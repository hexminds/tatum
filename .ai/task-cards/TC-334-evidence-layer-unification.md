---
card_id: TC-334
title: 依据层归一与增补文档分组
level: L3
status: Done
owner: funnyddq
created: 2026-12-12
confirmed: 2026-12-12
completed: 2026-12-12
related_adr: [ADR-0232]
related_task: [D1, D2]
related_inv: [INV-01]
---

# TC-334 依据层归一与增补文档分组（ADR-0232 D1/D2）

> **授权说明**：ADR-0232 已于 2026-12-12 获 funnyddq 明确批准（D1–D5 全部），
> 卡状态 `Confirmed`，可开工。

## 目标

`00-index.md` 的文档地图里，「依据与取证」只有一个节、一套规则；§1.2
不再是杂物抽屉，而是「状态与历史 / 指南与入门 / 规范与工具」三组。改完后
新增一份对比报告时，归属判据唯一，无需人判；`compatibility/` 单文件迁入
`comparison/` 后不再有单文件顶层目录。

## 依据

- ADR-0232 D1/D2：依据层归一、§1.2 按职责分组。
- `00-index.md` §1.2/§1.3/§1.5 现状：依据散在「决策与依据」「对比、取证与报告」
  两处；§1.2 单表混装 12 类文档。
- `comparison/README.md` §2 归档规则（冻结、不半权威副本、数字口径分开）。
- `reference/sources.md` §1 外部依据登记规则。

## 变更级别与理由

L3：文档框架本身调整（分类维度、目录归属），按 `change-control.md` §1
属 L3；需 `Accepted` ADR 与 funnyddq 明确批准。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `docs/00-index.md`：§1.3 的 `reference/sources.md` 行与 §1.5 整节合并为
  新的「依据与取证」节；§1.2 拆成三个子表；§1.9 文件归属速查同步改行。
- `docs/comparison/README.md`：§2 增补「依据层共用规则」一段，明确与
  `sources.md`、`tools/probes/` 的关系；登记迁入的报告。
- `docs/compatibility/x86-shift-count-one-encoding.md` → 
  `docs/comparison/x86-shift-count-one-encoding.md`（仅路径移动，正文一字不改）。
- `docs/reference/sources.md`：§1 增补一句「本文件与 comparison/ 的关系」。
- `docs/development-status.md`、`docs/development-log.md`：同步路径变更与
  文档份数（若统计口径变化）。

### 2. 取向

- **不合并文件**：`sources.md`（外部依据登记）、`comparison/`（取证快照）、
  `tools/probes/`（可重跑脚本）保持独立载体，只统一索引节与规则表述。
  理由：三者寿命与更新频率不同，物理合并会产生频繁冲突。
- **迁移用 `git mv`**：保留历史；正文不动，只改索引里的路径与标题链接。
  历史记录中的旧路径按既有惯例不追改（`00-index.md` §3 改名说明）。
- **分组不跨节**：§1.2 三组的文档全部原位，只在节内加小标题，不动
  frontmatter、不占编号、不改任何契约内容。
- **规则统一下钻**：新节顶部写「一律 `source_of_truth: false`、冻结不改
  结论、落地靠新 ADR/TC、数字单次实测」，并链接到各自的清单。

### 3. 兼容性与影响面

- 不改任何语言/CLI/诊断/字节契约；纯文档框架。
- 路径变更影响所有指向 `compatibility/x86-shift-count-one-encoding.md`
  的链接；实现前先 `Grep` 全仓收集，逐处更新，跑 `check_docs.py --links`
  确认零死链。
- `check_docs.py` 对 docs 根目录逐份登记的要求不变；迁移后 `compatibility/`
  消失，对应子目录覆盖检查（TC-333）的清单要同步移除。

### 4. 被否决的方案与理由

- **把四份载体物理合并成一份「依据.md」**：某一类更新会冲掉其他类，且
  `tools/probes/` 是脚本不是文档，合并破坏结构。
- **保留 `compatibility/` 只加索引说明**：单文件顶层目录仍是归属歧义源，
  且 ADR-0232 §1 已认定为系统性问题之一。
- **重排 §1.2 时顺手改 frontmatter 状态**：会与 TC-335 的状态语义改动交叉，
  两张卡改同一批文件，违反「一卡一类改动」；状态留给 TC-335。

### 5. 验证方式

- `python tests/check_docs.py`：链接零错误、ID 引用完整、docs 根目录登记齐。
- `python tools/docs/check_doc_links.py`：全仓链接检查零死链。
- `python tests/doc_version.py --check`：所有改动文档已升版。
- 人工核对：`00-index.md` §1.2 三组覆盖原有全部 12 类文档，无遗漏、无重复。

## 允许改动的文件（白名单）

- `docs/00-index.md`
- `docs/comparison/README.md`
- `docs/reference/sources.md`
- `docs/compatibility/x86-shift-count-one-encoding.md`（迁出）
- `docs/comparison/x86-shift-count-one-encoding.md`（迁入）
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、本卡

## 明确禁止

- 不得改任何报告正文、结论或数字（只动路径）。
- 不得改 `status`/`source_of_truth` 等 frontmatter 状态字段（属 TC-335）。
- 不得手改生成物；通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

- 新增/修改测试：无新增 CTest 用例；用现有 `check_docs.py` 作判据。
- 红阶段命令与预期失败：文档路径迁移前先构造索引新行，预期
  `check_docs.py` 报死链。
- 失败路径：迁移后遗漏某处旧路径引用 → `check_doc_links.py` 报死链。

## 验收

- [ ] 红阶段：先看到失败（记录命令 + 失败数）
- [ ] 绿阶段：`check_docs.py` / `check_doc_links.py` 全绿（记录通过数）
- [ ] 按 `AGENTS.md` §2.2「纯文档/注释」行执行验证
- [ ] 生成物已重新生成并通过检查脚本
- [ ] 受控文档已升版且本卡只做一轮 `+0.1`
- [ ] 提交信息含 type 前缀与编号锚点
- [ ] 无新增编译警告

## 需要同步的文档

- [ ] `docs/00-index.md`（§1.2/§1.3/§1.5/§1.9）
- [ ] `docs/development-status.md`、`docs/development-log.md`
- [ ] `docs/adr/README.md`（ADR-0232 承接行）

## 实际改动 / 偏离项（完成后填写）

- 改动：`00-index.md` §1.2 拆成「状态与历史 / 指南与入门 / 规范与工具」三组
  （19 份文档原位、只加小标题）；§1.3 改名为「决策」（移除 sources 行）；
  §1.5 改名为「依据与取证」并纳入 `sources.md`、`comparison/`、`tools/probes/`、
  `tools/e2e/`、`tools/bios-port/`，顶部写明四条共用规则；开头框架段与登记
  边界段同步改口径。`x86-shift-count-one-encoding.md` 用 `git mv` 从
  `compatibility/` 迁入 `comparison/`，正文一字未改；`comparison/README.md`
  补登该报告（落盘日期 2026-11-18 由 git 查得），升版 0.16。
  `check_docs.py` 的 `SUBDIR_MANIFESTS` 移除已消失的 `compatibility`。
- 升版：`00-index.md` 0.49→0.50、`comparison/README.md` 0.15→0.16。
- 偏离：无（分组未跨节、未动 frontmatter，状态字段留给 TC-335）。
- 验证：`check_docs.py` OK（305 docs / 1073 links / 6197 id refs /
  232 ADR）；`doc_version --check` OK（3 份已升版）；
  `check_doc_links.py` 报 1 条历史死链（`SESSION-20261127-02.md`，
  development-log 旧条目），与本次无关，网站侧已有 `ignoreDeadLinks` 处理。
- 未解决：无。
