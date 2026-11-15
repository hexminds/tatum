---
title: tatum 文档索引
doc_id: INDEX
version: 0.1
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

### 1.1 契约与流程

| 文件 | 内容 | 状态 | 单一事实源 | 读者 |
| --- | --- | --- | --- | --- |
| [`../AGENTS.md`](../AGENTS.md) | 开发、测试、文档与提交的强制规范；红线与验证矩阵 | Accepted | **是（规则）** | A（强制） |
| 本文件 | 文档地图、阅读顺序、状态定义、frontmatter 约定 | Accepted | **是（地图）** | A、D、T |
| [`process/ai-workflow.md`](./process/ai-workflow.md) | 任务生命周期、上下文加载矩阵、任务卡与交接的衔接 | Accepted | **是（流程）** | A |
| [`process/task-card.md`](./process/task-card.md) | 任务卡模板与授权边界规则 | Accepted | 否（模板） | A |
| [`process/session-handoff.md`](./process/session-handoff.md) | 会话交接协议、开场流程、保留策略 | Accepted | **是（交接）** | A |
| [`process/change-control.md`](./process/change-control.md) | 变更分级 L0–L3、ADR 触发条件、同步顺序 | Accepted | **是（分级）** | A、D |

### 1.2 架构决策（ADR）

| 文件 | 内容 | 状态 | 单一事实源 | 读者 |
| --- | --- | --- | --- | --- |
| [`adr/README.md`](./adr/README.md) | ADR 规则、状态机、索引 | Accepted | 否（索引） | A、D |
| [`adr/0000-template.md`](./adr/0000-template.md) | ADR 模板 | Proposed | 否 | A |
| `adr/0001` ~ `adr/0006` | 回溯自既有实现的 6 条初始决策 | Accepted | **是（决策理由）** | A、D |

### 1.3 状态与计划

| 文件 | 内容 | 状态 | 单一事实源 | 读者 |
| --- | --- | --- | --- | --- |
| [`development-status.md`](./development-status.md) | 当前状态快照：阶段、最近完成、下一步、未完成事项、关键数字 | Accepted | **是（当前状态）** | A（会话启动必读）、D、T |
| [`development-plan.md`](./development-plan.md) | 阶段计划、任务组、范围边界与验收标准 | Accepted | **是（计划）** | A、D |
| [`development-log.md`](./development-log.md) | 完整开发编年，append-only | Accepted | **是（历史事实）** | D、T、A（按需） |

### 1.4 规范与设计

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

### 1.5 协作运行时

| 文件 | 内容 | 状态 | 单一事实源 | 读者 |
| --- | --- | --- | --- | --- |
| [`../.ai/README.md`](../.ai/README.md) | 任务卡与交接记录的存放规则 | Accepted | 否 | A |
| `../.ai/task-cards/` | 每张任务卡（实现前授权，完成后归档） | — | **是（授权范围）** | A、D |
| `../.ai/sessions/` | 会话交接记录（每轮结束写入） | — | **是（每轮事实）** | A |
| [`../.ai/bug-log.md`](../.ai/bug-log.md) | Bug 台账：现象 / 根因 / 修复 / 验证 / 教训 | — | **是（缺陷记录）** | A、D、T |

### 1.6 生成物与工具

| 文件 | 内容 | 生成 / 检查 |
| --- | --- | --- |
| [`test-cases.md`](./test-cases.md) | 用例索引 | `tests/gen_test_docs.py` / `--check` |
| `../src/lang_insn_tables.h`、`../src/lang_cpu_tables.h` | 指令与 CPU 表 | `tools/gen_insn_tables.py`、`tools/gen_cpu_tables.py` / `tests/check_insn_tables.py` |
| `../docs/web/js/lexer-dfa.js`、`../tests/lexer_diff/corpus.json`、`../docs/img/lexer-dfa.svg`、`syntax-v0.1.md` §2.5 AUTOGEN | 词法 DFA | `tools/gen_lexer_dfa.py` / `tests/check_lexer_dfa.py` |
| `../tests/test-cases.cmake` | CTest 用例登记（手工维护） | `tests/gen_test_docs.py --check` |
| `../tests/check_docs.py` | 文档框架一致性校验（frontmatter / doc_id / 链接 / ADR 编号） | 本批新增 |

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
