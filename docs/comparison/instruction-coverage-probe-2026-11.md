---
title: 16/32/64 位指令覆盖与 tatum-dbg 执行能力探针报告（2026-11-29）
doc_id: COMPARE-COVERAGE-PROBE
version: 0.5
status: Archived
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: false
---

# 16/32/64 位指令覆盖与 `tatum-dbg` 执行能力探针报告

> **本文件是只读探针快照，不是行为事实的权威来源。** 与 [`../01-charter.md`](../01-charter.md)、[`../development-status.md`](../development-status.md)、[`../design-disassembler.md`](../design-disassembler.md) 冲突时以那几份为准；回归数字以 `development-status.md` 为唯一出处，本文只记本次实测结果。
>
> 取证时点：**2026-11-29T14:54:23+08:00**。被测：`build/bin/Debug/tatum.exe` 与 `build/tests/unit/Debug/test_lang_disasm.exe`。**未修改任何产品代码**，探针临时文件仅落系统临时目录与 `temp/`。

## 0. 结论摘要

| 问题 | 结论 |
| --- | --- |
| 16/32/64 位指令覆盖是否完备？ | **在现行三判据下完备**。CTest 283/283 全绿（首次单跑 `golden_str_substr` 偶发失败，单独重跑与全量复跑均通过，不计回归）；语法矩阵 117 条（95 same / 2 登记 gap / 0 diff）、宏矩阵 186 条（183 same / 0 gap / 0 diff）、语料 71/71、反汇编往返单测 1622 项全过。没有「已知未实现的位宽或编码族」 |
| 还有多少反汇编文本边界？ | **5 条**，均为「同义编码选了另一条」的文本表达力边界（rip-rel 4、cpu 门控 1），不是解码缺陷；见 `design-disassembler.md` §8.1 |
| `tatum-dbg` 能否加单步/寄存器？ | **现行定位下不能**。三条独立边界：NON-GOAL（不做 JIT / 运行时代码生成）、ADR-0052 D4「执行（G/T/R）同样不做：本项目没有模拟器，也不打算有」、roadmap §12 P17「执行仍不在项目定位内」。实现上 `tatum_core` 无 CPU 状态、无内存模型、无执行引擎 |

> **口径补记（2026-12-03）**：下文的「完备」只对**现行三判据**（全量 CTest、语法矩阵、宏矩阵、语料）成立，**不是 NASM 全助记符完备**。2026-11 审计的 599 条「未定」不在三判据内；2026-12 的助记符级普查已从这批名字中判出 **363 条** NASM 能编而 tatum 不能。见 [insn-coverage-census-2026-12.md](./insn-coverage-census-2026-12.md)。

## 1. 覆盖判据实测（沿用现行三判据）

命令与原始输出摘要：

| 判据 | 命令 | 结果 |
| --- | --- | --- |
| 全量 CTest | `ctest --test-dir build -C Debug`（CMake 路径取自 `build/CMakeCache.txt`） | 283/283 全绿（复跑确认） |
| 语法矩阵 | `python tests/compare_nasm/nasm_syntax_matrix.py --tatum build/bin/Debug/tatum.exe` | 117 条：nasm 通过 97，逐字节相同 95，与 EXPECT 不符 **0** |
| 宏矩阵 | `python tests/compare_nasm/nasm_macro_matrix.py --tatum build/bin/Debug/tatum.exe` | 186 条：逐字节相同 183，静默字节差 0，tatum 拒收 0，与 EXPECT 不符 **0** |
| 真实语料 | `python tools/e2e/nasm_syntax_corpus.py --tatum ...` | `files=91 baseline_fail=20 eligible=71 pass=71`，已知缺口 0 |
| 反汇编往返 | `build/tests/unit/Debug/test_lang_disasm.exe` | `1622 checks passed` |

**判读**：现行判据内没有真缺口。语法矩阵 2 条 `gap` 与宏矩阵 3 条 `nasm_err` 都是**已登记的有意偏离**，逐条见 [`nasm-syntax-linebreak-evidence-2026-11.md`](./nasm-syntax-linebreak-evidence-2026-11.md) §3 与 ADR-0074 §4.2。想找「新的不全」必须先定义新判据（新 SDM 指令族、更大语料、新对拍脚本），那属于新卡范围，不是补现成清单。

反汇编的 5 条文本边界按 `design-disassembler.md` §8.1：解码文本是对的，只是重新汇编时会选另一条同义编码；其中 rip-rel 4 条源语言没有 `rip` 寄存器，无法由会话源码复现。这几条**不是可修的功能缺口**，修它需要改语言表达力（新寄存器/新修饰符），属 L2 且要新 ADR。

## 2. `tatum-dbg` 执行能力边界取证

### 2.1 三处独立边界（任一即可阻止动手）

1. **项目宪章 NON-GOAL**。`01-charter.md` §3 第 4 条：「不做 JIT / 运行时代码生成。汇编器是离线工具」。改 Non-goal 属 **L3，需 funnyddq 批准 + Accepted ADR**（AGENTS.md §4/§5）。
2. **ADR-0052 D4（Accepted）**。`docs/adr/0052-interactive-assembler-frontend.md` §4 原文：「执行（DOS DEBUG 的 `G`/`T`/`R`）同样不做：本项目没有模拟器，也不打算有」。要推翻须新 ADR 明确废止该条，不能只在卡里写「这次做个例外」。
3. **roadmap §12 P17 边界**：「执行（`G`/`T`/`R`）仍不在项目定位内」。当前 P17 只覆盖输入与显示（行编辑、粘贴、重绘、配色）。

### 2.2 代码现状：没有任何可复用的 CPU 状态

| 事实 | 证据 |
| --- | --- |
| 交互器无寄存器/内存模型 | `src/dbg.c` 的 `Dbg` 只持有 `SBuf body`（会话源码）、`SBuf image`（flat binary 字节）、`bits`、`org`、主题与行编辑状态；1015 行里没有 CPU 状态字段 |
| 无执行引擎 | `src/lang_exec.*` 执行的是**元语言**（`#macro`/`#if`/语句 IR 的宏展开），不是机器码；全 `src/*.h` 里 `rax`/`eip`/`rip` 只出现在指令表、解码器与词法器数据中，没有可写的 CPU 寄存器组 |
| 反汇编器只解不执行 | `src/lang_disasm.c` 按 `insns.dat` 解码成文本，返回字节与 `known` 标记；无副作用、不接触寄存器 |
| 现有命令集无执行语义 | `cmd_loop()` 分派仅 `A/D/O/B/W/U/Q/?`；`W` 是唯一写盘动作 |

### 2.3 「单步 + 寄存器」意味着什么（规模界定）

按 DOS DEBUG 的最简语义（`T` 单步、`R` 查看/设置寄存器、`G` 运行）反推所需组件：

| 组件 | 最小内容 | 现状 |
| --- | --- | --- |
| CPU 状态 | 16 位：AX/BX/CX/DX/SI/DI/BP/SP/CS/DS/ES/SS/IP/FLAGS；32 位加 E*、64 位加 R8–R15/RIP | 无 |
| 内存模型 | 按 `org` 映射的 flat 地址空间 + 栈 | 只有原始 `image` 字节缓冲 |
| 译码→执行 | 每条指令的**语义**（不只是文本）：数据传送、算术/逻辑、标志位、分支、栈操作、字符串、I/O、中断；VEX/EVEX 向量语义另算 | 反汇编器只给文本；`insns.dat` 无语义列 |
| 副作用边界 | 内存写、端口 I/O、系统调用（`int 21h` 等）如何隔离 | 无定义 |
| 命令与回显 | `T`/`R`/`G` 的语法、寄存器名解析、标志位显示、单步后游标 | 无 |

这不是「补几个命令」，而是**新增一个 x86 执行引擎**作为独立架构组件；规模与现有 `tatum_core`（汇编 + 宏 + 反汇编 + 目标文件）同量级甚至更大。「只支持整数 GPR 与常见算术/分支」的最小可用子集也要先定义指令白名单与未支持指令的处理口径（trap / 当作 `db` / 拒绝单步），否则无法给出可验收的判据。

## 3. 建议路径

1. **指令覆盖**：现行判据全绿，不新增工作；若要看更广的 SDM 覆盖，先单独开卡定义判据与语料，不并入本次。
2. **执行功能**：先起草「撤销 Non-goal 第 4 条 + 废止 ADR-0052 D4 执行部分」的 ADR（草稿已另附 `ADR-0112-execution-engine-scope.md`，状态 Proposed），等 funnyddq 批准为 Accepted 后再开任务卡；卡内必须先定指令白名单、寄存器模型与未支持指令口径，才允许写实现代码。
3. 在 ADR 批准前，`tatum-dbg` 维持 `A/D/O/B/U/W/Q/?`，不新增执行类命令。

## 4. 依据

- CTest 全量输出（本次实测，见 §1）
- `tests/compare_nasm/nasm_syntax_matrix.py` / `nasm_macro_matrix.py` / `tools/e2e/nasm_syntax_corpus.py` 的本次输出
- `src/dbg.c` 的 `Dbg` 结构与 `cmd_loop()` 分派
- `docs/adr/0052-interactive-assembler-frontend.md` §4 D4
- `docs/01-charter.md` §3 Non-goals
- `docs/plan/roadmap.md` §12 P17 边界
- `docs/design-disassembler.md` §7、§8.1
