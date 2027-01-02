---
title: Bochs 与 QEMU 汇编/反汇编架构对比（2027-01）
doc_id: COMPARE-BOCHS-QEMU
version: 0.1
status: Archived
owner: funnyddq
last_reviewed: 2027-01-02
source_of_truth: false
---

# Bochs 与 QEMU 汇编/反汇编架构对比

> **本文件是对比分析报告，不是行为事实源。** 与 [`../design-insn-tables.md`](../design-insn-tables.md)、[`../high-level-design.md`](../high-level-design.md) 或 [`../development-status.md`](../development-status.md) 冲突时，以后者为准。本文结论如需落地，须另立 ADR 与任务卡。
>
> **源码来源（本地只读检出）**：
> - Bochs `3.1`（`~/src/bochs-3.1`，LGPL-2.1+）
> - QEMU `11.1.5`（`~/src/qemu-11.1.5`，GPL-2.0）
> - Tatum 工作树（`src/lang_asm_encode.c`、`src/lang_disasm_decode.c`、`src/lang_disasm_render.c`、`tools/insns.dat`）
>
> 两个外部仓库均仅作只读架构参考，严禁拷贝或逐行翻译其源码。

## 1. 结论速览

Bochs 和 QEMU 均不提供面向文本的 x86 汇编器。作为仿真器，它们的 x86 指令管线聚焦于**执行解码**与**面向人阅读的反汇编**；而 Tatum 是零依赖的汇编/反汇编一体化工具链，采用**单一数据源双向驱动**。

| 维度 | Bochs 3.1 | QEMU 11.1.5 | Tatum |
| --- | --- | --- | --- |
| 定位 | 全系统 x86 解释执行器 | 多架构 JIT 仿真器（TCG） | 零依赖 C11 汇编/反汇编工具链 |
| 文本汇编器 | 无（`bx_debug/` 仅提供调试与反汇编） | 无（仅 TCG 宿主机 JIT 二进制发射器） | 有（`lang_asm_encode.c`，表驱动匹配+发射） |
| 执行解码器 | 自研表驱动解码器（`cpu/decoder/`） | 新式 SDM 风格表驱动解码器（`decode-new.*`） | 独立执行器（`src/exec.c`） |
| 文本反汇编器 | 复用 CPU 解码器（`cpu/decoder/disasm.cc`） | 委托给 Capstone（`disas/capstone.c`） | 复用汇编指令表（`lang_disasm_*.c`） |
| 语法风格 | Intel 与 GAS 双风格 | x86 走 Capstone（默认 AT&T） | Intel 风格（与汇编器对称） |
| 表/代码生成方式 | C/C++ 预处理 X-Macro（`.def`） | 手写 C 结构体表（无外部生成器） | Python 离线生成 → 入库 C11 静态表 |
| 第三方依赖 | 核心解码器可独立编译（`BX_STANDALONE_DECODER`） | 文本反汇编依赖 Capstone | 零运行时依赖（仅 C11 标准库；生成器/门禁用 Python 3 标准库） |

## 2. 架构拆解

### 2.1 Bochs 3.1：解码与反汇编共用一套 X-Macro 表

`~/src/bochs-3.1/` 核心文件：

- `cpu/decoder/ia_opcodes.def` 与 `cpu/decoder/ia_opcodes_evex.def`：用 `bx_define_opcode(...)` X-Macro 统一定义每条操作码的枚举 ID、Intel/GAS 助记符、`/m` 与 `/r` 执行函数指针、`src[4]` 操作数来源描述符以及 `opflags`（如 `BX_LOCKABLE`、`BX_PREPARE_EVEX`）。
- `cpu/decoder/fetchdecode.h`、`cpu/decoder/fetchdecode32.cc`、`cpu/decoder/fetchdecode64.cc`：256 项 `decode32_descriptor[]` 函数指针分派表，分支到 `0F`、`0F38`、`0F3A`、`VEX`、`EVEX`、`XOP` 与 `x87` 的 opmap。
- `cpu/decoder/disasm.cc`：`disasm()` 直接调用 `fetchDecode32`/`fetchDecode64` 填充 `bxInstruction_c`，再遍历 `BxOpcodesTable[ia_opcode].src[0..3]`，通过 `get_intel_disasm_opcode_name` / `get_gas_disasm_opcode_name` 输出文本。
- `bx_debug/dbg_main.cc`：仅提供调试器反汇编命令（`bx_dbg_disassemble_current` 等），无汇编命令。

**核心特征**：CPU 能执行的指令，调试器即可用同一套解码表反汇编。使用 `BX_STANDALONE_DECODER` 编译可剥离执行函数指针，得到独立解码/反汇编器。

### 2.2 QEMU 11.1.5：执行解码与文本反汇编彻底解耦

`~/src/qemu-11.1.5/` 核心文件：

- `disas/meson.build`：保留了若干非 x86 架构的旧式 binutils 风格反汇编器（Alpha、MIPS、RISC-V、SPARC、m68k、SH4 等），**没有自研 x86 文本反汇编器**。
- `disas/capstone.c`：x86 反汇编委托给 **Capstone**（默认设置 `CS_OPT_SYNTAX_ATT`，并开启 `CS_OPT_SKIPDATA` 将未知字节输出为 `.byte`）。
- `target/i386/tcg/decode-new.h` 与 `target/i386/tcg/decode-new.c.inc`（3,177 行）：Paolo Bonzini 于 2022 年起引入的新式表驱动解码器，直接按 Intel SDM 操作数编码建模：
  - `X86OpType`（`E/G/I/J/M/V/W/...`，外加少量自定义项如 `EM`、`WM`、`I_unsigned`、`nop`）。
  - `X86OpSize`（`b/w/d/q/v/z/dq/qq/x/y/...`）。
  - 从 `opcodes_root[256]` 逐级查表，解码结果交给 `emit.c.inc` 生成 TCG IR。
- `tcg/x86_64/tcg-target.c.inc`（4,599 行）：TCG 宿主机 JIT 后端仅直接发射宿主机 x86-64 机器码字节，不解析汇编文本，也不覆盖 16/32 位模式或完整 x86 ISA。

**核心特征**：QEMU 通过外包给 Capstone 避免在多客体架构上自维护文本反汇编器，同时让执行解码表保持紧凑并贴近 Intel SDM。

### 2.3 Tatum：单一事实源的双向表驱动

Tatum 核心文件：

- `tools/insns.dat`（快照时 3,240 行 / 2,558 形式 / 1,270 助记符，见 [`../design-insn-tables.md`](../design-insn-tables.md)）、`tools/regs.dat`、`tools/xref_access.dat` → 离线 Python 生成器 → 入库 C11 静态表（`src/lang_insn_tables.h` / `.c`）。
- `src/lang_asm_encode.c`（3,440 行）：二分查找助记符表，按表序首匹配（生成器校验同签名下窄立即数必须靠前），记录最深失败原因用于诊断，通过 9 类编码规格（`VEX`、`EVEX`、`SSE`、`FIXED`、`X87`、`GPR`、`BR`、`FAR`、`MOFFS`）发射字节。
- `src/lang_disasm_decode.c`（958 行）与 `src/lang_disasm_render.c`（1,727 行）：复用同一张 `InsnForm` 表，运行时构建保留表序的 `(class, map, opc)` 桶索引（ADR-0053），解码并渲染可重新汇编的 Intel 语法文本。

## 3. 利弊对比

| 维度 | Bochs 3.1 | QEMU 11.1.5 | Tatum |
| --- | --- | --- | --- |
| **优势** | 1. 执行解码与反汇编严格统一<br>2. 256 项数组 + 函数指针直接分派速度快<br>3. 原生支持 Intel 与 GAS 双语法<br>4. 指令集覆盖面广（含 x87、AVX-512、AMX 边缘细节） | 1. `decode-new` 词表与 Intel SDM 映射清晰<br>2. 文本反汇编外包给 Capstone，多架构维护成本低<br>3. 与 TCG 后端发射器解耦 | 1. 汇编与反汇编同源，便于严格往返（round-trip）校验<br>2. 零运行时依赖，纯 C11 可移植性好<br>3. Python 生成器构建期校验角色规则、立即数排序与 xref 完整性<br>4. 诊断质量远高于仿真器 |
| **劣势** | 1. 无汇编器<br>2. 巨型 X-Macro `.def` 与 opmap 文件（`ia_opcodes*.def` 合计约 700 KB）可读性差、耦合重<br>3. 反汇编输出不受“可重新汇编”约束 | 1. 无文本汇编器<br>2. 执行解码与文本反汇编覆盖面或行为可能漂移<br>3. 外部 Capstone 依赖与零依赖目标冲突 | 1. `InsnForm` 固定字段比字节码/SDM 表更刚性（新增前缀或装饰符需改 L3 C 代码）<br>2. 首次反汇编需运行时建桶索引（`index_build`），不如编译期多级分派表直接<br>3. 暂仅支持 Intel 语法（无 GAS/AT&T 输出） |

## 4. 对 Tatum 的启示

**值得借鉴**：

1. **QEMU `decode-new` 作 SDM 交叉核对**：其紧凑的 `X86OpType` / `X86OpSize` 词表适合只读核查缺失形式与 16/32/64 位操作数宽度规则（`v`、`z`、`d64`、`f64`）。
2. **Bochs 的多级分派与错误分级**：编译期多级操作码表与细粒度解码错误码（`BX_DECODE_OK`、`BX_EVEX_*`）为 Tatum 反汇编后续在零依赖前提下提升吞吐提供了清晰参照。

**不应照搬**：

1. **不要学 QEMU 将反汇编外包给 Capstone**：会破坏零依赖约束和单一事实源的往返一致性。
2. **不要学 Bochs 使用巨型 X-Macro `.def`**：Tatum 现有的 `insns.dat` + Python 生成器 + `check_insn_tables.py` 门禁在可读性、静态校验和跨平台构建上更优。
