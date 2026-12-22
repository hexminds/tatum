---
title: "tatum-link 平坦二进制输出与轻量节排序（L2）"
adr_id: ADR-0246
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-21
category: decision
source_of_truth: true
---

# ADR-0246 tatum-link 平坦二进制输出与轻量节排序（L2）

- **状态**：Accepted（2026-12-17；实现由 `TC-392` 跟踪）
- **日期**：2026-12-17
- **范围**：`tatum-link` 平坦二进制输出（`--oformat=binary`）与 `--section-first` 轻量节排序。输入为静态 ELF64/ELF32 与 COFF64/COFF32 对象。PE、ELF、Mach-O 与 OMF 输出路径不变。`--keep-section` 推迟（见 D5）。
- **相关**：PLAN-P28 §3 M3；ADR-0240（裸机基址，§5 缺口）、ADR-0245（边界符号）、ADR-0220（固定节折叠）、ADR-0222（32 位奇偶对齐）；`matum` 路线图 T-20。

## 1. 背景与问题

`matum` T-20 构建真实的 16→32→64 引导加载器链（如 `matum/tests/x64_os/boot/loader.asm`）。这类引导加载器需要从多个 `.o`/`.obj` 文件在固定物理 `--image-base` 处链接出的**平坦原始二进制**，且在文件偏移 `0` 处有 Multiboot2 头（`0xE85250D6`）。`tatum-link` 目前无法产出它：

1. 输出格式仅由输入格式隐含（COFF→PE、ELF→ELF、Mach-O→Mach-O、OMF→MZ/COM）；没有平坦二进制发射器。
2. `link_elf.c`/`link_coff.c` 把每个 alloc 节折叠进固定的四节模型（`.text`/`.rodata`/`.data`/`.bss`，ADR-0220），丢弃输入节名。内核无法把 `.multiboot`/`.boot` 放在偏移 `0`，也无法保留自定义表节。
3. ADR-0240 §5 明确把节排序/保留留作开放（「无链接脚本」）；该缺口阻塞 T-20。

GNU `ld` 用 `--oformat binary` 加链接脚本解决。本 ADR 钉死最小平坦二进制发射器加一个轻量排序选项，明确不含链接脚本解析器。

## 2. 决策

### D1. 输出格式选项 `--oformat=binary`

新增长选项 `--oformat=<fmt>`。本 ADR 恰好接受一个值 `binary`；任何其他值报 `LK009`。`tatum-link` 上**没有短选项**：`-f` 是 `tatum` 的对象格式标志，`tatum-link` 通过长选项暴露格式选择（`--oformat` 匹配 GNU `ld`）。

设置后，输出是**平坦二进制**：无 ELF/PE 头、无节头、无符号表、无超出逐节对齐的填充。文件恰为内存镜像字节（减去 `.bss`）。

### D2. 输入门禁

`--oformat=binary` 只接受**静态 ELF64/ELF32** 与 **COFF64/COFF32** 对象。以下组合报 `LK009`：

- `-l` / `--dynamic-linker` 动态导入（平坦镜像没有加载器，也没有 GOT/PLT 运行时）；
- Mach-O 与 OMF 输入（它们的二进制发射不在 M3 范围内）；
- `--subsystem`（仅 PE）与 `--lma-base`（VMA/LMA 分离需要平坦镜像所没有的加载地址头；平坦二进制的 `--image-base` *就是*加载地址）。

现有的混用护栏（`LK013` 格式混用、`LK023` 位宽混用）不变。

### D3. 基址与布局

- 二进制输出的默认 `--image-base` 是 `0`（非 ELF 的 `0x400000`/PE 的 `0x140000000`）。
- 二进制输出对 `image_base` **无页对齐要求**（ELF 的 `4 KiB` 检查与 Mach-O 的非零检查不适用）。32 位目标仍经现有 `LK008` 范围护栏强制 32 位地址适配。
- 布局顺序是规范 RX → RO → RW → `.bss`：
  1. 任何 `--section-first` 节，按 CLI 顺序（全部置于 `.text` 之前），
  2. `.text`，
  3. `.rodata`（ELF）/ `.rdata`（COFF），
  4. `.data`，
  5. `.bss`（仅内存）。
- 每节的 RVA 是前一节末尾向上取整到该节自身对齐；其文件偏移等于其 RVA（文件始于镜像基址）。文件被零填充至每节对齐边界。`.bss` 占用 RVA 空间但不写**任何**文件字节；`__bss_start`/`__bss_end`/`_end`/`__kernel_end` 仍反映其内存 VMA（ADR-0245）。

### D4. 节名保留与 `--section-first`

- `LinkImage` 增加有序的 `char **section_first` / `size_t n_section_first` 列表，由镜像所有并在 `link_image_free()` 中释放。
- ELF 读取器（ELF64 与 ELF32）与 COFF 读取器把每个 alloc 输入节的**真实名**（ELF：`e_shstrndx` + `sh_name`；COFF：现有 `coff_name`）与列表比对。匹配时，该节以其真实名保留为独立的 `LinkOutSection`，而非按标志折叠（`elf_canon`/`coff_canon`）。列表为空（默认）时读取器与今天完全一样折叠，故所有现有输出逐字节不变。
- `--section-first <name>` 可重复且保序。同名的多个输入节按输入顺序合并为一个输出节，与现有节合并一致。
- 若某个 `--section-first` 名未匹配**任何**输入节，链接以 `LK009` 失败：依赖偏移 `0` 处头部的引导加载器必须在拼写错误时大声失败，而非静默产出损坏镜像。

### D5. `--keep-section` 推迟

`--keep-section <name>` 及其 `__start_<name>`/`__stop_<name>` 边界符号**不在**本 ADR 中。计划将其标记为「可选允许」；它额外要求把 ADR-0245 的固定九名解析器泛化到任意名。D4 的节名保留管道是其前提，当消费者（`.init_array`、`.drivers`）出现时将被后续 ADR 复用。

### D6. 二进制输出入口点（`-e`）可选

平坦二进制没有存放入口地址的头字段，故 `-e` 对 `--oformat=binary` **可选**。给定时，符号必须能解析（`LK010`），但其值在输出中不使用。对所有其他输出格式，`-e` 仍必填（不变）。

### D7. 重定位应用与边界符号

- 布局分配 RVA 后，新二进制路径调用现有 `link_synth_resolve()`（ADR-0245），故 M2 边界符号在二进制输出中同样解析。
- 随后由现有逐格式例程应用重定位（ELF 输入用 `link_elf_relocs_apply`，COFF 输入用 `link_relocs_apply`）；其数学（`image_base + sec->rva + off`）无需改动。
- GOT/PLT/动态重定位种类仍不支持（`LK016`/`LK008`）；因 D2 已拒绝 `-l`，它们不可能来自动态导入。

### D8. 新模块与写出

新增 `src/link/link_bin.c`，提供 `link_bin_layout()`（分配 RVA/文件偏移、调用 `link_synth_resolve()`、验证入口与 `LK008` 范围）与 `link_bin_write_file()`（发射每个非 `.bss` 节的原始字节后接零填充到其下一个对齐；`.bss` 贡献零字节）。声明放在 `link_internal.h`。

### D9. 诊断

不新增 `LK` 代码。复用：`LK009`（选项误用 / 缺少 `--section-first` 节）、`LK008`（地址溢出）、`LK010`（入口）、`LK011`（输出写出）、`LK016`（不支持的重定位）。

## 3. 替代方案与拒绝理由

| 方案 | 拒绝理由 |
| --- | --- |
| 完整链接脚本（`-T`）解析器，带 `SECTIONS`/`AT` | 一个子系统（ADR-0240 §5）；M3 明确是「轻量排序，无解析器」。 |
| `tatum-link` 上的 `-f bin` 短选项 | `-f` 是 `tatum` 的对象格式标志；`tatum-link` 用长选项，`--oformat` 匹配 GNU `ld`。 |
| 把 `--keep-section` 纳入本 ADR | 推迟：它需要超出 ADR-0245 固定集的任意名边界合成；计划标记其为可选。 |
| 对 ELF/PE 输出也保留自定义节名 | 改变现有 ELF/PE 节头并破坏逐字节 goldens；排序目前只需平坦二进制。 |
| 对缺失的 `--section-first` 节静默空操作 | 危险：引导加载器会在头部缺失于偏移 `0` 的情况下启动。用 `LK009` 大声失败。 |
| 把 `.bss` 作为文件零发射 | 对内核镜像浪费；零填充范围由 ADR-0245 边界符号传达，而非文件字节。 |
| 对二进制输出要求 `-e` | 没有可写它的头字段；强制它增加摩擦而无消费者。 |

## 4. 影响

**正面**

- 引导加载器/内核可在固定基址产出平坦原始镜像，偏移 `0` 处有 Multiboot2 头，由多个 ELF/COFF 对象链接而成。
- 关闭 P26-M2 / ADR-0240 §5 缺口（引导镜像的节放置）。
- 可选加入：无 `--oformat=binary`/`--section-first` 时，每个现有输出逐字节不变。
- 原样复用 ADR-0245 边界符号与现有重定位数学。

**负面**

- 平坦二进制不携带元数据（无符号表、无节头）直到 P28-M4；源码级 GDB 调试需要配对的 ELF 镜像。
- `--section-first` 在 M3 中仅二进制；ELF/PE 输出仍无法放置自定义节。
- 两个新 CLI 选项扩大公开面。
- `--keep-section` 仍待定，故 `.init_array`/驱动表惯例尚不可用。

## 5. 复审触发条件

满足以下任一条件时重新评估本决策：

- 消费者需要 `--keep-section`/`__start_<name>`/`__stop_<name>`（`.init_array`、`.drivers`）→ 复用 D4 的后续 ADR。
- 消费者需要在 ELF/PE 输出（而非仅平坦二进制）中放置自定义节 → P28-M4。
- 消费者必须容忍缺失的 `--section-first` 节（静默空操作）→ 重新审视 D4。
- 消费者需要平坦镜像的 LMA ≠ VMA（自重定位引导加载器）→ 重新审视 D2 中对 `--lma-base` 的拒绝。
- 消费者需要 `binary` 之外的 `--oformat` 值（`ihex`、`srec`、COFF 输入上的 `elf`）→ 扩展 D1。

## 6. 依据

- 上游计划：`docs/plan/p28-os-kernel-toolchain.md` §3 M3；下游 `matum` 路线图 T-20。
- ADR-0240（裸机基址，§5 开放排序缺口）、ADR-0245（边界符号与 `link_synth_resolve`）、ADR-0220（固定四节折叠）、ADR-0222（32 位奇偶对齐）。
- 代码：`src/link/link_main.c`（选项表 ~399–404、镜像基址默认 ~559–567、分发 663–890）、`src/link/link_elf.c`（`elf_canon`、ELF64/ELF32 读取器）、`src/link/link_coff.c`（`coff_canon`、`coff_name`）、`src/link/link_elf_out.c`（`link_elf_layout`、`link_elf_relocs_apply`）、`src/link/link_pe.c`（`link_layout`、`link_relocs_apply`）、`src/link/link_merge.c`（`link_synth_resolve`）、`src/link/link_internal.h`（`LinkImage` 110–152）。
- 诊断：`docs/diagnostics.md`（`LK008`/`LK009`/`LK010`/`LK011`/`LK016` 行）。
