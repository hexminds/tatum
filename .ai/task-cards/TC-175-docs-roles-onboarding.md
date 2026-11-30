---
card_id: TC-175
title: 文档角色模型、流程术语与新人上手
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-30
related_adr: [ADR-0128]
related_task: [文档框架补强]
related_inv: [INV-01]
---

# TC-175 文档角色模型、流程术语与新人上手

## 目标

让第一次参与项目的人在文档中心内能回答四个问题：

1. 项目自身的开发模式、决策、计划与流程在哪里；
2. 这些流程里用到的术语分别是什么意思；
3. 自己属于哪类角色、该按什么顺序读、首个任务做什么；
4. 架构、评审、文档、发布等职责由谁承担、谁有批准权。

完成后，`docs/roles.md` 与 `docs/guide-onboarding.md` 可从 `00-index.md`
§2、README 与文档中心导航到达；`02-glossary.md` §5 能查到流程术语；
`00-index.md` §2 不再只有 A/D/T 三个读者缩写。

## 依据

- 规范条款：`AGENTS.md` §4（权限）、§6（单一事实源）、§7（术语红线）、
  §9（提交授权）
- 设计章节：`docs/00-index.md` §1（文档地图）、§2（阅读顺序）；
  `docs/process/ai-workflow.md` §1（角色与权限）
- ADR：ADR-0128（Accepted，2026-11-30）
- 上游计划项：本轮用户指令「按照建议的落地顺序全面落实」

## 变更级别与理由

L2。新增两份受控文档、一批流程术语与站点导航入口，属于文档框架与
协作契约的扩展；不改语言可见行为、公共 API/CLI、生成物契约与验证
矩阵。按 `change-control.md` §1，L2 需要 Accepted ADR；本卡只记录
实现取向，决策理由见 ADR-0128。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - 新增 `docs/roles.md`：角色总表、阅读路径、决策权边界、与外部用户
     角色的区别。
   - 新增 `docs/guide-onboarding.md`：项目速览、当前状态入口、工作流转、
     三条阅读线、两个练习、禁区与求助路径。
   - `docs/02-glossary.md`：增设 §5「协作与流程」，每词一句定义并指向
     权威章节。
   - `docs/00-index.md`：§1.2 登记两份新文档；§2 扩充角色与阅读路径。
   - `docs/process/ai-workflow.md` §1：增加指向 `roles.md` 的入口。
   - `docs/adr/README.md`：登记 ADR-0128。
   - `docs/07-traceability.md` §4：注明流程/角色类 ADR 不进入 FR 矩阵。
   - `docs/development-status.md`：新增本轮最近完成条目，刷新文档与 ADR
     计数。
   - `docs/development-log.md`：追加本轮编年条目。
   - `website/.vitepress/config.mts`：顶部导航加入「新人上手」，侧栏
     「概览与章程」加入角色页、「指南」加入上手指南。
   - `README.md`：在文档中心链接旁增加参与开发入口。
2. **取向**：`roles.md` 是角色模型的唯一出处；`02-glossary.md` 只做术语
   索引与禁用词约束，不复制流程规则；`guide-onboarding.md` 是
   `source_of_truth: false` 的指南，只给路径与练习；`00-index.md` 继续
   只做地图，阅读路径指向上述文档。
3. **兼容性与影响面**：不改 C 代码、CLI、诊断文案、指令表、Golden 与
   生成物；既有文档链接不删除，只新增。站点新增两个页面与导航项，不改
   现有页面 URL。
4. **被否决的方案与理由**：
   - 另建 `process/glossary.md`：会形成第二份术语定义，违反单一事实源；
   - 只把架构角色写进 `00-index.md` 的阅读路径：无法表达职责与批准权；
   - 把角色表塞进 `AGENTS.md`：会把 L2 改动抬成 L3，且违背契约摘要定位。
5. **验证方式**：文档类改动，按 `AGENTS.md` §2.2「纯文档」行执行
   `tests/check_docs.py`、`tests/gen_test_docs.py --check`、
   `tests/doc_version.py --check`；另跑文档中心构建与站点链接检查。
   不跑 CTest，不重新生成产物。

## 允许改动的文件（白名单）

- `docs/adr/0128-roles-and-process-glossary.md`
- `docs/adr/README.md`
- `docs/roles.md`
- `docs/guide-onboarding.md`
- `docs/02-glossary.md`
- `docs/00-index.md`
- `docs/process/ai-workflow.md`
- `docs/07-traceability.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `website/.vitepress/config.mts`
- `README.md`
- `.ai/task-cards/TC-175-docs-roles-onboarding.md`
- `.ai/sessions/SESSION-20261130-15.md`

## 明确禁止

- 不得改 `AGENTS.md` 红线、`01-charter.md` 的不变量、`03-requirements.md`
  的 FR/NFR 编号与状态。
- 不得改 C 代码、诊断码、指令表、生成物、Golden、CTest 用例。
- 不得删除或改指既有文档 URL；不得把外部用户角色写成项目贡献者角色。
- 不得提交或推送；提交需用户单独授权（`AGENTS.md` §9）。

## 测试计划（先于实现填写）

- 新增/修改的测试：无（纯文档）。使用既有文档门禁与站点构建作为验证。
- 红阶段命令与预期失败：不适用；本轮不涉及可执行行为。门禁在文档未
  同步完成前会失败，作为「文档未闭合」的红信号。
- 失败路径：坏链、缺失 `doc_id`、新文档未登记索引、ADR 未入索引、
  受控文档版本未升版；逐项由 `check_docs.py` / `doc_version.py` 报出。

## 验收

- [x] 红阶段：不适用（纯文档，按 `tdd-policy.md` §2 豁免）
- [x] 绿阶段：`python tests/check_docs.py` 全绿
- [x] 按 `AGENTS.md` §2.2「纯文档/注释」行执行：文档检查通过，不重跑
      构建与 ctest
- [x] 生成物未改动、未重新生成（本轮不涉及）
- [x] 受控文档已升版且本卡只做一轮 `+0.1`
- [x] 文档中心构建成功，站点链接检查通过
- [x] 无新增编译警告（本轮不编译）

## 需要同步的文档

- [x] `docs/00-index.md`（文档地图与阅读路径）
- [x] `docs/02-glossary.md`（§5 流程术语）
- [x] `docs/process/ai-workflow.md`（角色入口）
- [x] `docs/07-traceability.md`（流程类 ADR 不进入 FR 矩阵）
- [x] `docs/adr/README.md`（ADR-0128 索引）
- [x] `docs/development-status.md`（快照）
- [x] `docs/development-log.md`（编年）
- [x] `website/.vitepress/config.mts`（站点导航）
- [x] `README.md`（参与开发入口）
- [x] `.ai/sessions/SESSION-20261130-15.md`（交接）

## 实际改动 / 偏离项（完成后填写）

按 ADR-0128 完成 14 个文件的新增/修改，无方案偏离。验证：
`check_docs.py` OK（189 docs / 128 ADRs / 3746 id refs）；
`gen_test_docs.py --check` OK（285 用例）；
`doc_version.py --check` OK（7 份文档升版）；
`npm run docs:build` rc=0（190 篇）；
`check_doc_links.py --site` OK（305 条链接）。
未提交、未推送、未发布；细节见 `.ai/sessions/SESSION-20261130-15.md`。
