---
title: Tatum 文档索引
doc_id: INDEX
version: 0.55
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-15
category: overview
source_of_truth: true
---

# 文档索引

> **本文件是文档地图，不是内容权威。** 每类事实的唯一出处见下表「单一事实源」列与 [`AGENTS.md`](../AGENTS.md) §6「单一事实源速查」。文档之间冲突时按 [`AGENTS.md`](../AGENTS.md) §1 的优先级处理：先停下来说明冲突的两个出处，不要自行「顺手统一」。

文档框架按本项目需要组织：基线文档采用无数字前缀的语义命名（文件名即角色，§1.1 保留旧编号映射供冻结账本查对），其余按用途分入 `adr/`、`plan/`、`process/`、`reference/`；决策的输入证据（外部依据登记、架构对比、编码兼容性说明、取证脚本）统一归 §1.5「依据与取证」，一律 `source_of_truth: false`，冲突时以被它引用的基线文档为准。本项目特有的文档单独成节登记，不占编号；测试与工具在 §1.6、§1.7 按真实目录登记，协作运行时在 §1.8。仓库根目录的 `CODE_OF_CONDUCT.md`、`COMMUNITY.md`、`CONTRIBUTING.md`、`SECURITY.md`、`SUPPORT.md` 是面向外部读者的门面文件，各有自身权威范围，不属于 `docs/` 受控文档集、不在本索引登记（社区平台/规则/决策路径的细项见 §1.2 的 `community.md`，入口导航见 `COMMUNITY.md`）；本索引与这些文件不互相覆盖。

本索引的登记边界：`docs/` 根目录的每份文档由 [`tests/check_docs.py`](../tests/check_docs.py) 强制登记到本索引 §1（含 §1.6 的两份生成物）；`adr/` 由 [`adr/README.md`](./adr/README.md) 逐份覆盖并由同一脚本校验；`comparison/` 由 [`comparison/README.md`](./comparison/README.md) 逐份覆盖并从本清单双向核对；`process/`、`plan/`、`reference/`、`onboarding/`、`external-tools/` 由本节表格逐份登记（依据类载体统一在 §1.5）。子目录各自的清单是本索引的**下钻入口**，两份清单交叉核对即可发现漏登记；下钻清单缺失时该目录视为未纳入受控文档集。

## 1. 文档地图

读者/贡献者角色缩写：**OWNER** = 项目负责人；**A** = AI Agent；**ARCH** = 架构设计师；**D** = 开发者；**T** = 测试人员；**REV** = 评审者；**SEC** = 安全评审者；**DOC** = 文档维护者；**REL** = 发布 / 维护负责人；**CONTRIB** = 新贡献者。职责、决策权与阅读路径见 [`roles.md`](./roles.md)；外部用户角色见 [`requirements.md`](./requirements.md) §3。

### 1.1 基线文档

| 文档 | 内容 | 状态 | 单一事实源 |
| --- | --- | --- | --- |
| [`AGENTS.md`](../AGENTS.md) | AI 协作契约：优先级、每次任务前必做、红线、权限与分级速查 | Accepted | 否（摘要，细则在 `process/`） |
| [`index.md`](./index.md) | 本文件：文档地图、阅读顺序、状态定义、frontmatter 约定、维护规则 | Accepted | **是（地图）** |
| [`charter.md`](./charter.md) | 愿景、做什么、Non-goals、原则、不变量 INV-01～08、成功指标、安全边界摘要 | Accepted | **是（范围与不变量）** |
| [`glossary.md`](./glossary.md) | 术语唯一定义与禁止用法 | Accepted | **是（术语）** |
| [`requirements.md`](./requirements.md) | 104 条 FR + 8 条 NFR、编号与粒度规则、状态定义 | Accepted | **是（需求编号）** |
| [`technology-selection.md`](./technology-selection.md) | 构建与语言选型、工具脚本、外部核对工具、依赖清单、暂不引入 | Accepted | **是（选型结论）** |
| [`high-level-design.md`](./high-level-design.md) | 模块划分、记号模型、展开引擎、存储、公共 API 与诊断 | Accepted | **是（架构）** |
| 低层设计（11 份） | [`language-specification.md`](./language-specification.md)、[`syntax-v0.1.md`](./syntax-v0.1.md)、[`keywords.md`](./keywords.md)、[`macro-system.md`](./macro-system.md)、[`design-insn-tables.md`](./design-insn-tables.md)、[`design-object-files.md`](./design-object-files.md)、[`design-linker.md`](./design-linker.md)、[`design-assembler-passes.md`](./design-assembler-passes.md)、[`design-text-pool.md`](./design-text-pool.md)、[`design-disassembler.md`](./design-disassembler.md)、[`design-execution-engine.md`](./design-execution-engine.md) | 低层设计：翻译单元与输出契约、语言行为、关键字、宏语义、指令表、目标文件、趟结构与松弛复用、文本所有权、反汇编、离线执行引擎（按主题拆分，不合并为单文件） | Accepted / Draft（见各文件） | **是（各主题契约，Draft 者除外）** |
| [`traceability.md`](./traceability.md) | FR/NFR → 设计 → ADR → 实现 → 测试全链路矩阵；覆盖缺口 | Accepted | **是（需求覆盖）** |
| [`security-privacy.md`](./security-privacy.md) | 信任边界、威胁模型 T-01～T-10、资源上限、文件系统边界、安全缺口 | Accepted | **是（安全与隐私）** |
| [`operations.md`](./operations.md) | 环境要求、构建命令、本机限制、发布与回滚、备份风险 | Accepted | **是（构建与运维）** |

**低层设计为何拆成多份**：本项目的低层契约分为语言行为、宏语义、指令表、目标文件、执行引擎等互不重叠的主题，合成一份会到 5000 行以上，且每次改动都冲突。因此按主题拆成上表 11 份，文件名即主题名；成熟度由各文件 frontmatter 的 `status` 表达，不决定归属。

**旧编号 → 新名映射**（冻结台账中仍见旧名，供查阅）：`00-index.md`→`index.md`、`01-charter.md`→`charter.md`、`02-glossary.md`→`glossary.md`、`03-requirements.md`→`requirements.md`、`04-tech-selection.md`→`technology-selection.md`、`05-high-level-design.md`→`high-level-design.md`、`07-traceability.md`→`traceability.md`、`08-security-privacy.md`→`security-privacy.md`、`09-operations.md`→`operations.md`；原 `06` 组无编号前缀，文件名不变。另有两处缩写改名：`language-spec.md`→`language-specification.md`、`tech-selection.md`→`technology-selection.md`（同上）。决策见 [`ADR-0233`](./adr/0233-doc-names-no-numbering.md)。

### 1.2 增补文档（本项目特有）

按职责分三组登记。分组只改变呈现，不代表契约层级；事实权威仍看「单一事实源」列。

**状态与历史**

| 文件 | 内容 | 状态 | 单一事实源 |
| --- | --- | --- | --- |
| [`development-status.md`](./development-status.md) | 当前状态快照：阶段、现状要点、最近 5 条、下一步、未收口遗留、关键数字（≤ 20 KB，唯一必读全文） | Accepted | **是（当前状态）** |
| [`development-log.md`](./development-log.md) | 完整开发编年（append-only，含每批提交、验证结果与遗留） | Accepted | **是（历史事实）** |
| [`development-plan.md`](./development-plan.md) | **已废弃**：拆分指引与章节对照（内容已移入 `plan/`） | Deprecated | 否（指引） |
| [`superpowers/plans/*.md`](./superpowers/) | 独立计划的步骤、实施记录与 deferred minors | — | 否（独立计划） |

**指南与入门**

| 文件 | 内容 | 状态 | 单一事实源 |
| --- | --- | --- | --- |
| [`roles.md`](./roles.md) | 项目内部读者/贡献者角色：职责、决策权、阅读路径与角色代号 | Accepted | **是（角色与职责）** |
| [`community.md`](./community.md) | 社区平台、讨论分类、参与规则、决策路径与官方渠道（GitHub only） | Accepted | **是（社区规则）** |
| [`guide-onboarding.md`](./guide-onboarding.md) | 新人上手入口页：路线、最短闭环与十条禁区；详细内容见 `onboarding/` | Accepted | 否（指南） |
| [`onboarding/README.md`](./onboarding/README.md) | 入门索引：许可边界、角色路线、四份主文档与完成标志 | Accepted | 否（指南） |
| [`onboarding/01-environment.md`](./onboarding/01-environment.md) | 环境准备、首次构建、首次运行/测试与排错 | Accepted | 否（指南） |
| [`onboarding/02-workflow.md`](./onboarding/02-workflow.md) | 变更分级、任务卡、DoR/DoD、TDD、验证矩阵、提交/评审与外部贡献 | Accepted | 否（指南） |
| [`onboarding/03-codebase-tour.md`](./onboarding/03-codebase-tour.md) | 代码地图、主流水线、按改动类型找入口、`mov eax, 60` 追踪 | Accepted | 否（指南） |
| [`onboarding/04-tutorial-30-days.md`](./onboarding/04-tutorial-30-days.md) | 30 天逐日计划、每周验收与 capstone | Accepted | 否（指南） |
| [`guide-add-instruction.md`](./guide-add-instruction.md) | 新增指令的流程、检查清单与陷阱库（1–50） | Accepted | 否（指南） |
| [`guide-user-manual.md`](./guide-user-manual.md) | 用户手册：命令行、宏与元语句、伪指令、操作数与寻址、输出与限制，逐条带可复现示例 | Draft | 否（手册） |

**规范与工具**

| 文件 | 内容 | 状态 | 单一事实源 |
| --- | --- | --- | --- |
| [`testing.md`](./testing.md) | 测试策略、目录组织、验证矩阵、外部核对工具与报告格式 | Accepted | **是（测试策略）** |
| [`context-map.md`](./context-map.md) | 上下文定位图：文档章节 → 起始行 → 约体量，用于按需读取（由 `tools/gen_context_map.py` 生成） | Accepted | 否（导航） |
| [`c-coding-style.md`](./c-coding-style.md) | C 代码风格、命名、内存与函数设计约定 | Accepted | **是（代码风格）** |
| [`external-tools/nasm-bugs.md`](./external-tools/nasm-bugs.md) | NASM 等外部工具缺陷台账（append-only，编号沿用 BUG-NNN；ADR-0203） | Accepted | **是（外部工具缺陷）** |
| [`design-execution-engine.md`](./design-execution-engine.md) | 离线执行引擎设计：16/32/64 寄存器模型、64 KiB 扁平内存、整数白名单、标志语义、单步与 `R`/`T`/`G` 命令契约、DB012/DB013 口径（ADR-0112 授权，TC-159/160 实施）；§8.1 增补 `E`/`P`/`F` 与 `D` 数据源统一（ADR-0113 / TC-161）；§8.2 增补 `C` 条件断点与 `M` 只写观察点（ADR-0114 / TC-162） | Draft | 否（Draft 无约束力） |

### 1.3 决策

| 路径 | 内容 | 状态 | 单一事实源 |
| --- | --- | --- | --- |
| [`adr/README.md`](./adr/README.md) | ADR 规则、状态机与全量索引 | Accepted | 否（索引） |
| [`adr/0000-template.md`](./adr/0000-template.md) | ADR 模板 | Proposed | 否 |
| `adr/0001` 起 | 全部决策记录；逐份标题、状态与替代关系见索引 | Accepted / Superseded | **是（决策理由）** |

> ADR 不逐份抄进本表：新增 ADR 时只更新 [`adr/README.md`](adr/README.md)，本表保持一行。[`reference/tatum-dbg.md`](reference/tatum-dbg.md) 是工具手册，见 §1.7。历史 ADR 与编年中的工具路径是决策/记录时路径；工具目录迁移后的旧→新映射见 [`tools/README.md`](../tools/README.md)。

### 1.4 计划与流程

| 路径 | 内容 | 状态 | 单一事实源 |
| --- | --- | --- | --- |
| [`plan/roadmap.md`](./plan/roadmap.md) | 阶段、任务组、范围边界、执行顺序、验收标准、后续展望 | Accepted | **是（计划）** |
| [`plan/risks.md`](./plan/risks.md) | 风险登记（RISK-01～09）、缓解措施、复审规则 | Accepted | **是（风险）** |
| [`process/ai-workflow.md`](./process/ai-workflow.md) | 任务生命周期、上下文加载矩阵、任务卡与交接衔接 | Accepted | **是（流程）** |
| [`process/task-card.md`](./process/task-card.md) | 任务卡模板与授权边界规则 | Accepted | 否（模板） |
| [`process/definition-of-ready.md`](./process/definition-of-ready.md) | 开工前的六项就绪条件与「假就绪」形态 | Accepted | **是（就绪判据）** |
| [`process/definition-of-done.md`](./process/definition-of-done.md) | 任务/批次/阶段三层完成清单与六种假完成 | Accepted | **是（完成判据）** |
| [`process/tdd-policy.md`](./process/tdd-policy.md) | 红阶段形态、适用与豁免、门禁自检要求 | Accepted | **是（测试先行）** |
| [`process/document-versioning.md`](./process/document-versioning.md) | 文档版本语义、升版规则、提交锁 | Accepted | **是（版本规则）** |
| [`process/notification-protocol.md`](./process/notification-protocol.md) | 三档通知、提问与汇报格式、静默区间 | Accepted | **是（交互协议）** |
| [`process/session-handoff.md`](./process/session-handoff.md) | 会话交接协议、开场流程、保留策略 | Accepted | **是（交接）** |
| [`process/change-control.md`](./process/change-control.md) | 变更分级 L0–L3、ADR 触发条件、同步顺序 | Accepted | **是（分级）** |
| [`process/branching-strategy.md`](./process/branching-strategy.md) | 分支模型、提交粒度、推送授权、回滚 | Accepted | **是（分支）** |

### 1.5 依据与取证

决策的输入证据集中在本节，四种载体共用一套规则：**一律 `source_of_truth: false`**、冻结后不改结论（勘误除外）、落地靠新 ADR/TC 承接、数字为单次实测不与 [`development-status.md`](./development-status.md) 的回归数字混口径。临时分析稿在结论形成后要么转正到 `comparison/`、要么删除（[`comparison/README.md`](./comparison/README.md) §2）。

| 路径 | 类型 | 内容 | 权威性 | 重跑入口 |
| --- | --- | --- | --- | --- |
| [`reference/sources.md`](./reference/sources.md) | 依据登记 | 外部依据登记（SDM、NASM、iced-x86、MASM、AMD APM…）、关键结论摘录、否决记录 | 否（索引） | — |
| [`comparison/README.md`](./comparison/README.md) | 索引 | 对比报告归档索引：结论、落盘时点、失效条件、承接处与探针位置 | 否（索引） | — |
| `comparison/*.md` | 报告 | 全部外部对比、差距分析、架构分析、编码兼容性说明与语料验收报告；逐份标题见索引 | 否（报告） | `tools/probes/` 对应脚本 |
| `tools/probes/` | 取证脚本 | 已发表结论背后的可重跑脚本（含 `audit_insn_coverage.py`、`insn_census.py`）；不是回归门禁 | 否（取证） | [`tools/probes/README.md`](../tools/probes/README.md) |
| `tools/e2e/` | 手动对拍 / 门禁入口 | 真实 NASM 语料端到端；`nasm_syntax_corpus.py` 由 CTest `nasm_corpus_syntax` 调用，`corpus_diff.py` 手动运行 | 否（报告支撑） | [`tools/e2e/README.md`](../tools/e2e/README.md) |
| `tools/bios-port/` | 手动验证 | IBM 5150 BIOS 移植验证与差异归因 | 否（报告支撑） | 目录内脚本 |

**三级区分**：常规回归门禁在 `tests/compare_nasm/`（CTest）；真实语料的手动对拍在 `tools/e2e/`（其中 `nasm_syntax_corpus.py` 也已注册为 CTest）；一次性取证在 `tools/probes/`。报告一律进 `comparison/`，`source_of_truth: false`；真实语料输入在 `tests/corpus/`。

### 1.6 测试与质量门禁

测试策略的唯一出处是 [`testing.md`](./testing.md)；本节只登记入口与运行方式，不重复策略正文。

| 路径 | 类型 | 入口 / 检查 | CTest | 说明 |
| --- | --- | --- | --- | --- |
| [`tests/AGENTS.md`](../tests/AGENTS.md) | 规范 | — | — | 测试代码编写规范 |
| `tests/CMakeLists.txt` | 注册 | `ctest` | 是 | 顶层测试注册；`TATUM_FUZZ=ON` 时只注册 `fuzz_short` |
| `tests/unit/` | 单元测试 | `ctest -R test_` | 是 | C 单元测试与 `nasm_macros` 移植用例 |
| `tests/golden/` | Golden | `ctest -R golden` | 是 | 期望输出与 `run_case` runner |
| `tests/compare_nasm/` | 差分门禁 | `ctest -R nasm_diff`、`iced_check` | 是 | NASM/iced-x86 逐例对拍；缺工具时 SKIP 77 |
| `tests/lexer_diff/` | 词法差分 | `ctest -R lexer_dfa_diff` | 是 | C 实现与 JS DFA 解释器逐见证比对 |
| `tests/fuzz/` | fuzz | `ctest -R fuzz_short`、`fuzz_smoke` | 是 | 短跑门禁；长跑与语料生长手动 |
| `tests/ubsan/` | sanitizer | 手动 | 否 | UBSan 探针与报告 |
| `tests/manual/` | 手动检查 | 手动 | 否 | ELF64 跨平台检查 |
| `tests/corpus/` | 测试数据 | — | 否 | libjpeg-turbo SIMD 输入语料（只读） |
| `tests/report/` | 报告模板 | `test-report` 目标 | 否 | 模板入库；生成的 `index.html` 与 `cases/` 不入库 |
| `tests/test-cases.cmake` | 用例登记 | 手工维护 | 是 | 手工用例注册，`test_docs_sync` 校验覆盖 |
| `tests/check_docs.py`、`check_insn_tables.py`、`check_lexer_dfa.py`、`check_doc_cpu_names.py` | 门禁脚本 | `ctest -R check_docs`、`insn_tables_gen`、`lexer_dfa_gen`、`doc_cpu_names` | 是 | 文档框架、指令表、DFA 与 CPU 名称一致性 |
| `tests/doc_version.py` | 门禁脚本 | `--check` / `--bump <文件>` | 否 | 文档版本提交锁；由 pre-commit 调用 |
| `tests/gen_test_docs.py` | 生成器 | `--check` | 是 | 生成 [`test-cases.md`](test-cases.md)；`test_docs_sync` 校验 |
| `tests/gen_diag_codes.py` | 生成器 | `--check` | 是 | 生成 [`diagnostics.md`](diagnostics.md)；`diag_codes_check` 校验 |
| `tests/gen_test_report.py` | 报告工具 | `cmake --build ... --target test-report` | 否 | 运行 CTest 并生成 HTML 报告 |
| `tests/unit_tests.py`、`unit_tests_dbg.py`、`unit_tests_disasm.py` | 黑盒测试 | `ctest -R unit_python`、`unit_dbg`、`unit_disasm` | 是 | CLI、`tatum-dbg` 与反汇编出口的断言式测试 |
| [`test-cases.md`](./test-cases.md) | 生成物 | `gen_test_docs.py --check` | 是 | 用例索引；不得手改 |
| [`diagnostics.md`](./diagnostics.md) | 生成物 | `gen_diag_codes.py --check` | 是 | 诊断码表；不得手改 |

### 1.7 生成器、数据源与开发工具

| 路径 | 类型 | 入口 / 输入→输出 | 检查 / 说明 |
| --- | --- | --- | --- |
| `tools/*.dat` | 数据源 | `insns.dat`、`cpus.dat`、`regs.dat`、`xref_access.dat` | 生成器读取；`check_insn_tables` 校验 |
| `tools/lexer-dfa.json` | 数据源 | 词法 DFA 定义 | `gen_lexer_dfa.py` 读取 |
| `tools/gen_insn_tables.py` | 生成器 | `insns.dat` → `src/lang_insn_tables.h` | `tests/check_insn_tables.py` |
| `tools/gen_cpu_tables.py` | 生成器 | `cpus.dat` → `src/lang_cpu_tables.h` | `tests/check_insn_tables.py` |
| `tools/gen_lexer_dfa.py` | 生成器 | `lexer-dfa.json` → `docs/web/js/lexer-dfa.js`、`tests/lexer_diff/corpus.json`、`docs/img/lexer-dfa.svg`、[`syntax-v0.1.md`](syntax-v0.1.md) §2.5 | `tests/check_lexer_dfa.py` |
| `tools/gen_nasm_unimplemented.py` | 生成器 | NASM `x86/insns.dat` + `insns.dat` → `tools/nasm_unimplemented.dat`、`src/lang_asm_reserved.h` | `--check` 自检 + CTest `nasm_unimplemented_gen`（缺 NASM 源 SKIP 77）；§1.6 不重复登记，此处是唯一入口 |
| `tools/nasm_unimplemented.dat` | 数据源（生成物） | NASM 认识而 tatum 指令表没有的助记符，一行一个 | 由 `gen_nasm_unimplemented.py` 生成，不得手改 |
| `src/lang_asm_reserved.h` | 生成物 | 保留表的 C 名字数组（排序、大小写不敏感二分查找） | `gen_nasm_unimplemented.py --check`；不得手改 |
| `tools/gen_nasm_use_pkgs.py` | 生成器 | NASM `macros/*.mac` → `src/nasm_use_pkgs.h` | 重新生成后比对；暂无专用 `--check` |
| `tools/build.sh` | 构建 | 统一构建入口 | 手动 |
| `tools/docs/check_doc_links.py` | 文档工具 | 检查相对链接与站点链接 | 手动 |
| `tools/docs/render_web_diagrams.py` | 文档工具 | 渲染内联图 | 手动 |
| `tools/diag/list_extensions.py` | 检视 | 列出指令扩展 | 手动 |
| `tools/diag/` | 诊断 | 开发期诊断脚本 | 手动 |
| `tools/bench/` | 基准 | 汇编、反汇编、内存与预处理基准 | 手动，不入 CTest |
| `tools/um/` | 手册校验 | 用户手册示例检查 | 手动 |
| [`reference/tatum-dbg.md`](./reference/tatum-dbg.md) | 工具手册 | `tatum-dbg` 启动选项、命令表、回显与回滚、转储、退出码、已知限制（决策见 ADR-0052） | Draft |

> 取证类工具 `tools/probes/`、`tools/e2e/`、`tools/bios-port/` 归入 §1.5，不在这里重复登记。

### 1.8 协作运行时

| 路径 | 用途 | 生命周期 / 权威性 |
| --- | --- | --- |
| [`.ai/README.md`](../.ai/README.md) | 任务卡、交接记录与 Bug 台账的存放规则 | 长期；规则 |
| `.ai/task-cards/` | 每张任务卡（实现前授权，完成后归档） | 每任务；**是（授权范围）** |
| `.ai/sessions/` | 会话交接记录（每轮结束写入） | 每轮；**是（每轮事实）** |
| [`.ai/bug-log.md`](../.ai/bug-log.md) | Bug 台账：现象 / 根因 / 修复 / 验证 / 教训（本仓代码） | append-only；**是（缺陷记录）** |
| [`.ai/handoff-practices.md`](../.ai/handoff-practices.md) | 跨 AI 接手要点：实操陷阱的「症状 → 判据 → 权威出处」索引，每轮交接同步 | 长期；**否（派生索引，权威在各条出处）** |
| `.github/ISSUE_TEMPLATE/` | Issue Forms：Bug 与文档问题模板；`config.yml` 关闭空白 Issue 并导流 Discussions/安全渠道 | 长期；与 [`community.md`](community.md) 一致 |
| `.githooks/pre-commit` | 提交前跑 `check_docs`、`gen_test_docs --check`、`doc_version --check` | 本地钩子；`git config core.hooksPath .githooks` 启用 |

### 1.9 文件归属速查

| 你要加的东西 | 放哪里 |
| --- | --- |
| 契约、规范、设计 | `docs/` §1.1（基线）或 §1.2 |
| 决策理由 | `docs/adr/`，并更新 [`adr/README.md`](adr/README.md) |
| 计划、流程 | `docs/plan/`、`docs/process/` |
| 与外部实现的对比报告 | `docs/comparison/`；取证脚本放 `tools/probes/` |
| 外部工具自身的缺陷 | `docs/external-tools/<tool>-bugs.md`（ADR-0203） |
| 可重复的回归用例 | `tests/`，注册 CTest 并更新 `test-cases.cmake` |
| 生成器、数据源、手动工具 | `tools/` |
| 每轮协作事实 | `.ai/` |

## 2. 阅读顺序

| 你是 | 按顺序读 |
| --- | --- |
| **AI 新会话（任何任务）** | [`AGENTS.md`](../AGENTS.md) → [`development-status.md`](./development-status.md) **全文** → `.ai/sessions/INDEX.md` 与最新一份 → [`context-map.md`](./context-map.md) 定位 → 任务相关章节（[`process/ai-workflow.md`](process/ai-workflow.md) §3） |
| 新贡献者（首次参与） | [`roles.md`](./roles.md) → [`guide-onboarding.md`](./guide-onboarding.md) → 本文件 → [`development-status.md`](./development-status.md) → 第一张任务卡 |
| 新加入的开发者 | [`roles.md`](./roles.md) → [`guide-onboarding.md`](./guide-onboarding.md) → 本文件 → [`charter.md`](./charter.md) → [`glossary.md`](./glossary.md) → [`requirements.md`](./requirements.md) → [`high-level-design.md`](./high-level-design.md) → [`process/ai-workflow.md`](process/ai-workflow.md) |
| 测试人员 | [`roles.md`](./roles.md) → [`testing.md`](./testing.md) → [`test-cases.md`](./test-cases.md) → [`requirements.md`](./requirements.md) → [`traceability.md`](./traceability.md) → 涉及指令时读 [`guide-add-instruction.md`](./guide-add-instruction.md) |
| 架构设计师 | [`roles.md`](./roles.md) → [`charter.md`](./charter.md) → [`high-level-design.md`](./high-level-design.md) → 06 组设计文档 → [`adr/README.md`](./adr/README.md) → [`traceability.md`](./traceability.md) |
| 评审 / 审计 | [`AGENTS.md`](../AGENTS.md) §8（红线）→ 本文件 §1 → [`roles.md`](./roles.md) → [`traceability.md`](./traceability.md) → [`development-log.md`](./development-log.md) 对应批次 → [`adr/README.md`](./adr/README.md) |
| 安全评审 | [`roles.md`](./roles.md) → [`security-privacy.md`](./security-privacy.md) §2 → §8 → [`operations.md`](./operations.md) → [`testing.md`](./testing.md) |
| 文档维护者 | [`roles.md`](./roles.md) → 本文件 → [`glossary.md`](./glossary.md) → [`process/document-versioning.md`](process/document-versioning.md) → `tests/check_docs.py` |
| 发布 / 维护 | [`roles.md`](./roles.md) → [`process/branching-strategy.md`](process/branching-strategy.md) → [`process/document-versioning.md`](process/document-versioning.md) → [`operations.md`](./operations.md) |
| 新增指令 / 编码批次 | [`AGENTS.md`](../AGENTS.md) §2–§3 → [`design-insn-tables.md`](./design-insn-tables.md) §2 → [`guide-add-instruction.md`](./guide-add-instruction.md) → [`syntax-v0.1.md`](./syntax-v0.1.md) §9 |
| 语言与宏行为 | [`language-specification.md`](./language-specification.md) → [`syntax-v0.1.md`](./syntax-v0.1.md) → [`macro-system.md`](./macro-system.md) → [`keywords.md`](./keywords.md) |

## 3. 文档状态

| 状态 | 含义 |
| --- | --- |
| `Draft` | 内容已成型，待确认；不具最终约束力，**不得**标 `source_of_truth: true` |
| `Accepted` | 当前有效，具有约束力；实质修改须按 [`process/change-control.md`](process/change-control.md) 处理 |
| `Archived` | 已冻结的取证快照（如 `comparison/` 报告）；保留作历史、不随实现改写、不具当前约束力；结论落地靠新 ADR/TC 承接 |
| `Deprecated` | 不再适用，保留作历史，须在正文顶部指向替代者 |

ADR 另有 `Proposed` / `Superseded` / `Rejected`，见 [`adr/README.md`](adr/README.md) §2；ADR 不使用 `Archived`（它有 `Superseded`/`Deprecated`）。

**回溯说明**：本文件与 `process/`、`adr/` 中标注 `Accepted` 的文档，是 2026-11-15 按既有实现与既有规范回溯整理的结果，不是新决策；其内容均可在 [`AGENTS.md`](../AGENTS.md)、[`development-log.md`](development-log.md) 或设计文档中找到出处。

**2026-11-18 改名说明**：基线文档改为 `01`–`09` 编号命名，全仓引用已同步更新。历史记录（[`development-log.md`](development-log.md) 旧条目与 `.ai/sessions/` 旧交接）中的旧文件名保留原样，只作历史事实，不再指向现存文件。

## 4. Frontmatter 约定

[`AGENTS.md`](../AGENTS.md) 与 `docs/**/*.md`（除 `superpowers/`）必须带：

```yaml
---
title: ...
doc_id: ...        # 全局唯一；ADR 用 adr_id
version: 0.1       # 次版本 +0.1
status: Draft | Accepted | Archived | Deprecated
owner: funnyddq
last_reviewed: YYYY-MM-DD
source_of_truth: true | false
---
```

规则：

1. `doc_id` 全局唯一，ADR 用 `adr_id: ADR-0001` 且与文件名一致。
2. 修改 `Accepted` 文档的实质内容时**同时**更新 `version`（+0.1）与 `last_reviewed`。
3. 生成物（[`test-cases.md`](test-cases.md)）的 frontmatter 由生成器输出，**不得手改**；改头部格式须改 `tests/gen_test_docs.py`。
4. 模板文件（[`adr/0000-template.md`](adr/0000-template.md)）的占位 `doc_id` 跳过唯一性检查。
5. 编号只用于基线文档；新增的增补文档不占编号，直接在 §1.2 登记。
6. `source_of_truth: true` 的判定口径：该问题是**全仓唯一可裁决的出处**，且状态为 `Accepted` 或 `Deprecated`。`Draft` / `Archived` 一律标 `false`，转 `Accepted` 时再升 `true`。`tests/check_docs.py` 强制检查此约束。

## 5. 维护规则

1. 新增文档：在本文件 §1 登记一行，补齐 frontmatter；基线编号不复用，增补文档不编号。
2. 新增 ADR：更新 [`adr/README.md`](adr/README.md) 索引，编号四位递增、永不复用。
3. 废弃文档：标 `Deprecated` 并指向替代者，**不删除**。
4. 运行数字（用例数、形式数、检查项数）只在 [`development-status.md`](development-status.md) 维护，且必须由命令实测（[`AGENTS.md`](../AGENTS.md) §6）。
5. 文档地图只在本文件维护；其他文档不重复列表，改为链接本文件。
6. 每次改动后按 [`testing.md`](testing.md) §1.1 的验证矩阵执行：纯文档改动跑 `python tests/check_docs.py` 与相关文档检查，不重跑构建。
7. 提交前由 `.githooks/pre-commit` 自动跑文档门禁；钩子是本地配置，克隆仓库后执行一次 `git config core.hooksPath .githooks` 启用。规则细节见 [`process/document-versioning.md`](process/document-versioning.md)。
8. 中文写作不按列宽折行：新写或改写的中文段落一段一行；确需换行时只在标点后，禁止在句子中间断行（Markdown 会把单个换行渲染成空格）。
