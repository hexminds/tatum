---
title: Tatum 链接器设计（tatum-link：COFF AMD64 → PE32+、ELF64 → ET_EXEC）
doc_id: DESIGN-LINK
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: true
---

# Tatum 链接器设计（tatum-link：COFF AMD64 → PE32+、ELF64 → ET_EXEC）

> 本文档记录 [ADR-0219](adr/0219-linker-introduction.md) 第 1 阶段
> （TC-308）与 [ADR-0220](adr/0220-elf64-linking.md) 第 2 阶段
> （TC-309）的实现契约：`tatum-link` 如何把 `tatum -f win64` 产出的
> COFF AMD64 目标文件链接为 PE32+，以及把 `tatum -f elf64` 产出的
> ELF64 ET_REL 链接为 Linux x86-64 ET_EXEC。后续 Mach-O 64、32 位与
> 16 位阶段在本文件按批次追加，不另立同名设计文档。

## 1. 范围

- 输入：COFF AMD64（`IMAGE_FILE_MACHINE_AMD64 = 0x8664`）或 ELF64
  小端 x86-64 ET_REL；同一链接内不得混用两种格式（`LK013`）。
- 输出：PE32+ 控制台或窗口程序，或固定基址的 ELF64 ET_EXEC。
- PE 动态链接：从未定义符号名解析到 `-l <dll>` 指定 DLL 的导出表，
  生成 ILT/IAT 与 `FF 25` 跳转桩；导出转发（`DLL.Function`）由系统
  加载器解析，链接器只校验转发字符串存在。
- ELF 动态链接：`-l <name>` 指定共享库，解析未定义函数符号为
  `.plt` 桩 + `.got.plt` 槽 + `.rela.plt` 的 `R_X86_64_JUMP_SLOT`，
  立即绑定；只导入函数（数据与 TLS 符号报 `LK017`）。
- 不做：归档库、调试信息、异常/展开表、增量链接、ASLR、
  按序号导入、延迟加载、16 位与 32 位（后续阶段）。

## 2. 模块与数据流

| 模块 | 职责 |
| --- | --- |
| `src/link/link_main.c` | CLI、DLL 搜索、阶段编排、退出码 |
| `src/link/link_coff.c` | COFF 头/节/符号/重定位读取，按节合并 |
| `src/link/link_merge.c` | 输出节、符号表、重定位登记与查找 |
| `src/link/link_import.c` | PE 导出表读取、导入表布局、IAT/桩修补 |
| `src/link/link_pe.c` | 节布局、重定位应用、PE32+ 头部与文件写出 |
| `src/link/link_elf.c` | ELF64 ET_REL 节/符号/RELA 读取，按 flags 合并 |
| `src/link/link_elf_dyn.c` | ELF64 ET_DYN 导出表读取、PLT 导入与动态节建尺寸 |
| `src/link/link_elf_out.c` | ELF64 布局、重定位、程序头/节头与文件写出 |
| `src/link/link_internal.h` | 内部数据模型与跨模块原型 |

流水线：

```
读入 COFF（可多个）
  → 合并 .text/.rdata/.data/.bss 与全局/局部符号
  → 解析未定义符号：先查对象，再查 DLL 导出；生成 .text 桩
  → 布局：固定节序、RVA、文件偏移、入口 RVA
  → 构造 .idata：导入描述符、ILT/IAT、hint/name、DLL 名
  → 应用重定位（ADDR64/ADDR32/ADDR32NB/REL32/SECTION/SECREL）
  → 写 PE32+（头部、节表、节数据、导入目录）
```

ELF64 路径（按输入首 4 字节分派）：

```
读入 ET_REL（可多个；按 sh_flags 合并 .text/.rodata/.data/.bss）
  → 解析未定义符号：查 -l 共享库导出，建 .plt 桩与 .got.plt 槽
  → 布局：固定节序、vaddr = image_base + file_off、入口地址
  → 构造 .interp/.dynsym/.dynstr/.rela.plt/.dynamic
  → 应用重定位（64/PC32/PLT32/32/32S/16/8）
  → 写 ET_EXEC（ELF 头、程序头、节数据、.shstrtab、节头表）
```

## 3. COFF 读入与合并

- 名字：短名（≤8 字节）、`<4 个零><偏移>` 与 `/偏移` 三种写法都接受；
  后者是本仓 COFF writer 与 NASM 的写法。
- 节分类：带 `CNT_CODE` 或名字以 `.text`/`.code` 开头 → `.text`；
  未初始化 → `.bss`；`.rdata`/`.rodata`/`.const` → `.rdata`；
  `.data` → `.data`；其余初始化节并入 `.data`。
- 丢弃：`LNK_REMOVE`、`MEM_DISCARDABLE`、`.debug*`、`.llvm*`、
  `.drectve` 不参与输出，其符号与重定位跳过。
- 对齐：按节特征的高 4 位（1…8192），合并时取最大值；`COMMON`
  符号分配到 `.bss` 并对齐 16。
- 符号：全局/弱/局部；局部符号用 `@<对象序号>.<符号序号>` 生成
  唯一内部名，避免跨对象冲突；强定义重复报 `LK004`。
- 重定位：`ADDR64`、`ADDR32`、`ADDR32NB`、`REL32`、`SECTION`、
  `SECREL`；其余类型报 `LK008`。加数从字段读回，符合 COFF 语义。
- COMDAT 报 `LK008`，不做合并去重。

## 4. PE32+ 布局

- 节序固定为 `.text → .rdata → .data → .bss → .idata`，空节不写进
  文件（`.text` 例外）；自定义节追加在末尾。
- 默认 ImageBase `0x140000000`，SectionAlignment `0x1000`，
  FileAlignment `0x200`；头区按实际节数计算并对齐到 `FileAlignment`。
- 每个节的文件偏移按 `FileAlignment` 对齐；`.bss` 不占文件字节。
- `SizeOfImage` 取最后一个节结束地址按 `SectionAlignment` 向上对齐。
- 入口：`-e <symbol>` 必须指向已定义符号，RVA = 节 RVA + 节内偏移。
- 头部：PE32+ magic `0x20B`，可选头 `0xF0`，16 个数据目录；
  导入目录索引 1，IAT 索引 12；时间戳与校验和写 0，保证可复现。
- 特征：`EXECUTABLE_IMAGE | LARGE_ADDRESS_AWARE | RELOCS_STRIPPED`
  （`0x0023`）；Subsystem 默认 console（3），可改 windows（2）。

## 5. 导入与跳转桩

- DLL 搜索：先 `-L` 目录，再 `%SystemRoot%/System32`，最后当前目录；
  名字可带或不带 `.dll`。
- 导出表：解析 PE32/PE32+ 的导出目录、名字表、序号表与函数表；
  转发导出（函数 RVA 落在导出目录范围内）只校验字符串可读。
- 每个未定义符号在 `.text` 末尾生成 6 字节桩
  `FF 25 <RIP 相对位移>`，指向 `.idata` 中的 IAT 槽；调用点的
  `REL32` 重定位指向桩。
- `.idata` 顺序：导入描述符 → 每组 ILT → 每组 IAT → hint/name →
  DLL 名。ILT/IAT 槽存 hint/name 的 **RVA**，描述符字段同样存 RVA。
- 导入目录大小 = `(DLL 组数 + 1) * 20`；IAT 目录覆盖全部 IAT 数组。

## 6. 重定位

- `ADDR64`：写 64 位 VA；`ADDR32`：写 32 位 VA 并检查溢出；
  `ADDR32NB`：写 RVA；`REL32`：`S + A - (P + 4)`，检查 int32；
  `SECTION`：写 1 起的节号；`SECREL`：写目标节内偏移。
- 绝对符号（COFF 节号 -1）按常量处理；未定义且无法导入报 `LK005`。
- 写入越界或位移溢出报 `LK008`，不静默截断。

## 7. 诊断与退出码

| 码 | 含义 |
| --- | --- |
| LK001 | 没有输入目标文件 |
| LK002 | 目标文件无法读取或不是合法 COFF |
| LK003 | 机器类型不是 AMD64 |
| LK004 | 符号重复定义 |
| LK005 | 未定义符号（对象与 DLL 均未提供） |
| LK006 | 导入 DLL 打不开或不是 PE |
| LK007 | DLL 导出表损坏或转发无法解析 |
| LK008 | 不支持的重定位/节特性或地址越界 |
| LK009 | 命令行选项非法 |
| LK010 | 入口符号未找到或未定义 |
| LK011 | 输出文件打不开或写入失败 |
| LK012 | 目标文件不是合法的 ELF64 x86-64 ET_REL |
| LK013 | 输入的 COFF 与 ELF 目标文件混用 |
| LK014 | ELF 动态库打不开或不是合法的 ELF64 x86-64 ET_DYN |
| LK015 | 已加载的 ELF 动态库里找不到所需的导出符号 |
| LK016 | 不支持的 ELF 重定位类型（GOT 系列等） |
| LK017 | 不支持数据或 TLS 符号导入 |

退出码：`0` 成功、`1` 链接错误、`2` 用法错误；诊断一律 stderr，
格式沿用 `file:line:col: error|warning|note:`，工具级错误用
`tatum-link` 作为伪文件名。

## 8. 已知限制

- 固定基址且不生成 `.reloc`，不启用 ASLR。
- 不链接 CRT，入口由用户指定，不调用全局构造；需要 `ExitProcess`
  一类系统 API 时显式 `-l kernel32`。
- 不解析 `.lib` 导入库，只读 DLL 导出表；不按序号导入。
- 不做归档库、共享库、调试信息、异常/展开表。
- 空节不写进 PE；`SECTION` 重定位引用空节时没有实际意义。
- 只支持 x86-64；32 位与 16 位在后续阶段补。

## 9. 验证

- `test_link_coff`：COFF 读取、重定位、未定义符号与机器类型错误。
- `test_link_merge`：节对齐合并、全局/局部符号、重复定义与未定义。
- `test_link_pe`：PE32+ 头部/节表、可复现性、假 DLL 导入与桩。
- `link_pe64_e2e`（仅 Windows）：汇编 → 链接 → 运行，断言退出码 42
  与 `kernel32.dll`/`ExitProcess` 导入；非 Windows 以 77 跳过。
- `test_link_elf`：ELF64 ET_REL 合并、局部符号唯一名、64/PC32/32/32S/16/8
  重定位、ET_EXEC 头字段与可复现性；GOT 系列报 `LK016`，非 ET_REL 报
  `LK012`。
- `test_link_elf_dyn`：假 ET_DYN 的导出查询、PLT/GOT/`.rela.plt`/
  `.dynamic` 内容、缺符号 `LK015`、数据符号 `LK017`、非法库 `LK014`。
- `elf64_e2e`（仅 Linux）：汇编 → 静态链接 → 运行（退出码 42）；再以
  `-l c` 动态链接 glibc，断言 `PT_INTERP`/`PT_DYNAMIC`、动态节与
  `DT_NEEDED`，运行（退出码 42）；覆盖 `LK005/LK009/LK010/LK012/LK013/LK014`。
- 全量 Debug/Release CTest 与文档门禁按 `AGENTS.md` §2.2 执行。

## 10. ELF64 读入与合并

- 输入判定：首 4 字节为 `7F 45 4C 46` 走 ELF64；其余按 COFF 处理。
  要求 `ELFCLASS64`、`ELFDATA2LSB`、`ET_REL`、`EM_X86_64`，否则 `LK012`。
- 节分类只依据 `sh_flags`：`SHF_EXECINSTR` → `.text`；`SHF_WRITE` →
  `.data`；`SHT_NOBITS` → `.bss`；其余可分配节 → `.rodata`。非
  `SHF_ALLOC` 节（调试、注释）丢弃。
- 符号：`STT_SECTION` 不登记为独立符号，重定位时按“目标输出节基址 +
  输入节基址 + 加数”换算；未定义全局/弱符号保留原名，局部符号用
  `@<对象序号>.<符号序号>` 唯一化；`SHN_ABS` 按常量，`SHN_COMMON`
  分配到 `.bss`。
- 重定位：读 `SHT_RELA`（24 字节，`r_info = sym << 32 | type`）；映射
  `R_X86_64_64/PC32/PLT32/32/32S/16/8`，GOT 系列与未知类型报 `LK016`。
- 目标节未参与链接的 RELA 表整段跳过。

## 11. ELF64 布局与动态链接

- 默认 ImageBase `0x400000`，`--image-base` 可改，但必须 4 KiB 对齐
  （否则 `LK009`）；`vaddr = image_base + file_off`。节序：`.interp → .text → .plt → .rodata → .data →
  .got.plt → .dynsym → .dynstr → .rela.plt → .dynamic → .bss`。
- 两个 `PT_LOAD`：R+X 段从文件 0 开始，覆盖头、`.interp`、`.text`、
  `.plt`、`.rodata`；R+W 段从下一个 0x1000 边界开始，覆盖 `.data`、
  `.got.plt`、动态节与 `.bss`。`.bss` 只计 `p_memsz`。
- 动态链接时另加 `PT_INTERP`、`PT_DYNAMIC` 与 `PT_GNU_STACK`；解释器
  由 `--dynamic-linker` 指定，默认 `/lib64/ld-linux-x86-64.so.2`。
- `.got.plt` 前 3 个槽保留，导入槽从第 4 个开始；每个导入的 `.plt`
  桩为 `FF 25 <disp32>`，指向对应 GOT 槽。
- `.dynamic` 写 `DT_NEEDED`、`DT_PLTGOT`、`DT_STRTAB`、`DT_SYMTAB`、
  `DT_STRSZ`、`DT_SYMENT`、`DT_PLTRELSZ`、`DT_PLTREL`、`DT_JMPREL`、
  `DT_BIND_NOW`、`DT_FLAGS(DF_BIND_NOW)` 与 `DT_NULL`；不写 `DT_RELA`
  系列（没有 `.rela.dyn`）。
- 共享库搜索：先 `-L` 目录，再 `/lib64`、`/usr/lib64`、
  `/lib/x86_64-linux-gnu`、`/usr/lib/x86_64-linux-gnu`、`/lib`、`/usr/lib`；
  候选名为原名、`lib<name>.so`、`lib<name>.so.6`、`lib<name>.so.1`，
  跳过非 ELF 文件（如链接脚本）。`SONAME` 优先作为 `DT_NEEDED`。
- 导出查询按名线性扫描 `SHT_DYNSYM`；无节头时用 `PT_DYNAMIC` +
  `DT_HASH`/`DT_GNU_HASH` 求符号数量。只导入 `FUNC`/`NOTYPE`/`IFUNC`。

## 12. ELF64 重定位

- `R_X86_64_64`：`S + A`；`R_X86_64_PC32`/`PLT32`：`S + A - P`；
  `R_X86_64_32`：`S + A` 且必须落在 `[0, 2^32)`；`32S`：int32；
  `16`/`8`：按无符号/有符号范围检查后截断。
- 导入函数的 `PLT32` 在符号解析后指向 `.plt` 桩，因此与普通 PC32
  使用同一公式；导出函数调用不经过 GOT。
- 溢出与写入越界报 `LK008`；未定义符号在导入解析阶段报 `LK005`。
- 不输出 `.symtab`；节头表与 `.shstrtab` 放文件末尾，不进入任何段。
