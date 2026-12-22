---
title: "在静态 ELF 与 PE 输出中合成链接器边界符号（L2）"
adr_id: ADR-0245
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-21
category: decision
source_of_truth: true
---

# ADR-0245 在静态 ELF 与 PE 输出中合成链接器边界符号（L2）

- **状态**：Accepted（2026-12-17；实现由 `TC-391` 跟踪）
- **日期**：2026-12-17
- **范围**：`tatum-link` 静态 ELF64/ELF32 与 PE32+/PE32 输出及符号解析。动态 ELF、Mach-O 与 OMF 路径不变。不新增 CLI 选项，也不新增诊断代码。
- **前序**：PLAN-P28 §3 M2；ADR-0220（固定节折叠）、ADR-0222（32 位对齐）、ADR-0240（裸机基址与 VMA/LMA 分离）；`matum` 路线图 T-20。

## 1. 背景与问题

`matum` T-20 构建一个真正的 x86-64 内核：它必须在启动时清零 `.bss`，让物理内存管理器避开内核镜像，并按节设置 RX/RO/RW+NX 权限进行映射。这三者都需要 `.text`/`.rodata`/`.data`/`.bss` 以及整个镜像的最终内存范围。而 `tatum-link` 目前一个都不暴露：

1. 节序是固定的四节按标志折叠（ADR-0220），且没有链接脚本（ADR-0240 §5）。输入无法把“镜像大小”或“bss 范围”声明为符号。
2. 因此内核要么硬编码镜像末尾，要么增加一个链接后的 Python/sed 改写步骤——一旦某个节大小变化，两者都会失效。
3. ELF 静态输出目前不生成 `.symtab`（P28-M4），PE 镜像从不携带符号表，所以即便是人类可读的边界列表也不存在；这些值必须在链接器内部解析并代入重定位。
4. 一个未解析的名字目前会走到重定位应用阶段并报告 `LK005`（未定义符号）。输入对象引用的边界名并非用户错误；它必须在不加额外标志的情况下解析成功。

GNU `ld` 用 `PROVIDE` 加上其规范的 `__bss_start`/`_end` 符号解决这一点。本 ADR 确定固定四节模型能够支撑的最小等价方案，而不引入链接脚本解析器。

## 2. 决策

### D1. 规范符号集合

链接器精确识别以下九个名字。值为 **VMA**（`--image-base + RVA`，与写入 `PT_LOAD.p_vaddr` / PE RVA 加上 `ImageBase` 的值一致）：

| 符号 | ELF 节 | PE 节 | 含义 |
| --- | --- | --- | --- |
| `__image_start` | image | image | 镜像基址（`--image-base`）的 VMA |
| `__text_start` / `__text_end` | `.text` | `.text` | RX 代码范围 |
| `__rodata_start` / `__rodata_end` | `.rodata` | `.rdata` | 只读数据范围 |
| `__data_start` / `__data_end` | `.data` | `.data` | 已初始化可写数据范围 |
| `__bss_start` / `__bss_end` | `.bss` | `.bss` | 零初始化范围 |
| `_end`、`__kernel_end` | — | — | 内存镜像末尾（存在 `.bss` 时为 `.bss` 末尾） |

PE 没有 `.rodata`；`__rodata_*` 映射到 `.rdata`（PE 只读节）。Mach-O 与 OMF 不在范围内（它们保持现有的 `LK005` 行为）。

### D2. `PROVIDE` 语义

边界符号仅在**同时**满足以下两点时合成：

1. 某个输入对象通过重定位引用它，且
2. 没有输入对象定义它。

用户定义始终获胜，且**不**产生 `LK004` 重复定义错误；链接器只是从不创建合成候选（或在定义晚于引用到达时替换它）。入口符号（`-e`）不算边界引用：它必须命名一个真实符号。

**没有 CLI 选项**：该集合是静态链接器契约的一部分，当没有任何内容引用边界名时输出逐字节不变（当前也不生成符号表）。

### D3. 值与零长度范围

令 `image_start = image_base`。对每个节对，当该节存在且 `size > 0` 时：

- `__<sec>_start = image_base + section.rva`
- `__<sec>_end = __<sec>_start + section.size`

当该节缺失或大小为零时，`__<sec>_start == __<sec>_end ==` 规范顺序中**前一个存在节**之后的 VMA（ELF `.text → .rodata → .data → .bss`；PE `.text → .rdata → .data → .bss`）。`.text` 始终存在，因此范围始终有定义。这让 `[__bss_start, __bss_end)` 上的 `rep stosb` 与 `while (p < __bss_end)` 成为安全的空操作，而不是迫使内核写条件代码。

`_end` 与 `__kernel_end` 在存在 `.bss` 时等于 `__bss_end`，否则等于该顺序中最后一个存在节的末尾（ELF `rw_mem_end` / PE `SizeOfImage` 末尾）。

### D4. 解析顺序与数据模型

- `LinkSym` 增加一个标志 `bool synth`。`link_sym_add()` 将名字在 D1 集合中的**未定义**引用标记为合成（而不是留给 `LK005`）。之后到达的真实定义会覆盖候选并清除 `synth`；两个合成候选永不触发 `LK004`。
- 在节布局算出最终 RVA 之后、**应用重定位之前**，新增的 `link_synth_resolve()` 为每个合成符号分配一个 `sec`/`off` 对（`__image_start` 以及前一个节缺失的范围则为绝对 `sec = -2`、`off = value`）。因此现有重定位计算（`R_X86_64_64`/`PC32`/`32S`，COFF `ADDR64`/`REL32`/`ADDR32`/`ADDR32NB`）无需改动：它已经读取 `section.rva + sym.off` 或绝对值。
- 调用点：ELF 静态路径在 `link_elf_layout()` 末尾；PE 路径在其节 RVA/`SizeOfImage` 确定之后、`link_relocs_apply()` 之前。动态 ELF（`-l`）、Mach-O 与 OMF 不调用它。

### D5. 诊断

不新增诊断代码。在范围外格式引用边界名仍报 `LK005`（未定义符号）。32/64 位范围护栏仍为 `LK008`（ADR-0240）；所有边界值都落在它已检查的镜像范围内。

## 3. 替代方案与拒绝理由

| 方案 | 拒绝理由 |
| --- | --- |
| 要求链接脚本（`-T`）配合 `PROVIDE` | 解析器、逐节放置与排序是一个子系统（ADR-0240 §5）。P28-M3 单独覆盖轻量节序；内核现在只需要命名范围。 |
| 把符号写入 `.symtab` 让用户去链接 | ELF 静态输出还没有 `.symtab`（P28-M4），PE 镜像也没有；现在就做会把 M2 与 M4 耦合起来，且即使未使用也改变输出文件。 |
| 对每个保留节做 GNU `__start_<name>`/`__stop_<name>` | 需要 P28-M3 的节保留/重命名；四节折叠还没有这些节。 |
| 被引用的节缺失时报错 | 迫使内核为每种配置写 `#ifdef`/条件汇编；零长度范围是 `ld` 的既有惯例，能让循环保持安全。 |
| 用逐符号 CLI（`--defsym`、`--provide`）代替固定集合 | OS 需要一个规范、始终存在的契约；CLI 条目增加无消费者的公开面，且让每个内核构建脚本各不相同。 |
| 只实现 ELF，让 PE 保持未定义 | ADR-0222/TC-311 已确立 32 位与 64 位静态输出的 ELF/PE 对齐；`link_pe.c` 中有相同的布局数据，对齐成本很低。 |

## 4. 影响

**正面**

- 内核可以直接用链接器提供的符号在 ELF 与 PE 输出上清零 `.bss`、计算 PMM 空闲范围并设置 VMM 权限。
- 无 CLI 选项、无新诊断、无符号表；不使用这些名字的构建逐字节一致。
- 现有重定位代码原样复用；新逻辑只是一个标志加一趟布局后的解析。

**负面**

- 九个名字成为保留命名空间：同名用户符号会被静默遮蔽（有意为之，匹配 `PROVIDE`）。
- 这些值在输出文件中不可见（没有 `.symtab`），因此调试器或映射文件在 P28-M4 之前无法显示它们。
- `.rodata` vs `.rdata` 是格式相关的映射，调用方必须知晓。
- Mach-O 与 OMF 内核用户仍须硬编码范围。

## 5. 复审触发条件

满足以下任一条件时重新评估本决策：

- 有消费者需要自定义或保留节（`.multiboot`、`.init_array`、`.drivers`）的边界 → 关联 P28-M3 的 `--keep-section`/`__start_<name>` 惯例。
- 有消费者需要符号在输出符号表或映射文件中可见 → P28-M4。
- 出现 Mach-O 或 OMF 内核工作流。
- 下游项目中有真实用户符号与九个名字之一冲突。
- 有消费者需要段级（而非节级）边界或逐段 LMA 范围。

## 6. 依据

- 上游计划：`docs/plan/p28-os-kernel-toolchain.md` §3 M2；下游 `matum` 路线图 T-20。
- ADR-0220（固定 `.text`/`.rodata`/`.data`/`.bss` 折叠）、ADR-0222（32 位格式对齐）、ADR-0240（镜像/LMA 基址与 `LK008` 护栏）。
- 代码：`src/link/link_internal.h`（`LinkSym` 77–88、`LinkImage` 109–145）、`src/link/link_merge.c`（`link_sym_add` 147–192）、`src/link/link_elf_out.c`（`set_section_offsets` 103–157、`link_elf_layout` 159+）、`src/link/link_pe.c`（节布局 90–166、`link_relocs_apply` 168–299）、`src/link/link_main.c`（选项表 399–404、分发 471–488）。
- 诊断：`docs/diagnostics.md`（`LK004`/`LK005`/`LK008` 行）。