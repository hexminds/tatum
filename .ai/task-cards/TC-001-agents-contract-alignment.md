---
card_id: TC-001
title: AGENTS.md 改为契约摘要形态并引入任务卡门禁
level: L3
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0008]
related_task: [流程基础设施]
related_inv: [INV-01, INV-02]
---

# TC-001 AGENTS.md 改为契约摘要形态并引入任务卡门禁

## 目标

把 `AGENTS.md` 从 492 行手册改写成与 lucia 同构的契约摘要（优先级链、
每次任务前必做、硬约束、权限三级、变更分级、单一事实源、术语红线、
绝对禁止、提交规范、不一致处理），并把「编码前必须定设计方案」写成
可勾选的门禁：黄区及以上无 `Confirmed` 任务卡、卡内无「设计方案」
一节，不得写实现代码。

可判定标准：新会话只读 `AGENTS.md` 一份文件即可判断「这次任务该做什么、
不许做什么」；同一份判断在 `task-card.md` 里有对应的必填栏；
`AGENTS.md` 不再有第 6 章这类「手册式」细节段。

## 依据

- 用户指令（2026-11-18）：「按照 lucia 的约束改造 AGENTS.md，全面对齐，
  要求编码之前必须定好设计方案，引入 TC 等开发模式。」
- 决策留痕：`docs/adr/0008-agents-contract-form-and-task-cards.md`（Accepted，
  取代 ADR-0007 的编号不变约束）。
- 就绪判据：`docs/process/definition-of-ready.md` §5（六项条件即卡内
  「依据」与「验证」两栏）。
- 不变量：INV-01（规范/实现/测试描述一致）、INV-02（生成物不手改）。

## 变更级别与理由

**L3**：改 `AGENTS.md` 红线与整体结构（文档框架本身），并引入新的
开工门禁。按 `change-control.md` §1，L3 需 ADR + funnyddq 明确批准；
ADR-0008 已记，用户本次指令即批准。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `AGENTS.md`：整篇重写为 10 节契约；`source_of_truth` 改 `false`。
   - `docs/process/task-card.md`：新增「设计方案」必填小节、TDD 证据栏、
     文档升版栏。
   - `docs/testing.md`：新增 §1.1 验证矩阵（原 §6.1 整体迁入）。
   - `docs/process/definition-of-done.md`：新增 §7 报告格式（原 §6.6）。
   - `docs/09-operations.md` §2：补构建规则 5 条（原 §7）。
   - `docs/05-high-level-design.md` §7：补跨平台注意点 6 条（原 §8）。
   - `docs/adr/0008`（新增）、`docs/adr/0007`（标 Superseded）、
     `docs/adr/README.md`（索引）。
   - 约 20 份活文档的 `AGENTS.md §x` 引用同步。
2. **取向**
   - `AGENTS.md` 只留「必须遵守什么」的速查与指针，一张表管一类事实；
     细则按单一事实源落到 `testing.md` / `definition-of-done.md` /
     `09-operations.md` / `00-index.md`，不新建并行文档。
   - 验证矩阵迁入 `testing.md`：它本来就是「测试策略、验证矩阵」的
     单一事实源（`00-index.md` §1.2 已如此登记），迁入是消除重复而非搬家。
   - 任务卡机制用「文件名 `TC-xxx` + frontmatter `status` + 交接记录写
     卡号」三处约束，**不引入门禁脚本**（脚本绑定卡状态易误伤纯文档提交，
     见 ADR-0008 §3 方案 D）。
3. **兼容性与影响面**
   - 章节号全部重排，旧引用失效：实测全仓 115 处 / 40 份文件，其中历史
     记录（`development-log.md` 旧条目、`.ai/sessions/` 旧交接、
     `superpowers/plans/`、已废弃 `development-plan.md`、`temp/`）按
     append-only 保留；活文档约 60 处一次同步。
   - 不动代码逻辑与测试断言；仅 `tests/unit/test_lang_asm.c` 一处注释里的
     章节号改为 `docs/testing.md` §7。
   - 不触碰任何生成物，`gen_test_docs --check` 应保持 223 用例不变。
4. **被否决的方案与理由**
   - 沿用 ADR-0007「编号不变、只做局部瘦身」：会得到 lucia 骨架与旧编号
     两套语义并存，读者更迷惑；且实测同步代价已不构成理由。
   - 只补任务卡章节、维持手册形态：没解决「读不完 → 凭印象 → 违反规则」
     的根因（2026-11-18 漏卡改 28 个文件即例证）。
   - 用钩子强制「有卡才能提交」：卡号与提交的绑定规则复杂，易误伤纯文档
     提交，本轮先用契约约束。
5. **验证方式**
   - 纯文档批次，按 `testing.md` §1.1 纯文档行：`check_docs.py`（含
     `--selftest`）、`gen_test_docs.py --check`、`check_doc_cpu_names.py`、
     `check_insn_tables.py`、`check_lexer_dfa.py`、`doc_version.py --check`。
   - 旧章节号残留：脚本扫描活文档，输出应为空（历史记录除外）。
   - 不跑 ctest（无代码/生成物改动），理由按 ADR-0005 记入报告。

## 允许改动的文件（白名单）

- `AGENTS.md`
- `docs/adr/0007-agents-slimming.md`、`docs/adr/0008-*.md`、`docs/adr/README.md`
- `docs/adr/0001`、`0002`、`0003`、`0005`（仅引用行）
- `docs/process/*.md`
- `docs/testing.md`、`docs/09-operations.md`、`docs/05-high-level-design.md`
- `docs/00-index.md`、`docs/01-charter.md`、`docs/02-glossary.md`、
  `docs/04-tech-selection.md`、`docs/07-traceability.md`、
  `docs/guide-add-instruction.md`、`docs/plan/roadmap.md`、
  `docs/reference/sources.md`
- `docs/development-log.md`、`docs/development-status.md`
- `tests/unit/test_lang_asm.c`（仅注释）
- `.ai/task-cards/`、`.ai/sessions/`

## 明确禁止

- 不改任何代码逻辑、测试断言、Golden、生成物与其生成器。
- 不改历史记录（`development-log.md` 旧条目、旧 `.ai/sessions/`、
  `superpowers/plans/`、`development-plan.md`）里的旧章节号。
- 不引入新的门禁脚本或钩子（本轮范围外）。
- 不删除任何受控文档；ADR-0007 只标 `Superseded`，不删除。
- 不提交（提交授权见 `AGENTS.md` §9，本轮未获授权）。

## 测试计划（先于实现填写）

- 纯文档改动，无新增 CTest 用例。
- 门禁命令见「设计方案」第 5 条；期望全部 OK，`doc_version` 报告
  「已变更，版本均已升级」。
- 负例：旧章节号扫描必须为空；`check_docs --selftest` 必须仍能检出
  10 类注入错误（证明门禁未因改文档而失效）。

## 验收

- [x] 红阶段/绿阶段：不适用（纯文档，无可执行的失败用例）
- [x] `check_docs.py`：OK（46 docs / 45 unique ids / 89 links /
      379 id refs / 72 requirements / 8 ADRs / 21 indexed）
- [x] `check_docs.py --selftest`：10 类错误均被检出
- [x] `gen_test_docs.py --check`：223 个注册用例均有说明，文档已同步
- [x] `check_doc_cpu_names.py`：42 isa / 61 cpus / 135 names
- [x] `check_insn_tables.py`、`check_lexer_dfa.py`：OK
- [x] `doc_version.py --check`：29 份已变更文档版本均已升级
- [x] 旧章节号残留扫描：活文档 0 处（历史记录除外）
- [x] 无构建/ctest（纯文档行，ADR-0005）

## 需要同步的文档

- [x] `docs/00-index.md` §1.1：`AGENTS.md` 行描述改为「优先级、任务前
      必做、红线、权限与分级速查」，单一事实源列改为「否（摘要）」
- [x] `docs/adr/README.md` §3：新增 ADR-0008，ADR-0007 标 Superseded
- [x] `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`
- [x] `docs/process/ai-workflow.md` §2、§3：流程与引用

## 实际改动 / 偏离项（完成后填写）

改动文件 31 个（详见 `docs/development-log.md` 本轮条目），其中
新增 2 份（ADR-0008、TC-001），重写 2 份（`AGENTS.md`、
`docs/process/task-card.md`），其余为引用同步、细节下沉与升版。

偏离项：

1. `AGENTS.md` 实际 204 行，超出 ADR-0008 写的「150–180 行」。原因：
   §6 单一事实源表按项目实际拆成 18 行（lucia 只有 9 行，因为它没有
   06 组六份文档与安全 / 运维两份基线）。结论：接受 204 行，ADR-0008
   的复审阈值 250 行不变。
2. ADR-0002 原文引用的「`AGENTS.md` §11 风险 1」在改造前就已失效
   （§11 是版本控制，没有「风险」小节），本次改指 `docs/plan/risks.md`，
   属修既有坏引用，不新增决策。
3. `docs/process/tdd-policy.md` 原写「规则权威仍是 `AGENTS.md` §6.4」，
   其「完整版」其实就在本文件 §8，改为指向本文件 §8 + `AGENTS.md` §8
   的禁止条款。

未解决问题：无。`AGENTS.md` 未压到 180 行以内的理由见偏离项 1。
