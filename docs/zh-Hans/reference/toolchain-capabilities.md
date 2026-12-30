---
title: Tatum 工具链能力现状
doc_id: REF-TOOLCHAINS
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-30
source_of_truth: false
---

# Tatum 工具链能力现状

> 本文档盘点 Tatum 工具链的**能力保留现状**：哪些历史路径仍然可用、哪些已关闭、默认链路是什么。它是各工具手册与设计文档的**能力总览补充**；本文所有表述均为派生结论，其权威出处见各路径引用与文末「关联文档」表。**运行数字**（阶段数、任务组数）仅在 [`development-status.md`](../development-status.md) 维护（ADR-0228），本文刻意不重复。

## 1. 历史脉络

Tatum 本身就是工具链（汇编器、链接器、归档器、符号检查器、交互前端），因此它的「历史」即自身能力面的成长过程。除 §4 明确关闭者外，下表中的每个阶段仍可通过所列开关触达。

| 阶段 | 落地的内容 | 工具 / 开关 |
| --- | --- | --- |
| ① 原生汇编器 | tatum 自研方言：卫生 `#` 元前端（`#macro`、`#const`、`#if`、`#for`、`#include` 等）与 `%` NASM 预处理器并存 | `tatum`（默认 `--syntax=tatum`） |
| ② 兼容方言 | NASM 3.02（ADR-0074）、面向 IBM PC 5150 BIOS 的 asm86（ADR-0162）、MASM（ADR-0217）以 `--syntax` 模式加入 | `--syntax=nasm` / `asm86` / `masm` |
| ③ 目标格式 | COFF `win64`/`win32`（ADR-0045、ADR-0048）、Mach-O `macho64`/`macho32`（ADR-0047）、ELF、32 位格式、16/32 位 OMF、扁平二进制 | `-f bin\|elf64\|elf32\|win64\|win32\|macho64\|macho32\|omf` |
| ④ 反汇编 + 交互前端 | 反汇编器共享 `insns.dat`（ADR-0053）；交互前端 `tatum-dbg`（ADR-0052） | `--disasm`、`tatum-dbg` |
| ⑤ 链接器 | 按 ADR-0219 D5 五阶段交付：PE32+ → ELF64 → Mach-O 64 → 32 位 ×3 → OMF 16/32 | `tatum-link` |
| ⑥ 归档器 + 符号检查器 | `tatum-ar`（ADR-0226/0227/0248/0254）；`tatum-nm`（ADR-0262/0263/0265） | `tatum-ar`、`tatum-nm` |
| ⑦ CLI 方言统一 | ADR-0260 下线双前端模型（`--frontend`/`-a`/`--assemble`），`--syntax` 成为唯一的方言 + 管线选择器 | `--syntax`、`-E`、`-M`、`--no-preprocess` |

## 2. 能力保留状态总表

| 能力 | 状态 | 开关 / 工具 | 详述 |
| --- | --- | --- | --- |
| 原生 tatum 方言 | 保留（默认） | `--syntax=tatum` | §3.1 |
| NASM 兼容方言 | 保留 | `--syntax=nasm` | §3.2 |
| MASM 兼容方言 | 保留 | `--syntax=masm` | §3.3 |
| asm86 方言 | 保留 | `--syntax=asm86` | §3.4 |
| 目标格式（8 种） | 保留 | `-f <fmt>` | §3.5 |
| 链接器目标（PE/ELF/Mach-O/OMF/KEX） | 保留 | `tatum-link` | §3.6 |
| 归档器 | 保留 | `tatum-ar` | §3.7 |
| 符号检查器 | 保留 | `tatum-nm` | §3.8 |
| 交互前端 | 保留 | `tatum-dbg` | §3.9 |
| 反汇编 | 保留 | `--disasm` / `tatum-dbg` `U` | §3.10 |
| 双前端（`--frontend`/`-a`/`--assemble`） | **已关闭** | —（`CL002`） | §4.1 |
| 链接器边界项（4 项） | **已关闭** | — | §4.2 |
| `tatum-nm`/`tatum-ar` 格式边界 | 非目标 | — | §4.3 |
| 宪章非目标 | 未提供 | — | §4.4 |

## 3. 各路径详述

### 3.1 原生 tatum 方言 — `--syntax=tatum`（默认）

默认方言；目标源为 `.ttm`。活动的宏阶段是卫生 `#` 展开（`#macro`、`#const`、`#var`、`#if`、`#for`、`#while`、`#include`、`#import`）。默认管线：`#` 展开 → 汇编。

- `-E` 在生成 `LangIr` 之前解析全部 `#` 指令，输出为自包含的纯汇编文本，不含任何残留 `#` 指令。
- `-M` 输出 `#include` / `#import` 的去重 Make 依赖规则。
- `-D NAME[=VAL]` 绑定顶层 `#const`：`-D NAME` 绑定 `NAME = 1`（int64）；`-D NAME=VAL` 按 tatum 整数字面量解析 `VAL`。
- `--no-preprocess` 被拒绝（`CL007`）——不存在可跳过的独立文本预处理阶段。
- `--emit-doc <html|markdown|json>` 仅在本方言下有效（其余方言报 `CL007`）。
- `%` 前缀指令（`%define`、`%macro`、`%include` 等）在本方言被拒绝（`AS165`），并引导用户改用原生 `#` 或 `--syntax=nasm`。

权威出处：ADR-0260、ADR-0241、ADR-0242、ADR-0244；[`macro-system.md`](../macro-system.md)。

### 3.2 NASM 兼容方言 — `--syntax=nasm`

目标源为 `.asm`（NASM 3.02 兼容）。活动的宏阶段是 NASM `%` 文本预处理器（`%define`、`%macro`、`%rep`、`%include` 等）。默认管线：`%` 预处理 → 内存内汇编。

- `-E` 输出 `%` 展开文本；`-M` 输出 `%include` 依赖；`--no-preprocess` 直接汇编已展开的 `.pp` 输入（两阶段流程，带 `%line` 标记）。
- 原生 `#` 元指令在词法器中被禁用（`meta_enabled = 0`）；按 ADR-0074，`#` 仍是合法标识符字符。
- `.cfi_*` 调用帧指令（ADR-0282 D2/D3）：`.cfi_startproc`/`.cfi_endproc`、`.cfi_def_cfa*`、`.cfi_offset`、`.cfi_register`、`.cfi_restore`、`.cfi_remember_state`/`.cfi_restore_state` 在 `-f elf32`/`-f elf64` 对象中生成 ELF `.eh_frame` 节；其他格式与非法用法报 `AS301`。

权威出处：ADR-0074、ADR-0260、ADR-0282；[`design-frontends.md`](../design-frontends.md)。

### 3.3 MASM 兼容方言 — `--syntax=masm`

目标源为 `.asm`（MASM 兼容）。活动的宏阶段是 MASM 文本预处理器（`MACRO`、`REPT`、`IF`、`INCLUDE` 等）。默认管线：MASM 预处理 → 内存内汇编。

- `-E` 输出 MASM 展开文本；`-M` 输出 `INCLUDE` 依赖。
- 原生 `#` 元指令在词法器中被禁用。

权威出处：ADR-0217、ADR-0231、ADR-0236、ADR-0260。

### 3.4 asm86 方言 — `--syntax=asm86`

目标源为 `.asm`，面向 IBM PC 5150 BIOS / ASM86。它与 `masm` 共享 MASM 文本预处理器（`pp_set_masm` 对 `masm` 与 `asm86` 均启用）。`--compat=asm86`、`--compat=asm86-v2` 与 `--rom-*` 兼容开关保持 BIOS ROM 回归测试的逐字节一致。

权威出处：ADR-0162、ADR-0163、ADR-0217、ADR-0260。

### 3.5 目标格式 — `-f`

支持八种输出格式：`bin`（扁平二进制）、`elf64`、`elf32`、`win64`（COFF AMD64）、`win32`（COFF I386）、`macho64`、`macho32`、`omf`（16/32 位）。DWARF 调试信息输出（ADR-0099）在相关格式之上叠加。

权威出处：[`design-object-files.md`](../design-object-files.md)、[`high-level-design.md`](../high-level-design.md)。

### 3.6 链接器 — `tatum-link`

交叉链接器读取 `tatum -f` 产出的可重定位对象，生成可执行文件或扁平镜像。输入 → 输出矩阵：

| 输入对象（`tatum -f`） | 输出 | 默认镜像基址 |
| --- | --- | --- |
| `win64`（COFF AMD64） | PE32+ | `0x140000000` |
| `win32`（COFF I386） | PE32 | `0x400000` |
| `elf64` | ELF64 x86-64 `ET_EXEC` | `0x400000` |
| `elf32` | ELF32 x86 `ET_EXEC` | `0x08048000` |
| `macho64` | Mach-O 64 `MH_EXECUTE` | `0x100000000` |
| `macho32` | Mach-O 32 `MH_EXECUTE` | `0x1000` |
| `omf`（16 位） | DOS MZ EXE；`-o` 以 `.com` 结尾时为 `.COM` | `0x400000` |
| `omf`（32 位） | PE32 | `0x400000` |

- `--target=kex` 由 AMD64 COFF 对象生成静态 KEX v2 可执行文件（需 `--image-base` 与 `-e`）。
- `--oformat=binary` 仅由 ELF 或 COFF 对象生成扁平原始镜像（无头部），镜像基址为 `0`。
- `-g` / `--emit-symtab` 为静态 ELF64/ELF32 透传调试信息（`.symtab`/`.strtab` + `.debug_*`）、为静态 PE32+/PE32 透传 `.debug$S`/`.debug$T`；动态、Mach-O、OMF、KEX 与 binary 输出仍被拒绝（ADR-0247、ADR-0282 D6/D7/D9）。来自 `.cfi_*` 的 ELF `.eh_frame` 节会被合并并对重复 CIE 去重（ADR-0282 D4）。
- `-T`/`--script` 选择声明式链接脚本子集（静态 ELF64/ELF32 或 `--oformat=binary`）；`--keep-section` 保留指定节并合成 `__start_<stem>`/`__stop_<stem>` 边界符号（ADR-0279）。
- `-shared`（PE DLL 带 `.edata` 导出，或 ELF64 `ET_DYN` 共享对象）、`-pie`（ELF64 `ET_DYN` 可执行文件）、`--reloc`（PE `.reloc` ASLR 表）、`--export`/`--def`（导出列表）与 `--soname`（ELF `DT_SONAME`）覆盖 P30 Batch 3B（ADR-0280）；`LK034`/`LK035` 报告非法导出定义与不支持的动态重定位。

单次链接内不得混用格式（`LK013`），亦不得混用 16/32/64 位对象（`LK023`）。权威出处：[`reference/tatum-link.md`](tatum-link.md)、[`design-linker.md`](../design-linker.md)。

### 3.7 归档器 — `tatum-ar`

子命令 `r`（创建/合并）、`q`（快速追加，绝不覆盖）、`s`（重建符号索引 = `ranlib`）、`d`（删除）、`t`（列出）、`x`（解出）。

- OMF 与 COFF 归档采用 Microsoft Library 布局（大端 `/` 与小端 `/` 两套链接符号表、可选 `//` 长名表）；ELF64 归档采用 GNU/SVR4 单索引布局。
- time、uid、gid、mode 恒写为 `0` —— 归档逐字节可复现（INV-08）。
- 单个归档只含一种格式（不混用 OMF/COFF/ELF64）；`q` 始终重建索引（刻意不提供 GNU「仅追加不建索引」的快速路径）。

权威出处：[`reference/tatum-ar.md`](tatum-ar.md)、ADR-0226、ADR-0227、ADR-0248、ADR-0254。

### 3.8 符号检查器 — `tatum-nm`

读取 ELF32/ELF64 可重定位对象、GNU/SVR4 ELF 归档，以及独立 i386/AMD64 COFF 对象。类型字母与 GNU `nm` 兼容：`T`/`t`、`D`/`d`、`B`/`b`、`R`/`r`、`A`/`a`、`U`、`W`、`V`、`?`，外加 COFF 专属的 `C`（公共符号）与 `w`（未定义弱外部）。`-S` 显示节相对的大小/地址，`-g`/`-u` 过滤外部/未定义符号，`-n` 按地址排序。

权威出处：[`reference/tatum-nm.md`](tatum-nm.md)、ADR-0262、ADR-0263、ADR-0265。

### 3.9 交互前端 — `tatum-dbg`

交互式汇编/调试前端。命令：`A`（汇编）、`D`（转储）、`O`（输出格式）、`B`/`W`（断点/监视点）、`Q`/`?`（退出/帮助），以及 `R`/`T`/`G`/`E`/`P`/`F`/`C`/`M`/`U`。支持汇编、内存转储、反汇编、单步、断点、条件断点与扁平二进制输出。

权威出处：[`reference/tatum-dbg.md`](tatum-dbg.md)、ADR-0052、ADR-0113、ADR-0114。

### 3.10 反汇编

可通过 `tatum --disasm` 与 `tatum-dbg` `U` 触达。它与汇编器共享指令表（`insns.dat`），因此传统、VEX、EVEX 编码始终与汇编保持一致。已知的残余局限是 `design-disassembler.md` §8 记录的四条 rip-relative 表达式情形。

权威出处：ADR-0053、[`design-disassembler.md`](../design-disassembler.md)。

## 4. 已关闭路径

### 4.1 双前端（`--frontend` / `-a` / `--assemble`）

ADR-0260 下线了 `--frontend <preproc|lang|asm>` 开关、其 `-a`/`--assemble` 别名，以及面向用户的 `lang` 前端概念。传入其中任何一个都会以「无法识别的选项」失败（`CL002`，退出码 2），且不保留任何兼容别名。公开 C API 同步跟进：`TatumOptions.frontend` / `TATUM_FRONTEND_*` 被替换为 `TatumOptions.mode` / `TATUM_MODE_*`。这是对 CLI 契约（INV-07）的有意破坏性变更。

权威出处：ADR-0260。

### 4.2 链接器边界非目标

ADR-0257 将四项残余的 `tatum-link` 边界项声明为非目标，逐项记录拒绝理由与重估触发条件，并将 FR-104 关闭为 Implemented：

| 边界项 | 拒绝理由 | 重估触发条件 |
| --- | --- | --- |
| 4 GiB 段 | 位置计数器与重定位算术为 32 位；OMF 32 位路径已拒绝此类段 | 有消费者需要 ≥ 4 GiB 的单段（需 64 位位置计数器） |
| 组基址 `LOC=13` | 段基址 `LOC=13`（ADR-0230）已实现；组基址变体与 16 位 `LOC=13` 报 `LK026`/`LK025` | 有消费者需要组相对的 32 位基址修正或 16 位 `LOC=13` |
| `LOC=5/6` 加载器解析 | PE/ELF/Mach-O 与 OMF MZ/COM 的重定位模型从不使用加载器解析的修正 | 有 DOS/OS2 消费者产出加载器解析的修正 |
| LE/LX/PharLap 输出 | 无消费者的冷门 DOS 扩展器格式；OMF MZ/`.COM` + 32 位 OMF→PE32 已覆盖 16/32 位需求 | 有消费者面向 OS/2、VxD 或 PharLap 扩展器 |

权威出处：ADR-0257；[`design-linker.md`](../design-linker.md) §17。

### 4.3 `tatum-nm` / `tatum-ar` 的格式边界

- `tatum-nm` 不读取 COFF 库、导入对象、bigobj、Mach-O 或 OMF（ADR-0262、ADR-0263、ADR-0265）。
- `tatum-ar` 不产出 Mach-O 归档，且不在单个归档中混用 OMF/COFF/ELF64 成员。

这些是记录在案的超出范围边界，而非待修缺陷；出现消费者时，重估路径是新增 ADR。

### 4.4 宪章非目标

依据 [`charter.md`](../charter.md) §3，Tatum **不提供**：外部汇编器的兼容层；链接镜像的加载器/执行器；可独立复用的反汇编器；JIT 或宿主原生代码生成（执行仅为离线解释）；IDE；任何第三方运行时依赖（INV-05）；或声明系统/厂商范围之外的特定厂商指令集（ADR-0202），例如 MPX、RTM、Cyrix、VIA、287、LOADALL、LWP、FRED、UINTR。

## 5. 默认链路一览

### 5.1 汇编管线绑定（按 `--syntax`）

`--syntax` 唯一决定汇编方言及其宏/展开阶段（ADR-0260 D2）：

| `--syntax` | 源 | 宏 / 展开阶段 | 默认管线 | `-E` 输出 | `-M` 依赖 |
| --- | --- | --- | --- | --- | --- |
| `tatum`（默认） | `.ttm` | 卫生 `#` 展开 | `#` 展开 → 汇编 | 展开后纯汇编文本 | `#include` / `#import` |
| `nasm` | `.asm` | NASM `%` 文本预处理器 | `%` 预处理 → 内存内汇编 | `%` 展开文本 | `%include` |
| `masm` | `.asm` | MASM 文本预处理器 | MASM 预处理 → 内存内汇编 | MASM 展开文本 | `INCLUDE` |
| `asm86` | `.asm` | MASM 文本预处理器 | MASM 预处理 → 内存内汇编 | MASM 展开文本 | `INCLUDE` |

### 5.2 链接默认项

`tatum-link` 通过嗅探输入对象的魔术字节选定目标（无需 `-f`）：输入格式同时决定输出格式与默认镜像基址（见 §3.6 表）。`--image-base` 覆盖默认值；`--subsystem` 选择 PE 子系统：`console`（默认）、`windows`、`efi_application`、`efi_boot_service_driver` 或 `efi_runtime_driver`（仅 PE 输出）。

## 6. 未验证面

1. **macOS 宿主真机实测。** CTest 矩阵在 Linux（Ubuntu）与 Windows 上运行；Mach-O 端到端用例在非 macOS 上按 `SKIP` 跳过。三宿主逐字节一致（INV-08）仍需一次 macOS 宿主运行才能端到端证明。
2. **NASM 方言未支持项。** 已知缺口逐条登记在 ADR-0074 §4.2（如窄字段处理、64 位 `[es:…]` 寻址），而非静默接受。
3. **反汇编残余表达力局限。** `design-disassembler.md` §8 的四条 rip-relative 情形仍是记录在案的局限。
4. **`tatum-nm`/`tatum-ar` 格式边界。** §4.3 的未支持格式是记录在案的边界，而非未完成的交付项。

## 7. 关联文档

| 文档 | 角色 |
| --- | --- |
| [`charter.md`](../charter.md) | 范围、能力与非目标（事实源） |
| [`high-level-design.md`](../high-level-design.md) | 架构与跨平台契约 |
| [`design-object-files.md`](../design-object-files.md)、[`design-linker.md`](../design-linker.md) | 对象/可执行格式与链接 |
| [`design-disassembler.md`](../design-disassembler.md)、[`design-execution-engine.md`](../design-execution-engine.md) | 反汇编与离线执行 |
| [`design-frontends.md`](../design-frontends.md)、[`macro-system.md`](../macro-system.md)、[`language-specification.md`](../language-specification.md)、[`keywords.md`](../keywords.md) | 方言、宏、语言与 CLI |
| [`reference/tatum-link.md`](tatum-link.md)、[`reference/tatum-ar.md`](tatum-ar.md)、[`reference/tatum-nm.md`](tatum-nm.md)、[`reference/tatum-dbg.md`](tatum-dbg.md) | 各工具手册 |
| [`plan/roadmap.md`](../plan/roadmap.md)、[`development-status.md`](../development-status.md) | 计划与运行数字 |
| ADR-0260、ADR-0257、ADR-0219、ADR-0074、ADR-0162、ADR-0217、ADR-0052、ADR-0053、ADR-0202、ADR-0226/0227/0248/0254、ADR-0262/0263/0265、ADR-0228 | 支撑本总览的各项决策 |
