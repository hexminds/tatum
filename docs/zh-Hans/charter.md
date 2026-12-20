---
title: 项目宪章
doc_id: CHARTER
version: 1.6
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-20
category: overview
source_of_truth: true
---

# 项目宪章

> 本文件是**范围与不变量的唯一出处**。
> 与 [`AGENTS.md`](../AGENTS.md) 的分工：
> 宪章说「做什么、不做什么、什么永远不能破」，
> [`AGENTS.md`](../AGENTS.md) 说「具体怎么做、
> 怎么验证」。两者冲突时以宪章为准。

## 背景：本宪章使用的术语

本宪章是一份**范围契约**而非叙事文本，因此少数几个术语承载了它的绝大部分分量。
每个术语都是既有的软件工程概念，在此被赋予项目特定的含义；
其规范性的一行定义见 [`glossary.md`](glossary.md)，本节交代背景。
更深入的理论——尤其是*契约式设计*——见下文「附录 A：契约式设计」。

- **范围（Scope）** 源自项目管理。PMI《PMBOK 指南》中的*范围说明书*会在开工前就固定
  项目要交付什么、不交付什么，正是为了之后能识别「范围蔓延」。范围说明书分两半：
  正向清单（交付物）与负向清单（排除项）。此处 "scope" 即 §2（我们做什么）与
  §3（我们刻意不做什么）的并集。
- **不做什么（Non-goal）** 是范围明确的负向半边：我们选择不追求的方向，写下来是为了
  之后不再反复争论。明确写出「不做什么」是工程文档的常见做法——例如 Rust RFC 流程
  要求提案者写明该提案「不做什么」，以此防范范围蔓延。§3 把每条 Non-goal 设为 L3 决策，
  因此它们不能被悄悄放弃。
- **不变量（Invariant）** 源自*契约式设计*（Bertrand Meyer，Eiffel）：
  一个必须始终成立的条件——例如类不变量「size 永不为负」。
  此处 §5 的每条 `INV-xx` 都是任何变更都不得破坏的性质。
  完整思想（含三项义务与 Eiffel 实例）见下文「附录 A：契约式设计」。
- **唯一出处（Single source of truth）** 源自数据治理：
  某类事实只有一个权威存放处，其它地方只能引用。
  典型例子是主数据管理：客户地址只存放在一个系统，其它系统引用而非复制。
  此处宪章就是范围与不变量的那个权威存放处，[`AGENTS.md`](../AGENTS.md) 则是「怎么做」的权威存放处。
- **宪章（Charter）** 呼应*项目章程*：一份简短的授权文件，赋予项目使命——
  它为何存在、能做什么、不能做什么。开源基金会也用同一手段（例如 CNCF 项目章程）
  把项目的范围与治理白纸黑字固定下来。本文件对工具链起的就是这个作用。

阅读路径：§2（做什么）、§3（不做什么）、§5（什么永远不能破）——
三者合起来就是本项目的契约。

## 1. 愿景

构建一套 x86 汇编工具链——一门**语法清晰、行为可解释、易于扩展**的语言，
配上一个汇编器、反汇编器、链接器与归档器，在 Windows / Linux / macOS 上
稳定产出字节一致的目标文件与可执行文件。工具链提供三个前端
（默认 `lang`、经 `-E` 触发的 `preproc`、作为两阶段流水线的 `asm`），
除原生 `tatum` 方言外，还提供对齐 NASM 与对齐 MASM 的方言。
我们追求的不是与既有汇编器的兼容层；
而是在提供某方言的平台上，同一份源码产出相同的字节，逐字节判定。

## 2. 做什么

| 能力 | 当前状态 | 权威文档 |
| --- | --- | --- |
| 语言前端：`lang`（默认，汇编已展开文本）、`preproc`（`-E`）、`asm`（先展开再汇编）；方言 `--syntax tatum\|nasm\|asm86\|masm` | 已实现 | [`high-level-design.md`](high-level-design.md)、[`language-specification.md`](language-specification.md)、[`keywords.md`](keywords.md) |
| 预处理语言：宏、条件、包含、上下文栈 | 已实现 | [`keywords.md`](keywords.md)、[`macro-system.md`](macro-system.md) |
| 词法分析与 DFA 文档化 | 已实现 | [`syntax-v0.1.md`](syntax-v0.1.md) §2.5 |
| 指令表驱动的编码（含 AVX-512、APX 与历史指令族；规模由 `tools/insns.dat` 实测，见 [`development-status.md`](development-status.md)） | 已实现 | [`design-insn-tables.md`](design-insn-tables.md)、[`syntax-v0.1.md`](syntax-v0.1.md) §9 |
| AVX-512F 主体、掩码、元组类型 | 已实现 | [`syntax-v0.1.md`](syntax-v0.1.md) §9 |
| 汇编期与运行时内省：三层求值原语与可选的运行时元数据节 | 已实现 | [ADR-0250](adr/0250-assembly-time-introspection.md)、[ADR-0251](adr/0251-runtime-introspection-metadata.md) |
| 目标文件输出：裸二进制、ELF64/ELF32、COFF（win64/win32）、Mach-O 64/32、16/32 位 OMF | 已实现 | [`design-object-files.md`](design-object-files.md) |
| 链接：PE32+/PE32、ELF64/ELF32（静态与 glibc 动态）、Mach-O 64/32（静态与 libSystem 动态） | 已实现 | [`design-linker.md`](design-linker.md)、[ADR-0219](adr/0219-linker-introduction.md) |
| 链接：16 位 OMF → MZ/`.COM`、32 位 OMF → PE32、Microsoft Library 按需拉取 | 已实现 | [`design-linker.md`](design-linker.md)、[ADR-0223](adr/0223-omf-dos-linking.md)～[ADR-0225](adr/0225-omf32-linking.md) |
| 链接：合成边界符号、平铺二进制输出、ELF64 `.symtab`/DWARF 透传 | 已实现 | [`design-linker.md`](design-linker.md)、[ADR-0245](adr/0245-linker-synthesized-boundary-symbols.md)～[ADR-0247](adr/0247-elf64-symtab-dwarf-passthrough.md) |
| 归档工具 `tatum-ar`：创建/合并、删除、列成员、提取；OMF 与 ELF64 `.a` 归档 | 已实现 | [`design-linker.md`](design-linker.md) §18、[ADR-0226](adr/0226-ar-archive-writer.md)、[ADR-0227](adr/0227-ar-incremental.md)、[ADR-0248](adr/0248-elf64-static-archives.md) |
| 反汇编：`--disasm` 与 `tatum-dbg` 的 `U`，与汇编器共享 `insns.dat` | 已实现 | [`design-disassembler.md`](design-disassembler.md)、[ADR-0053](adr/0053-disassembler-shared-tables.md) |
| 离线有限子集解释执行与交互式前端 `tatum-dbg` | 已实现 | [`design-execution-engine.md`](design-execution-engine.md)、[ADR-0052](adr/0052-interactive-assembler-frontend.md) |
| 统一配置系统与 `--show-config` | 已实现 | [`keywords.md`](keywords.md) §7 |

## 3. 不做什么（Non-goals）

以下方向**明确不做**；要改变需 L3 授权 + `Accepted` ADR：

1. **不做与现有汇编器的兼容层。** 提供 NASM 与 MASM 对齐方言（`--syntax nasm|masm`），
   但绝不是逐 bug 兼容层；不以其它汇编器的行为为本项目标准。
2. **不做加载器。** 链接由 [ADR-0219](adr/0219-linker-introduction.md) 授权的
   `tatum-link` 全权提供；加载并运行可执行文件是宿主操作系统的职责，不属于工具链。
3. **不做独立的通用反汇编器。** 反汇编只为还原出「重新汇编后逐字节一致」的文本
   （`--disasm`、`tatum-dbg` 的 `U`），与汇编器共享 `insns.dat`——不做符号化、
   控制流分析、16 位目标文件支持或 NASM/MASM 双语输出；范围以
   [ADR-0053](adr/0053-disassembler-shared-tables.md)
   / [ADR-0058](adr/0058-disassembler-dbg-diagnostics.md) 与
   [`design-disassembler.md`](design-disassembler.md) 为准。
4. **不做 JIT / 宿主原生代码生成。** 执行仅为离线解释（`tatum-dbg`，整数子集），
   绝不 JIT 或调用宿主 CPU 执行——跨平台确定性（INV-08）不允许；
   由 ADR-0112 授权，范围见 [`design-execution-engine.md`](design-execution-engine.md)。
5. **不做 IDE / 图形界面。** `website/` 下的 VitePress 站点将 `docs/`
   镜像用于文档展示；它是文档，不是产品 UI。
6. **不引入第三方运行时依赖。** 见 INV-05。
7. **不做特定的历史/厂商指令族。** MPX（`bnd*`）、RTM/HLE（`xbegin` 一族）、
   Cyrix EMMI/SMM、VIA PadLock、287/LOADALL、AMD LWP 数据指令（`lwpins`/`lwpval`），
   以及 Intel FRED/UINTR/MSRLIST/TSXLDTRK/HRESET/PCONFIG/PBNDKB/WRMSRNS、
   TXT `getsec`、SMM `rsm`、已移除的 `pcommit` 与未公开 `udb/udw` 不提供编码，
   汇编时按未知助记符报 `AS121`；范围与理由见 [ADR-0202](adr/0202-system-vendor-scope.md)。

## 4. 原则

1. 正确性优先于实现便利性。
2. 简单优先于不必要的抽象。
3. 明确的行为优先于隐式行为。
4. 特性之间保持一致：同一概念在不同助记符下行为一致。
5. 跨平台实现优先；平台差异必须显式隔离（见
   [`high-level-design.md`](high-level-design.md) §7）。
6. 未经验证不得声称完成。

原则 1–3 在 [`AGENTS.md`](../AGENTS.md) §8 的禁止项中有对应条款；宪章在此重申，
是因为它们约束的是**取舍**（要不要为兼容性牺牲正确性），而不只是编码风格。

## 5. 不变量

不变量是**任何变更都不得破坏**的性质。
违反即视为 L3 变更，必须有 ADR 并说明为何值得破例。

| 编号 | 不变量 | 由什么保证 |
| --- | --- | --- |
| INV-01 | 规范、实现、测试三者对同一行为的描述一致 | [`syntax-v0.1.md`](syntax-v0.1.md) §9 覆盖表 + CTest + `check_doc_cpu_names` |
| INV-02 | 生成物不得手改，只能重新生成 | [`index.md`](index.md) §1.4 + 各 `--check` 脚本 |
| INV-03 | 指令行为由数据表驱动，不硬编码在 C 代码里 | [`design-insn-tables.md`](design-insn-tables.md) 三层边界 + ADR-0001 |
| INV-04 | 形式匹配按行序首匹配，行序属于语义 | ADR-0002 + Golden 用例 |
| INV-05 | 构建只依赖 C11 标准库与 CMake；工具脚本只依赖 Python 3 标准库 | 依赖清单审查（[`technology-selection.md`](technology-selection.md)） |
| INV-06 | 每条诊断必须带源位置（文件、行、列） | [`testing.md`](testing.md) 的诊断契约 + Golden |
| INV-07 | CLI 的选项名、stdout/stderr 分流与退出码属于公开契约 | [`keywords.md`](keywords.md) + CLI Golden |
| INV-08 | 同一份源码在 Windows / Linux / macOS 产出相同字节 | 跨平台测试 + [`high-level-design.md`](high-level-design.md) §7 |

## 6. 成功指标

| 指标 | 判定方式 |
| --- | --- |
| Debug / Release ctest | `ctest --test-dir build -C <cfg>` |
| `test_lang_asm` 检查项 | 运行该测试的 stdout |
| 构建告警 | 构建日志 `grep -ci warning` |
| 生成物幂等 | 重新生成后零 diff（`git status --short`） |
| 指令覆盖 | `tools/insns.dat` 统计 |

当前数字只维护在 [`development-status.md`](development-status.md)（见
[`AGENTS.md`](../AGENTS.md) §6）；本表只记录指标及其判定方式，不记录运行中的数字。

## 7. 安全与隐私边界

汇编器处理的是**不可信输入**（任意 `.asm` 文件都可能含超长行、深层嵌套宏、
循环包含或畸形字节），但**不执行**被汇编的代码、不联网、无账户。

三条边界：

1. **不越界**：畸形输入不得导致越界读写或未定义行为。
2. **不失控**：宏深度、包含层数、`%rep` 迭代都有显式上限，超限即诊断退出。
3. **不越权**：只读写运行者指定的文件，不静默覆盖、不写用户目录之外。

对当前安全状况的诚实结论：**仅部分内存安全验证**。崩溃、越界与常见未定义行为
由 ASan 构建、UBSan 构建（trap 与源码行号两种模式）、确定性变异 fuzz 与
覆盖率引导的进程内 fuzz，外加量化的压力基线所覆盖。仍缺：泄漏检测
（Windows ASan 无 LSan）、fuzz 与 ASan 同时启用，以及任何输入规模上限——
内存仍随输入线性增长。因此我们只能说「崩溃、越界与常见未定义行为已覆盖」，
不能说「内存安全已验证」。

完整威胁模型（T-01～T-11）、资源上限表、文件系统边界、诊断注入风险与
安全测试清单见 [`security-privacy.md`](./security-privacy.md)——本文件只保留这三条边界，
不重复细节。

## 8. 与其它文档的关系

- 范围变化 → 改本文件 §2/§3，并在 [`plan/roadmap.md`](plan/roadmap.md) 调整任务组。
- 不变量变化 → 必须先有 `Accepted` ADR，再改本表。
- 具体规则与验证命令 → [`AGENTS.md`](../AGENTS.md)。
- 术语 → [`glossary.md`](glossary.md)；
  选型理由 → [`technology-selection.md`](technology-selection.md) 与 `adr/`。

## 附录 A：契约式设计

**不变量**一词借自*契约式设计*（Design by Contract，DbC），由 Bertrand Meyer 提出、
并最早在 Eiffel 语言中落地。DbC 把每个软件组件都看作调用方与被调用方之间的一份
**契约**，由三项义务构成：

1. **前置条件（Precondition）**——操作运行前，*调用方*必须保证成立的条件。
2. **后置条件（Postcondition）**——操作结束后，*被调用方*保证成立的条件。
3. **类不变量（Class invariant）**——双方都可假定在一切稳定状态（每次公开操作前后）
   都成立的条件。

经典例子是有界栈：

```eiffel
class STACK [G]
    capacity: INTEGER
    count: INTEGER
    top: G
    push (x: G)
        require          -- 前置条件
            count < capacity
        ensure           -- 后置条件
            count = old count + 1
            top = x
    pop
        require
            count > 0
        ensure
            count = old count - 1
    invariant            -- 类不变量
        0 <= count and count <= capacity
end
```

契约的价值在于它划分责任：前置条件被违反是*调用方*的 bug，后置条件或不变量被违反是
*被调用方*的 bug。这种归责正是契约的意义——它把「未定义行为」变成「有明确一方负责」。

本宪章只采用第三项——**不变量**，并把它从单个类提升到整个项目。
§5 的每条 `INV-xx` 都是项目级不变量：在代码库的每个稳定状态（即每次被接受的变更）
都必须成立的性质。因此破坏一条不变量不是「以后再修的缺陷」，而是**违约**——
这正是 §5 将其视为 L3 变更、必须由 ADR 说明为何值得破例的原因。

前置条件与后置条件有意不作为本宪章的机制；
它们在运营上的对应物存在于 [`AGENTS.md`](../AGENTS.md) 中，
即附加在每项任务上的前置条件与验证（例如「提交前先跑文档门禁」）。
