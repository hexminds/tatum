---
title: tatum 文档索引
doc_id: INDEX
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-15
source_of_truth: true
---

# 文档索引

> **本文件是文档地图，不是内容权威。** 每类事实的唯一出处见
> `AGENTS.md` §9.1 的文档分工表与下表「单一事实源」列。文档之间冲突时
> 按 `AGENTS.md` §2 的原则处理：先停下来说明冲突的两个出处，不要自行
> 「顺手统一」。

文档框架借自 lucia 项目（受控元数据 + ADR + 流程外置 + 运行时记录），
但**只移植机制，不重排既有文档名**。现有文档的路径保持不变，以免打断
`AGENTS.md` 中的引用、`tests/*.py` 检查脚本的路径与历史提交的可追溯性。

## 1. 文档地图

读者缩写：**A** = AI Agent；**D** = 开发者；**T** = 测试人员。

### 1.0 编号角色（01–09）与文件映射

lucia 用 `01-charter` ~ `09-operations` 编号。本项目**保留现名**，用本表
做对照，编号只用于与 lucia 框架对话时不迷路。

| 编号 | 角色 | 承载文件 | 状态 |
| --- | --- | --- | --- |
| 01 | 宪章：范围、Non-goals、原则、不变量 | [`charter.md`](./charter.md) | 已建 |
| 02 | 术语唯一定义 | [`glossary.md`](./glossary.md) | 已建 |
| 03 | 需求（FR / NFR） | [`requirements.md`](./requirements.md) | 已建 |
| 04 | 技术选型与依赖 | [`tech-selection.md`](./tech-selection.md) | 已建 |
| 05 | 高层设计 | [`architecture.md`](./architecture.md) | 映射 |
| 06 | 低层设计 | [`design-insn-tables.md`](./design-insn-tables.md)、[`macro-system.md`](./macro-system.md)、[`design-object-files.md`](./design-object-files.md)、[`language-spec.md`](./language-spec.md) | 映射 |
| 07 | 追踪矩阵 | [`traceability.md`](./traceability.md) | 已建 |
| 08 | 安全与隐私 | [`charter.md`](./charter.md) §7 | 合并（不单列，威胁模型很薄） |
| 09 | 构建、发布与运维 | [`operations.md`](./operations.md) | 已建 |

需求编号按**编码家族**分组（48 条 FR + 6 条 NFR），不按助记符逐条编：
`insns.dat` 有 853 助记符 / 1462 形式，逐条编会得到几千行无人维护的矩阵。
组内新增指令不新增 FR，只在 `syntax-v0.1.md` §9 覆盖表登记。

### 1.1 定位、需求与选型

| 文件 | 内容 | 状态 | 单一事实源 | 读者 |
| --- | --- | --- | --- | --- |
| [`charter.md`](./charter.md) | 愿景、做什么、Non-goals、原则、不变量 INV-01～08、成功指标、安全边界 | Accepted | **是（范围与不变量）** | A、D |
| [`glossary.md`](./glossary.md) | 术语唯一定义与禁止用法 | Accepted | **是（术语）** | A、D、T |
| [`requirements.md`](./requirements.md) | 48 条 FR + 6 条 NFR、状态定义、编号与粒度规则 | Accepted | **是（需求编号）** | A、D、T |
| [`traceability.md`](./traceability.md) | FR/NFR → 设计 → ADR → 实现 → 测试全链路矩阵；覆盖缺口 | Accepted | **是（需求覆盖）** | A、T |
| [`tech-selection.md`](./tech-selection.md) | 构建与语言选型、工具脚本、外部核对工具、依赖清单、暂不引入 | Accepted | **是（选型结论）** | D、A |
| [`operations.md`](./operations.md) | 环境要求、构建命令、本机限制、发布与回滚、备份风险 | Accepted | **是（构建与运维）** | D、A |

### 1.2 契约与流程

| 文件 | 内容 | 状态 | 单一事实源 | 读者 |
| --- | --- | --- | --- | --- |
| [`../AGENTS.md`](../AGENTS.md) | 开发、测试、文档与提交的强制规范；红线与验证矩阵 | Accepted | **是（规则）** | A（强制） |
| 本文件 | 文档地图、阅读顺序、状态定义、frontmatter 约定 | Accepted | **是（地图）** | A、D、T |
| [`process/ai-workflow.md`](./process/ai-workflow.md) | 任务生命周期、上下文加载矩阵、任务卡与交接的衔接 | Accepted | **是（流程）** | A |
| [`process/task-card.md`](./process/task-card.md) | 任务卡模板与授权边界规则 | Accepted | 否（模板） | A |
| [`process/definition-of-ready.md`](./process/definition-of-ready.md) | 开工前的六项就绪条件与「假就绪」形态 | Accepted | **是（就绪判据）** | A、D |
| [`process/definition-of-done.md`](./process/definition-of-done.md) | 任务/批次/阶段三层完成清单与六种假完成 | Accepted | **是（完成判据）** | A、D、T |
| [`process/tdd-policy.md`](./process/tdd-policy.md) | 红阶段形态、适用与豁免、门禁自检要求 | Accepted | **是（测试先行）** | A、D、T |
| [`process/document-versioning.md`](./process/document-versioning.md) | 文档版本语义、升版规则、提交锁 | Accepted | **是（版本规则）** | A、D |
| [`process/notification-protocol.md`](./process/notification-protocol.md) | 三档通知、提问与汇报格式、静默区间 | Accepted | **是（交互协议）** | A |
| [`process/session-handoff.md`](./process/session-handoff.md) | 会话交接协议、开场流程、保留策略 | Accepted | **是（交接）** | A |
| [`process/change-control.md`](./process/change-control.md) | 变更分级 L0–L3、ADR 触发条件、同步顺序 | Accepted | **是（分级）** | A、D |
| [`process/branching-strategy.md`](./process/branching-strategy.md) | 分支模型、提交粒度、推送授权、回滚 | Accepted | **是（分支）** | A、D |

### 1.3 架构决策（ADR）

| 文件 | 内容 | 状态 | 单一事实源 | 读者 |
| --- | --- | --- | --- | --- |
| [`adr/README.md`](./adr/README.md) | ADR 规则、状态机、索引 | Accepted | 否（索引） | A、D |
| [`adr/0000-template.md`](./adr/0000-template.md) | ADR 模板 | Proposed | 否 | A |
| `adr/0001` ~ `adr/0006` | 回溯自既有实现的 6 条初始决策 | Accepted | **是（决策理由）** | A、D |
| `adr/0007` | 契约瘦身以章节编号不变为前提 | Accepted | **是（决策理由）** | A、D |

### 1.4 状态与计划

| 文件 | 内容 | 状态 | 单一事实源 | 读者 |
| --- | --- | --- | --- | --- |
| [`development-status.md`](./development-status.md) | 当前状态快照：阶段、最近完成、下一步、未完成事项、关键数字 | Accepted | **是（当前状态）** | A（会话启动必读）、D、T |
| [`plan/roadmap.md`](./plan/roadmap.md) | 阶段、任务组、范围边界、执行顺序、验收标准、后续展望 | Accepted | **是（计划）** | A、D |
| [`plan/risks.md`](./plan/risks.md) | 风险登记（RISK-01～09）、缓解措施、复审规则 | Accepted | **是（风险）** | A、D |
| [`development-plan.md`](./development-plan.md) | **已废弃**：拆分指引与章节对照（内容已移入 `plan/`） | Deprecated | 否（指引） | — |
| [`development-log.md`](./development-log.md) | 完整开发编年，append-only | Accepted | **是（历史事实）** | D、T、A（按需） |

### 1.5 规范与设计

| 文件 | 内容 | 状态 | 单一事实源 | 读者 |
| --- | --- | --- | --- | --- |
| [`language-spec.md`](./language-spec.md) | 预处理语言的文档定位、翻译单元与输出契约总纲 | Accepted | **是（总纲）** | D、T、A |
| [`syntax-v0.1.md`](./syntax-v0.1.md) | 汇编语言规范：语法、操作数、§9 指令覆盖与已知缺口 | Accepted | **是（语言行为）** | D、T、A |
| [`keywords.md`](./keywords.md) | 预处理语言的关键字、指令与命令行语义 | Accepted | **是（关键字）** | D、T、A |
| [`macro-system.md`](./macro-system.md) | 宏系统的数据结构、展开算法与实参分解规则 | Accepted | **是（宏语义）** | D、T、A |
| [`architecture.md`](./architecture.md) | 模块划分、记号模型、展开引擎、存储与公共 API | Accepted | **是（架构）** | D、A |
| [`design-insn-tables.md`](./design-insn-tables.md) | 指令表三层边界、与 NASM 对比、§5 各批实施记录 | Accepted | **是（指令表设计）** | D、T、A |
| [`design-object-files.md`](./design-object-files.md) | ELF64 目标文件输出设计 | Accepted | **是（目标文件）** | D |
| [`c-coding-style.md`](./c-coding-style.md) | C 代码风格与命名约定 | Accepted | **是（代码风格）** | D、A |
| [`testing.md`](./testing.md) | 测试策略、验证矩阵与外部核对工具 | Accepted | **是（测试策略）** | T、A |
| [`test-cases.md`](./test-cases.md) | 测试用例索引 | Accepted | 否（**生成物**） | T |
| [`guide-add-instruction.md`](./guide-add-instruction.md) | 新增指令的操作流程与检查清单 | Accepted | 否（指南） | D、T |
| [`superpowers/plans/*.md`](./superpowers/) | 独立计划的步骤、实施记录与 deferred minors | — | 否（独立计划） | A、D |

### 1.6 协作运行时

| 文件 | 内容 | 状态 | 单一事实源 | 读者 |
| --- | --- | --- | --- | --- |
| [`../.ai/README.md`](../.ai/README.md) | 任务卡与交接记录的存放规则 | Accepted | 否 | A |
| `../.ai/task-cards/` | 每张任务卡（实现前授权，完成后归档） | — | **是（授权范围）** | A、D |
| `../.ai/sessions/` | 会话交接记录（每轮结束写入） | — | **是（每轮事实）** | A |
| [`../.ai/bug-log.md`](../.ai/bug-log.md) | Bug 台账：现象 / 根因 / 修复 / 验证 / 教训 | — | **是（缺陷记录）** | A、D、T |

### 1.7 生成物与工具

| 文件 | 内容 | 生成 / 检查 |
| --- | --- | --- |
| [`test-cases.md`](./test-cases.md) | 用例索引 | `tests/gen_test_docs.py` / `--check` |
| `../src/lang_insn_tables.h`、`../src/lang_cpu_tables.h` | 指令与 CPU 表 | `tools/gen_insn_tables.py`、`tools/gen_cpu_tables.py` / `tests/check_insn_tables.py` |
| `../docs/web/js/lexer-dfa.js`、`../tests/lexer_diff/corpus.json`、`../docs/img/lexer-dfa.svg`、`syntax-v0.1.md` §2.5 AUTOGEN | 词法 DFA | `tools/gen_lexer_dfa.py` / `tests/check_lexer_dfa.py` |
| `../tests/test-cases.cmake` | CTest 用例登记（手工维护） | `tests/gen_test_docs.py --check` |
| `../tests/check_docs.py` | 文档框架一致性（frontmatter / doc_id / 链接 / ADR 编号 / ID 引用完整性） | `--selftest` 注入错误自检 |
| `../tests/doc_version.py` | 文档版本提交锁：正文改动必须升版 | `--check` / `--bump <文件>` |
| `../.githooks/pre-commit` | 提交前跑 check_docs + gen_test_docs --check + doc_version --check | `git config core.hooksPath .githooks` 启用 |

## 2. 阅读顺序

| 你是 | 按顺序读 |
| --- | --- |
| **AI 新会话（任何任务）** | `AGENTS.md` → `development-status.md` → `.ai/sessions/` 最新一份 → `process/ai-workflow.md` §3 上下文加载矩阵 → 任务相关文档 |
| 新增指令 / 编码批次 | `AGENTS.md` §5–§6 → `design-insn-tables.md` §2 → `guide-add-instruction.md` → `syntax-v0.1.md` §9 |
| 新加入的开发者 | 本文件 → `language-spec.md` → `syntax-v0.1.md` §1–§8 → `architecture.md` → `macro-system.md` → `testing.md` |
| 测试人员 | `testing.md` → `test-cases.md` → 涉及指令时读 `guide-add-instruction.md` |
| 评审 / 审计 | `AGENTS.md` §1（红线）→ `00-index` §1 → `development-log.md` 对应批次 → `adr/README.md` 索引 |

## 3. 文档状态

| 状态 | 含义 |
| --- | --- |
| `Draft` | 内容已成型，待确认；不具最终约束力 |
| `Accepted` | 当前有效，具有约束力；实质修改须按 `process/change-control.md` 处理 |
| `Deprecated` | 不再适用，保留作历史，须在正文顶部指向替代者 |

ADR 另有 `Proposed` / `Superseded` / `Rejected`，见 `adr/README.md` §2。

**回溯说明**：本文件与 `process/`、`adr/` 中标注 `Accepted` 的文档，是
2026-11-15 按既有实现与既有规范回溯整理的结果，不是新决策；其内容均可
在 `AGENTS.md`、`development-log.md` 或设计文档中找到出处。

## 4. Frontmatter 约定

`AGENTS.md` 与 `docs/**/*.md`（除 `superpowers/`）必须带：

```yaml
---
title: ...
doc_id: ...        # 全局唯一；ADR 用 adr_id
version: 0.1       # 次版本 +0.1
status: Draft | Accepted | Deprecated
owner: funnyddq
last_reviewed: YYYY-MM-DD
source_of_truth: true | false
---
```

规则：

1. `doc_id` 全局唯一，ADR 用 `adr_id: ADR-0001` 且与文件名一致。
2. 修改 `Accepted` 文档的实质内容时**同时**更新 `version`（+0.1）与
   `last_reviewed`。
3. 生成物（`test-cases.md`）的 frontmatter 由生成器输出，**不得手改**；
   改头部格式须改 `tests/gen_test_docs.py`。
4. 模板文件（`adr/0000-template.md`）的占位 `doc_id` 跳过唯一性检查。

## 5. 维护规则

1. 新增文档：在本文件 §1 登记一行，补齐 frontmatter。
2. 新增 ADR：更新 `adr/README.md` 索引，编号四位递增、永不复用。
3. 废弃文档：标 `Deprecated` 并指向替代者，**不删除**。
4. 运行数字（用例数、形式数、检查项数）只在 `development-status.md`
   维护，且必须由命令实测（`AGENTS.md` §9.1 规则 2）。
5. 文档地图只在本文件维护；`development-status.md` 不再重复列表，改为
   链接本文件（本批已同步）。
6. 每次改动后按 `AGENTS.md` §6.1 的验证矩阵执行：纯文档改动跑
   `python tests/check_docs.py` 与相关文档检查，不重跑构建。
7. 提交前由 `.githooks/pre-commit` 自动跑文档门禁；钩子是本地配置，
   克隆仓库后执行一次 `git config core.hooksPath .githooks` 启用。规则
   细节见 `process/document-versioning.md`。
