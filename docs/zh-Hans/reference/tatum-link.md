---
title: tatum-link 命令手册（PE32+/PE32、ELF64/ELF32、Mach-O、OMF/MZ 链接器）
doc_id: REF-LINK
version: 0.7
status: Draft
owner: funnyddq
last_reviewed: 2026-12-30
source_of_truth: false
---

# tatum-link 命令手册（PE32+/PE32、ELF64/ELF32、Mach-O、OMF/MZ 链接器）

> `tatum-link` 是跨链接器：在任何宿主上读取 `tatum -f` 产出的可重定位对象，并发出可执行文件或扁平映像。COFF `win64`/`win32` → PE32+/PE32；ELF `elf64`/`elf32` → Linux x86-64/x86 `ET_EXEC`；Mach-O `macho64`/`macho32` → macOS `MH_EXECUTE`；16 位 OMF → DOS MZ EXE 或 `.COM`，32 位 OMF → PE32。权威设计见 [design-linker.md](../design-linker.md)。

## 1. 用法与选项

```text
tatum-link [options] object...
```

| 选项 | 含义 |
| --- | --- |
| `--target=kex` | 从 AMD64 COFF 对象发出静态 KEX v2 可执行文件。要求 `--image-base` 与 `-e`。 |
| `-o <file>` | 输出可执行文件（必需） |
| `-e <symbol>` | 入口符号（除非 `--oformat=binary`，否则必需） |
| `-l <name>` | 库：DLL / 共享对象 / 静态 `.lib`（可重复） |
| `-L <dir>` | 库搜索目录（可重复） |
| `--subsystem <name>` | `console`（默认）、`windows`、`efi_application`、`efi_boot_service_driver`、`efi_runtime_driver` —— 仅 PE 输出 |
| `--image-base <address>` | 基址（各格式默认值见下表） |
| `--lma-base <address>` | 仅 ELF 静态：物理加载地址（`PT_LOAD p_paddr`）；默认等于 `--image-base` |
| `--dynamic-linker <path>` | ELF 解释器路径 |
| `--oformat <fmt>` | 输出格式；仅 `binary`（扁平原始映像） |
| `--section-first <name>` | 把某节放最前并保留其名字（可重复，仅 binary 输出） |
| `-T`、`--script <file>` | 声明式链接脚本（静态 ELF64/ELF32 或 ELF/COFF 输入的 `--oformat=binary`；最多一个） |
| `--keep-section <name>` | 保留指定输入节的原名并按需合成 `__start_<stem>`/`__stop_<stem>` 边界符号（可重复） |
| `-g`、`--emit-symtab` | 透传调试信息：静态 ELF64/ELF32 发出 `.symtab`/`.strtab` 与 `.debug_*`，静态 PE32+/PE32 保留 `.debug$S`/`.debug$T`（动态、Mach-O、OMF、KEX 与 binary 输出被拒绝） |
| `-h`、`--help` | 打印用法并退出 0 |
| `--version` | 打印版本并退出 0 |
| `-shared` | PE32/PE32+：发出 DLL（`IMAGE_FILE_DLL`、`.edata` 导出，隐含 `--reloc`）；ELF64：发出带导出 `.dynsym` 的 `ET_DYN` 共享对象 |
| `-pie` | 仅 ELF64：`ET_DYN` 位置无关可执行文件（必须 `-e`） |
| `--reloc` | 仅 PE：发出 `.reloc` 基址重定位表（ASLR） |
| `--export <name>` | 导出符号（可重复、保持顺序；PE DLL 或 ELF64 `-shared`） |
| `--def <file>` | 从 MSVC `.def` 子集读取 PE DLL 导出（配合 `-shared`） |
| `--soname <name>` | 仅 ELF64 `-shared`/`-pie`：`DT_SONAME` 字符串 |

`-l`、`-L` 与 `--section-first` 可重复。输入格式与位宽**从第一个对象的魔数嗅探**——没有 `-f`/`--format` 选项；对象文件决定目标。

## 2. 输入 → 输出矩阵

| 输入对象（`tatum -f`） | 输出 | 默认映像基址 |
| --- | --- | --- |
| `win64`（COFF AMD64） | PE32+ | `0x140000000` |
| `win32`（COFF I386） | PE32 | `0x400000` |
| `elf64` | ELF64 x86-64 `ET_EXEC` | `0x400000` |
| `elf32` | ELF32 x86 `ET_EXEC` | `0x08048000` |
| `macho64` | Mach-O 64 `MH_EXECUTE` | `0x100000000` |
| `macho32` | Mach-O 32 `MH_EXECUTE` | `0x1000` |
| `omf`（16 位） | DOS MZ EXE，若 `-o` 以 `.com` 结尾则为 `.COM` | `0x400000` |
| `omf`（32 位） | PE32 | `0x400000` |

一次链接内不得混用格式（`LK013`），也不得混用 16/32/64 位对象（`LK023`）。`--oformat=binary` 只接受 ELF 与 COFF 对象，并把映像基址设为 `0`。

动态数据与 TLS 导入（ADR-0283 D1–D3）：PE 把 `__imp_<name>` 解析为 IAT 槽 VA，不生成 `.text` 跳转桩；ELF64 仅当全部引用为 `GOTPCREL` 时导入 `OBJECT` 符号（清零 `.got` 槽 + `.rela.dyn` 中的 `R_X86_64_GLOB_DAT`，不生成 `.plt` 桩）；Mach-O 通过 8 字节 `__got` 指针槽与立即 `POINTER` 绑定导入 `OBJECT` 导出，不生成 `__stubs` 项。TLS 导入与直接 ELF 数据引用报 `LK017`。

ELF64 本地执行 TLS（ADR-0283 D4/D5）：`.tdata`/`.tbss` 输入保留 `SHF_TLS`/`STT_TLS`，链接器生成 `PT_TLS` 并解析 `R_X86_64_TPOFF32`（`wrt ..tpoff`）；`-shared`/`-pie` 以 `LK035` 拒绝本地执行 TLS。

## 3. 选项详解

### 3.1 入口与输出

- `-o` 必需（否则 `LK009`）。`-e` 除 `--oformat=binary` 外必需（扁平映像无需入口点）；`-e <symbol>` 必须指向一个已定义符号（缺失或未定义则 `LK010`）。
- PE 的入口写为 RVA；ELF/Mach-O 为 `vaddr = image_base + file_off`。

### 3.2 `-l` — 库

`-l <name>` 的含义取决于目标格式：

- **PE（COFF/32 位 OMF）**：DLL 导入。`-l kernel32` 依次搜索 `-L` 目录、`%SystemRoot%\System32`、当前目录，接受 `kernel32` 或 `kernel32.dll`；未定义符号按导出表解析，生成 ILT/IAT 与 `FF 25` 跳转桩。转发导出只做字符串校验。
- **ELF**：共享对象，回退到静态归档。名字依次解析为 `name`、`lib<name>.so`、`lib<name>.so.6`、`lib<name>.so.1`（在 `-L` 目录与标准 `/lib64`/`/usr/lib`… 集合中）；静态归档尝试 `lib<name>.a`/`<name>.a`。只通过 `.plt`/`.got.plt` 导入函数符号（数据与 TLS 导入报告 `LK017`）。
- **Mach-O**：dylib。`-l system`（也接受 `System`/`libSystem`）解析到 `/usr/lib/libSystem.B.dylib`；其他名字在 `/usr/lib` 等处尝试 `<name>.dylib`、`lib<name>.dylib`、`lib<name>.B.dylib`。
- **16 位 OMF**：静态 Microsoft Library（`.lib`），其 OMF 成员按需拉入。32 位 OMF 在名字不带 `.dll` 后缀时接受 `.lib`（静态），带后缀时接受 DLL 导入。

`-L <dir>` 前置一个搜索目录（可重复，按序搜索）。

### 3.3 `--subsystem`、`--image-base`、`--lma-base`、`--dynamic-linker`

- `--subsystem <name>` 设置 PE 子系统：`console`（`3`，默认）、`windows`（`2`）、
  `efi_application`（`10`）、`efi_boot_service_driver`（`11`）、`efi_runtime_driver`（`12`）；
  其它名字报 `LK009`（退出码 2）。仅对 PE32+/PE32 输出有效（对 ELF/Mach-O、16 位 OMF、`-T`、
  `--oformat=binary` 与 KEX 报 `LK009`）。三个 `efi_*` 值写入 UEFI 映像使用的 PE 格式
  `IMAGE_SUBSYSTEM_EFI_*` 编码（UEFI 规范 §4.1）。不传 `-l` 的 PE 链接本来就是零导入映像
  （无 `.idata`，导入/IAT 数据目录为 0）；`--reloc` 产出 `.reloc` `DIR64` 表并清除
  `IMAGE_FILE_RELOCS_STRIPPED`，不传 `--reloc` 时该标志保持置位。`--reloc` 不会因
  `efi_*` 值自动开启：固件可能把映像加载到首选基址之外时请显式传入。
- `--image-base <address>` 覆盖默认基址（见上表）。PE32 基址必须能放进 32 位；ELF 与 Mach-O 基址必须 4 KiB 对齐（Mach-O 还须非零）——否则 `LK009`。
- `--lma-base <address>` 为静态输出设置 ELF `PT_LOAD p_paddr`；默认等于 `--image-base`。仅对静态 ELF 有效（动态或非 ELF 报 `LK009`）。
- `--dynamic-linker <path>` 设置 ELF 解释器；默认 `/lib64/ld-linux-x86-64.so.2`（64 位）或 `/lib/ld-linux.so.2`（32 位）。仅 ELF 输出。

### 3.4 `--oformat=binary` 与 `--section-first`

- `--oformat binary` 发出扁平原始映像（无头部），仅来自 ELF 或 COFF 对象，映像基址 `0`。
- `--section-first <name>`（可重复）把指定节放最前并保留其名字；仅 binary 输出。在其他地方无效（`LK009`）。
- `binary` 输出不接受 `-l`、`--subsystem`、`--lma-base`、`--dynamic-linker` 或 `--emit-symtab`（`LK009`）。

### 3.5 `-T` / `--script` 与 `--keep-section`

`-T <file>` 选择声明式布局子集（ADR-0279，[design-linker.md](../design-linker.md) §24）：

```text
ENTRY(_start)
SECTIONS {
  . = 0x400000;
  .text 0xFFFFFFFF80001000 : { *(.text) }
  stack_top = . + 0x2000;
  .rodata : { *(.rodata) }
  .data AT(0x100000) : { *(.data) }
  .bss : { *(.bss) }
}
```

支持：`ENTRY(sym)`、带每个输出节 VMA 的 `SECTIONS`、`AT(LMA)`、`ALIGN(N)`、
首个匹配输入模式（`*(.text .text.* *)`）、`.`/符号赋值以及 64 位无符号表达式
（`ALIGN`、一元 `+/-`、`* / % + - << >> & ^ |`）。
显式 VMA 必须满足有效对齐（`LK033`）；VMA/LMA 范围不得重叠（`LK033`）；
未被认领的输入节报 `LK032`。
脚本符号为绝对符号（`SHN_ABS`），与强输入定义冲突报 `LK004`，`-e` 覆盖 `ENTRY`。
静态 ELF 为每个非空输出节发出一个 `PT_LOAD`，文件偏移与 VMA 页同余；
扁平二进制按 LMA 升序写出非 NOBITS 节，重定位与符号使用 VMA。

门控：`-T` 要求静态 ELF64/ELF32 或 ELF/COFF 输入的 `--oformat=binary`，
并拒绝 `-l`、`--dynamic-linker`、`-g`、`--lma-base`、`--section-first`、
PE/Mach-O/OMF/KEX（`LK009`，退出码 2）。ELF 输出要求 `-e` 或 `ENTRY`（`LK009`）；
binary 入口保持可选。

`--keep-section <name>`（可重复、保持顺序）在扁平二进制或静态 ELF 输出中
按真实名字保留指定输入节，并按需合成 `__start_<stem>` / `__stop_<stem>`
边界符号（PROVIDE 语义；stem 去掉前导 `.`，其余非 `[A-Za-z0-9_]` 映射为 `_`，
例如 `.drivers` → `__start_drivers`/`__stop_drivers`）。两个名字共享 stem 报 `LK032`。
配合 `-T` 时，脚本必须把 `*(<name>)` 路由到名为 `<name>` 的输出节（`LK032`）。
`--keep-section` 对 PE/Mach-O/OMF/KEX 与动态 ELF 被拒绝（`LK009`）。

### 3.6 `-g` / `--emit-symtab`

- **静态 ELF64/ELF32**：发出 `.debug_*` 节（非可分配、`sh_addr = 0`、重定位回填到最终 VMA）以及 `.symtab`/`.strtab`（ELF64 为 24 字节 `Elf64_Sym`，ELF32 为 16 字节 `Elf32_Sym`）。
- **静态 PE32+/PE32**：把 `.debug$S`/`.debug$T` 保留为只读信息节（特征码 `0x40000240`，位于 `.idata` 之后），其 `SECREL`/`SECTION` 重定位按最终节地址与节号回填；不生成 PDB。
- 动态链接（`-l`）、Mach-O、OMF、`--target=kex`、`-T`/`--script` 与 `--oformat=binary` 仍被拒绝（`LK009`，退出码 2）。格式门控消息为 `--emit-symtab is only valid for ELF or PE output`。不带 `-g` 时输出逐字节不变，调试输入节被丢弃。

### 3.7 `-shared`、`-pie`、`--reloc`、`--export`、`--def`、`--soname`（ADR-0280）

- **`-shared`** —— PE32/PE32+：发出带 `IMAGE_FILE_DLL` 与 `.edata` 导出目录的 DLL，隐含 `--reloc`；ELF64：发出 `ET_DYN` 共享对象。无 `--export`/`--def` 时 PE DLL 的导出目录为空；ELF64 `-shared` 在未给 `--export` 时导出全部 `STB_GLOBAL`/`STB_WEAK` 已定义符号。
- **`-pie`** —— 仅 ELF64：`ET_DYN` 不可抢占可执行文件；必须 `-e`。`-shared` 与 `-pie` 互斥（`LK009`）。
- **`--reloc`** —— PE32/PE32+：追加 `.reloc` 表（数据目录 5），对绝对 VA 重定位写 `DIR64`（PE32+）或 `HIGHLOW`（PE32）条目，并清除 `IMAGE_FILE_RELOCS_STRIPPED`。无绝对重定位时 PE 输出与原先逐字节一致。
- **`--export <name>`** —— 可重复、保持顺序。PE DLL：以同名导出已定义符号；ELF64 `-shared`：限定导出的动态符号集。`--export` 需要 PE 或 ELF64 `-shared`（`LK009`）。
- **`--def <file>`** —— 仅 PE DLL（配合 `-shared`）：MSVC `.def` 子集，支持 `LIBRARY`、`EXPORTS`、`;` 注释与 `name[=internal][ @ordinal][ DATA]`；未指定序号的导出按从 1 开始的最小空闲序号分配；转发导出（`file.func`）被拒绝（`LK034`）。
- **`--soname <name>`** —— 仅 ELF64 `-shared`/`-pie`：`DT_SONAME`（`-shared` 默认取输出文件名基本名；`-pie` 仅在显式给出时写入）。
- 门控（`LK009`，退出码 2）：这些选项对 Mach-O、OMF、KEX、`--oformat=binary`、`-T`/`--script`、`--keep-section` 拒绝；`--reloc`/`--def` 对 ELF 拒绝；`-pie`/`--soname` 对 PE 拒绝；无 PE `-shared` 的 `--def`；无 PE/ELF64 `-shared` 的 `--export`；ELF32 上的 `-shared`；与 `-shared`/`-pie`/`--reloc` 同用的 `--lma-base`/`--section-first`；无 `-shared`/`-pie` 的 `--soname`。
- `-shared`/`-pie` 中无法表达为动态重定位的重定位报告 `LK035`；未定义的入口/导出报告 `LK010`。

## 4. 示例

ELF64 静态可执行文件：

```asm
; prog.asm
bits 64
global _start
section .text
_start:
  mov eax, 60
  mov edi, 42
  syscall
```

```sh
tatum -f elf64 -o prog.o prog.asm
tatum-link -o prog -e _start prog.o
```

链接 libc 的 ELF64，带显式解释器：

```sh
tatum-link -o prog -e main -l c -dynamic-linker /lib64/ld-linux-x86-64.so.2 main.o
```

带独立物理加载地址与符号表的 ELF 静态：

```sh
tatum-link -o prog -e _start --lma-base 0x100000 -g prog.o
```

导入系统 API 的 PE64 控制台程序：

```sh
tatum -f win64 -o main.obj main.asm
tatum-link -o app.exe -e main -l kernel32 --subsystem console main.obj
```

PE32 GUI 程序：

```sh
tatum-link -o app.exe -e main --subsystem windows main.obj
```

PE32+ UEFI 应用程序（无宿主导入、可重定位）：

```sh
tatum-link -o app.efi -e EfiMain --subsystem efi_application --reloc main.obj
```

Mach-O 可执行文件：

```sh
tatum -f macho64 -o main.o main.asm
tatum-link -o main -e _main -l system main.o
```

16 位 OMF → `.COM` 与 MZ EXE：

```sh
tatum -f omf -o main.o main.asm
tatum-link -o prog.com -e start main.o      # .com suffix → COM image
tatum-link -o prog.exe -e start main.o      # otherwise MZ EXE
```

带受控节顺序的扁平二进制映像：

```sh
tatum-link -o image.bin --oformat=binary --section-first .text obj1.o obj2.o
```

## 5. 退出码与诊断

| 退出码 | 含义 |
| --- | --- |
| `0` | 成功 |
| `1` | 运行时失败（不可读对象、未定义符号、不支持的重定位、写入失败、…） |
| `2` | 用法错误（非法选项、非法选项组合、缺少 `-o`/`-e`/输入） |

诊断以 `LK` 前缀走 stderr（`docs/diagnostics.md`）：

| 代码 | 含义 |
| --- | --- |
| `LK001` | 无输入对象文件 |
| `LK002` | 对象无法读取或不是有效 COFF |
| `LK003` | COFF machine 既非 AMD64 也非 I386 |
| `LK004` | 符号定义重复 |
| `LK005` | 未定义符号（不在对象、导入 DLL 或静态库中） |
| `LK006` | 导入 DLL 无法打开或不是 PE |
| `LK007` | DLL 导出表损坏，或转发目标无法解析 |
| `LK008` | 不支持的重定位/节特征，或地址越界 |
| `LK009` | 非法命令行选项或组合 |
| `LK010` | 入口符号未找到或未定义 |
| `LK011` | 输出无法打开或写出 |
| `LK012` | 对象不是有效的 ELF64/ELF32 x86 `ET_REL` |
| `LK013` | 一次链接混入 COFF 与 ELF 对象 |
| `LK014` | ELF `-l` 库未找到（既非共享对象也非静态归档）或不是有效 ELF 共享对象 |
| `LK015` | 在已加载的 ELF 共享库中未找到所需导出 |
| `LK016` | 不支持的 ELF 重定位类型（GOT 家族等） |
| `LK017` | 不支持的导入符号（数据导入仅限 ELF64 GOTPCREL/PE `__imp_`/Mach-O data；TLS 不可导入） |
| `LK018` | 对象不是有效的 Mach-O 64/32 x86 `MH_OBJECT` |
| `LK019` | Mach-O dylib 无法打开或不是有效 Mach-O 64 x86-64 dylib |
| `LK020` | 在已加载的 Mach-O dylib 中未找到所需导出 |
| `LK021` | 不支持的 Mach-O 重定位类型或非法重定位字段 |
| `LK022` | Mach-O 布局、dyld 绑定信息或临时签名构造失败 |
| `LK023` | 一次链接混入 16/32 位或 32/64 位对象 |
| `LK024` | OMF 记录损坏（长度、校验和或索引越界） |
| `LK025` | 不支持的 OMF 记录或属性 |
| `LK026` | 不支持的 FIXUPP 形式，或跨段近引用 |
| `LK027` | MZ/COM/OMF 布局失败（段、入口或栈越界） |
| `LK028` | 违反 `.COM` 约束（多段，或入口超过 64 KiB） |
| `LK029` | 静态库无法打开或不是有效归档 |
| `LK030` | 静态库成员与目标格式不匹配 |
| `LK031` | 链接脚本无法打开或存在语法错误（报告路径与行号） |
| `LK032` | 链接脚本语义错误（缺失/重复命令、重复输出节、非法表达式/`ALIGN`、未认领输入、混用 PROGBITS/NOBITS、keep-section 路由或 stem 冲突） |
| `LK033` | 链接脚本布局冲突（显式 VMA 未对齐、VMA/LMA 重叠、`. =` 回退） |
| `LK034` | 导出定义无效（`.def` 语法错误、导出名或序号非法或重复、转发导出、`--export`/`--def` 目标冲突、`--soname` 非法） |
| `LK035` | `-shared`/`-pie` 输出中无法表达为动态重定位的重定位类型（含 `-shared` 中的本地执行 TLS 重定位） |

## 6. 已知限制

- 不**生产**归档库（那是 `tatum-ar`）；链接器只读取。
- 除 `-g` 之外无调试信息（静态 ELF64/ELF32 为 `.symtab`/`.strtab` + `.debug_*`，静态 PE32+/PE32 为 `.debug$S`/`.debug$T`；Mach-O `-g` 延后），无 `.eh_frame_hdr`/personality/LSDA，也不从 `.cfi_*` 生成 PE 展开（PE 展开仍走 MASM `PROC FRAME` 路径），无增量链接。来自 `.cfi_*` 的 ELF `.eh_frame` 输入会被合并（重复 CIE 去重、重写 FDE 指针）并落入 RX 段。ASLR 为可选（`--reloc` / PE `-shared`）；ELF64 `-shared`/`-pie` 不发出 `DT_HASH`/`DT_GNU_HASH`，无版本脚本或可见性属性，也不支持转发 PE 导出（`LK034`）。
- PE：无按序号导入，无延迟加载；Mach-O：无惰性绑定，无链式 fixup，无 arm64。
- 16 位 OMF：无远公共符号，无 4 GByte 段，无 DOS 扩展器输出；32 位 OMF：无 `LOC=11` 48 位指针，32 位模块中无 16 位节。
- ELF/Mach-O 动态链接导入函数，并按上述规则导入数据（PE `__imp_`、ELF64 仅 GOT、Mach-O `__got`）；TLS 符号导入总是报 `LK017`，ELF32 数据导入报 `LK017`。ELF64 TLS 仅支持静态本地执行；动态/initial-exec/TLV TLS 不在范围内，且 `tatum-link` 不拉取 Mach-O 归档成员。
- `-T` 仅支持 ADR-0279 子集：无 `MEMORY`、`PROVIDE`、`KEEP()`、`SORT`、`ASSERT`、`ADDR`/`SIZEOF`、输入符号表达式、GOT/PLT 重定位或动态输出。
- `--subsystem windows` GUI 设置与 `efi_*` UEFI 值只改变头部：`windows` 不提供 WinMain 入口或
  任何 CRT 启动，EFI 值不增加 UEFI Boot Services 导入或 `.efi` 专用输出模式（需要可重定位
  映像时请传 `--reloc`）。

## 7. 参考

静态 KEX 使用 `tatum-link --target=kex --image-base=0x400000 -e _start -o app.kex start.obj app.obj`。
基址必须 4 KiB 对齐且落在用户地址范围内。该目标拒绝库、绝对重定位与不兼容的输出选项。
符号必须在输入内解析。每个加载具有 RX、R 或 RW 权限，头部包含 CRC-32/IEEE 校验和。
输出没有加载器重定位目录。

- [design-linker.md — Tatum 链接器设计](../design-linker.md)
- [ADR-0219 — 链接器引入](../adr/0219-linker-introduction.md)
- [ADR-0220 — ELF64 链接](../adr/0220-elf64-linking.md)
- [ADR-0221 — Mach-O 64 链接](../adr/0221-macho64-linking.md)
- [ADR-0222 — 32 位链接](../adr/0222-32bit-linking.md)
- [ADR-0223 — OMF DOS 链接](../adr/0223-omf-dos-linking.md)
- [diagnostics.md](../diagnostics.md)
