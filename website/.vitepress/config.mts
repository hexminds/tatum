import fs from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import { defineConfig } from 'vitepress'

const configDir = path.dirname(fileURLToPath(import.meta.url))
// 构建用的双语文档镜像由 scripts/prepare-docs.mjs 生成；源文档始终在 docs/
// 与 docs/zh-Hans/。root locale = 英文（事实源），zh-Hans locale = 中文译文。
const docsDir = path.resolve(configDir, '../.docs')
const sourceDocsDir = path.resolve(configDir, '../../docs')
const repoUrl = 'https://github.com/hexminds/tatum'
const repoBranch = 'master'

type LocaleKey = 'root' | 'zh-Hans'

/** 每种语言的界面文案。文档正文标题仍取自 frontmatter.title（逐批翻译中）。 */
interface Strings {
  category: Record<string, string>
  nav: { home: string; start: string; learn: string; manual: string; adr: string; status: string; versionPrefix: string }
  badges: { draft: string; deprecated: string; archived: string; nonAuthoritative: string }
  sidebar: {
    adrIndex: string
    plan: string
    process: string
    reference: string
    comparison: string
    learn: string
    archiveIndex: string
  }
  search: {
    buttonText: string
    buttonAriaLabel: string
    displayDetails: string
    resetButtonTitle: string
    backButtonTitle: string
    noResultsText: string
    selectText: string
    selectKeyAriaLabel: string
    navigateText: string
    navigateUpKeyAriaLabel: string
    navigateDownKeyAriaLabel: string
    closeText: string
    closeKeyAriaLabel: string
  }
  outline: string
  prev: string
  next: string
  sidebarMenu: string
  returnToTop: string
  darkMode: string
  lightMode: string
  editLink: string
  footerMessage: (software: string, docs: string) => string
  copyright: string
}

const EN: Strings = {
  category: {
    overview: 'Overview & Governance',
    design: 'Architecture & Design',
    quality: 'Quality & Operations',
    guide: 'Guides',
    history: 'History & Plans'
  },
  nav: {
    home: 'Home', start: 'Get Started', learn: 'Learning Center', manual: 'User Manual', adr: 'ADR',
    status: 'Status', versionPrefix: 'Docs'
  },
  badges: {
    draft: 'Draft', deprecated: 'Deprecated', archived: 'Archived',
    nonAuthoritative: 'Non-authoritative'
  },
  sidebar: {
    adrIndex: 'ADR Index & Rules', plan: 'Plans', process: 'Processes', learn: 'Learning Center',
    reference: 'Reference', comparison: 'Comparison & Analysis (Archived)',
    archiveIndex: 'Archive Index'
  },
  search: {
    buttonText: 'Search docs', buttonAriaLabel: 'Search docs',
    displayDetails: 'Display details', resetButtonTitle: 'Clear the query',
    backButtonTitle: 'Cancel', noResultsText: 'No results for',
    selectText: 'Select', selectKeyAriaLabel: 'Enter',
    navigateText: 'Navigate', navigateUpKeyAriaLabel: 'Up',
    navigateDownKeyAriaLabel: 'Down', closeText: 'Close', closeKeyAriaLabel: 'Esc'
  },
  outline: 'On this page', prev: 'Previous', next: 'Next',
  sidebarMenu: 'Menu', returnToTop: 'Back to top',
  darkMode: 'Appearance', lightMode: 'Light mode',
  editLink: 'Edit this page on GitHub',
  footerMessage: (s, d) => `Software v${s} · Docs v${d}; the authoritative source is docs/ in the repository`,
  copyright: 'tatum · Assembler & macro preprocessor'
}

const ZH: Strings = {
  category: {
    overview: '概览与治理',
    design: '架构与设计',
    quality: '质量与运维',
    guide: '指南',
    history: '编年与计划'
  },
  nav: {
    home: '首页', start: '上手', learn: '学习中心', manual: '手册', adr: 'ADR',
    status: '状态', versionPrefix: '文档'
  },
  badges: { draft: '草稿', deprecated: '废弃', archived: '归档', nonAuthoritative: '非权威' },
  sidebar: {
    adrIndex: 'ADR 索引与规则', plan: '计划', process: '流程', learn: '学习中心',
    reference: '参考', comparison: '对比与分析报告（归档快照）',
    archiveIndex: '归档索引'
  },
  search: {
    buttonText: '搜索文档', buttonAriaLabel: '搜索文档',
    displayDetails: '显示详情', resetButtonTitle: '清除查询条件',
    backButtonTitle: '返回', noResultsText: '没有找到结果',
    selectText: '选择', selectKeyAriaLabel: '回车',
    navigateText: '切换', navigateUpKeyAriaLabel: '向上',
    navigateDownKeyAriaLabel: '向下', closeText: '关闭', closeKeyAriaLabel: 'Esc'
  },
  outline: '本页目录', prev: '上一页', next: '下一页',
  sidebarMenu: '目录', returnToTop: '回到顶部',
  darkMode: '外观', lightMode: '浅色模式',
  editLink: '在 GitHub 上编辑此页',
  footerMessage: (s, d) => `软件版本 ${s} · 文档版本 ${d}；文档内容以仓库内 docs/ 受控文档为准`,
  copyright: 'tatum · 汇编器与宏预处理器'
}

const STRINGS: Record<LocaleKey, Strings> = { root: EN, 'zh-Hans': ZH }
// 每个语言在镜像里的路径前缀：英文为空，中文为 zh-Hans/。
const PREFIX: Record<LocaleKey, string> = { root: '', 'zh-Hans': 'zh-Hans/' }

/** 从文档镜像的 frontmatter 读取标题；缺失时回退到首个一级标题。 */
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

function statusBadge(file: string, authoritative: boolean, s: Strings): string {
  const status = readField(file, 'status') ?? ''
  if (status === 'Draft') return s.badges.draft
  if (status === 'Deprecated') return s.badges.deprecated
  if (status === 'Archived') return s.badges.archived
  if (!authoritative) return s.badges.nonAuthoritative
  return ''
}

function docLink(locale: LocaleKey, sub: string, name: string): string {
  const prefix = PREFIX[locale]
  if (name === 'README.md') return `/${prefix}${sub}/`
  if (sub === '' && name === 'index.md') return prefix ? `/${prefix}` : '/'
  return `/${prefix}${sub ? `${sub}/` : ''}${name.replace(/\.md$/, '')}`
}

function docTitle(locale: LocaleKey, sub: string, name: string): string {
  return readTitle(path.join(docsDir, PREFIX[locale], sub, name))
}

function docItems(locale: LocaleKey, sub: string, names: string[], authoritative = true) {
  const s = STRINGS[locale]
  return names.map((name) => {
    const file = path.join(docsDir, PREFIX[locale], sub, name)
    const badge = statusBadge(file, authoritative, s)
    const title = docTitle(locale, sub, name)
    return { text: badge ? `${title} · ${badge}` : title, link: docLink(locale, sub, name) }
  })
}

function allDocs(locale: LocaleKey, sub: string, exclude: string[] = []) {
  const abs = path.join(docsDir, PREFIX[locale], sub)
  return fs
    .readdirSync(abs, { withFileTypes: true })
    .filter((entry) => entry.isFile() && entry.name.endsWith('.md'))
    .map((entry) => entry.name)
    .filter((name) => !exclude.includes(name))
    .sort((a, b) => a.localeCompare(b, 'en'))
}

/** 按显式顺序排列；未列入 order 的文档回退到字母序并排在末尾。 */
function orderBy(names: string[], order: string[]): string[] {
  const rank = new Map(order.map((name, index) => [name, index]))
  return [...names].sort((a, b) => {
    const ra = rank.get(a) ?? Number.MAX_SAFE_INTEGER
    const rb = rank.get(b) ?? Number.MAX_SAFE_INTEGER
    return ra !== rb ? ra - rb : a.localeCompare(b, 'en')
  })
}

/** learn/ 镜像是否存在于该语言（中文译文未完成时，该语言不展示学习中心入口）。 */
function hasLearn(locale: LocaleKey): boolean {
  return fs.existsSync(path.join(docsDir, PREFIX[locale], 'learn'))
}

/** learn/ 侧栏顺序与 docs/learn/README.md 的章节顺序一致。 */
const LEARN_ORDER = [
  'README.md', '01-foundations.md', '02-lang-macros.md',
  '03-preproc-macros.md', '04-assembly.md', '05-toolchain.md'
]

const ADR_VOLUMES = [
  { from: 1, to: 50 },
  { from: 51, to: 100 },
  { from: 101, to: 150 },
  { from: 151, to: 200 },
  { from: 201, to: 9999 }
]

/** ADR 侧栏按 digests/ 的编号区间折叠分组，与索引分层保持同源。 */
function adrGroups(locale: LocaleKey) {
  const files = allDocs(locale, 'adr', ['0000-template.md', 'README.md'])
  return ADR_VOLUMES.map((vol) => {
    const items = files
      .filter((name) => {
        const id = readAdrId(path.join(docsDir, PREFIX[locale], 'adr', name))
        const n = id ? parseInt(id.slice(4), 10) : NaN
        return n >= vol.from && n <= vol.to
      })
      .map((name) => {
        const abs = path.join(docsDir, PREFIX[locale], 'adr', name)
        const id = readAdrId(abs)
        return {
          text: id ? `${id} ${readTitle(abs)}` : readTitle(abs),
          link: docLink(locale, 'adr', name)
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

const CATEGORY_KEYS = ['overview', 'design', 'quality', 'guide', 'history']

// 侧栏阅读顺序与 index.md §1.1/§1.2 同源（基线 → 设计 → 质量 → 指南 → 编年）；
// 未列入的新文档仍会按字母序出现在所属分类末尾。
const ROOT_ORDER = [
  'index.md', 'charter.md', 'glossary.md', 'requirements.md',
  'technology-selection.md', 'traceability.md', 'security-privacy.md',
  'roles.md', 'community.md', 'development-status.md', 'context-map.md',
  'high-level-design.md', 'language-specification.md', 'syntax-v0.1.md',
  'keywords.md', 'macro-system.md', 'design-insn-tables.md',
  'design-object-files.md', 'design-linker.md', 'design-assembler-passes.md',
  'design-text-pool.md', 'design-disassembler.md', 'design-execution-engine.md',
  'operations.md', 'testing.md', 'c-coding-style.md', 'test-cases.md',
  'diagnostics.md',
  'guide-onboarding.md', 'guide-add-instruction.md', 'guide-user-manual.md',
  'development-log.md', 'development-plan.md'
]

// plan/ 侧栏顺序与 index.md §1.4 同源。
const PLAN_ORDER = [
  'roadmap.md', 'p28-os-kernel-toolchain.md', 'p29-os-kernel-shell-support.md',
  'risks.md'
]

/**
 * 根侧栏按源文档的 frontmatter.category 分组生成，缺省 category 视为漏登记：
 * 构建期抛错，强制每份 docs/ 根文档都有归属。分类维度与 index.md §1.1 同源。
 */
function rootSidebar(locale: LocaleKey) {
  const s = STRINGS[locale]
  const names = allDocs(locale, '', ['AGENTS.md'])
  const grouped = new Map<string, string[]>()
  for (const name of names) {
    const cat = readField(path.join(docsDir, PREFIX[locale], name), 'category')
    if (!cat || !CATEGORY_KEYS.includes(cat)) {
      throw new Error(`docs/${PREFIX[locale]}${name} 缺少合法 category，请补 frontmatter（见 ADR-0233 D4）`)
    }
    if (!grouped.has(cat)) grouped.set(cat, [])
    grouped.get(cat)!.push(name)
  }
  return CATEGORY_KEYS.filter((key) => grouped.has(key)).map((key) => ({
    text: s.category[key],
    items: docItems(locale, '', orderBy(grouped.get(key)!, ROOT_ORDER))
  }))
}

function nav(locale: LocaleKey) {
  const s = STRINGS[locale]
  const p = PREFIX[locale]
  return [
    { text: s.nav.home, link: `/${p}` },
    { text: s.nav.start, link: `/${p}onboarding/` },
    ...(hasLearn(locale) ? [{ text: s.nav.learn, link: `/${p}learn/` }] : []),
    { text: s.nav.manual, link: `/${p}guide-user-manual` },
    { text: s.nav.adr, link: `/${p}adr/` },
    { text: s.nav.status, link: `/${p}development-status` },
    { text: `v${softwareVersion} · ${s.nav.versionPrefix} ${docsVersion}`, link: `/${p}development-status` }
  ]
}

function sidebar(locale: LocaleKey) {
  const s = STRINGS[locale]
  const p = PREFIX[locale]
  return {
    [`/${p}adr/`]: [
      { text: s.sidebar.adrIndex, link: `/${p}adr/` },
      ...adrGroups(locale)
    ],
    [`/${p}plan/`]: [
      { text: s.sidebar.plan, items: docItems(locale, 'plan', orderBy(allDocs(locale, 'plan'), PLAN_ORDER)) }
    ],
    [`/${p}process/`]: [
      { text: s.sidebar.process, items: docItems(locale, 'process', allDocs(locale, 'process')) }
    ],
    [`/${p}reference/`]: [
      { text: s.sidebar.reference, items: docItems(locale, 'reference', allDocs(locale, 'reference')) }
    ],
    [`/${p}comparison/`]: [
      {
        text: s.sidebar.comparison,
        items: [
          { text: s.sidebar.archiveIndex, link: `/${p}comparison/` },
          ...docItems(locale, 'comparison', allDocs(locale, 'comparison', ['README.md']), false)
        ]
      }
    ],
    ...(hasLearn(locale)
      ? { [`/${p}learn/`]: [{ text: s.sidebar.learn, items: docItems(locale, 'learn', orderBy(allDocs(locale, 'learn'), LEARN_ORDER)) }] }
      : {}),
    [`/${p}`]: rootSidebar(locale)
  }
}

function localeTheme(locale: LocaleKey) {
  const s = STRINGS[locale]
  return {
    nav: nav(locale),
    sidebar: sidebar(locale),
    search: {
      provider: 'local' as const,
      options: {
        detailedView: true,
        translations: {
          button: { buttonText: s.search.buttonText, buttonAriaLabel: s.search.buttonAriaLabel },
          modal: {
            displayDetails: s.search.displayDetails,
            resetButtonTitle: s.search.resetButtonTitle,
            backButtonTitle: s.search.backButtonTitle,
            noResultsText: s.search.noResultsText,
            footer: {
              selectText: s.search.selectText,
              selectKeyAriaLabel: s.search.selectKeyAriaLabel,
              navigateText: s.search.navigateText,
              navigateUpKeyAriaLabel: s.search.navigateUpKeyAriaLabel,
              navigateDownKeyAriaLabel: s.search.navigateDownKeyAriaLabel,
              closeText: s.search.closeText,
              closeKeyAriaLabel: s.search.closeKeyAriaLabel
            }
          }
        }
      }
    },
    outline: { level: [2, 3] as [number, number], label: s.outline },
    docFooter: { prev: s.prev, next: s.next },
    sidebarMenuLabel: s.sidebarMenu,
    returnToTopLabel: s.returnToTop,
    darkModeSwitchLabel: s.darkMode,
    lightModeSwitchLabel: s.lightMode,
    editLink: {
      // 镜像根的 AGENTS.md 来自仓库根，其余页面来自 docs/（含 zh-Hans/ 子目录）；
      // pattern 会被序列化后在渲染端执行，不能引用外层变量，URL 必须内联。
      pattern: ({ filePath }: { filePath: string }) =>
        filePath === 'AGENTS.md'
          ? 'https://github.com/hexminds/tatum/edit/master/AGENTS.md'
          : `https://github.com/hexminds/tatum/edit/master/docs/${filePath}`,
      text: s.editLink
    },
    footer: {
      message: s.footerMessage(softwareVersion, docsVersion),
      copyright: s.copyright
    }
  }
}

export default defineConfig({
  lang: 'en',
  title: 'Tatum Documentation',
  description: 'Tatum: an x86 assembler and macro preprocessor — documentation',
  base,
  srcDir: docsDir,
  cleanUrls: false,
  rewrites: {
    'adr/README.md': 'adr/index.md',
    'comparison/README.md': 'comparison/index.md',
    'onboarding/README.md': 'onboarding/index.md',
    'learn/README.md': 'learn/index.md',
    'zh-Hans/adr/README.md': 'zh-Hans/adr/index.md',
    'zh-Hans/comparison/README.md': 'zh-Hans/comparison/index.md',
    'zh-Hans/onboarding/README.md': 'zh-Hans/onboarding/index.md',
    'zh-Hans/learn/README.md': 'zh-Hans/learn/index.md'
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
  locales: {
    root: {
      lang: 'en',
      label: 'English',
      title: 'Tatum Documentation',
      description: 'Tatum: an x86 assembler and macro preprocessor — documentation',
      themeConfig: localeTheme('root')
    },
    'zh-Hans': {
      lang: 'zh-Hans',
      label: '简体中文',
      title: 'Tatum 文档中心',
      description: 'Tatum：面向 x86 的汇编器与宏预处理器 — 文档中心',
      themeConfig: localeTheme('zh-Hans')
    }
  },
  themeConfig: {
    socialLinks: [{ icon: 'github', link: repoUrl }]
  }
})
