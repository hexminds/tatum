---
title: 文档索引架构治理（L3 结构改进）
adr_id: ADR-0232
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-12
source_of_truth: false
---

# ADR-0232 文档索引架构治理（L3 结构改进）

- **状态**：Accepted（2026-12-12 funnyddq 明确批准 D1–D5 全部）
- **日期**：2026-12-12
- **影响范围**：`docs/00-index.md`、`docs/adr/README.md`、`docs/comparison/`、
  `docs/compatibility/`、`docs/reference/`、`tests/check_docs.py`
- **相关**：`00-index.md` §1.2/§1.3/§1.5/§3/§4、`adr/README.md` §2、
  `process/document-versioning.md` §1–§4、`check_docs.py`、提交 `da1f544`

## 1. 背景与问题

提交 `da1f544`（L0）修掉了四处**索引漂移**，但根因未除。2026-12-12 对
`docs/` 305 份文档做结构审计，得到五类系统性问题：

1. **依据层被拆散**：`reference/sources.md`（外部依据）、`comparison/*.md`
   （实测取证，15 份）、`compatibility/`（单份编码说明）、`tools/probes/`
   （取证脚本）属于同一个认知层次——决策的输入证据——却分在四个规则集下，
   归档规则各自表述。审计前 `comparison/README.md` 漏登记 2 份报告，其中
   一份是 `Accepted` 且被 `development-status.md` 点名为结论承接处，说明
   分散登记已造成实际遗漏。
2. **§1.2「增补文档」是杂物抽屉**：同一张表混装状态快照、编年史、导航图、
   测试策略、角色规范、社区规则、6 份上手指南、代码风格、废弃文档与独立
   计划。它按「不属于其他类」定义，而非按职责定义，新增文档归属只能靠人判。
3. **状态语义冲突**：`design-disassembler.md`、`design-execution-engine.md`
   同时是 `status: Draft` 与 `source_of_truth: true`，而 `00-index.md` §3
   定义 Draft「不具最终约束力」。`comparison/` 15 份报告中 14 份停在 Draft，
   与「归档即冻结」的定位不符。全仓 `source_of_truth: true` 共 159 份
   （ADR 121/231），§4 只给字段取值、没给判定口径。
4. **ADR 状态与索引互相矛盾**：`ADR-0054` 文件与索引都是 `Proposed`，但其
   决策（D8 的 `strict` 择优）已由 TC-070 落地；`ADR-0176` 文件是
   `Proposed`、索引却是 `Accepted`。按 `adr/README.md` §2「只有 Accepted
   具有约束力」，已落地事实挂在无约束力的决策上，权威链断裂。
5. **门禁有覆盖盲区**：`check_docs.py` 强制 `docs/` 根目录逐份登记与 ADR
   索引覆盖，但不查 `comparison/`、`process/`、`plan/`、`reference/`、
   `onboarding/`、`external-tools/`、`compatibility/` 的登记完整性，也不查
   索引自述与表格的一致性（「七份」与 10 份的矛盾即由此漏过）。漂移在提交
   门禁下仍能发生，是前四类问题无法自愈的机制性原因。

以上均为 2026-12-12 实测；L0 修补只纠正了现象，未改分类维度、状态机与门禁。

## 2. 决策

采用**「一层归一、两处分 nut、三处补语义、门禁兜底」**的治理方案，分五项
子决策落地。本 ADR 只定方向与否决理由；实现取向写进各任务卡。

**D1 — 依据层归一。** 将 `reference/sources.md`、`comparison/`、
`compatibility/`、`tools/probes/`、`tools/e2e/` 统一归入 `00-index.md` 的
一个「依据与取证」节。四者仍是不同载体（登记 / 快照 / 说明 / 脚本），但共用
一套规则：一律 `source_of_truth: false`、冻结后不改结论、落地靠新 ADR/TC
承接、数字单次实测不与 `development-status.md` 混口径。`compatibility/`
的单份报告迁入 `comparison/`，目录删除；迁移只改路径与登记，不改报告正文。

**D2 — 拆开 §1.2 杂物抽屉。** 按职责分成三组：①「状态与历史」
（`development-status.md`、`development-log.md`、`development-plan.md`）；
②「指南与入门」（`guide-*`、`onboarding/`、`roles.md`、`community.md`）；
③「规范与工具」（`c-coding-style.md`、`context-map.md`、`testing.md`、
`design-execution-engine.md`）。`superpowers/` 保持独立说明。分组不动
frontmatter、不改编号、不改任何契约内容，只重排索引呈现。

**D3 — 状态语义补齐。** ① 给 `source_of_truth: true` 写可判定的口径：
**「该问题是全仓唯一可裁决的出处，且状态为 Accepted 或 Deprecated」**；
Draft 文档一律标 false，待转 Accepted 时再升 true。据此把
`design-disassembler.md`、`design-execution-engine.md` 暂降 false
（内容不变，等各自转 Accepted 时恢复）。② 文档状态机增加 `Archived`：
用于「已冻结、不再随实现演进、但仍作取证」的报告，位于 Accepted 之后、
不具当前约束力；`comparison/` 14 份 Draft 报告迁到 Archived，唯一
Accepted 的 `insn-form-gap-audit-2026-12.md` 也迁 Archived（它是取证快照，
不是当前契约）。③ ADR 状态对齐：`ADR-0054` 依实际落地转 Accepted；
`ADR-0176` 文件由 Proposed 转 Accepted（与索引一致）。两者只改 frontmatter
与索引状态列，正文不动。

**D4 — ADR 索引分层。** `adr/README.md` 的 §3 主表每行只保留「编号 / 标题 /
状态 / 一行结论」，现有一行数百字的内容摘要按主题拆到 `adr/digests/` 分卷
（按编号区间，如 `0001-0050.md`）；主表每行末尾链接到分卷对应锚点。
同时把 `adr/README.md` 加入 `development-status.md` 的「禁止整读」清单，
并在索引顶部写明「先读主表定位，再按锚点读分卷」。

**D5 — 门禁兜底。** `tests/check_docs.py` 增加两项检查：① 对每个 `docs/`
子目录，比对实际 `.md` 文件集与其清单（00-index 对应节 / README / 分卷索引）
的链接集，双向差集为空；② 可判定的自述一致性断言（如「06 组份数 = 表格行
数」「索引里 `§N` 引用指向存在的章节」）。新增检查必须先有失败用例（红阶段），
再实现（绿阶段）。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 维持现状，只靠人工发现漂移 | `da1f544` 前已连续漏登两份报告、错写章节号、「七份/十份」矛盾；人工不可靠，门禁不覆盖即必然复发 |
| 把 `source_of_truth` 改成带命名空间的枚举（如 `truth.scope: glossary`） | 需改 304 份文档 frontmatter 与 `check_docs.py`，一次性 diff 过大且不可分批验证；本决策只需一个可判定口径即可解决现存冲突 |
| 把全部 ADR 索引行删到只剩标题，理由全放 ADR 正文 | 索引将失去「一行看懂决策」的定位价值，读者必须逐份打开文件；拆卷保留摘要比全删信息损失小 |
| 只加门禁、不动分类与状态 | 门禁能把漏登记变红，但修不了 Draft+true 的语义冲突与杂物抽屉的归属歧义；机制兜底不能代替结构治理 |
| 把 `compatibility/`、`tools/e2e/` 也升为 `source_of_truth: true` | 它们都是某次实测快照，与「全仓唯一裁决出处」的口径直接冲突，且与 `INV-01`（规范/实现/测试描述一致）相悖 |

## 4. 后果

**正面**

- 依据层只有一个规则集与一个清单，漏登记由门禁自动发现（`D1`/`D5`）。
- `source_of_truth` 与 `status` 不再互相矛盾；ADR 状态与索引一致，权威链可追溯（`D3`）。
- `adr/README.md` 从 141 KB 降到主表约 20 KB，可按锚点读分卷（`D4`）。
- §1.2 新增文档有明确归属判据，不再靠人判（`D2`）。

**负面**

- 15 份报告路径变更（`compatibility/` 迁 `comparison/`）与 14 份状态迁移，
  产生较大的一次性 diff；历史记录中的旧路径按既有惯例不追改。
- `Archived` 是新状态值，需同步 `00-index.md` §3、`adr/README.md` §2 的
  状态机图与 `check_docs.py` 的合法值集合；漏改任一处门禁即红。
- `ADR-0054`/`0176` 转 Accepted 后，其正文中的「待确认」措辞在下次复审时需
  清理，但本批不改正文，留一笔技术债。
- 门禁扩展后，现存未登记项可能一次性变红，需在同一卡内补齐，不能靠放宽
  判据通过。

## 5. 复审触发条件

- `check_docs.py` 扩展上线后 30 天内仍出现一次以上索引漂移（漏登记 /
  自述矛盾 / 状态冲突）→ 复审 D5 的判据是否过窄。
- `source_of_truth` 的 true/false 比例再次失衡（true > 2/3 或出现 Draft+true）
  → 复审 D3 的口径是否需要细化到分类型。
- `adr/README.md` 主表再次超过 40 KB → 复审 D4 的分卷粒度。
- 出现第二个单文件顶层目录（类似原 `compatibility/`）→ 复审 D1 的归属判据。

## 6. 依据

- 2026-12-12 结构审计：`docs/` 305 份 md；159 份 `source_of_truth: true`；
  `comparison/` 15 份报告（14 Draft / 1 Accepted）；`adr/README.md` 141149 B。
- 提交 `da1f544`：L0 修补的四处漂移与验证记录。
- `00-index.md` §3 状态定义、§4 frontmatter 约定、§5 维护规则。
- `adr/README.md` §2 状态机（只有 Accepted 具有约束力）。
- `process/document-versioning.md` §2–§4：任何正文变动升版、生成物与模板豁免。
- `AGENTS.md` §1 优先级、§5 变更分级（文档框架本身属 L3）、§8 禁止项。
