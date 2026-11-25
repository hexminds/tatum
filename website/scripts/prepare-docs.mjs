/**
 * 生成 VitePress 构建用的文档镜像：docs/ → website/.docs/
 *
 * 源受控文档不做任何修改；副本只做两类构建期修复：
 *  1. frontmatter 的 title 以 YAML 保留字符（如反引号）开头时补引号，
 *     否则严格 YAML 解析（VitePress 的搜索索引）会失败；
 *  2. 修复少量既有 Markdown 缺陷（CommonMark 不支持代码段内用 \` 转义），
 *     这些行会让表格串列或端口渲染出裸标签。
 * 副本是生成物，已加入 .gitignore，每次构建前重建。
 */
import fs from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'

const scriptDir = path.dirname(fileURLToPath(import.meta.url))
const websiteDir = path.resolve(scriptDir, '..')
const sourceDir = path.resolve(websiteDir, '../docs')
const targetDir = path.resolve(websiteDir, '.docs')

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
  return output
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

const count = (dir) =>
  fs.readdirSync(dir, { withFileTypes: true }).reduce((sum, entry) => {
    const p = path.join(dir, entry.name)
    return sum + (entry.isDirectory() ? count(p) : entry.name.endsWith('.md') ? 1 : 0)
  }, 0)

console.log(`[prepare-docs] 已生成 ${path.relative(websiteDir, targetDir)}（${count(targetDir)} 篇）`)
