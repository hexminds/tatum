import fs from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import { defineConfig } from 'vitepress'

const configDir = path.dirname(fileURLToPath(import.meta.url))
// 构建用的文档镜像由 scripts/prepare-docs.mjs 生成；源文档始终在 docs/
const docsDir = path.resolve(configDir, '../.docs')
const sourceDocsDir = path.resolve(configDir, '../../docs')
const repoUrl = 'https://github.com/hexminds/tatum'
const repoBranch = 'master'

/**
 * 从文档镜像的 frontmatter 读取标题；缺失时回退到首个一级标题。
 * 镜像内容来自 docs/，站点不改写任何受控文档。
 */
function readTitle(file: string): string {
  const raw = fs.readFileSync(file, 'utf8')
  const frontmatter = /^---\r?\n([\s\S]*?)\r?\n---/.exec(raw)
  let title = ''
  if (frontmatter) {
    const matched = /^title:\s*(.+)$/m.exec(frontmatter[1])
    if (matched) title = matched[1].trim().replace(/^['"]|['"]$/g, '')
  }
  if (!title) {
    const heading = /^#\s+(.+)$/m.exec(raw)
    title = heading ? heading[1].trim() : path.basename(file, '.md')
  }
  // 侧栏是纯文本渲染，去掉行内代码反引号，避免标题里露出 `fs` 这种写法。
  return title.replace(/`/g, '')
}

function readAdrId(file: string): string | undefined {
  const raw = fs.readFileSync(file, 'utf8')
  const matched = /^adr_id:\s*(ADR-\d+)$/m.exec(raw)
  return matched?.[1]
}

/** 读取 frontmatter 的标量字段（category / status）。 */
function readField(file: string, key: string): string | undefined {
  const raw = fs.readFileSync(file, 'utf8')
  const frontmatter = /^---\r?\n([\s\S]*?)\r?\n---/.exec(raw)
  if (!frontmatter) return undefined
  const matched = new RegExp(`^${key}:\\s*(.+)$`, 'm').exec(frontmatter[1])
  return matched?.[1].trim().replace(/^['"]|['"]$/g, '')
}

/** 文档状态徽标：Draft / Deprecated / Archived 与非权威文档的标记。 */
function statusBadge(file: string, authoritative: boolean): string {
  const status = readField(file, 'status') ?? ''
  if (status === 'Draft') return '草稿'
  if (status === 'Deprecated') return '废弃'
  if (status === 'Archived') return '归档'
  if (!authoritative) return '非权威'
  return ''
}

function docLink(sub: string, name: string): string {
  if (name === 'README.md') return `/${sub}/`
  if (sub === '' && name === 'index.md') return '/'
  return `/${sub ? `${sub}/` : ''}${name.replace(/\.md$/, '')}`
}

function docTitle(sub: string, name: string): string {
  return readTitle(path.join(docsDir, sub, name))
}

function docItems(sub: string, names: string[], authoritative = true) {
  return names.map((name) => {
    const title = docTitle(sub, name)
    const badge = statusBadge(path.join(docsDir, sub, name), authoritative)
    return { text: badge ? `${title} · ${badge}` : title, link: docLink(sub, name) }
  })
}

function allDocs(sub: string, exclude: string[] = []) {
  const abs = path.join(docsDir, sub)
  return fs
    .readdirSync(abs, { withFileTypes: true })
    .filter((entry) => entry.isFile() && entry.name.endsWith('.md'))
    .map((entry) => entry.name)
    .filter((name) => !exclude.includes(name))
    .sort((a, b) => a.localeCompare(b, 'en'))
}

const ADR_VOLUMES = [
  { from: 1, to: 50 },
  { from: 51, to: 100 },
  { from: 101, to: 150 },
  { from: 151, to: 200 },
  { from: 201, to: 9999 }
]

/** ADR 侧栏按 digests/ 的编号区间折叠分组，与索引分层保持同源。 */
function adrGroups() {
  const files = allDocs('adr', ['0000-template.md', 'README.md'])
  return ADR_VOLUMES.map((vol) => {
    const items = files
      .filter((name) => {
        const id = readAdrId(path.join(docsDir, 'adr', name))
        const n = id ? parseInt(id.slice(4), 10) : NaN
        return n >= vol.from && n <= vol.to
      })
      .map((name) => {
        const abs = path.join(docsDir, 'adr', name)
        const id = readAdrId(abs)
        return {
          text: id ? `${id} ${readTitle(abs)}` : readTitle(abs),
          link: docLink('adr', name)
        }
      })
    return {
      text: `ADR ${String(vol.from).padStart(4, '0')}–${vol.to === 9999 ? '…' : String(vol.to).padStart(4, '0')}`,
      collapsed: true,
      items
    }
  }).filter((group) => group.items.length > 0)
}

const base = process.env.DOCS_BASE || '/'

/** 站点同时展示软件版本（CMakeLists.txt）与文档版本（docs/index.md），二者随源码仓库同步。 */
function readSoftwareVersion(): string {
  try {
    const cmake = fs.readFileSync(path.resolve(configDir, '../../CMakeLists.txt'), 'utf8')
    return /project\s*\(\s*tatum\s+VERSION\s+([0-9][0-9.]*)/i.exec(cmake)?.[1] ?? 'unknown'
  } catch {
    return 'unknown'
  }
}

function readDocsVersion(): string {
  try {
    const raw = fs.readFileSync(path.join(sourceDocsDir, 'index.md'), 'utf8')
    return /^version:\s*(.+)$/m.exec(raw)?.[1].trim().replace(/^['"]|['"]$/g, '') ?? 'unknown'
  } catch {
    return 'unknown'
  }
}

const softwareVersion = readSoftwareVersion()
const docsVersion = readDocsVersion()

/**
 * 根侧栏按源文档的 frontmatter.category 分组生成，缺省 category 视为漏登记：
 * 构建期抛错，强制每份 docs/ 根文档都有归属。分类维度与 00-index.md §1.1 同源。
 */
const CATEGORY_GROUPS: Array<{ key: string; text: string }> = [
  { key: 'overview', text: '概览与治理' },
  { key: 'design', text: '架构与设计' },
  { key: 'quality', text: '质量与运维' },
  { key: 'guide', text: '指南' },
  { key: 'history', text: '编年与计划' }
]

function rootSidebar() {
  const names = allDocs('', ['AGENTS.md'])
  const grouped = new Map<string, string[]>()
  for (const name of names) {
    const cat = readField(path.join(docsDir, name), 'category')
    if (!cat || !CATEGORY_GROUPS.some((g) => g.key === cat)) {
      throw new Error(`docs/${name} 缺少合法 category，请补 frontmatter（见 ADR-0233 D4）`)
    }
    if (!grouped.has(cat)) grouped.set(cat, [])
    grouped.get(cat)!.push(name)
  }
  return CATEGORY_GROUPS.filter((g) => grouped.has(g.key)).map((g) => ({
    text: g.text,
    items: docItems('', grouped.get(g.key)!)
  }))
}

export default defineConfig({
  lang: 'zh-CN',
  title: 'Tatum文档中心',
  description: 'Tatum：面向 x86 的汇编器与宏预处理器 — 文档中心',
  base,
  srcDir: docsDir,
  cleanUrls: false,
  rewrites: {
    'adr/README.md': 'adr/index.md',
    'comparison/README.md': 'comparison/index.md',
    'onboarding/README.md': 'onboarding/index.md'
  },
  // 站外链接已由 scripts/prepare-docs.mjs 在镜像里改写为 GitHub 链接，
  // 其余相对链接交给 VitePress 做死链检查。
  head: [['meta', { name: 'theme-color', content: '#2f6f4f' }]],
  markdown: {
    // 文档里大量尖括号占位符（如 <segment>:<offset>、<golden>/cases/…）未用代码段包裹；
    // 关闭内联 HTML 才能按字面展示，同时避免 Vue 把它们当未闭合标签。
    html: false,
    // 本站不使用 markdown-it-attrs 的属性语法；而它的 curlyAttrs 会把行内代码里的
    // `{vex}`/`{rex2}` 等占位符误判为属性块，导致 inferTitle 阶段崩溃（构建失败）。
    // 关掉该插件即可，不影响任何现有页面。
    attrs: { disable: true },
    // 文档里的 ```nasm 代码块沿用 x86 汇编语法高亮
    languageAlias: { nasm: 'asm', tasm: 'asm' },
    config(md) {
      // 行内代码里的 {{...}}（如 ADR-0125 的 C 初始化器）会被 Vue 当插值解析；
      // 在 code_inline 上加 v-pre 关闭编译。围栏代码块由 VitePress 自行处理。
      const render = md.renderer.rules.code_inline
      if (render) {
        md.renderer.rules.code_inline = (tokens, idx, options, env, self) =>
          render(tokens, idx, options, env, self).replace('<code', '<code v-pre')
      }
    }
  },
  themeConfig: {
    nav: [
      { text: '首页', link: '/' },
      { text: '上手', link: '/onboarding/' },
      { text: '手册', link: '/guide-user-manual' },
      { text: 'ADR', link: '/adr/' },
      { text: '状态', link: '/development-status' },
      { text: `v${softwareVersion} · 文档 ${docsVersion}`, link: '/development-status' }
    ],
    sidebar: {
      '/adr/': [
        { text: 'ADR 索引与规则', link: '/adr/' },
        ...adrGroups()
      ],
      '/plan/': [
        { text: '计划', items: docItems('plan', allDocs('plan')) }
      ],
      '/process/': [
        { text: '流程', items: docItems('process', allDocs('process')) }
      ],
      '/reference/': [
        { text: '参考', items: docItems('reference', allDocs('reference')) }
      ],
      '/comparison/': [
        {
          text: '对比与分析报告（归档快照）',
          items: [
            { text: '归档索引', link: '/comparison/' },
            ...docItems('comparison', allDocs('comparison', ['README.md']), false)
          ]
        }
      ],
      '/': rootSidebar()
    },
    search: {
      provider: 'local',
      options: {
        detailedView: true,
        translations: {
          button: {
            buttonText: '搜索文档',
            buttonAriaLabel: '搜索文档'
          },
          modal: {
            displayDetails: '显示详情',
            resetButtonTitle: '清除查询条件',
            backButtonTitle: '返回',
            noResultsText: '没有找到结果',
            footer: {
              selectText: '选择',
              selectKeyAriaLabel: '回车',
              navigateText: '切换',
              navigateUpKeyAriaLabel: '向上',
              navigateDownKeyAriaLabel: '向下',
              closeText: '关闭',
              closeKeyAriaLabel: 'Esc'
            }
          }
        }
      }
    },
    outline: { level: [2, 3], label: '本页目录' },
    docFooter: { prev: '上一页', next: '下一页' },
    sidebarMenuLabel: '目录',
    returnToTopLabel: '回到顶部',
    darkModeSwitchLabel: '外观',
    lightModeSwitchLabel: '浅色模式',
    socialLinks: [{ icon: 'github', link: repoUrl }],
    editLink: {
      // 镜像根的 AGENTS.md 来自仓库根，其余页面来自 docs/；编辑链接要分别指回去。
      // 注意：pattern 会被序列化后在渲染端执行，不能引用外层变量，URL 必须内联。
      pattern: ({ filePath }: { filePath: string }) =>
        filePath === 'AGENTS.md'
          ? 'https://github.com/hexminds/tatum/edit/master/AGENTS.md'
          : `https://github.com/hexminds/tatum/edit/master/docs/${filePath}`,
      text: '在 GitHub 上编辑此页'
    },
    footer: {
      message: `软件版本 ${softwareVersion} · 文档版本 ${docsVersion}；文档内容以仓库内 docs/ 受控文档为准`,
      copyright: 'tatum · 汇编器与宏预处理器'
    }
  }
})
