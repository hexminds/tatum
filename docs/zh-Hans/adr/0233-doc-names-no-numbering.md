---
title: 移除基线文档数字编号，改用语义化文档名
adr_id: ADR-0233
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-12
source_of_truth: false
---

# ADR-0233 移除基线文档数字编号，改用语义化文档名

- **状态**：Accepted（2026-12-12 funnyddq 明确批准：全部去编号 + 冻结台账按惯例不追改）
- **日期**：2026-12-12
- **影响范围**：`docs/` 根目录 9 份编号文档、全仓引用（约 2056 处活动引用）、
  `tests/check_docs.py`、`website/.vitepress/config.mts`、
  `website/scripts/prepare-docs.mjs`、`AGENTS.md`（红线，属用户明确指令范围）
- **相关**：ADR-0232（D4 索引分层）、`00-index.md` §1.1、提交 `b5db871`

## 1. 背景与问题

基线文档用 `00`–`09` 编号承载角色，引用稳定、改名不改号。但三项结构性矛盾：

1. **06 一对多**：00–09 里唯独 `06` 对应 10 份文件，
   且这 10 份文件名不带 `06-` 前缀。编号作为「唯一可引用标识」
   在 06 上失效，契约里只能写「06 组设计文档」。
2. **编号封闭**：00–09 已占满，新增基线文档无处安放，
   只能挤进 §1.2「增补」，这是 §1.2 沦为杂物抽屉的根因之一。
3. **状态与分类耦合**：`design-execution-engine.md` 属低层设计，
   却因 Draft + `source_of_truth: false` 被排除在 06 表格外，
   同主题文档因状态分属两类。

ADR-0232 之前考虑给 06 子编号、开扩展位；
funnyddq 2026-12-12 选择更彻底的方案：**整体移除编号，按语义化文档名引用**。

## 2. 决策

### D1 文件名映射（全部去编号）

| 旧名 | 新名 |
| --- | --- |
| `00-index.md` | `index.md` |
| `01-charter.md` | `charter.md` |
| `02-glossary.md` | `glossary.md` |
| `03-requirements.md` | `requirements.md` |
| `04-tech-selection.md` | `tech-selection.md` |
| `05-high-level-design.md` | `high-level-design.md` |
| `07-traceability.md` | `traceability.md` |
| `08-security-privacy.md` | `security-privacy.md` |
| `09-operations.md` | `operations.md` |

`06` 组文档本就无编号前缀，文件名保持不变；按主题收全（含 Draft 的 `design-execution-engine.md`），
成熟度只由 frontmatter `status` 表达。

**D1b 缩写消除**（2026-12-12 funnyddq 追加）：
`tech-selection.md` → `technology-selection.md`、
`language-spec.md` → `language-specification.md`。理由：
两者是根目录仅有的缩写式文件名，与「语义化文档名」不一致；活动区引用一并迁移，冻结台账按 D2 不追改。

### D2 引用迁移

- 全仓**活动**引用统一换成新名（链接文本、路径字符串、
  frontmatter 说明、脚本常量、网站配置）。
- **冻结台账不追改**：`docs/development-log.md`、`docs/adr/`、
  `docs/comparison/`、`.ai/sessions/`、
  `.ai/bug-log.md` 里的约 524 处旧名保持原样，遵循既有「冻结快照不追改」约定。
- `index.md` 由 `00-index.md` 改名而来；
  网站 rewrites 中 `'00-index.md': 'index.md'` 一条随之删除（源名已不存在），其余 rewrites 保留。

### D3 索引与门禁去编号

- `index.md` §1.1 表格去掉「编号」列，改按文档名登记；
  §1.1 标题改为「基线文档」；「06 为什么是十份文件」一段改写为「低层设计为何拆成十份」。
- `check_docs.py`：`check_index()` 的 `00-index.md` 路径常量改 `index.md`；
  `check_self_claims()` 的「06 份数」断言改为「低层设计文档数」
  断言（或在无法稳定解析时移除，由 `check_subdir_coverage` 兜底）；
  `_selftest()` fixture 与错误文案同步；DOC 头部校验项说明同步。
- `AGENTS.md` §1 优先级链、§3 硬约束速查、
  §6 单一事实源表的编号引用全部换成新文档名（红线文件，属用户明确指令范围）。

### D4 文档中心重构（上一轮建议的五项）

1. **侧栏数据化**：根侧栏由 frontmatter 的 `category` 字段生成，
   消除 31 个硬编码文件名；增加构建期断言「每份 docs 根文档都有侧栏归属」。
2. **统一维度**：`nav` 只留任务型入口（首页 / 上手 / 手册 / ADR / 状态），
   侧栏按「读者旅程」单一轴分组，删除 nav 中与侧栏同名的「语言规范 / 架构」。
3. **ADR 侧栏按卷分组**：
   复用 `adr/digests/` 五个编号区间，233 条平铺改可折叠分组。
4. **侧栏状态徽标**：从 frontmatter 的 `status` 读 Draft /
   Deprecated / Archived / 非权威，与 `index.md` §3 状态语义同源。
5. **清死配置**：删 `'/compatibility/'` 侧栏节与镜像空目录；
   补 `context-map.md`、`design-execution-engine.md`、
   `design-linker.md` 三份漏文档进侧栏。

### D5 阅读顺序交给导航图

编号不再暗示线性阅读顺序；`context-map.md` 按角色给阅读路径（贡献者 / 使用者 / 审查者），
`index.md` §1.1 只登记身份与权威性。

## 3. 备选方案与否决理由

- **保留 00-index.md，只去 01–09**：funnyddq 否决。
  地图页也是编号的一部分，部分保留会让「去编号」不彻底，且新名 `index.md` 天然是站点首页。
- **保留编号，给 06 子编号 06.1–06.10**：ADR-0232 之前考虑过，
  但用户选择更彻底的方案。子编号仍维护一套编号心智负担，且没有解决编号封闭问题。
- **加 `doc-` 前缀**：funnyddq 否决。`docs/` 目录本身已表达文档属性，前缀冗余。
- **冻结台账一并迁移**：funnyddq 否决，遵循既有「冻结快照不追改」
  约定；新旧名映射写在 `index.md` 备查。

## 4. 负面后果与接受理由

- **一次性巨大 diff**：约 2056 处活动引用变更，
  历史记录与新名并存（约 524 处旧名）。接受理由：命名体系是长期契约，越晚改成本越高。
- **`AGENTS.md` 红线改动**：属用户明确指令范围，
  改后必须升 version 并通过 `check_docs.py`。
- **外部链接可能失效**：GitHub 等站外指向旧文件名的链接会 404。
  接受理由：本项目文档中心以仓库内路径为准，站外链接非契约；
  可用 Git 重命名保留部分 GitHub 跳转。
- **构建期侧栏断言可能与新增文档冲突**：
  新文档若无 `category` 字段会报错，这正是目的——强制纳管，不给漂移留空间。

## 5. 复审触发条件

- 新增基线文档再次找不到归属（侧栏断言未覆盖）→ 复审 D4 的 category 取值域。
- 出现新的「一对多角色」需求（类似原 06）→ 复审 D1 是否引入目录级分组。
- 冻结台账里的旧名造成读者实际困扰 → 复审 D2 是否提供重定向说明页。

## 6. 依据

- 2026-12-12 两轮架构审计：`06` 实际 10 份且无编号前缀；00–09 已占满；
  `design-execution-engine.md` 因 Draft 被排除；
  文档中心侧栏 31 个硬编码文件名漏 3 份、233 条 ADR 平铺、残留 `compatibility/` 死配置。
- 引用统计：全仓 2580 处文件名引用，其中活动区 2056 处、冻结区 524 处。
- funnyddq 2026-12-12 明确批准 D1–D5 全部与「冻结台账不追改」口径。
