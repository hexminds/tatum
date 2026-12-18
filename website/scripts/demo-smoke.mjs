/**
 * 词法自动机网页演示器冒烟测试（零第三方依赖）。
 *
 * 用本机 Chrome/Edge 的无头 CDP 打开 docs/web/index.html，读取页面自带示例，
 * 逐一驱动步进按钮，断言 UI 记号流/诊断与 TATUM_LEXER_DFA.simulate() 一致，
 * 并在 .screenshots/demo-smoke/ 留截图。浏览器驱动只依赖 Node 22+ 的 fetch /
 * WebSocket，不引入 playwright/puppeteer，保持演示器零依赖的约束。
 *
 * 用法：
 *   npm --prefix website run demo:smoke
 *   TATUM_DEMO_BROWSER=/path/to/chrome npm --prefix website run demo:smoke
 *
 * 退出码：全部示例通过为 0；断言失败为 1；依赖缺失（Node < 22 没有内建
 * WebSocket，或找不到 Chrome/Edge）为 77，供 CTest 按 SKIP_RETURN_CODE
 * 跳过而不是判失败。
 */
import fs from 'node:fs'
import os from 'node:os'
import path from 'node:path'
import crypto from 'node:crypto'
import { spawn, spawnSync } from 'node:child_process'
import { fileURLToPath, pathToFileURL } from 'node:url'

const scriptDir = path.dirname(fileURLToPath(import.meta.url))
const websiteDir = path.resolve(scriptDir, '..')
const repoRoot = path.resolve(websiteDir, '..')
const pageUrl = pathToFileURL(path.join(repoRoot, 'docs', 'web', 'index.html')).href
const shotDir = path.join(repoRoot, '.screenshots', 'demo-smoke')

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms))

// 并行 CTest（ctest -j）下无头浏览器启动与页面加载会被其它重负载用例拖慢，
// 所有等待统一用宽松的总时限，避免偶发超时把整轮 CTest 染红。
const BROWSER_START_TIMEOUT_MS = 30000
const CONNECT_TIMEOUT_MS = 30000
const READY_TIMEOUT_MS = 60000
const CDP_TIMEOUT_MS = 60000

function findBrowser() {
  const envPaths = [process.env.TATUM_DEMO_BROWSER, process.env.CHROME_PATH].filter(Boolean)
  const winPaths = [
    'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe',
    'C:/Program Files/Google/Chrome/Application/chrome.exe',
    'C:/Program Files (x86)/Google/Chrome/Application/chrome.exe'
  ]
  const candidates = [
    ...envPaths.map((p) => ({ value: p, absolute: true })),
    ...winPaths.filter((p) => fs.existsSync(p)).map((p) => ({ value: p, absolute: true })),
    ...['google-chrome', 'chromium', 'chromium-browser'].map((p) => ({ value: p, absolute: false }))
  ]
  for (const c of candidates) {
    if (c.absolute) {
      if (fs.existsSync(c.value)) return c.value
      continue
    }
    const probe = spawnSync(c.value, ['--version'], { stdio: 'ignore' })
    if (probe.status === 0) return c.value
  }
  return null
}

class CDP {
  constructor(ws) {
    this.ws = ws
    this.nextId = 1
    this.pending = new Map()
    ws.addEventListener('message', (event) => {
      const msg = JSON.parse(event.data)
      if (!msg.id) return
      const slot = this.pending.get(msg.id)
      if (!slot) return
      this.pending.delete(msg.id)
      if (msg.error) slot.reject(new Error(`${msg.error.message} (${msg.error.code})`))
      else slot.resolve(msg.result)
    })
  }

  send(method, params = {}) {
    const id = this.nextId++
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        this.pending.delete(id)
        reject(new Error(`CDP 调用超时（${CDP_TIMEOUT_MS}ms）：${method}`))
      }, CDP_TIMEOUT_MS)
      this.pending.set(id, {
        resolve: (value) => { clearTimeout(timer); resolve(value) },
        reject: (err) => { clearTimeout(timer); reject(err) }
      })
      this.ws.send(JSON.stringify({ id, method, params }))
    })
  }

  async evaluate(expression) {
    const result = await this.send('Runtime.evaluate', {
      expression,
      returnByValue: true,
      awaitPromise: true
    })
    if (result.exceptionDetails) {
      const detail = result.exceptionDetails.exception?.description || result.exceptionDetails.text
      throw new Error(`页面脚本异常：${detail}`)
    }
    return result.result.value
  }
}

async function connect(port) {
  let targets = []
  const deadline = Date.now() + CONNECT_TIMEOUT_MS
  while (Date.now() < deadline) {
    try {
      const res = await fetch(`http://127.0.0.1:${port}/json/list`)
      targets = await res.json()
      if (targets.some((t) => t.type === 'page')) break
    } catch {
      // 浏览器还没监听，继续等
    }
    await sleep(100)
  }
  const target = targets.find((t) => t.type === 'page')
  if (!target) throw new Error(`无头浏览器没有可用的 page target（port=${port}）`)
  const ws = new WebSocket(target.webSocketDebuggerUrl)
  await new Promise((resolve, reject) => {
    const timer = setTimeout(
      () => reject(new Error(`CDP WebSocket 连接超时（${CONNECT_TIMEOUT_MS}ms）`)),
      CONNECT_TIMEOUT_MS
    )
    ws.addEventListener('open', () => { clearTimeout(timer); resolve() }, { once: true })
    ws.addEventListener('error', () => {
      clearTimeout(timer)
      reject(new Error('CDP WebSocket 连接失败'))
    }, { once: true })
  })
  return new CDP(ws)
}

async function waitReady(cdp) {
  // 就绪条件只依赖演示器自身的脚本与 DOM：页面头部引用了 Google Fonts 外链样式，
  // 在断网/代理受限/并行负载下 `load` 事件可能长时间不触发（readyState 停在
  // interactive），以 readyState === 'complete' 判就绪会把外网抖动变成假失败。
  const deadline = Date.now() + READY_TIMEOUT_MS
  let lastError = null
  while (Date.now() < deadline) {
    try {
      const ok = await cdp.evaluate(`(function(){
        return document.readyState !== 'loading' &&
          !!window.TATUM_LEXER_DFA && !!window.TATUM_LEXER_DFA.data &&
          !!document.getElementById('lexer-sim') &&
          !!document.getElementById('sim-input') &&
          !!document.getElementById('sim-preset');
      })()`)
      if (ok) return
      lastError = null
    } catch (err) {
      // 导航过程中执行上下文可能尚未建立，继续轮询
      lastError = err
    }
    await sleep(100)
  }
  let snapshot = 'unavailable'
  try {
    snapshot = JSON.stringify(await cdp.evaluate(`(function(){
      return {
        readyState: document.readyState,
        hasDfa: !!window.TATUM_LEXER_DFA,
        hasSim: !!document.getElementById('lexer-sim'),
        hasPreset: !!document.getElementById('sim-preset')
      };
    })()`))
  } catch {
    // 保留 unavailable
  }
  const tail = lastError ? `；最后一次错误：${lastError.message}` : ''
  throw new Error(
    `页面加载超时（${READY_TIMEOUT_MS}ms）：演示器脚本未就绪，页面状态 ${snapshot}${tail}`
  )
}

async function screenshot(cdp, name) {
  const clip = await cdp.evaluate(`(function(){
    var r = document.getElementById('lexer-sim').getBoundingClientRect();
    return { x: r.left + window.scrollX, y: r.top + window.scrollY,
             width: r.width, height: r.height };
  })()`)
  if (!clip.width || !clip.height) throw new Error('演示器容器尺寸为零，无法截图')
  const shot = await cdp.send('Page.captureScreenshot', {
    format: 'png',
    captureBeyondViewport: true,
    clip: { ...clip, scale: 1 }
  })
  const file = path.join(shotDir, name)
  await fs.promises.writeFile(file, Buffer.from(shot.data, 'base64'))
  return file
}

if (typeof WebSocket !== 'function') {
  console.log('演示器冒烟跳过：当前 Node 没有内建 WebSocket（需要 Node 22+）')
  process.exit(77)
}

const browserPath = findBrowser()
if (!browserPath) {
  console.log('演示器冒烟跳过：未找到 Chrome/Edge；可用 TATUM_DEMO_BROWSER 指定路径')
  process.exit(77)
}

const profileDir = await fs.promises.mkdtemp(path.join(os.tmpdir(), 'tatum-demo-smoke-'))
const args = [
  '--headless=new',
  '--disable-gpu',
  '--hide-scrollbars',
  '--no-first-run',
  '--no-default-browser-check',
  '--disable-extensions',
  '--no-proxy-server',
  // 演示器页面头部引用了 Google Fonts 外链；测试里直接让域名解析失败，
  // 避免断网/代理抖动拖住 load 事件，让结果与网络环境无关。
  '--host-resolver-rules=MAP * ~NOTFOUND',
  '--remote-allow-origins=*',
  '--remote-debugging-port=0',
  `--user-data-dir=${profileDir}`,
  '--window-size=1440,900',
  'about:blank'
]
if (process.platform === 'linux') args.push('--no-sandbox')

const browser = spawn(browserPath, args, { stdio: 'ignore' })
let ws = null
const failures = []

try {
  let port = 0
  const portFile = path.join(profileDir, 'DevToolsActivePort')
  const portDeadline = Date.now() + BROWSER_START_TIMEOUT_MS
  while (Date.now() < portDeadline && !port) {
    if (fs.existsSync(portFile)) {
      const first = fs.readFileSync(portFile, 'utf8').split(/\r?\n/)[0]
      port = Number.parseInt(first, 10) || 0
    }
    if (!port) await sleep(100)
  }
  if (!port) throw new Error(`读取 DevToolsActivePort 超时（${BROWSER_START_TIMEOUT_MS}ms）`)

  const cdp = await connect(port)
  ws = cdp.ws
  await cdp.send('Page.enable')
  await cdp.send('Runtime.enable')
  await cdp.send('Emulation.setDeviceMetricsOverride', {
    width: 1440, height: 900, deviceScaleFactor: 1, mobile: false
  })
  await cdp.send('Page.navigate', { url: pageUrl })
  await waitReady(cdp)

  const shape = await cdp.evaluate(`(function(){
    var d = window.TATUM_LEXER_DFA.data;
    return {
      states: d.states.length,
      nodes: document.querySelectorAll('#sim-node, .sim-node').length,
      edges: document.querySelectorAll('.sim-edge').length
    };
  })()`)
  if (shape.nodes !== shape.states || shape.edges === 0) {
    throw new Error(`状态图渲染异常：states=${shape.states} nodes=${shape.nodes} edges=${shape.edges}`)
  }

  const presets = await cdp.evaluate(`Array.from(document.querySelectorAll('#sim-preset option'))
    .map(function (o) { return o.value; }).filter(Boolean)`)
  if (!presets.length) throw new Error('页面没有可驱动的示例')

  await fs.promises.mkdir(shotDir, { recursive: true })
  console.log(`演示器冒烟：${presets.length} 个示例，浏览器 ${path.basename(browserPath)}`)

  for (let i = 0; i < presets.length; i++) {
    const source = presets[i]
    const expr = JSON.stringify(source)
    const expected = await cdp.evaluate(`(function(){
      var r = window.TATUM_LEXER_DFA.simulate(${expr}, { trace: true });
      return {
        tokens: r.tokens.map(function (t) {
          return t.kind + ' ' + t.line + ':' + t.col + ' ' + JSON.stringify(t.text);
        }),
        error: r.error ? r.error.line + ':' + r.error.col + ' ' + r.error.msg : null,
        steps: r.steps.length
      };
    })()`)
    const actual = await cdp.evaluate(`(function(){
      var ta = document.getElementById('sim-input');
      ta.value = ${expr};
      ta.dispatchEvent(new Event('input', { bubbles: true }));
      var btn = document.getElementById('sim-step');
      var n = 0;
      while (!btn.disabled && n < 5000) { btn.click(); n++; }
      var panel = document.getElementById('sim-error-panel');
      return {
        tokens: Array.from(document.querySelectorAll('#sim-tokens li'))
          .map(function (li) { return li.textContent.trim(); }),
        error: panel.hidden ? null : document.getElementById('sim-error').textContent,
        steps: n,
        state: document.getElementById('sim-state-name').textContent,
        depth: document.getElementById('sim-depth').textContent
      };
    })()`)

    const problems = []
    if (JSON.stringify(actual.tokens) !== JSON.stringify(expected.tokens)) {
      problems.push(`记号流不符：期望 ${JSON.stringify(expected.tokens)}，实际 ${JSON.stringify(actual.tokens)}`)
    }
    const wantError = expected.error
      ? `${expected.error}（扫描终止，已扫记号保留）`
      : null
    if (actual.error !== wantError) {
      problems.push(`诊断不符：期望 ${JSON.stringify(wantError)}，实际 ${JSON.stringify(actual.error)}`)
    }
    // 成功路径最后一次点击只是让 step() 收尾并禁用按钮，不计入转移步数；
    // 错误路径在出错那一步即禁用，故两者一致。
    const wantClicks = expected.steps + (expected.error ? 0 : 1)
    if (actual.steps !== wantClicks) {
      problems.push(`步数不符：期望 ${wantClicks}，实际 ${actual.steps}`)
    }
    if (!expected.error && (actual.state !== 'START' || actual.depth !== 'd=0')) {
      problems.push(`结束状态异常：${actual.state} / ${actual.depth}`)
    }

    const digest = crypto.createHash('sha1').update(source).digest('hex').slice(0, 8)
    const shot = await screenshot(cdp, `${String(i + 1).padStart(2, '0')}-${digest}.png`)
    if (problems.length) {
      failures.push({ i: i + 1, source, problems })
      console.log(`FAIL ${i + 1}/${presets.length} ${JSON.stringify(source)}`)
      problems.forEach((p) => console.log(`     ${p}`))
    } else {
      console.log(`PASS ${i + 1}/${presets.length} ${JSON.stringify(source)} → ${path.basename(shot)}`)
    }
  }

  if (failures.length) {
    throw new Error(`${failures.length}/${presets.length} 个示例断言失败`)
  }
  console.log(`全部通过，截图目录：${shotDir}`)
} catch (err) {
  console.error(`演示器冒烟失败：${err.message}`)
  process.exitCode = 1
} finally {
  if (ws && ws.readyState === WebSocket.OPEN) ws.close()
  if (process.platform === 'win32') {
    spawnSync('taskkill', ['/PID', String(browser.pid), '/T', '/F'], { stdio: 'ignore' })
  } else {
    browser.kill('SIGKILL')
  }
  try {
    await fs.promises.rm(profileDir, { recursive: true, force: true, maxRetries: 5, retryDelay: 200 })
  } catch {
    // 临时目录残留不影响断言结果
  }
  // 兜底：若 WebSocket 关闭握手或浏览器残留子进程仍拖住事件循环，强制退出，
  // 避免 CTest 撞到 300 秒用例上限（历史上出现过断言全过后卡在 Edge 清理）。
  setTimeout(() => process.exit(process.exitCode || 0), 5000).unref()
}
