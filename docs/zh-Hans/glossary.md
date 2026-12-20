---
title: 术语表
doc_id: GLOSSARY
version: 0.9
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-20
category: overview
source_of_truth: true
---

# 术语表

> 术语的**唯一定义出处**。同一概念在文档、
> 代码、提交信息里必须用同一个词；同义词只保留一个，
> 其余列为「禁止用法」。新增术语先登记再使用。

## 1. 指令与编码

| 术语 | 定义 | 禁止用法 |
| --- | --- | --- |
| **助记符**（mnemonic） | 指令的名字，如 `vaddps`。不含操作数。 | 「指令名」「操作码」 |
| **指令形式**（insn form / operand form） | 助记符 + 一组合法操作数模式，是编码的最小单位。一个助记符通常对应多个形式。 | 「变体」「版本」 |
| **形式匹配** | 从候选形式中选出与源码操作数相容的那一个，按行序首匹配。 | 「解析指令」 |
| **门控**（gating） | 用 `isa` key / CPU 名称判定某形式在当前 `cpu` 设置下是否可用。 | 「CPU 检查」「过滤」 |
| **isa key** | 指令所属的指令集扩展标识，如 `avx512f`、`avx512vl`。 | 「特性标记」 |
| **cpu 名称** | `cpu` 指令接受的处理器名，如 `skylake`。一组 isa key 的集合。 | 「CPU 型号」 |
| **EVEX / VEX** | 两种 x86 编码前缀格式；前者支持掩码与 512 位，后者用于 AVX/AVX2。 | — |
| **元组类型**（tuple type） | EVEX 指令在内存操作数下的 disp8 压缩规则分类（如 `Full Vector`、`Half Vector`）。 | 「寻址类型」 |
| **广播**（broadcast） | 从内存取一个标量并复制到向量各元素，EVEX 的 `{1toN}` 语法。 | 「展开」 |
| **掩码寄存器**（mask register） | `k0`–`k7`；`{k1}{z}` 形式的写掩码与零化。 | 「条件寄存器」 |
| **尺寸类**（size class） | 操作数宽度的抽象分类（8/16/32/64/128/256/512）。 | 「位宽」 |

## 2. 语言与预处理

| 术语 | 定义 | 禁止用法 |
| --- | --- | --- |
| **预处理语言** | Tatum 的宏与条件处理层，先于指令编码执行。 | 「宏语言」 |
| **翻译单元** | 一次汇编的完整输入（主文件 + 其 `%include` 展开）。 | 「源文件」 |
| **宏实参分解** | 按逗号切分宏调用实参时对方括号与嵌套的跟踪规则（ADR-0004）。 | 「参数解析」 |
| **单行宏 / 多行宏** | `%define` 展开为文本 / `%macro` 展开为语句序列。 | 「简单宏 / 复杂宏」 |
| **上下文栈** | `%push` / `%pop` 维护的宏上下文，含局部标签前缀。 | 「作用域栈」 |
| **记号**（token） | 词法分析输出的最小单元，类型由 DFA 决定。 | 「符号」 |

## 3. 工程与验证

| 术语 | 定义 | 禁止用法 |
| --- | --- | --- |
| **生成物** | 由脚本产出、不得手改的文件，如 `src/lang_insn_tables.h`、`docs/test-cases.md`、`syntax-v0.1.md` §2.5 的 AUTOGEN 区。 | 「自动文件」 |
| **AUTOGEN 区域** | 文档中由生成器替换的区间，两侧有起止标记。 | 「自动段」 |
| **Golden** | 已提交的期望输出快照，用于逐字节/逐行比对。 | 「基准」「快照文件」 |
| **见证**（witness） | 差分测试中用于对比 C 与 JS 实现的输入样本。 | 「样本」「测试数据」 |
| **门禁** | 阻止不一致进入仓库的可执行检查（脚本或 CTest 用例）。 | 「校验」「lint」 |
| **首匹配** | 从上到下选择第一个相容的形式，行序因此具有语义。 | 「优先级匹配」 |
| **受控文档** | 带 frontmatter 的文档集：`AGENTS.md` 与 `docs/**`（除 `superpowers/`）。 | 「规范文档」 |
| **单一事实源** | 某类事实的唯一权威出处，其它文档只能引用不能复述。 | 「主文档」 |
| **变更级别**（change level / `L0`–`L3`） | 按变更对契约与验证的影响划分的四级：`L0` 不改变契约的措辞/格式/补测试；`L1` 不改契约的内部实现与数据行；`L2` 语言可见行为、公共 API/CLI 或生成物契约变化；`L3` `AGENTS.md` 红线、架构不变量、项目定位与文档框架变化。判定与 ADR 要求见 [`process/change-control.md`](./process/change-control.md) §1，判断不清按高一级。 | 「优先级」「风险等级」 |

## 4. 使用规则

1. 写文档时先查本表；表里没有的概念先登记一行再使用。
2. 代码标识符用英文，与表中术语一一对应（如 `insn_form`、`isa_key`）。
3. 发现同一概念出现两个词时，不要统一；按 `AGENTS.md` §10 处理。
4. 术语表本身不收录通用编程概念（如「指针」「结构体」）。

## 5. 协作与流程

本章只给术语索引与禁用词约束；
完整规则、清单与状态机仍只在被指向的流程文档中维护，
术语表不复制第二份。

| 术语 | 定义 | 禁止用法 |
| --- | --- | --- |
| **任务卡**（task card） | 一次实现任务的授权边界：目标、依据、设计方案、白名单、验收；不是待办清单。入口见 [`process/task-card.md`](./process/task-card.md)。 | 「工单」「待办」 |
| **任务组**（task group） | [`plan/roadmap.md`](./plan/roadmap.md) 中的独立会话单元；组内批次按顺序推进，每批次以独立提交结束。 | 「迭代」「里程碑」 |
| **批次**（batch） | 一次提交对应的完整改动；批次级完成判据见 [`process/definition-of-done.md`](./process/definition-of-done.md) §3。 | 「轮次」 |
| **阶段**（phase） | [`plan/roadmap.md`](./plan/roadmap.md) 的 P 编号阶段（如 P8、P17）；阶段收口以 `development-status.md` 重写为准。 | 「版本」 |
| **交接记录**（session handoff） | `.ai/sessions/` 中每轮会话的事实记录：实际改动、决定、偏离、未解决项、下轮必读。入口见 [`process/session-handoff.md`](./process/session-handoff.md)。 | 「日报」「会议记录」 |
| **阶段报告**（phase report） | 按 [`process/notification-protocol.md`](./process/notification-protocol.md) C 档汇总的「仅告知」事项，在阶段边界一次给出，不逐条打断。 | 「周报」 |
| **ADR 状态** | `Proposed` / `Accepted` / `Superseded` / `Deprecated` / `Rejected`；只有 `Accepted` 具约束力。定义见 [`adr/README.md`](./adr/README.md) §2。 | 「审批状态」 |
| **就绪判据**（Definition of Ready，DoR） | 开工前必须满足的六项条件；定义见 [`process/definition-of-ready.md`](./process/definition-of-ready.md) §2。 | 「开工检查」 |
| **完成判据**（Definition of Done，DoD） | 任务/批次/阶段三层完成清单；定义见 [`process/definition-of-done.md`](./process/definition-of-done.md)。 | 「验收清单」 |
| **红阶段 / 绿阶段**（red / green phase） | TDD 的两个阶段：先让新用例按预期失败，再做最小实现让它通过。定义见 [`process/tdd-policy.md`](./process/tdd-policy.md) §3/§5。 | 「测试阶段」 |
| **基线**（baseline） | 当前被接受的构建与测试状态（如双配置 CTest 全绿、用例数），用于判断改动是否引入回归。 | 「标准值」 |
| **对拍**（differential comparison） | 同一输入交给两个实现，逐字节或逐行比较输出；判责口径见 `AGENTS.md` §2.2 与 [`tests/compare_nasm/`](../tests/compare_nasm/)。 | 「对拷」 |
| **探针**（probe） | 为观察某一行为临时构造的最小输入或脚本；结论转正后按 [`index.md`](./index.md) §1.3 归档或删除。 | — |
| **读者角色**（reader role） | 项目内部读者/贡献者代号：`OWNER`、`A`、`ARCH`、`D`、`T`、`REV`、`SEC`、`DOC`、`REL`、`CONTRIB`；职责与阅读路径见 [`roles.md`](./roles.md)。 | 「用户类型」 |
| **权限区**（permission zone） | 绿区/黄区/红区三级自主与确认边界；定义见 `AGENTS.md` §4。 | 「权限等级」 |
| **提交授权**（commit authorization） | 允许执行提交/推送的来源与范围；定义见 `AGENTS.md` §9。 | 「提交许可」 |
| **文档版本升级** | 受控文档正文变更时 `version` 次版本 `+0.1`，同一提交不得二次升级；定义见 [`process/document-versioning.md`](./process/document-versioning.md)。 | 「改版本号」 |

## 6. 宪章与范围

这些术语带有项目特定的操作含义，贯穿各文档；详细的背景与理由见
[`charter.md`](./charter.md)。

| 术语 | 定义 | 禁止用法 |
| --- | --- | --- |
| **范围**（scope） | 项目做什么与不做什么：正向边界是 [`charter.md`](./charter.md) §2，负向边界是 §3（non-goals）。 | 「功能清单」 |
| **不目标**（non-goal） | 明确排除在外的方向；增删改任一条都需 L3 授权 + `Accepted` ADR（[`charter.md`](./charter.md) §3）。 | 「不做」「范围外」（作标题名词时） |
| **不变量**（invariant） | 任何变更都不得破坏的性质（`INV-01`…`INV-08`）；违反其一即视为 L3 变更（[`charter.md`](./charter.md) §5）。 | 「规则」「保证」 |
| **宪章**（charter） | 作为范围与不变量唯一出处的文档；它陈述「做什么 / 不做什么 / 什么永远不能破」，而 [`AGENTS.md`](../AGENTS.md) 陈述「怎么做」；冲突时以宪章为准。 | 「宣言」「使命声明」 |
