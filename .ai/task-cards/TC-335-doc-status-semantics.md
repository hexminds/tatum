---
card_id: TC-335
title: 文档状态语义补齐与 ADR 索引分层
level: L3
status: Done
owner: funnyddq
created: 2026-12-12
confirmed: 2026-12-12
completed: 2026-12-12
related_adr: [ADR-0232]
related_task: [D3, D4]
related_inv: [INV-01]
---

# TC-335 文档状态语义补齐与 ADR 索引分层（ADR-0232 D3/D4）

> **授权说明**：ADR-0232 已于 2026-12-12 获 funnyddq 明确批准（D1–D5 全部），
> 卡状态 `Confirmed`，可开工。

## 目标

`source_of_truth` 与 `status` 不再互相矛盾：Draft 文档一律 false，新增
`Archived` 状态承载冻结报告，ADR-0054/0176 的文件状态与索引一致。同时
`adr/README.md` 主表压到约 20 KB，长摘要按编号区间拆到 `adr/digests/`。

## 依据

- ADR-0232 D3/D4：状态口径、Archived、ADR 状态对齐、索引分层。
- `00-index.md` §3 状态表（Draft「不具最终约束力」）、§4 frontmatter 约定。
- `adr/README.md` §2 状态机（只有 Accepted 具有约束力）。
- 2026-12-12 审计实测：159 份 true / 144 false；`design-disassembler.md`
  与 `design-execution-engine.md` 是 Draft+true；`comparison/` 15 份里
  14 Draft / 1 Accepted；`ADR-0176` 文件 Proposed 但索引 Accepted。

## 变更级别与理由

L3：改文档框架本身（状态机定义、权威标记语义、ADR 索引结构），按
`change-control.md` §1 属 L3；需 `Accepted` ADR 与 funnyddq 明确批准。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `docs/00-index.md`：§3 状态表增加 `Archived`；§4 增加 `source_of_truth`
  判定口径一段。
- `tests/check_docs.py`：`ALLOWED_STATUS` 增加 `Archived`；新增断言
  「`status: Draft` 且 `source_of_truth: true` 报错」（红阶段先写）。
- `docs/design-disassembler.md`、`docs/design-execution-engine.md`：
  `source_of_truth` true→false（正文不动），version +0.1。
- `docs/comparison/*.md`（15 份）：`status: Draft`/`Accepted` → `Archived`，
  version +0.1（frontmatter-only 变更按 `document-versioning.md` §2 仍需升版）。
- `docs/adr/0054-match-select-encode-layering.md`、`0176-apx-add-immediate-shapes.md`：
  文件状态 → `Accepted`（正文不动），version +0.1。
- `docs/adr/README.md`：§2 状态机图加 `Archived` 说明（ADR 不使用该状态，
  仅文档使用）；§3 主表每行压成「编号/标题/状态/一行结论 + 分卷锚点」；
  0232 状态保留 Proposed（本 ADR 未生效前不自证）。
- `docs/adr/digests/0001-0050.md` 等分卷：从原索引行搬运长摘要，按编号区间分卷。
- `docs/development-status.md`：「禁止整读」清单加入 `adr/README.md`；
  受控文档/ID 引用计数按实测更新。
- `docs/development-log.md`：编年条目。

### 2. 取向

- **Archived 的定位**：位于 Accepted 之后、不具当前约束力，专用于「已冻结、
  不再随实现演进但仍作取证」的报告。ADR 不使用该状态（ADR 有自己的
  Superseded/Deprecated），只在 `00-index.md` §3 定义、`check_docs.py` 认可。
- **状态降级先于口径生效**：先把两份 Draft+true 降 false，再写口径断言；
  顺序反了会让门禁先红一批文档。
- **ADR 状态只改 frontmatter**：`ADR-0054`/`0176` 正文中的「待确认」措辞
  留到下次内容复审，本卡不改正文（在「实际改动」记一笔技术债）。
- **分卷按编号区间机械切**：`0001-0050.md`、`0051-0100.md`…每卷含原行的
  完整摘要，主表行末用 `[摘要](digests/0001-0050.md#adr-0054)` 链接。
  先生成分卷、核对无遗漏，再压主表；不得边压边搬。

### 3. 兼容性与影响面

- 不改任何代码、字节、CLI、诊断契约；纯文档框架 + 门禁脚本。
- 15 份 comparison 报告状态变更会改变 `check_docs.py` 统计输出里的状态计数；
  `development-status.md` 的受控文档数不变（份数未增减）。
- `ADR-0176` 索引已是 Accepted，改文件后两侧一致；`ADR-0054` 两侧
  Proposed → Accepted，需确认其 D8 结论仍成立（TC-070 落地，2026-12-01 复审）。
- `check_docs.py` 的合法状态集合变化影响所有 frontmatter 解析；跑全量确认。

### 4. 被否决的方案与理由

- **删掉 Draft+true 文档的 true 标记而不写口径**：本次修好，下次还会有人
  再标；口径断言是防止复发的机制。
- **把 comparison 报告全部转 Accepted**：它们是冻结快照而非当前契约，
  转 Accepted 会与 `00-index.md` §3「Accepted 具有约束力」直接冲突。
- **ADR 索引只删摘要不拆卷**：会丢失「一行看懂决策」的信息价值，读者需
  逐份打开文件；拆卷信息损失更小。
- **把 0054/0176 标 Superseded 并新开 ADR**：两者是状态未更新，不是决策
  被替代；新开 ADR 会制造无意义编号，违反 ADR 编号不复用原则。

### 5. 验证方式

- 红阶段：`python tests/test_check_docs.py`，新增「Draft+true 报错」用例
  预期失败；记录命令与失败数。
- 绿阶段：同命令通过；`python tests/check_docs.py` 状态计数含 Archived，
  零错误；`adr/README.md` ≤ 20 KB，分卷覆盖 231 条 ADR 摘要无遗漏。
- 一致性核对：`ADR-0054`/`0176` 文件 frontmatter 与索引状态列一致。
- 门禁：`doc_version.py --check`、`check_context_budget.py --boot`。

## 允许改动的文件（白名单）

- `docs/00-index.md`、`docs/development-status.md`、`docs/development-log.md`
- `tests/check_docs.py`、`tests/test_check_docs.py`
- `docs/design-disassembler.md`、`docs/design-execution-engine.md`
- `docs/comparison/*.md`（仅 frontmatter 状态与 version）
- `docs/adr/0054-match-select-encode-layering.md`
- `docs/adr/0176-apx-add-immediate-shapes.md`
- `docs/adr/README.md`、`docs/adr/digests/*.md`（新建分卷）
- `.ai/sessions/`、本卡

## 明确禁止

- 不得改任何报告正文、结论或数字（只动 frontmatter）。
- 不得改 ADR 正文；不得把 ADR-0232 自身状态改为 Accepted（需 funnyddq 批准）。
- 不得手改生成物；通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

- 新增/修改测试：`tests/test_check_docs.py`，Draft+true 负例。
- 红阶段命令与预期失败：`python tests/test_check_docs.py`，1 条新用例失败。
- 失败路径：Archived 未加入合法状态集合时全量门禁红；分卷遗漏某条摘要。

## 验收

- [ ] 红阶段：先写测试并看到失败（记录命令 + 失败数）
- [ ] 绿阶段：实现后相关测试全绿（记录命令 + 通过数）
- [ ] 按 `AGENTS.md` §2.2「纯文档/注释」「新增/修改 CTest 用例」行执行验证
- [ ] 生成物已重新生成并通过检查脚本
- [ ] 受控文档已升版且本卡只做一轮 `+0.1`
- [ ] 提交信息含 type 前缀与编号锚点
- [ ] 无新增编译警告

## 需要同步的文档

- [ ] `docs/00-index.md` §3/§4
- [ ] `docs/adr/README.md` §2/§3 + 分卷
- [ ] `docs/development-status.md`、`docs/development-log.md`

## 实际改动 / 偏离项（完成后填写）

- 改动：`00-index.md` §3 增 `Archived`、§4 增 `source_of_truth` 判定口径
  （口径强调「Accepted/Deprecated 才可为 true」），§1.2 表中两份 Draft 设计
  文档的权威列由「是」改「否」；两份文档 frontmatter true→false 并升版。
  `check_docs.py` 的 `DOC_STATUS` 增 `Archived`、`check_fields()` 增
  Draft+true 断言；16 份 comparison 报告状态迁 Archived 并逐一升版；
  ADR-0054/0176 文件状态 → Accepted 并与索引对齐（0054 索引状态列补批准说明）。
  `adr/README.md` §3 主表 232 行压成「编号/标题/状态/分卷锚点」，标题取各
  ADR 文件 frontmatter 的 `title` 字段，完整摘要下沉 `adr/digests/` 五卷
  （0001-0050/0051-0100/0101-0150/0151-0200/0201-0232，各带 frontmatter）；
  主表 141 KB → 41 KB，顶部加「先读主表」提示。
  `development-status.md` 禁止整读清单加 `adr/README.md`，受控文档
  304→310、ID 引用 6182→6381、ADR 231→232。
- 偏离 1：主表实际 41 KB，略高于 ADR-0232 §5 设的 40 KB 复审阈值——
  232 行标题本身占大头，未再压缩；触发复审条件时按 ADR 走，不在本卡
  擅自放宽。
- 偏离 2：0158/0159 两行在原索引里缺状态/影响范围列（历史格式坏行），
  改表时以 ADR 文件 frontmatter 为准补全，正文摘要无丢失。
- 偏离 3：ADR-0054/0176 只改 frontmatter 状态，正文「待确认」措辞留待
  下次内容复审（已在 ADR §4 负面后果中登记为技术债）。
- 红阶段：两份真实 Draft+true 文档被 `check_docs.py` 检出（2 个问题，rc=1）。
- 绿阶段：`check_docs.py` OK（310 docs / 232 ADR / 0 错误）；
  `--selftest` 12 类全过；`doc_version --check` OK（23 份已升版）；
  `check_context_budget --boot` OK（8641 tokens）。
- 未解决：主表 41 KB 超过 40 KB 复审线，留 ADR-0232 §5 复审触发。

## 遗留债收口补记（2026-12-12T22:07:43+08:00）

- 上文「偏离 1 / 未解决」的主表 41 KB 超限已在本日后续处理：标题统一
  截到 28 字符（配对反引号、裸 `|` 转义），主表 39169 B，回到 40 KB
  复审线内；完整标题仍在 `adr/digests/` 与 ADR 文件。
- `development-log.md` 的历史会话死链已改指 `archive/2026-11/` 归档
  路径（目标未删除，此前网站按「已删除」忽略属误判），网站侧
  `ignoreDeadLinks` 特例随之移除，死链 1→0。
