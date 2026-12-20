/**
 * 生成 VitePress 双语文档镜像：
 *   docs/          → website/.docs/          英文（root locale，事实源）
 *   docs/zh-Hans/  → website/.docs/zh-Hans/  中文译文
 *
 * 源受控文档不做任何修改；副本只做构建期修复：
 *  1. frontmatter 的 title 以 YAML 保留字符（如反引号）开头时补引号，
 *     否则严格 YAML 解析（VitePress 的搜索索引）会失败；
 *  2. 修复少量既有 Markdown 缺陷（CommonMark 不支持代码段内用 \` 转义），
 *     这些行会让表格串列或端口渲染出裸标签；
 *  3. 把仓库根 AGENTS.md 改写为镜像根契约页；docs/ 之外的链接改 GitHub。
 * 副本是生成物，已加入 .gitignore，每次构建前重建。
 *
 * 用法：
 *   node scripts/prepare-docs.mjs          一次性镜像（docs:build 的预步骤）
 *   node scripts/prepare-docs.mjs --watch  监听 docs/ 与仓库根 AGENTS.md，
 *                                          变化时重建镜像并启动 vitepress dev（docs:dev）
 *
 * 两遍镜像共用同一套改写逻辑，链接解析基准始终是英文源 docs/：译文是整树
 * 复制，其中的相对链接文本仍按 docs/ 布局书写，只有落地目录不同。判定
 * 「是否在文档内 / 是否目录 / 是否越界到仓库根」都按源布局解析，改写后的
 * 链接（站内相对或 GitHub 绝对）在两遍镜像里都成立。
 */
import fs from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import { spawn } from 'node:child_process'

const scriptDir = path.dirname(fileURLToPath(import.meta.url))
const websiteDir = path.resolve(scriptDir, '..')
const repoRoot = path.resolve(websiteDir, '..')
const sourceDir = path.resolve(websiteDir, '../docs')
const targetDir = path.resolve(websiteDir, '.docs')
const zhSourceDir = path.join(sourceDir, 'zh-Hans')
const zhTargetDir = path.join(targetDir, 'zh-Hans')
const repoUrl = 'https://github.com/hexminds/tatum'
// 与 .vitepress/config.mts 的 repoBranch 保持一致；站点构建时用于站外链接。
const repoBranch = 'master'

function quoteTitleLine(line) {
  const matched = /^(\s*title:\s*)(.+?)\s*$/.exec(line)
  if (!matched) return line
  const value = matched[2]
  if (/^['"|>]/.test(value) || (!/^[`@&*!%[\]{},#]/.test(value) && !/:\s/.test(value))) return line
  return `${matched[1]}'${value.replace(/'/g, "''")}'`
}

function sanitizeFrontmatter(source) {
  if (!source.startsWith('---')) return source
  const end = source.indexOf('\n---', 3)
  if (end === -1) return source
  const fixed = source
    .slice(3, end)
    .split('\n')
    .map(quoteTitleLine)
    .join('\n')
  return `---${fixed}${source.slice(end)}`
}

let rewrittenLinks = 0

/** docs/ 内、但以目录形式存在且没有站点入口页的链接也要外链。 */
const README_REWRITE_DIRS = new Set(['adr', 'comparison'])
/** 英文遍不镜像 zh-Hans（单独处理）与旧演示器 web。 */
const MIRROR_EXCLUDES = new Set(['web', 'zh-Hans'])

function isInsideDocs(resolved, srcDir) {
  const rel = path.relative(srcDir, resolved)
  return rel !== '' && !rel.startsWith('..') && !path.isAbsolute(rel)
}

function rewriteOneLink(relPath, target, srcDir) {
  if (/^(?:https?:|mailto:|#|data:|\/)/.test(target)) return target
  if (target.includes('{') || target.includes('<')) return target
  const hashAt = target.indexOf('#')
  const rawPath = hashAt === -1 ? target : target.slice(0, hashAt)
  const hash = hashAt === -1 ? '' : target.slice(hashAt)
  if (!rawPath) return target

  const resolved = path.resolve(path.dirname(path.join(srcDir, relPath)), rawPath)
  if (resolved === srcDir) return target
  // 仓库根 AGENTS.md 是镜像根的契约页；两遍镜像的指向都落到英文站点的 /AGENTS，
  // 避免中文译文里的相对越界链接变成死链。框架阶段契约页内容中英同源。
  if (resolved === path.join(repoRoot, 'AGENTS.md')) return '/AGENTS' + hash
  if (path.basename(rawPath) === 'AGENTS.md' && !isInsideDocs(resolved, srcDir)) {
    return '/AGENTS' + hash
  }
  let isDir = false
  try {
    isDir = fs.statSync(resolved).isDirectory()
  } catch {
    // 不存在的目标保持原样，交给 VitePress 的死链检查报告。
    return target
  }

  if (isInsideDocs(resolved, srcDir)) {
    if (!isDir) return target
    const relDir = path.relative(srcDir, resolved).split(path.sep).join('/')
    const hasSiteIndex =
      fs.existsSync(path.join(resolved, 'index.md')) ||
      (README_REWRITE_DIRS.has(relDir) && fs.existsSync(path.join(resolved, 'README.md')))
    if (hasSiteIndex) return target
  }

  const relRepo = path.relative(repoRoot, resolved).split(path.sep).join('/')
  const kind = isDir ? 'tree' : 'blob'
  rewrittenLinks += 1
  return `${repoUrl}/${kind}/${repoBranch}/${relRepo}${hash}`
}

/**
 * docs/ 之外的链接（源码、脚本、任务卡等）和没有站点入口页的目录链接，
 * 在镜像里改写为 GitHub 链接；源文档保持相对路径不变。
 */
function rewriteRepoLinks(relPath, source, srcDir) {
  let fence = ''
  return source
    .split('\n')
    .map((line) => {
      const matched = /^\s*(`{3,}|~{3,})/.exec(line)
      if (matched) {
        const marker = matched[1][0]
        if (!fence) fence = marker
        else if (fence === marker) fence = ''
        return line
      }
      if (fence) return line
      return line.replace(/\]\(([^)\s]+)\)/g, (whole, target) => {
        const rewritten = rewriteOneLink(relPath, target, srcDir)
        return rewritten === target ? whole : `](${rewritten})`
      })
    })
    .join('\n')
}

/** docs/ 下的 README/index 在镜像里的落地路由，与 config.mts 的 rewrites 一致。 */
const docsRouteOverrides = {
  'index.md': '/',
  'adr/README.md': '/adr/',
  'comparison/README.md': '/comparison/',
  'onboarding/README.md': '/onboarding/'
}

/**
 * AGENTS.md 在仓库根，链接写法是仓库相对路径（如 docs/charter.md）。
 * 站点里它位于镜像根，docs/ 的内容也挂在根上，因此 docs 内文件要映射成
 * 站内路由；docs 之外的目标（源码、任务卡、缺陷记录）仍改 GitHub。
 */
function rewriteAgentsLink(target) {
  if (/^(?:https?:|mailto:|#|data:|\/)/.test(target)) return target
  if (target.includes('{') || target.includes('<')) return target
  const hashAt = target.indexOf('#')
  const rawPath = hashAt === -1 ? target : target.slice(0, hashAt)
  const hash = hashAt === -1 ? '' : target.slice(hashAt)
  if (!rawPath) return target

  const resolved = path.resolve(repoRoot, rawPath)
  if (!fs.existsSync(resolved)) return target
  if (resolved === path.join(repoRoot, 'AGENTS.md')) return '/AGENTS'

  const stat = fs.statSync(resolved)
  if (isInsideDocs(resolved, sourceDir)) {
    const relInDocs = path.relative(sourceDir, resolved).split(path.sep).join('/')
    if (!stat.isDirectory()) {
      const override = docsRouteOverrides[relInDocs]
      return override ? `${override}${hash}` : `/${relInDocs.replace(/\.md$/, '')}${hash}`
    }
    const hasSiteIndex =
      fs.existsSync(path.join(resolved, 'index.md')) ||
      (README_REWRITE_DIRS.has(relInDocs) && fs.existsSync(path.join(resolved, 'README.md')))
    if (hasSiteIndex) return `/${relInDocs}/${hash}`
  }

  const relRepo = path.relative(repoRoot, resolved).split(path.sep).join('/')
  const kind = stat.isDirectory() ? 'tree' : 'blob'
  return `${repoUrl}/${kind}/${repoBranch}/${relRepo}${hash}`
}

function rewriteAgentsSource(source) {
  let fence = ''
  return source
    .split('\n')
    .map((line) => {
      const matched = /^\s*(`{3,}|~{3,})/.exec(line)
      if (matched) {
        const marker = matched[1][0]
        if (!fence) fence = marker
        else if (fence === marker) fence = ''
        return line
      }
      if (fence) return line
      return line.replace(/\]\(([^)\s]+)\)/g, (whole, target) => {
        const rewritten = rewriteAgentsLink(target)
        return rewritten === target ? whole : `](${rewritten})`
      })
    })
    .join('\n')
}

function rewriteMarkdown(relPath, source, srcDir) {
  return rewriteRepoLinks(relPath, sanitizeFrontmatter(source), srcDir)
}

function copyDir(from, to, srcDir, rel = '') {
  fs.mkdirSync(to, { recursive: true })
  for (const entry of fs.readdirSync(from, { withFileTypes: true })) {
    if (rel === '' && MIRROR_EXCLUDES.has(entry.name)) continue
    const source = path.join(from, entry.name)
    const target = path.join(to, entry.name)
    const nextRel = rel ? `${rel}/${entry.name}` : entry.name
    if (entry.isDirectory()) {
      copyDir(source, target, srcDir, nextRel)
    } else if (entry.name.endsWith('.md')) {
      fs.writeFileSync(target, rewriteMarkdown(nextRel, fs.readFileSync(source, 'utf8'), srcDir), 'utf8')
    } else {
      fs.copyFileSync(source, target)
    }
  }
}

function mirror(from, to, srcDir) {
  fs.rmSync(to, { recursive: true, force: true })
  copyDir(from, to, srcDir)
}

function build() {
  rewrittenLinks = 0
  fs.rmSync(targetDir, { recursive: true, force: true })
  // 英文遍：docs/ → .docs/（排除 zh-Hans 子目录，它在中文遍单独镜像）
  mirror(sourceDir, targetDir, sourceDir)
  // 中文遍：docs/zh-Hans/ → .docs/zh-Hans/。链接仍按英文源布局解析（见文件头）。
  if (fs.existsSync(zhSourceDir)) {
    mirror(zhSourceDir, zhTargetDir, sourceDir)
    // 译文沿用源的 img/ 相对引用（如 syntax-v0.1.md → img/lexer-dfa.svg），
    // 但 docs/zh-Hans/ 本身没有该资源目录，从源 docs/ 补入以保持站内可直达。
    const srcImg = path.join(sourceDir, 'img')
    if (fs.existsSync(srcImg)) fs.cpSync(srcImg, path.join(zhTargetDir, 'img'), { recursive: true })
  }
  // 仓库根的 AGENTS.md 来自仓库根，作为镜像根的契约页；链接以仓库根为基准改写。
  const agentsSource = fs.readFileSync(path.join(repoRoot, 'AGENTS.md'), 'utf8')
  fs.writeFileSync(path.join(targetDir, 'AGENTS.md'), rewriteAgentsSource(agentsSource), 'utf8')

  const count = (dir) =>
    fs.readdirSync(dir, { withFileTypes: true }).reduce((sum, entry) => {
      const p = path.join(dir, entry.name)
      return sum + (entry.isDirectory() ? count(p) : entry.name.endsWith('.md') ? 1 : 0)
    }, 0)

  console.log(`[prepare-docs] 英文镜像 ${path.relative(websiteDir, targetDir)}（${count(targetDir)} 篇，含 AGENTS.md）`)
  if (fs.existsSync(zhTargetDir)) {
    console.log(`[prepare-docs] 中文镜像 ${path.relative(websiteDir, zhTargetDir)}（${count(zhTargetDir)} 篇）`)
  }
  console.log(`[prepare-docs] 站外链接改写 ${rewrittenLinks} 处 → ${repoUrl} 的 ${repoBranch} 分支`)
}

build()

// --watch：docs:dev 的实时镜像模式。VitePress 只监控 .docs/ 生成物、不监控 docs/ 源，
// 因此在 docs/ 与仓库根 AGENTS.md 变化时重建镜像，VitePress 会因 .docs/ 更新而热刷新。
if (process.argv.includes('--watch')) {
  let timer = null
  const scheduleRebuild = () => {
    clearTimeout(timer)
    timer = setTimeout(build, 120)
  }
  // recursive 在 Windows/macOS 生效；Linux 下该选项被忽略、仅监听顶层目录。
  fs.watch(sourceDir, { recursive: true }, scheduleRebuild)
  fs.watch(path.join(repoRoot, 'AGENTS.md'), scheduleRebuild)
  console.log('[prepare-docs] --watch：监听 docs/ 与仓库根 AGENTS.md，改动后自动重建镜像')

  const vitepressBin = path.join(websiteDir, 'node_modules', 'vitepress', 'bin', 'vitepress.js')
  const child = spawn(process.execPath, [vitepressBin, 'dev'], { cwd: websiteDir, stdio: 'inherit' })
  child.on('exit', (code) => process.exit(code ?? 0))
}
