---
title: tatum-nm 命令手册（对象符号检查器）
doc_id: REF-NM
version: 0.4
status: Draft
owner: funnyddq
last_reviewed: 2026-12-29
source_of_truth: false
---

# tatum-nm 命令手册（对象符号检查器）

> `tatum-nm` 是第五个、只读的工具链组件：它把已产出的 ELF64/ELF32 可重定位对象文件（`.o`）的符号表打印到 stdout，绝不修改输入。它填补 binutils `nm` 的缺口——此前唯一的符号输出是汇编器的 `-l` 列表附录（ADR-0028），它在汇编时生成，不能读取已有产物。决策与范围见 [ADR-0262](../adr/0262-tatum-nm-symbol-inspector.md)；类型字母映射与输出版式规定在 [design-object-files.md](../design-object-files.md) §13。

## 1. 用法与选项

```text
tatum-nm [options] <file>...
```

| 选项 | 含义 |
| --- | --- |
| `-S`、`--print-size` | 在地址后增加一列大小 |
| `-g`、`--extern-only` | 仅全局/外部符号 |
| `-u`、`--undefined-only` | 仅未定义符号 |
| `-n`、`--numeric-sort` | 按地址升序而非名字排序 |
| `-h`、`--help` | 打印用法并退出 0 |
| `--version` | 打印版本并退出 0 |

- `<file>...` 接受一个或多个可重定位对象文件；每个依次列出。
- 支持 ELF32/ELF64 可重定位对象、小端 Mach-O 64/32 `MH_OBJECT` x86 对象、16/32 位 OMF 对象、独立 i386/AMD64 COFF 对象，以及这些格式的 GNU/SVR4、Microsoft 与 Darwin/BSD 归档（ADR-0262、ADR-0263、ADR-0265、ADR-0283）。COFF 库、导入对象、bigobj、fat/universal Mach-O 与可执行文件仍在本范围之外。
- 独立文件与归档成员按内容魔数而非文件名分派（ELF `7F ELF`、COFF `0x014C`/`0x8664`、小端 Mach-O `0xFEEDFACF`/`0xFEEDFACE`、OMF 首记录 `0x80`）。
- 归档按归档顺序打印成员，每个以 `member-name:` 为头部。有多个输入文件时头部为 `archive-path:member-name:`。过滤器与排序独立应用于每个成员，即使没有匹配的符号也打印头部。损坏的归档或不支持的成员在 stderr 上产生诊断并退出 1。其他输入仍被处理。
- 选项可以任意顺序出现并可以组合（`-gn`、`-Sun`）。文件列表是选项解析后剩下的部分。

## 2. 输出格式

每行一个符号，形如 `<address> [<size>] <type> <name>`：

- 地址与大小是零填充十六进制——ELF64 与 Mach-O 64 为 16 位，ELF32 与 Mach-O 32 为 8 位，纯 16 位 OMF 模块为 4 位（含任一 32 位段时为 8 位）。
- COFF 对 AMD64 与 i386 使用相同宽度。值为节相对（Mach-O 用 `n_value`；OMF 用段内偏移）。没有大小信息的符号在 `-S` 下打印零。
- 大小列只在 `-S` 时出现；它打印 `st_size`（对 tatum 发出的对象为零）。
- 未定义符号打印空格对齐的空白地址，且在 `-S` 下省略大小列（其行与非 `-S` 形式相同）。
- 列表输出到 stdout，在 Windows 上以二进制模式打开，因此 `\n` 绝不会被改写为 `\r\n`；诊断走 stderr。

## 3. 类型字母

绑定 × 节类别映射派生 GNU `nm` 兼容字母：

| 字母 | 含义 |
| --- | --- |
| `T` / `t` | 定义于 `.text`（代码）——大写全局，小写本地 |
| `D` / `d` | 定义于 `.data` |
| `B` / `b` | 定义于 `.bss` |
| `R` / `r` | 定义于 `.rodata`（只读数据） |
| `A` / `a` | 绝对符号 |
| `U` | 未定义（外部引用） |
| `W` | 弱函数（弱 `.text`） |
| `V` | 弱对象（弱 `.data`/`.bss`/`.rodata`） |
| `?` | 任何不支持的情况 |
| `C` | COFF 公共符号，带其声明值 |
| `w` | 未定义 COFF 弱外部符号 |

本地绑定把字母小写（`T`→`t`），全局保持大写，弱按节类别选 `W`/`V`。未定义（`sec == -1`）总是 `U`；绝对（`sec == -2`）是 `A`/`a`。

ELF `.tdata` 打印 `D`/`d`，`.tbss` 打印 `B`/`b`。Mach-O 把 `__text`/指令节映射为 `T`/`t`，`__data` → `D`/`d`，`__bss`/`S_ZEROFILL` → `B`/`b`，`__const` 与其他只读节 → `R`/`r`，`N_ABS` → `A`/`a`，值为 0 的 `N_UNDF` → `U`（非 0 → `C`），弱定义（`N_EXT | N_WEAK_DEF`）→ `W`/`V`，其他打印 `?`。OMF `PUBDEF` 字母按段类名（`CODE`→`T`，`BSS`/`STACK`→`B`，`CONST`/只读→`R`，其余 `D`），`EXTDEF` 打印 `U`，`COMDEF`（`dtype 0x61`）打印 `C`，地址为 `len * align`。

## 4. 排序

默认按名字排序（逐字节 `strcmp`）。`-n` 按地址升序排序，未定义符号排最后；同地址按名字打破平局。

## 5. 示例

给定如下源码，用 `tatum -f elf64` 汇编：

```asm
; nm_basic.asm
bits 64

global exported_func
global exported_data
global exported_bss
global exported_ro
extern unresolved

section .text
exported_func:
    ret
hidden_helper:
    ret

section .data
exported_data:
    dq 0x1234
local_data:
    dq 0

section .rodata
exported_ro:
    db "R", 0
ro_const:
    db "k", 0

section .bss
exported_bss:
    resb 8
bss_buf:
    resb 16
```

```sh
tatum -f elf64 -o nm_basic.o nm_basic.asm
tatum-nm nm_basic.o
```

默认（按名字字母序）：

```text
0000000000000008 b bss_buf
0000000000000000 B exported_bss
0000000000000000 D exported_data
0000000000000000 T exported_func
0000000000000000 R exported_ro
0000000000000001 t hidden_helper
0000000000000008 d local_data
0000000000000002 r ro_const
                 U unresolved
```

`tatum-nm -n nm_basic.o`（地址升序，未定义排最后）：

```text
0000000000000000 B exported_bss
0000000000000000 D exported_data
0000000000000000 T exported_func
0000000000000000 R exported_ro
0000000000000001 t hidden_helper
0000000000000002 r ro_const
0000000000000008 b bss_buf
0000000000000008 d local_data
                 U unresolved
```

`tatum-nm -g nm_basic.o`（仅全局/外部——本地符号 `hidden_helper`、`local_data`、`ro_const`、`bss_buf` 被剔除）：

```text
0000000000000000 B exported_bss
0000000000000000 D exported_data
0000000000000000 T exported_func
0000000000000000 R exported_ro
                 U unresolved
```

`tatum-nm -u nm_basic.o`（仅未定义）：

```text
                 U unresolved
```

`tatum-nm -S nm_basic.o`（大小列；tatum 发出的对象携带 `st_size = 0`，未定义符号省略大小）：

```text
0000000000000008 0000000000000000 b bss_buf
0000000000000000 0000000000000000 B exported_bss
0000000000000000 0000000000000000 D exported_data
0000000000000000 0000000000000000 T exported_func
0000000000000000 0000000000000000 R exported_ro
0000000000000001 0000000000000000 t hidden_helper
0000000000000008 0000000000000000 d local_data
0000000000000002 0000000000000000 r ro_const
                 U unresolved
```

多个文件按给定顺序列出；没有每文件头部（与 GNU `nm` 处理归档时不同）。

## 6. 退出码与诊断

| 退出码 | 含义 |
| --- | --- |
| `0` | 成功（所有输入已列出） |
| `1` | 运行时错误——输入无法打开或不是受支持的 ELF 对象 |
| `2` | 用法错误——非法选项或无输入文件 |

诊断以 `NM` 前缀走 stderr（`docs/diagnostics.md`）：

| 代码 | 含义 | 退出 |
| --- | --- | --- |
| `NM001` | 非法命令行选项，或无输入文件 | 2 |
| `NM002` | 无法打开输入文件 | 1 |
| `NM003` | 无效的 x86 ELF、COFF、Mach-O 或 OMF 可重定位对象（不支持的内容或损坏） | 1 |
| `NM004` | 不支持的架构或文件类型（非 x86、非重定位、fat/universal 或大端 Mach-O） | 1 |

给出多个文件时，一个文件失败会把退出码设为 `1`，但剩余文件的列出继续。

## 7. 已知限制

- 归档在内存中读取，不解包成员。COFF 库、导入对象、bigobj、fat/universal Mach-O 与大端 Mach-O 不受支持。
- 可执行文件与共享对象不在范围内——工具停留在加载器边界的对象文件一侧。
- 无 DWARF/调试信息解析（Mach-O `N_STAB` 项跳过），无 demangle，无符号化。
- 只读：绝不修改输入（归档索引是单独的 `tatum-ar s` 操作）。
- 大小列对 ELF/COFF 反映 `st_size`；Mach-O 与 OMF 在 `-S` 下总是打印大小 0。

## 8. 参考

- [ADR-0263 — 将 tatum-nm 扩展到 ELF 归档](../adr/0263-tatum-nm-elf-archives.md)
- [ADR-0265 — 将 tatum-nm 扩展到 COFF 对象](../adr/0265-tatum-nm-coff-objects.md)
- [ADR-0283 — P30 Batch 3D：数据/TLS 导入与 Mach-O/OMF 工具](../adr/0283-p30-3d-data-tls-imports-and-macho-omf-tools.md)

- [ADR-0262 — 新增独立的 `tatum-nm` 符号检查工具](../adr/0262-tatum-nm-symbol-inspector.md)
- [design-object-files.md §13 — 符号检查](../design-object-files.md)
- [diagnostics.md](../diagnostics.md)
- [ADR-0028 — 列出符号表与交叉引用附录](../adr/0028-listing-symbols-xref.md)
