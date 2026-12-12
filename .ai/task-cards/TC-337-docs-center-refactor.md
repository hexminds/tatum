---
title: 文档中心侧栏与导航重构
card_id: TC-337
level: L2
status: Done
owner: funnyddq
created: 2026-12-12
confirmed: 2026-12-12
completed: 2026-12-12
---

# TC-337 文档中心侧栏与导航重构

## 目标

按 ADR-0233 D4–D5 重构 VitePress 导航：侧栏数据化、维度归一、ADR 分卷、
状态徽标、清死配置补漏文档；阅读顺序交由 `context-map.md` 表达。

## 设计方案

### 1. 改动点与文件

- `website/.vitepress/config.mts`：
  - 根侧栏改由 frontmatter `category` 字段分组生成（候选值：
    `overview` / `design` / `language` / `quality` / `guide` / `history`），
    新增 docs 根文档若缺 `category` 则构建期告警/报错。
  - `nav` 精简为任务型入口（首页/上手/手册/ADR/状态），删同名的
    「语言规范」「架构」。
  - ADR 侧栏按 `adr/digests/` 五个区间折叠分组。
  - 侧栏项从 frontmatter `status` 生成徽标（Draft/Deprecated/Archived/非权威）。
  - 删 `'/compatibility/'` 侧栏节；补 `context-map`、`design-execution-engine`、
    `design-linker` 三份漏文档。
- `website/scripts/prepare-docs.mjs`：镜像清理 `compatibility/` 空目录。
- `website/.vitepress/theme/custom.css`：状态徽标样式。
- `docs/context-map.md`：加按角色的阅读路径（贡献者/使用者/审查者）。

### 2. 取向

- 分类元数据落在源文档 frontmatter（`category`），网站只消费不另建清单——
  与「单一事实源」契约一致。
- 徽标复用 `index.md` §3 已有状态值，不引入新枚举。
- ADR 分卷锚点复用已生成的 `digests/`，不重造索引。

### 3. 兼容性与影响面

- 新增 frontmatter 字段会改变文档 frontmatter 检查（如 `check_docs.py` 若
  限制字段白名单需同步）。
- 网站 URL 不变（改名通过 rewrites/路由处理），ADR 链接仍指向 `/adr/`。
- `category` 缺省值需明确：无字段时归入「其他」还是报错——选报错以强制纳管。

### 4. 被否决的方案与理由

- **侧栏继续硬编码**：31 个手写名已漏 3 份，是本次问题的直接成因。
- **nav 保留「语言规范/架构」**：与侧栏同名分组重叠，读者两个入口。
- **ADR 侧栏保持平铺**：233 条无分组，刚做的 digests 分层无法触达。

### 5. 验证方式

- 本地 `npm run docs:build` 成功、0 死链、页面数正确。
- 脚本断言：docs 根文档集合 = 侧栏收录集合（双向差集为空）。
- 抽查 3 页确认徽标与分卷折叠渲染正确。

## 红/绿证据

- 红：新增一份无 `category` 的 docs 根文档 → 构建期断言失败。
- 绿：所有门禁与构建通过。

## 实际改动 / 偏离项（完成后填写）

- 根侧栏改 frontmatter `category` 驱动（5 类：overview/design/quality/guide/history），
  33 份文档注入 category；缺 category 构建期抛错，强制纳管。
- nav 精简为 6 项任务入口，删除与侧栏同名的「语言规范/架构」。
- ADR 侧栏按 digests 五区间折叠；status 映射徽标（草稿/废弃/归档/非权威）。
- 删 compatibility 侧栏节与源空目录（镜像不再残留）；补 context-map、
  design-execution-engine、design-linker 三份漏文档（由 category 驱动自动收录）。
- context-map 加 §1.1 按角色阅读路径（贡献者/使用者/审查者）。
- 偏离：`technology-selection.md`、`language-specification.md` 系用户追加的
  缩写消除（ADR-0233 D1b），不在原卡范围；冻结台账链接目标 3 处为必要修正。
- 验证：`npm run docs:build` 通过（313 篇，0 死链）；check_docs 311 docs /
  6393 refs / 233 ADR；doc_version 42 份升版；context_budget 9017 tokens。
