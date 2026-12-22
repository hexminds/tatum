---
title: "tatum-link ELF64 `.symtab`/`.strtab` 生成与 DWARF `.debug_*` 透传（L2）"
adr_id: ADR-0247
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-21
category: decision
source_of_truth: true
---

# ADR-0247 tatum-link ELF64 `.symtab`/`.strtab` 生成与 DWARF `.debug_*` 透传（L2）

- **状态**：Accepted（2026-12-17）
- **日期**：2026-12-17
- **范围**：`tatum-link` 对静态 ELF64 `ET_EXEC` 输出提供可选的 `.symtab`/`.strtab` 生成与 DWARF `.debug_*` 节保留及重定位。ELF32、PE、Mach-O、OMF、平铺二进制与动态 ELF 输出不变。
- **前序**：PLAN-P28 §3 M4；ADR-0220（ELF64 链接）、ADR-0240（裸机基址）、ADR-0245（边界符号）、ADR-0246（平铺二进制）；`tatum` DWARF 生成 TC-136/ADR-0101；`matum` 路线图 T-20/T-21/T-22。

## 1. 背景与问题

`tatum -g -f elf64` 已经在可重定位对象中生成 DWARF 3：`.debug_abbrev`、`.debug_info`、`.debug_line`、`.debug_aranges`，各带一张 `.rela.debug_*` 表，其地址字段（`DW_AT_low_pc`/`DW_AT_high_pc`、`DW_LNE_set_address`、aranges `low_pc`）携带针对输入 `.text` **节符号**的 `R_X86_64_64`/`R_X86_64_32` 重定位。但 `tatum-link` 目前：

1. 只映射 `SHF_ALLOC` `SHT_PROGBITS`/`SHT_NOBITS` 输入节（`link_elf.c` 第 1 步），因此每个 `.debug_*` 节都被静默丢弃（`map[target].out < 0` 让读取器也跳过 `.rela.debug_*` 表）。
2. 在链接后的 `ET_EXEC` 中**不生成 `.symtab`/`.strtab`**，因此 `gdb -ex "symbol-file kernel.elf"` 无法解析链接后内核的函数名、地址或回溯。

这阻塞了 `QEMU + GDB` 对 `#PF` 故障、上下文切换与 Ring-3 转换的源码级调试（P28-M4）。本 ADR 确定最小的静态 ELF64 `.symtab` 生成器加上一个带重定位的非 alloc `.debug_*` 透传，而不引入 DWARF 解析器。

## 2. 决策

### D1. `tatum-link` 上的可选 `-g` / `--emit-symtab`

新增一对 `tatum-link` 选项 `-g`（短）与 `--emit-symtab`（长），为无值同义。默认**关闭**：不带任何标志时，每个现有输出与今天逐字节一致（ADR-0220/0245/0246 输出不受影响）。这复用了 `tatum` 汇编器前端已有的 `-g` 拼写（表示“附加调试信息”）。

### D2. 仅静态 ELF64

`-g` **仅**对静态 ELF64 输出接受。以下组合报告 `LK009`（退出码 2），使调试请求绝不静默降级：

- `-g` 与 `-l` / `--dynamic-linker`（动态 ELF64）；动态符号已通过 `.dynsym` 流动，动态可执行文件的 `.debug_*` 透传推迟；
- `-g` 与 ELF32、COFF/PE、Mach-O、OMF 或 `--oformat=binary` 输入/输出。

现有混用护栏（`LK013` 格式混用、`LK023` 位宽混用）不变。

### D3. `.symtab` + `.strtab` 合成

ELF64 读取器在构建 `LinkImage.syms` 时已读取每个输入符号的真实名字、`st_info`、`st_shndx`、`st_value` 与 `st_size`（目前通过 `link_sym_local_name` 丢弃真实局部名，并丢弃 `st_size`）。在 `-g` 下，读取器额外记录每个符号的忠实调试记录（见 D9），以便写出合并后的 `.symtab`：

- `.symtab[0]` 是 NULL 条目；`.strtab[0]` 是 `'\0'`。
- 对每个非 `STT_SECTION` 输入符号（局部、全局、弱）：生成一个 `Elf64_Sym`，其中
  - `st_name` = **真实名字**在 `.strtab` 中的偏移（去重；局部符号保留真实名，而非合成的唯一键），
  - `st_info` = `(bind << 4) | type`（bind/type 保留自输入），
  - `st_other = 0`，
  - `st_shndx` = 已解析节的输出节头索引，或 `SHN_UNDEF`（0）、`SHN_ABS`（0xfff1）、`SHN_COMMON`（0xfff2），
  - `st_value` = 最终链接值：已定义符号为 `image_base + sec->rva + off`，`SHN_ABS` 为 `off`，未定义为 `0`，`SHN_COMMON` 为对齐，
  - `st_size` = 输入 `st_size`（公共符号保留其大小）。
- `STT_SECTION` 符号**不**重新生成；函数/对象符号足以支撑 GDB 的名字、地址与回溯解析（节符号需求是复审触发条件，而非 M4）。

`.symtab` 节头设置 `SHT_SYMTAB`、`sh_link` → `.strtab`、`sh_info` = 第一个非局部符号的索引、`sh_entsize = 24`。

### D4. `.debug_*` 透传

在 `-g` 下，ELF64 读取器在 alloc 趟之后的**第二趟**把每个真实名以 `.debug_` 开头（`SHT_PROGBITS`、`!SHF_ALLOC`）的输入节映射到按其**真实名**（`tatum` 今天生成的四个：`.debug_abbrev`、`.debug_info`、`.debug_line`、`.debug_aranges`）命名的独立输出节，按输入顺序拼接同名节，与 alloc 节合并完全一致。`tatum` 恰好生成这四个名字；`.debug_` 前缀规则是向前兼容的，并明确排除未来 DWARF 形式可能加入的 `.debug_str`/`.debug_ranges` 等。

输出调试节是**非 alloc**（`sh_addr = 0`、`sh_flags = 0`、`sh_addralign = 1`），放在 alloc 节之后、**每个 `PT_LOAD` 之外**，因此不增加运行时内存镜像，也不增加页对齐成本。

### D5. `.rela.debug_*` 重定位

一旦 D4 映射了调试节，读取器现有的重定位趟（目前跳过 `map[target].out < 0` 的表）原样处理 `.rela.debug_info`/`.rela.debug_line`/`.rela.debug_aranges`。`tatum` 的 ELF DWARF **仅**生成针对输入 `.text` 节符号的 `R_X86_64_64`/`R_X86_64_32`（见 §1）；这些通过现有的 `link_elf_relocs_apply` 计算解析（`S = base + sec->rva + off`，加数已含 `map[shndx].base`），因此重定位后的 `DW_AT_low_pc`/`DW_AT_high_pc`/`DW_LNE_set_address`/aranges 字段持有最终 VMA。调试节**永不作为重定位目标**（不生成 `.debug_*` 节相对重定位），因此其 `rva = 0` 不影响解析。

### D6. 布局与节头

写入器扩展 `link_elf_build()`，在 `-g` 下按序生成：

1. 现有 alloc 节与程序头（不变）；
2. `.debug_*` 节，每个 `sh_offset` = 其文件位置（在 alloc 文件镜像之后、`.symtab` 之前计算）、`sh_addr = 0`；
3. `.symtab`、`.strtab`，最后 `.shstrtab`。

`e_shstrndx` 指向 `.shstrtab` 的新索引；节头表枚举 NULL + alloc + debug + `.symtab` + `.strtab` + `.shstrtab`。不带 `-g` 时，写入器走完全相同的现有路径（无额外节，逐字节一致）。

### D7. `DW_AT_stmt_list` 限制（记录在案）

`tatum` 的 DWARF 写入器把 `DW_AT_stmt_list = 0` 作为**常量**生成（无重定位）。当多个对象的 `.debug_line` 节被拼接时，每个 CU 的 `stmt_list` 仍为 `0`，因此非首个 CU 的行表查找会落到第一个对象的行表。通过 `.symtab` + 重定位后的 `.debug_info`（low/high pc）解析函数名、地址与回溯**不受影响**；只有多文件的*行级*粒度降级。修复它需要 DWARF **生成器**中的节相对重定位（超出 M4 范围）——见 §5。

### D8. 诊断

不新增 `LK` 代码。复用：`LK009`（D2 中的选项门控）、`LK012`（畸形的 `.debug_*` 节或 `.symtab`）、`LK016`（`.rela.debug_*` 中不支持的重定位类型，经由现有 `reloc_kind`）、`LK008`（重定位溢出，经由 `link_elf_relocs_apply`）。

### D9. 数据结构

- `LinkImage` 增加 `bool emit_debug;`（像 `section_first` 一样在输入加载前由 `link_main.c` 设置）和一个并行的 `LinkDbgSym *dbg_syms; size_t n_dbg_syms, cap_dbg_syms;`（`LinkDbgSym { char *name; int sec; uint64_t off; int bind; int type; uint64_t size; bool common; uint64_t common_align; }`），在 `link_image_free()` 中释放。
- `LinkOutSection` 增加 `bool debug;`，让写入器能独立于名字区分 alloc 与 non-alloc 调试节。
- 两个字段**仅**由 ELF64 读取器在 `emit_debug` 下填充；ELF32/COFF/Mach-O/OMF 读取器与合并层不动。

## 3. 替代方案与拒绝理由

| 方案 | 拒绝理由 |
| --- | --- |
| 默认对静态 ELF64 生成 `.symtab` | 破坏每个逐字节精确的 ELF64 黄金样本与“未使用即不变”的非目标；可选 `-g` 保留它们。 |
| 现在就在所有格式（ELF32/PE/Mach-O/OMF）用 `-g` | 把 M4 摊到五个读写器；计划把 M4 限定在 ELF64（内核目标）。ELF32/PE/Mach-O 已有各自的调试路径（TC-136/138/139）。 |
| 也重新生成 `STT_SECTION` 符号 | 增加输出节相对簿记，对函数/回溯解析无 GDB 收益；推迟。 |
| 在链接器中解析 DWARF 以修补 `stmt_list` | 链接器里的 DWARF 解析器是一个子系统；应由生成器生成重定位（复审触发条件）。 |
| 拆分 `--emit-symtab` 专用与 `-g` 专用（有 symtab 无调试节） | 无消费者；单个可选标志同时开启两者可保持最小公开面。 |
| 让调试透传走二进制（`--oformat=binary`）路径 | 平铺镜像没有节/符号表；调试属于配对的 ELF 镜像（ADR-0246 §4 负面）。 |
| 为畸形调试输入新增诊断代码 | `LK012` 已覆盖“节/符号表损坏”；复用可保持代码表稳定。 |

## 4. 影响

**正面**

- `gdb -ex "symbol-file kernel.elf"` 为静态链接的内核解析函数名、地址与回溯，且 `.debug_info`/`.debug_line`/`.debug_aranges` 地址被重定位到最终 VMA。
- 可选：不带 `-g` → 每个现有 ELF64/ELF32/PE/Mach-O/OMF/binary 输出逐字节一致。
- 复用现有重定位应用与节合并机制；无新诊断代码。

**负面**

- `-g` 仅静态 ELF64；动态 ELF64、ELF32、PE 与 Mach-O 调试透传仍是缺口。
- 多文件行级调试受常量 `DW_AT_stmt_list` 限制（D7）。
- 并行的 `dbg_syms` 数组重复了合并层已持有的部分符号元数据。

## 5. 复审触发条件

满足以下任一条件时重新评估本决策：

- 有消费者需要动态 ELF64（`-g` + `-l`）或 ELF32/PE/Mach-O 的 `.symtab` → 扩展 D2。
- GDB 需要 `STT_SECTION` 符号或 `DW_AT_stmt_list` 精确的多文件行信息 → 复审 D3/D7，后者经由 DWARF 生成器的节相对重定位。
- 有消费者需要 `.debug_str`/`.debug_ranges`/`.debug_frame`（DWARF 4/5）→ D4 的 `.debug_` 前缀规则已接纳它们；确认其 `.rela.*` 种类在 `reloc_kind` 内或扩展它。
- 有消费者需要非 ELF64 平铺/`--oformat=binary` 镜像中的 `.symtab` → 超出二进制格式范围；复审。

## 6. 依据

- 上游计划：`docs/plan/p28-os-kernel-toolchain.md` §3 M4；下游 `matum` 路线图 T-20/T-21/T-22。
- ADR-0220（ELF64 链接/重定位）、ADR-0240（裸机基址）、ADR-0245（边界符号）、ADR-0246（平铺二进制）、TC-136/ADR-0101（汇编器中的 DWARF 生成）。
- 代码：`src/link/link_elf.c`（`link_elf_load_mem` ELF64 读取器：alloc 趟 ~558–590、符号趟 ~601–720、重定位趟 ~710–780）、`src/link/link_elf_out.c`（`collect`、`set_section_offsets`、`link_elf_relocs_apply`、`link_elf_build`）、`src/link/link_internal.h`（`LinkImage` 110–152、`LinkOutSection`、`LinkSym`）、`src/link/link_main.c`（选项表 ~402–409、分发 ~813–855）、`src/dwarf.c`（`put_patch_addr`/`addr_reloc`/`commit_section`/`dwarf_emit_elf`）。
- 诊断：`docs/diagnostics.md`（`LK008`/`LK009`/`LK012`/`LK016` 行）。