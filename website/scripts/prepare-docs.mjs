/**
 * 生成 VitePress 构建用的文档镜像：docs/ → website/.docs/
 *
 * 源受控文档不做任何修改；副本只做两类构建期修复：
 *  1. frontmatter 的 title 以 YAML 保留字符（如反引号）开头时补引号，
 *     否则严格 YAML 解析（VitePress 的搜索索引）会失败；
 *  2. 修复少量既有 Markdown 缺陷（CommonMark 不支持代码段内用 \` 转义），
 *     这些行会让表格串列或端口渲染出裸标签；
 *  3. 把仓库根 AGENTS.md 改写为镜像根 AGENTS.md：仓库相对链接映射到站内
 *     路由（docs/ 之外改 GitHub），指向它的链接改到站内 /AGENTS。
 * 副本是生成物，已加入 .gitignore，每次构建前重建。
 */
import fs from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'

const scriptDir = path.dirname(fileURLToPath(import.meta.url))
const websiteDir = path.resolve(scriptDir, '..')
const repoRoot = path.resolve(websiteDir, '..')
const sourceDir = path.resolve(websiteDir, '../docs')
const targetDir = path.resolve(websiteDir, '.docs')
const repoUrl = 'https://github.com/hexminds/tatum'
// 与 .vitepress/config.mts 的 repoBranch 保持一致；站点构建时用于站外链接。
const repoBranch = 'master'

const BT = '`'

// 已知缺陷行的定点修复；按文件路径 + 原文精确定位，找不到时跳过并告警。
const repairs = [
  {
    file: 'adr/README.md',
    from: `（${BT}\\\\ \\' \\" \\${BT} \\?${BT}、`,
    to: `（${BT}${BT}\\\\ \\' \\" \\${BT} \\?${BT}${BT}、`
  },
  {
    file: '07-traceability.md',
    from: `「\\${BT}7, 7\\${BT} 不存在」`,
    to: `「${BT}7, 7${BT} 不存在」`
  },
  {
    file: 'development-log.md',
    from: `${BT}| \\${BT}A## 6. 实现记录${BT}，D4`,
    to: `${BT}${BT}| ${BT}A## 6. 实现记录${BT}${BT}，D4`
  }
]

function quoteTitleLine(line) {
  const matched = /^(\s*title:\s*)(.+?)\s*$/.exec(line)
  if (!matched) return line
  const value = matched[2]
  if (/^['"|>]/.test(value) || !/^[`@&*!%[\]{},#]/.test(value)) return line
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

function isInsideDocs(resolved) {
  const rel = path.relative(sourceDir, resolved)
  return rel !== '' && !rel.startsWith('..') && !path.isAbsolute(rel)
}

function rewriteOneLink(relPath, target) {
  if (/^(?:https?:|mailto:|#|data:|\/)/.test(target)) return target
  if (target.includes('{') || target.includes('<')) return target
  const hashAt = target.indexOf('#')
  const rawPath = hashAt === -1 ? target : target.slice(0, hashAt)
  const hash = hashAt === -1 ? '' : target.slice(hashAt)
  if (!rawPath) return target

  const resolved = path.resolve(path.dirname(path.join(sourceDir, relPath)), rawPath)
  if (resolved === sourceDir) return target
  // 仓库根 AGENTS.md 被收录为文档中心的契约页（镜像根 AGENTS.md），
  // 所有指向它的链接都改到站内 /AGENTS，不再外链 GitHub。
  if (resolved === path.join(repoRoot, 'AGENTS.md')) return '/AGENTS'
  let isDir = false
  try {
    isDir = fs.statSync(resolved).isDirectory()
  } catch {
    // 不存在的目标保持原样，交给 VitePress 的死链检查报告。
    return target
  }

  if (isInsideDocs(resolved)) {
    if (!isDir) return target
    const relDir = path.relative(sourceDir, resolved).split(path.sep).join('/')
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
 * docs/ 之外的链接（AGENTS.md、源码、脚本、任务卡等）和没有站点入口页的
 * 目录链接，在镜像里改写为 GitHub 链接；源文档保持相对路径不变。
 */function rewriteRepoLinks(relPath, source) {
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
        const rewritten = rewriteOneLink(relPath, target)
        return rewritten === target ? whole : `](${rewritten})`
      })
    })
    .join('\n')
}

/** docs/ 下的 README/00-index 在镜像里的落地路由，与 config.mts 的 rewrites 一致。 */
const docsRouteOverrides = {
  '00-index.md': '/',
  'adr/README.md': '/adr/',
  'comparison/README.md': '/comparison/',
  'onboarding/README.md': '/onboarding/'
}

function docsRoute(relInDocs, hash) {
  const override = docsRouteOverrides[relInDocs]
  return override ? `${override}${hash}` : `/${relInDocs.replace(/\.md$/, '')}${hash}`
}

/**
 * AGENTS.md 在仓库根，链接写法是仓库相对路径（如 docs/01-charter.md）。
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
  if (isInsideDocs(resolved)) {
    const relInDocs = path.relative(sourceDir, resolved).split(path.sep).join('/')
    if (!stat.isDirectory()) return docsRoute(relInDocs, hash)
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

function rewriteMarkdown(relPath, source) {
  let output = sanitizeFrontmatter(source)
  for (const repair of repairs) {
    if (repair.file !== relPath) continue
    if (!output.includes(repair.from)) {
      console.warn(`[prepare-docs] 修复目标已变化，跳过：${relPath}`)
      continue
    }
    output = output.replace(repair.from, repair.to)
  }
  return rewriteRepoLinks(relPath, output)
}

function copyDir(from, to, rel = '') {
  fs.mkdirSync(to, { recursive: true })
  for (const entry of fs.readdirSync(from, { withFileTypes: true })) {
    // docs/web 是旧的单页演示器，不属于文档中心，且体积大
    if (rel === '' && entry.name === 'web') continue
    const source = path.join(from, entry.name)
    const target = path.join(to, entry.name)
    const nextRel = rel ? `${rel}/${entry.name}` : entry.name
    if (entry.isDirectory()) {
      copyDir(source, target, nextRel)
    } else if (entry.name.endsWith('.md')) {
      fs.writeFileSync(target, rewriteMarkdown(nextRel, fs.readFileSync(source, 'utf8')), 'utf8')
    } else {
      fs.copyFileSync(source, target)
    }
  }
}

fs.rmSync(targetDir, { recursive: true, force: true })
copyDir(sourceDir, targetDir)
// 仓库根的 AGENTS.md 不属于 docs/，但文档中心把它作为可站内阅读的契约页；
// 它的链接以仓库根为基准，需要走 AGENTS 专用的路由映射后再写入镜像。
const agentsSource = fs.readFileSync(path.join(repoRoot, 'AGENTS.md'), 'utf8')
fs.writeFileSync(
  path.join(targetDir, 'AGENTS.md'),
  rewriteAgentsSource(agentsSource),
  'utf8'
)

const count = (dir) =>
  fs.readdirSync(dir, { withFileTypes: true }).reduce((sum, entry) => {
    const p = path.join(dir, entry.name)
    return sum + (entry.isDirectory() ? count(p) : entry.name.endsWith('.md') ? 1 : 0)
  }, 0)

console.log(`[prepare-docs] 已生成 ${path.relative(websiteDir, targetDir)}（${count(targetDir)} 篇）`)
console.log(`[prepare-docs] 站外链接改写 ${rewrittenLinks} 处 → ${repoUrl} 的 ${repoBranch} 分支`)
