---
title: Tatum 文档索引
doc_id: INDEX
version: 0.33
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: true
---

# 文档索引

> **本文件是文档地图，不是内容权威。** 每类事实的唯一出处见下表「单一事实
> 源」列与 [`01-charter.md`](./01-charter.md) §6。文档之间冲突时按
> `AGENTS.md` §1 的优先级处理：先停下来说明冲突的两个出处，不要自行
> 「顺手统一」。

文档框架与 lucia 保持一致：基线文档用 `00`–`09` 编号（编号即角色，改名不
改号），其余按用途分入 `adr/`、`plan/`、`process/`、`reference/`；不属于
任何契约的分析类报告（架构对比、编码兼容性说明）进 `comparison/` 与
`compatibility/`，一律 `source_of_truth: false`，冲突时以被它引用的基线
文档为准。本项目特有的文档单独成节登记，不占编号。

## 1. 文档地图

读者/贡献者角色缩写：**OWNER** = 项目负责人；**A** = AI Agent；
**ARCH** = 架构设计师；**D** = 开发者；**T** = 测试人员；**REV** =
评审者；**SEC** = 安全评审者；**DOC** = 文档维护者；**REL** = 发布 /
维护负责人；**CONTRIB** = 新贡献者。职责、决策权与阅读路径见
[`roles.md`](./roles.md)；外部用户角色见 [`03-requirements.md`](./03-requirements.md) §3。

### 1.1 基线编号（00–09）

| 编号 | 文件 | 内容 | 状态 | 单一事实源 |
| --- | --- | --- | --- | --- |
| — | [`../AGENTS.md`](../AGENTS.md) | AI 协作契约：优先级、每次任务前必做、红线、权限与分级速查 | Accepted | 否（摘要，细则在 `process/`） |
| 00 | 本文件 | 文档地图、阅读顺序、状态定义、frontmatter 约定、维护规则 | Accepted | **是（地图）** |
| 01 | [`01-charter.md`](./01-charter.md) | 愿景、做什么、Non-goals、原则、不变量 INV-01～08、成功指标、安全边界摘要 | Accepted | **是（范围与不变量）** |
| 02 | [`02-glossary.md`](./02-glossary.md) | 术语唯一定义与禁止用法 | Accepted | **是（术语）** |
| 03 | [`03-requirements.md`](./03-requirements.md) | 66 条 FR + 6 条 NFR、编号与粒度规则、状态定义 | Accepted | **是（需求编号）** |
| 04 | [`04-tech-selection.md`](./04-tech-selection.md) | 构建与语言选型、工具脚本、外部核对工具、依赖清单、暂不引入 | Accepted | **是（选型结论）** |
| 05 | [`05-high-level-design.md`](./05-high-level-design.md) | 模块划分、记号模型、展开引擎、存储、公共 API 与诊断 | Accepted | **是（架构）** |
| 06 | [`language-spec.md`](./language-spec.md)、[`syntax-v0.1.md`](./syntax-v0.1.md)、[`keywords.md`](./keywords.md)、[`macro-system.md`](./macro-system.md)、[`design-insn-tables.md`](./design-insn-tables.md)、[`design-object-files.md`](./design-object-files.md)、[`design-assembler-passes.md`](./design-assembler-passes.md)、[`design-text-pool.md`](./design-text-pool.md)、[`design-disassembler.md`](./design-disassembler.md) | 低层设计：翻译单元与输出契约、语言行为、关键字、宏语义、指令表、目标文件、趟结构与松弛复用、文本所有权、反汇编（按主题拆分，不合并为单文件） | Accepted | **是（各主题契约）** |
| 07 | [`07-traceability.md`](./07-traceability.md) | FR/NFR → 设计 → ADR → 实现 → 测试全链路矩阵；覆盖缺口 | Accepted | **是（需求覆盖）** |
| 08 | [`08-security-privacy.md`](./08-security-privacy.md) | 信任边界、威胁模型 T-01～T-10、资源上限、文件系统边界、安全缺口 | Accepted | **是（安全与隐私）** |
| 09 | [`09-operations.md`](./09-operations.md) | 环境要求、构建命令、本机限制、发布与回滚、备份风险 | Accepted | **是（构建与运维）** |

**06 为什么是七份文件**：lucia 的 LLD 面对的是模块数有限的 TypeScript 单体，
一份文件放得下；Tatum 的低层契约分为语言行为、宏语义、指令表、目标文件
四类互不重叠的事实，合成一份会到 5000 行以上，且每次改动都冲突。因此 `06`
是**角色编号**，由七份主题文档共同承担；索引在此登记，不另造空的 `06-*.md`
目录页。

### 1.2 增补文档（本项目特有，lucia 无对应物）

| 文件 | 内容 | 状态 | 单一事实源 |
| --- | --- | --- | --- |
| [`development-status.md`](./development-status.md) | 当前状态快照：阶段、最近完成、下一步、未完成事项、关键数字 | Accepted | **是（当前状态）** |
| [`development-log.md`](./development-log.md) | 完整开发编年（append-only，含每批提交、验证结果与遗留） | Accepted | **是（历史事实）** |
| [`testing.md`](./testing.md) | 测试策略、目录组织、验证矩阵、外部核对工具与报告格式 | Accepted | **是（测试策略）** |
| [`roles.md`](./roles.md) | 项目内部读者/贡献者角色：职责、决策权、阅读路径与角色代号 | Accepted | **是（角色与职责）** |
| [`test-cases.md`](./test-cases.md) | 测试用例索引（**生成物**） | Accepted | 否（**生成物**） |
| [`diagnostics.md`](./diagnostics.md) | 诊断错误码表：码空间、分级契约、覆盖率与逐码含义（**生成物**） | Accepted | 否（**生成物**） |
| [`guide-onboarding.md`](./guide-onboarding.md) | 新人上手：项目速览、角色路线、L0/L1 练习与禁区 | Accepted | 否（指南） |
| [`guide-add-instruction.md`](./guide-add-instruction.md) | 新增指令的流程、检查清单与陷阱库（1–50） | Accepted | 否（指南） |
| [`guide-user-manual.md`](./guide-user-manual.md) | 用户手册：命令行、宏与元语句、伪指令、操作数与寻址、输出与限制，逐条带可复现示例 | Draft | 否（手册） |
| [`c-coding-style.md`](./c-coding-style.md) | C 代码风格、命名、内存与函数设计约定 | Accepted | **是（代码风格）** |
| [`design-execution-engine.md`](./design-execution-engine.md) | 离线执行引擎设计：16/32/64 寄存器模型、64 KiB 扁平内存、整数白名单、标志语义、单步与 `R`/`T`/`G` 命令契约、DB012/DB013 口径（ADR-0112 授权，TC-159/160 实施）；§8.1 增补 `E`/`P`/`F` 与 `D` 数据源统一（ADR-0113 / TC-161）；§8.2 增补 `C` 条件断点与 `M` 只写观察点（ADR-0114 / TC-162） | Draft | **是（执行引擎契约）** |
| [`development-plan.md`](./development-plan.md) | **已废弃**：拆分指引与章节对照（内容已移入 `plan/`） | Deprecated | 否（指引） |
| [`superpowers/plans/*.md`](./superpowers/) | 独立计划的步骤、实施记录与 deferred minors | — | 否（独立计划） |

### 1.3 决策、计划与流程

| 编号 | 文件 | 内容 | 状态 | 单一事实源 |
| --- | --- | --- | --- | --- |
| ADR | [`adr/README.md`](./adr/README.md) | ADR 规则、状态机、索引 | Accepted | 否（索引） |
| ADR | [`adr/0000-template.md`](./adr/0000-template.md) | ADR 模板 | Proposed | 否 |
| ADR | `adr/0001` ～ `adr/0007` | 指令表三层、首个匹配顺序、生成物、宏实参分解、纯文档验证、双前端单二进制、契约瘦身 | Accepted | **是（决策理由）** |
| 计划 | [`plan/roadmap.md`](./plan/roadmap.md) | 阶段、任务组、范围边界、执行顺序、验收标准、后续展望 | Accepted | **是（计划）** |
| 计划 | [`plan/risks.md`](./plan/risks.md) | 风险登记（RISK-01～09）、缓解措施、复审规则 | Accepted | **是（风险）** |
| 流程 | [`process/ai-workflow.md`](./process/ai-workflow.md) | 任务生命周期、上下文加载矩阵、任务卡与交接衔接 | Accepted | **是（流程）** |
| 流程 | [`process/task-card.md`](./process/task-card.md) | 任务卡模板与授权边界规则 | Accepted | 否（模板） |
| 流程 | [`process/definition-of-ready.md`](./process/definition-of-ready.md) | 开工前的六项就绪条件与「假就绪」形态 | Accepted | **是（就绪判据）** |
| 流程 | [`process/definition-of-done.md`](./process/definition-of-done.md) | 任务/批次/阶段三层完成清单与六种假完成 | Accepted | **是（完成判据）** |
| 流程 | [`process/tdd-policy.md`](./process/tdd-policy.md) | 红阶段形态、适用与豁免、门禁自检要求 | Accepted | **是（测试先行）** |
| 流程 | [`process/document-versioning.md`](./process/document-versioning.md) | 文档版本语义、升版规则、提交锁 | Accepted | **是（版本规则）** |
| 流程 | [`process/notification-protocol.md`](./process/notification-protocol.md) | 三档通知、提问与汇报格式、静默区间 | Accepted | **是（交互协议）** |
| 流程 | [`process/session-handoff.md`](./process/session-handoff.md) | 会话交接协议、开场流程、保留策略 | Accepted | **是（交接）** |
| 流程 | [`process/change-control.md`](./process/change-control.md) | 变更分级 L0–L3、ADR 触发条件、同步顺序 | Accepted | **是（分级）** |
| 流程 | [`process/branching-strategy.md`](./process/branching-strategy.md) | 分支模型、提交粒度、推送授权、回滚 | Accepted | **是（分支）** |
| 参考 | [`reference/sources.md`](./reference/sources.md) | 外部依据登记（SDM、NASM、iced-x86…）、关键结论摘录、否决记录 | Accepted | 否（索引） |
| 参考 | [`reference/tatum-dbg.md`](./reference/tatum-dbg.md) | 交互式汇编前端 `tatum-dbg` 的命令参考：启动选项、命令表、汇编模式的回显与回滚规则、转储与落盘、退出码、已知限制（决策见 ADR-0052） | Draft | 否（手册） |
| 索引 | [`comparison/README.md`](./comparison/README.md) | **对比报告归档索引**：六份报告的结论一句话、落盘时点、失效条件、取证环境，以及每条结论的承接处（ADR / 任务卡 / 测试）与转正后的探针脚本位置 | Draft | 否（索引） |
| 对比 | [`comparison/nasm-comparison.md`](./comparison/nasm-comparison.md) | 与 NASM 的架构对比报告（非权威，数字以 `development-status.md` 为准） | Draft | 否（报告） |
| 兼容 | [`compatibility/x86-shift-count-one-encoding.md`](./compatibility/x86-shift-count-one-encoding.md) | 移位/循环移位「计数为 1」的编码说明与 `D0`/`D1` 建议（非权威，落地结论见 ADR-0010、ADR-0012） | Draft | 否（报告） |
| 报告 | [`comparison/bios-5150-port-report.md`](./comparison/bios-5150-port-report.md) | IBM 5150 BIOS 移植的完整验证：8KB ROM 语义等价、530 组编码差异归因、33 字节布局漂移拆解、三条缺陷的成因（非权威，回归数字以 `development-status.md` 为准） | Draft | 否（报告） |
| 报告 | [`comparison/nasm-gap-analysis-2026-11.md`](./comparison/nasm-gap-analysis-2026-11.md) | 与 NASM 的**差距与改进落地**报告：功能/编码长度/架构/性能四面的实测清单，逐项标注已修（TC-032～TC-035、ADR-0031～0034）与未修，含 NASM 自身缺陷的判责记录（非权威） | Draft | 否（报告） |
| 报告 | [`comparison/libjpeg-turbo-corpus-2026-11.md`](./comparison/libjpeg-turbo-corpus-2026-11.md) | **真实语料验收**：libjpeg-turbo SIMD 汇编 91 文件 / 36,881 行（32 位 i386 + 64 位 x86_64），Tatum 预处理 + NASM 汇编的端到端对拍（原样 0/71，去 `.nolist` 后 71/71 字节相同），含指令混合探针与 `vmovq` 实机判定（非权威） | Draft | 否（报告） |
| 报告 | [`comparison/masm-matching-model-2026-11.md`](./comparison/masm-matching-model-2026-11.md) | **MASM 匹配模型考察**（VS 2026 / ml64 14.51，无公开源码，走诊断串表 + 行为探针 + 三方对拍）：MASM 既不评分也不报歧义，宽度定不下来就 `A2023` 拒收；三家对裸内存三种答案（`inc [rax]` NASM 发 `FE 00`、MASM/Tatum 报错）；`8C`/`8E` 的等价编码三家各异，跨家字节对拍必须按家分开（非权威，落地结论待 ADR） | Draft | 否（报告） |
| 报告 | [`comparison/nasm-matching-model-2026-11.md`](./comparison/nasm-matching-model-2026-11.md) | **NASM 匹配模型调研**：`MOK_FUZZY*` 评分是死枚举（2024-08 删掉了能用的尺寸推断回退、留下的刻度从未赋值）、实际是首匹配、真正的强项是尺寸约束求交 + 唯一性判定；给出「匹配 / 选择 / 编码」三层职责与 `prio` 声明的判据（非权威，落地结论待 ADR） | Draft | 否（报告） |
| 报告 | [`comparison/nasm-macro-gap-2026-11.md`](./comparison/nasm-macro-gap-2026-11.md) | **宏与预处理器差距**：按 NASM 手册第 5/6/7 章建 130 条探针（`same` 38、静默 `bytes_diff` 18、`gap` 73），缺口收敛为预处理器函数 25 / 单行宏机制 16 / 标准宏与宏包 22 / 多行宏参数 8 四块，并指出 `struc NAME, base` 是 TC-109 的实质缺陷、`%substr` 缺省长度与 `%?`/`%??` 是静默错字节（非权威，落地计划见 `plan/roadmap.md` §12 P16） | Draft | 否（报告） |
| 报告 | [`comparison/nasm-architecture-analysis.md`](./comparison/nasm-architecture-analysis.md) | **NASM 3.02 源码架构分析**：预处理—解析—多遍编码—后端输出的流水线分层、数据表驱动的编码、格式后端的函数表隔离，逐节标注可借鉴处与历史包袱（非权威，用于设计对照） | Draft | 否（报告） |
| 报告 | [`comparison/nasm-syntax-linebreak-evidence-2026-11.md`](./comparison/nasm-syntax-linebreak-evidence-2026-11.md) | **换行处理与 NASM 兼容剩余缺口取证**：续行的预处理层/lang 词法层分工与三路逐字节实测、`--syntax=nasm` 两条 gap 与有意偏离清单、手册 §3.3 括号跨行例子在默认 `asm` 前端报 `PA002` 的分层不一致（非权威，回归数字以 `development-status.md` 为准） | Draft | 否（报告） |
| 报告 | [`comparison/instruction-coverage-probe-2026-11.md`](./comparison/instruction-coverage-probe-2026-11.md) | **16/32/64 覆盖与执行能力探针**：现行三判据全绿（CTest 283/283、语法/宏矩阵 117/186、语料 71/71、往返 1622 项）、无已知位宽缺口；`tatum-dbg` 加单步/寄存器撞 Non-goal + ADR-0052 D4 + P17 边界，代码无 CPU 状态可复用（非权威） | Draft | 否（报告） |
| 报告 | [`comparison/nasm-insn-coverage-audit-2026-11.md`](./comparison/nasm-insn-coverage-audit-2026-11.md) | **NASM 3.02 指令覆盖审计**：以手册 Appendix F 为候选全集、固定模板黑盒双汇编，给出「NASM 接受而 tatum 拒绝」的候选清单与三类计数；字面差集含别名/手写族假阳性，不作为缺口判据（ADR-0115 / TC-163，非权威） | Draft | 否（报告） |

**对比测试报告的登记规则**：今后所有「与 NASM（或其它实现）的对比、对拍、
差距分析」类文档一律登记在本表并落进 `comparison/`，`source_of_truth: false`，
结论需要落地时按 ADR-0008 先开 TC 卡。临时目录里的分析稿在结论形成后**要么
转正到本节、要么删除**，不允许长期挂着一份半权威的副本——数字会随即过期，
两份不同步比没有更糟。

### 1.4 协作运行时与工具

| 文件 | 内容 | 生成 / 检查 |
| --- | --- | --- |
| [`../.ai/README.md`](../.ai/README.md) | 任务卡、交接记录与 Bug 台账的存放规则 | — |
| `../.ai/task-cards/` | 每张任务卡（实现前授权，完成后归档）；**是（授权范围）** | — |
| `../.ai/sessions/` | 会话交接记录（每轮结束写入）；**是（每轮事实）** | — |
| [`../.ai/bug-log.md`](../.ai/bug-log.md) | Bug 台账：现象 / 根因 / 修复 / 验证 / 教训；**是（缺陷记录）** | — |
| [`test-cases.md`](./test-cases.md) | 用例索引 | `tests/gen_test_docs.py` / `--check` |
| [`diagnostics.md`](./diagnostics.md) | 诊断码表 | `tests/gen_diag_codes.py` / `--check` |
| `../src/lang_insn_tables.h`、`../src/lang_cpu_tables.h` | 指令与 CPU 表 | `tools/gen_insn_tables.py`、`tools/gen_cpu_tables.py` / `tests/check_insn_tables.py` |
| `../docs/web/js/lexer-dfa.js`、`../tests/lexer_diff/corpus.json`、`../docs/img/lexer-dfa.svg`、`syntax-v0.1.md` §2.5 AUTOGEN | 词法 DFA | `tools/gen_lexer_dfa.py` / `tests/check_lexer_dfa.py` |
| `../tests/test-cases.cmake` | CTest 用例登记（手工维护） | `tests/gen_test_docs.py --check` |
| `../tests/check_docs.py` | 文档框架一致性（frontmatter / doc_id / 链接 / ADR 编号 / ID 引用 / 索引覆盖） | `--selftest` 注入错误自检 |
| `../tests/doc_version.py` | 文档版本提交锁：正文改动必须升版 | `--check` / `--bump <文件>` |
| `../tools/*.dat` | 指令、CPU、寄存器数据源 | 生成器读取；`check_insn_tables` 校验 |
| `../.githooks/pre-commit` | 提交前跑 check_docs + gen_test_docs --check + doc_version --check | `git config core.hooksPath .githooks` 启用 |

## 2. 阅读顺序

| 你是 | 按顺序读 |
| --- | --- |
| **AI 新会话（任何任务）** | `AGENTS.md` → 本文件 → [`development-status.md`](./development-status.md) → `.ai/sessions/` 最新一份 → `process/ai-workflow.md` §3 上下文加载矩阵 → 任务相关文档 |
| 新贡献者（首次参与） | [`roles.md`](./roles.md) → [`guide-onboarding.md`](./guide-onboarding.md) → 本文件 → [`development-status.md`](./development-status.md) → 第一张任务卡 |
| 新加入的开发者 | [`roles.md`](./roles.md) → [`guide-onboarding.md`](./guide-onboarding.md) → 本文件 → [`01-charter.md`](./01-charter.md) → [`02-glossary.md`](./02-glossary.md) → [`03-requirements.md`](./03-requirements.md) → [`05-high-level-design.md`](./05-high-level-design.md) → `process/ai-workflow.md` |
| 测试人员 | [`roles.md`](./roles.md) → [`testing.md`](./testing.md) → [`test-cases.md`](./test-cases.md) → [`03-requirements.md`](./03-requirements.md) → [`07-traceability.md`](./07-traceability.md) → 涉及指令时读 [`guide-add-instruction.md`](./guide-add-instruction.md) |
| 架构设计师 | [`roles.md`](./roles.md) → [`01-charter.md`](./01-charter.md) → [`05-high-level-design.md`](./05-high-level-design.md) → 06 组设计文档 → [`adr/README.md`](./adr/README.md) → [`07-traceability.md`](./07-traceability.md) |
| 评审 / 审计 | `AGENTS.md` §8（红线）→ 本文件 §1 → [`roles.md`](./roles.md) → [`07-traceability.md`](./07-traceability.md) → [`development-log.md`](./development-log.md) 对应批次 → [`adr/README.md`](./adr/README.md) |
| 安全评审 | [`roles.md`](./roles.md) → [`08-security-privacy.md`](./08-security-privacy.md) §2 → §8 → [`09-operations.md`](./09-operations.md) → [`testing.md`](./testing.md) |
| 文档维护者 | [`roles.md`](./roles.md) → 本文件 → [`02-glossary.md`](./02-glossary.md) → `process/document-versioning.md` → `tests/check_docs.py` |
| 发布 / 维护 | [`roles.md`](./roles.md) → `process/branching-strategy.md` → `process/document-versioning.md` → [`09-operations.md`](./09-operations.md) |
| 新增指令 / 编码批次 | `AGENTS.md` §2–§3 → [`design-insn-tables.md`](./design-insn-tables.md) §2 → [`guide-add-instruction.md`](./guide-add-instruction.md) → [`syntax-v0.1.md`](./syntax-v0.1.md) §9 |
| 语言与宏行为 | [`language-spec.md`](./language-spec.md) → [`syntax-v0.1.md`](./syntax-v0.1.md) → [`macro-system.md`](./macro-system.md) → [`keywords.md`](./keywords.md) |

## 3. 文档状态

| 状态 | 含义 |
| --- | --- |
| `Draft` | 内容已成型，待确认；不具最终约束力 |
| `Accepted` | 当前有效，具有约束力；实质修改须按 `process/change-control.md` 处理 |
| `Deprecated` | 不再适用，保留作历史，须在正文顶部指向替代者 |

ADR 另有 `Proposed` / `Superseded` / `Rejected`，见 `adr/README.md` §2。

**回溯说明**：本文件与 `process/`、`adr/` 中标注 `Accepted` 的文档，是
2026-11-15 按既有实现与既有规范回溯整理的结果，不是新决策；其内容均可在
`AGENTS.md`、`development-log.md` 或设计文档中找到出处。

**2026-11-18 改名说明**：基线文档按 lucia 框架改为 `01`–`09` 编号命名，全仓
引用已同步更新。历史记录（`development-log.md` 旧条目与 `.ai/sessions/` 旧
交接）中的旧文件名保留原样，只作历史事实，不再指向现存文件。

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
5. 编号只用于基线文档；新增的增补文档不占编号，直接在 §1.2 登记。

## 5. 维护规则

1. 新增文档：在本文件 §1 登记一行，补齐 frontmatter；基线编号不复用，
   增补文档不编号。
2. 新增 ADR：更新 `adr/README.md` 索引，编号四位递增、永不复用。
3. 废弃文档：标 `Deprecated` 并指向替代者，**不删除**。
4. 运行数字（用例数、形式数、检查项数）只在 `development-status.md`
   维护，且必须由命令实测（`AGENTS.md` §6）。
5. 文档地图只在本文件维护；其他文档不重复列表，改为链接本文件。
6. 每次改动后按 `testing.md` §1.1 的验证矩阵执行：纯文档改动跑
   `python tests/check_docs.py` 与相关文档检查，不重跑构建。
7. 提交前由 `.githooks/pre-commit` 自动跑文档门禁；钩子是本地配置，
   克隆仓库后执行一次 `git config core.hooksPath .githooks` 启用。规则
   细节见 `process/document-versioning.md`。
