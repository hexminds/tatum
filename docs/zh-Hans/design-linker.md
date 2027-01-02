---
title: Tatum 链接器设计（tatum-link：PE32+/PE32、ELF64/ELF32、Mach-O 64/32、OMF/MZ）
doc_id: DESIGN-LINK
version: 0.40
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
category: design
source_of_truth: true
---

# Tatum 链接器设计（tatum-link：PE32+/PE32、ELF64/ELF32、Mach-O 64/32、OMF/MZ）

> 本文档记录 [ADR-0219](adr/0219-linker-introduction.md) 第 1 阶段（TC-308）、[ADR-0220](adr/0220-elf64-linking.md) 第 2 阶段（TC-309）、[ADR-0221](adr/0221-macho64-linking.md) 第 3 阶段（TC-310）与 [ADR-0222](adr/0222-32bit-linking.md) 第 4 阶段（TC-311）的实现契约：`tatum-link` 如何把 `tatum -f win64/win32` 产出的 COFF 目标文件链接为 PE32+/PE32、把 `tatum -f elf64/elf32` 产出的 ELF ET_REL 链接为 Linux x86-64/x86 ET_EXEC，以及把 `tatum -f macho64/macho32` 产出的 Mach-O MH_OBJECT链接为 macOS MH_EXECUTE，以及把 `tatum -f omf` 产出的 16 位OMF 链接为 DOS MZ EXE 或 `.COM`（[ADR-0223](adr/0223-omf-dos-linking.md)，TC-312）。16 位阶段在本文件按批次追加，不另立同名设计文档。

## 1. 范围

- 输入：COFF AMD64（`0x8664`）或 I386（`0x014C`）、ELF64/ELF32 小端 x86 ET_REL、Mach-O 64/32 小端 x86 MH_OBJECT，或 16/32 位 OMF（32 位见 §17）；同一链接内不得混用这些格式（`LK013`），也不得混用 16/32/64 位（`LK023`）。
- 输出：PE32+/PE32 控制台或窗口程序、固定基址的 ELF64/ELF32 ET_EXEC、固定基址的 Mach-O 64/32 MH_EXECUTE，或 DOS MZ EXE /`.COM`（16 位 OMF 输入）、PE32（32 位 OMF 输入）。
- PE 动态链接：从未定义符号名解析到 `-l <dll>` 指定 DLL 的导出表，生成 ILT/IAT 与 `FF 25` 跳转桩；导出转发（`DLL.Function`）由系统加载器解析，链接器只校验转发字符串存在。
- ELF 动态链接：`-l <name>` 指定共享库，解析未定义函数符号为 `.plt` 桩 + `.got.plt` 槽 + `.rela.plt` 的 `R_X86_64_JUMP_SLOT`，立即绑定；只导入函数（数据与 TLS 符号报 `LK017`）。
- Mach-O 动态链接：`-l system`（或 `System`/`libSystem`）解析到 `/usr/lib/libSystem.B.dylib`；未定义函数生成 `__stubs` 的 `FF 25 disp32` 桩与 `__got` 槽，由 `LC_DYLD_INFO_ONLY` 的立即绑定 opcodes 在加载时回填；只导入函数（数据与 TLS 报 `LK017`）。
- Mach-O 两种形态都写 `LC_LOAD_DYLINKER`、`LC_MAIN`、`LC_BUILD_VERSION` 与 ad-hoc 代码签名（`LC_CODE_SIGNATURE`）。
- 不做：归档库、调试信息、异常/展开表、增量链接、ASLR、按序号导入、延迟加载、Mach-O 惰性绑定/`chained fixups`/arm64、16 位 far common；32 位 OMF 不做 4 GByte 段、`LOC=11` 48 位指针、`LOC=1/2` 与 DOS 扩展器输出（§17）。归档库的**产出**由独立工具 `tatum-ar` 负责（ADR-0226/0227，§18）；链接器只读取。

## 2. 模块与数据流

| 模块 | 职责 |
| --- | --- |
| `src/link/link_main.c` | CLI、DLL/共享库/静态库搜索、阶段编排、退出码 |
| `src/link/link_coff.c` | COFF（AMD64/I386）头/节/符号/重定位读取，按节合并 |
| `src/link/link_merge.c` | 输出节、符号表、重定位登记与查找 |
| `src/link/link_import.c` | PE 导出表读取、导入表布局、IAT/桩修补 |
| `src/link/link_pe.c` | 节布局、重定位应用、PE32+/PE32 头部与文件写出 |
| `src/link/link_elf.c` | ELF64/ELF32 ET_REL 节/符号/RELA/REL 读取，按 flags 合并 |
| `src/link/link_elf_dyn.c` | ELF64/ELF32 ET_DYN 导出表读取、PLT 导入与动态节建尺寸 |
| `src/link/link_elf_out.c` | ELF64/ELF32 布局、重定位、程序头/节头与文件写出 |
| `src/link/link_macho.c` | Mach-O 64/32 MH_OBJECT 节/符号/重定位读取与合并 |
| `src/link/link_macho_dyn.c` | Mach-O MH_DYLIB 导出读取、`__stubs`/`__got` 导入 |
| `src/link/link_macho_out.c` | MH_EXECUTE 布局、bind opcodes、ad-hoc 签名与写出 |
| `src/link/link_lib.c` | Microsoft Library 归档读取与 16/32 位 OMF 成员按需拉取 |
| `src/link/link_sha256.c` | CodeDirectory 页哈希用的 C11 SHA-256 |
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

Mach-O 64 路径（按输入首 4 字节分派）：

```
读入 MH_OBJECT（可多个；按 segname/sectname 与属性归并四类节）
  → 解析未定义符号：查 -l dylib 的 nlist 导出，建 __stubs 桩与 __got 槽
  → 布局：__PAGEZERO → __TEXT → __DATA → __LINKEDIT，入口文件偏移
  → 生成 LC_LOAD_DYLIB/LC_DYLD_INFO_ONLY 立即绑定 opcodes
  → 应用重定位（UNSIGNED/SIGNED/BRANCH）
  → 生成 ad-hoc CodeDirectory，写 MH_EXECUTE 与 LC_CODE_SIGNATURE
```

## 3. COFF 读入与合并

- 名字：短名（≤8 字节）、`<4 个零><偏移>` 与 `/偏移` 三种写法都接受；
  后者是本仓 COFF writer 与 NASM 的写法。
- 节分类：带 `CNT_CODE` 或名字以 `.text`/`.code` 开头 → `.text`；
  未初始化 → `.bss`；`.rdata`/`.rodata`/`.const` → `.rdata`；
  `.data` → `.data`；其余初始化节并入 `.data`。
- 丢弃：`LNK_REMOVE`、`MEM_DISCARDABLE`、`.debug*`、
  `.llvm*`、`.drectve` 不参与输出，其符号与重定位跳过。
- 对齐：按节特征的高 4 位（1…8192），合并时取最大值；
  `COMMON` 符号分配到 `.bss` 并对齐 16。
- 符号：全局/弱/局部；局部符号用 `@<对象序号>.<符号序号>` 生成唯一内部名，
  避免跨对象冲突；强定义重复报 `LK004`。
- 重定位：`ADDR64`、`ADDR32`、`ADDR32NB`、`REL32`、
  `SECTION`、`SECREL`；其余类型报 `LK008`。加数从字段读回，符合 COFF 语义。
- COMDAT 报 `LK008`，不做合并去重。

## 4. PE32+ 布局

- 节序固定为 `.text → .rdata → .data → .bss → .idata`，
  空节不写进文件（`.text` 例外）；自定义节追加在末尾。
- 默认 ImageBase `0x140000000`，SectionAlignment `0x1000`，
  FileAlignment `0x200`；头区按实际节数计算并对齐到 `FileAlignment`。
- 每个节的文件偏移按 `FileAlignment` 对齐；`.bss` 不占文件字节。
- `SizeOfImage` 取最后一个节结束地址按 `SectionAlignment` 向上对齐。
- 入口：`-e <symbol>` 必须指向已定义符号，RVA = 节 RVA + 节内偏移。
- 头部：PE32+ magic `0x20B`，可选头 `0xF0`，16 个数据目录；
  导入目录索引 1，IAT 索引 12；时间戳与校验和写 0，保证可复现。
- 特征：`EXECUTABLE_IMAGE | LARGE_ADDRESS_AWARE | RELOCS_STRIPPED`（`0x0023`）；
  Subsystem 默认 console（3），可改 windows（2）、efi_application（10）、
  efi_boot_service_driver（11）或 efi_runtime_driver（12）（ADR-0299）。

## 5. 导入与跳转桩

- DLL 搜索：先 `-L` 目录，再 `%SystemRoot%/System32`，
  最后当前目录；名字可带或不带 `.dll`。
- 导出表：解析 PE32/PE32+ 的导出目录、名字表、序号表与函数表；
  转发导出（函数 RVA 落在导出目录范围内）只校验字符串可读。
- 每个未定义符号在 `.text` 末尾生成 6 字节桩 `FF 25 <RIP 相对位移>`，
  指向 `.idata` 中的 IAT 槽；
  调用点的 `REL32` 重定位指向桩。
- `.idata` 顺序：导入描述符 → 每组 ILT → 每组 IAT → hint/name → DLL 名。
  ILT/IAT 槽存 hint/name 的 **RVA**，描述符字段同样存 RVA。
- 导入目录大小 = `(DLL 组数 + 1) * 20`；IAT 目录覆盖全部 IAT 数组。

## 6. 重定位

- `ADDR64`：写 64 位 VA；`ADDR32`：写 32 位 VA 并检查溢出；
  `ADDR32NB`：写 RVA；`REL32`：`S + A - (P + 4)`，
  检查 int32；`SECTION`：写 1 起的节号；`SECREL`：写目标节内偏移。
- 绝对符号（COFF 节号 -1）按常量处理；未定义且无法导入报 `LK005`。
- 写入越界或位移溢出报 `LK008`，不静默截断。

## 7. 诊断与退出码

| 码 | 含义 |
| --- | --- |
| LK001 | 没有输入目标文件 |
| LK002 | 目标文件无法读取或不是合法 COFF |
| LK003 | 机器类型既不是 AMD64 也不是 I386 |
| LK004 | 符号重复定义 |
| LK005 | 未定义符号（对象、导入 DLL 或静态库均未提供） |
| LK006 | 导入 DLL 打不开或不是 PE |
| LK007 | DLL 导出表损坏或转发无法解析 |
| LK008 | 不支持的重定位/节特性或地址越界 |
| LK009 | 命令行选项非法 |
| LK010 | 入口符号未找到或未定义 |
| LK011 | 输出文件打不开或写入失败 |
| LK012 | 目标文件不是合法的 ELF64/ELF32 x86 ET_REL |
| LK013 | 输入的 COFF、ELF 与 Mach-O 目标文件混用 |
| LK014 | ELF 动态库打不开或不是合法的 ELF64 x86-64 ET_DYN |
| LK015 | 已加载的 ELF 动态库里找不到所需的导出符号 |
| LK016 | 不支持的 ELF 重定位类型（GOT 系列等） |
| LK017 | 不支持数据或 TLS 符号导入 |
| LK018 | 目标文件不是合法的 Mach-O 64/32 x86 MH_OBJECT |
| LK019 | Mach-O 动态库打不开或不是合法的 Mach-O 64/32 x86 动态库 |
| LK020 | 已加载的 Mach-O 动态库里找不到所需的导出符号 |
| LK021 | 不支持的 Mach-O 重定位类型或重定位字段非法 |
| LK022 | Mach-O 布局、dyld 绑定信息或 ad-hoc 签名构造失败 |
| LK023 | 同一次链接混用了 32 位与 64 位目标文件 |
| LK024 | OMF 记录损坏（长度、校验和或索引越界） |
| LK025 | 不支持的 OMF 记录或属性 |
| LK026 | 不支持的 FIXUPP 形态或跨段近引用 |
| LK027 | MZ/COM/OMF 布局失败（段、入口、栈越界或组结构无效） |
| LK028 | `.COM` 约束不满足（多段或入口超过 64 KiB） |
| LK029 | 静态库打不开或不是合法 Microsoft Library |
| LK030 | 静态库成员不是 OMF 目标文件 |

退出码：`0` 成功、`1` 链接错误、`2` 用法错误；诊断一律 stderr，
格式沿用 `file:line:col: error|warning|note:`，工具级错误用 `tatum-link` 作为伪文件名。

## 8. 已知限制

- 固定基址且不生成 `.reloc`，不启用 ASLR。ELF 输出只有一个 VMA 基址
  和至多一个线性 LMA 基址（`--lma-base`，ADR-0240）；没有链接脚本、
  没有自定义节序，也没有逐段独立 LMA。
- 不链接 CRT，入口由用户指定，不调用全局构造；
  需要 `ExitProcess` 一类系统 API 时显式 `-l kernel32`。
- 不解析 PE 导入库（`.lib` 的 COFF 成员），
  PE 路径只读 DLL 导出表；不按序号导入。
  32 位 OMF 的 `.lib` 是 Microsoft Library 静态库（§17），不是 COFF 导入库。
- 不做 COFF 归档库、32 位 OMF 归档库产出、调试信息、异常/展开表；
  16 位 OMF 的 Microsoft Library 读取见 §16（D14），32 位见 §17。
- 空节不写进 PE；`SECTION` 重定位引用空节时没有实际意义。
- 支持 x86-64、i386、16 位 OMF（输出 MZ EXE 或 `.COM`）
  与 32 位 OMF（输出 PE32）；16 位批次范围见 §16，32 位见 §17。
- 32 位不生成 `.reloc`/PIE，PE32 固定基址；
  ELF32 与 Mach-O 32 也只做立即绑定，不支持 GOT 数据导入。
- Mach-O 只导入函数且只做立即绑定；不写 lazy bind、weak bind、
  export trie、`chained fixups`，不支持 arm64 与 PIE。
- Mach-O 的 ad-hoc 签名只用于本机运行；不接证书、不写时间戳。

## 9. 验证

- `test_link_coff`：COFF 读取、重定位、未定义符号与机器类型错误。
- `test_link_merge`：节对齐合并、全局/局部符号、重复定义与未定义。
- `test_link_pe`：PE32+ 头部/节表、可复现性、假 DLL 导入与桩。
- `link_pe64_e2e`（仅 Windows）：汇编 → 链接 → 运行，
  断言退出码 42 与 `kernel32.dll`/`ExitProcess` 导入；非 Windows 以 77 跳过。
- `test_link_elf`：ELF64 ET_REL 合并、局部符号唯一名、
  64/PC32/32/32S/16/8 重定位、ET_EXEC 头字段与可复现性；
  GOT 系列报 `LK016`，非 ET_REL 报 `LK012`。
- `test_link_elf_dyn`：假 ET_DYN 的导出查询、PLT/GOT/`.rela.plt`/`.dynamic` 内容、
  缺符号 `LK015`、数据符号 `LK017`、非法库 `LK014`。
- `elf64_e2e`（所有宿主运行结构与 CLI 检查；运行产物与 glibc 动态部分仅限 Linux）：汇编 → 静态链接 → 检查 ELF 布局（Linux 上运行断言退出码 42）；
  再以 `-l c` 动态链接 glibc，断言 `PT_INTERP`/`PT_DYNAMIC`、动态节与 `DT_NEEDED`，
  运行（退出码 42）；覆盖高半核 `--image-base`、`--lma-base` 的 `p_paddr` 分离、
  `LK008` 基址/LMA 溢出，以及 `LK005/LK009/LK010/LK012/LK013/LK014`。
- `test_link_macho`：MH_OBJECT 合并、符号偏移、
  pcrel 加数归一化、`BRANCH`/`UNSIGNED` 重定位、MH_EXECUTE 布局、
  `LC_MAIN`、签名结构与可复现性；`LK018/LK021/LK010`。
- `test_link_macho_dyn`：假 MH_DYLIB 导出、`__stubs`/`__got`、立即绑定 opcodes、
  `LC_LOAD_DYLIB`/`LC_DYLD_INFO_ONLY`；`LK017/LK019/LK020`。
- `macho64_e2e`：所有宿主做结构检查（段、入口、签名、
  首页哈希），macOS 追加 `-l system` 动态检查与静态/动态运行（退出码 42）；
  非 macOS 以 77 退出按跳过处理。
- `test_link_coff`/`test_link_pe`/`test_link_elf`/`test_link_elf_dyn`/`test_link_macho`
  追加 32 位用例；`link_pe32_e2e`（Windows 运行退出码 42）、
  `elf32_e2e`（结构检查 + Linux 运行）、`macho32_e2e`（结构检查）。
- 全量 Debug/Release CTest 与文档门禁按 `AGENTS.md` §2.2 执行。

## 10. ELF64 读入与合并

- 输入判定：首 4 字节为 `7F 45 4C 46` 走 ELF64；其余按 COFF 处理。
  要求 `ELFCLASS64`、`ELFDATA2LSB`、`ET_REL`、`EM_X86_64`，否则 `LK012`。
- 节分类只依据 `sh_flags`：`SHF_EXECINSTR` → `.text`；
  `SHF_WRITE` → `.data`；`SHT_NOBITS` → `.bss`；
  其余可分配节 → `.rodata`。非 `SHF_ALLOC` 节（调试、注释）丢弃。
- 符号：`STT_SECTION` 不登记为独立符号，
  重定位时按“目标输出节基址 + 输入节基址 + 加数”换算；
  未定义全局/弱符号保留原名，局部符号用 `@<对象序号>.<符号序号>` 唯一化；
  `SHN_ABS` 按常量，`SHN_COMMON` 分配到 `.bss`。
- 重定位：读 `SHT_RELA`（24 字节，`r_info = sym << 32 | type`）；
  映射 `R_X86_64_64/PC32/PLT32/32/32S/16/8`，GOT 系列与未知类型报 `LK016`。
- 目标节未参与链接的 RELA 表整段跳过。

## 11. ELF64 布局与动态链接

- 默认 ImageBase `0x400000`，`--image-base` 可改，但必须 4 KiB 对齐（否则 `LK009`）；
  `vaddr = image_base + file_off`。节序：
  `.interp → .text → .plt → .rodata → .data →.got.plt → .dynsym → .dynstr → .rela.plt → .dynamic → .bss`。
- 裸机 / 高半核镜像（ADR-0240）：`--image-base` 接受任意 64 位 4 KiB 对齐地址；
  当 `image_base + image_end` 超出位宽上限（64 位 `2^64-1`、32 位 `0xFFFFFFFF`）时
  链接以 `LK008` 失败，而不是静默回绕某个 `PT_LOAD` 地址。
  `--lma-base <地址>`（仅静态 ELF；非 ELF 或带 `-l` 报 `LK009`）写出
  `PT_LOAD` `p_paddr = lma_base + 偏移`，而 `p_vaddr` 保持 `image_base + 偏移`；
  缺省时 `p_paddr = p_vaddr`。非 `PT_LOAD` 程序头始终 `p_paddr = p_vaddr`。
  ELF32 适用同样规则。
- 两个 `PT_LOAD`：R+X 段从文件 0 开始，覆盖头、`.interp`、`.text`、
  `.plt`、`.rodata`；R+W 段从下一个 0x1000 边界开始，覆盖 `.data`、
  `.got.plt`、动态节与 `.bss`。`.bss` 只计 `p_memsz`。
- 动态链接时另加 `PT_INTERP`、`PT_DYNAMIC` 与 `PT_GNU_STACK`；
  解释器由 `--dynamic-linker` 指定，默认 `/lib64/ld-linux-x86-64.so.2`。
- `.got.plt` 前 3 个槽保留，导入槽从第 4 个开始；
  每个导入的 `.plt` 桩为 `FF 25 <disp32>`，指向对应 GOT 槽。
- `.dynamic` 写 `DT_NEEDED`、`DT_PLTGOT`、`DT_STRTAB`、
  `DT_SYMTAB`、`DT_STRSZ`、`DT_SYMENT`、`DT_PLTRELSZ`、
  `DT_PLTREL`、`DT_JMPREL`、`DT_BIND_NOW`、
  `DT_FLAGS(DF_BIND_NOW)` 与 `DT_NULL`；不写 `DT_RELA` 系列（没有 `.rela.dyn`）。
- 共享库搜索：先 `-L` 目录，再 `/lib64`、`/usr/lib64`、
  `/lib/x86_64-linux-gnu`、`/usr/lib/x86_64-linux-gnu`、`/lib`、
  `/usr/lib`；候选名为原名、`lib<name>.so`、`lib<name>.so.6`、
  `lib<name>.so.1`，跳过非 ELF 文件（如链接脚本）。`SONAME` 优先作为 `DT_NEEDED`。
- 导出查询按名线性扫描 `SHT_DYNSYM`；无节头时用 `PT_DYNAMIC` +
  `DT_HASH`/`DT_GNU_HASH` 求符号数量。只导入 `FUNC`/`NOTYPE`/`IFUNC`。

## 12. ELF64 重定位

- `R_X86_64_64`：`S + A`；`R_X86_64_PC32`/`PLT32`：
  `S + A - P`；`R_X86_64_32`：`S + A` 且必须落在 `[0, 2^32)`；
  `32S`：int32；`16`/`8`：按无符号/有符号范围检查后截断。
- 导入函数的 `PLT32` 在符号解析后指向 `.plt` 桩，
  因此与普通 PC32 使用同一公式；导出函数调用不经过 GOT。
- 溢出与写入越界报 `LK008`；未定义符号在导入解析阶段报 `LK005`。
- 不输出 `.symtab`；节头表与 `.shstrtab` 放文件末尾，不进入任何段。

## 13. Mach-O 64 读入与合并

- 输入判定：首 4 字节小端为 `CF FA ED FE`（`0xFEEDFACF`）走 Mach-O；
  要求 `CPU_TYPE_X86_64`、`CPUSUBTYPE_X86_64_ALL`、`MH_OBJECT`，
  否则 `LK018`。32 位 Mach-O 也归入 Mach-O 分派，由读取器报 `LK018`。
- 节归并：`__TEXT,__text` → `.text`；`__TEXT,__const` → `.rodata`；
  `__DATA,__data` → `.data`；`__DATA,__bss`（`S_ZEROFILL`）
  → `.bss`；其余节按 `S_ATTR_PURE_INSTRUCTIONS`/`S_ATTR_SOME_INSTRUCTIONS`
  与 `segname` 归入四类；`__DWARF` 与 `S_ATTR_DEBUG` 节丢弃。
- 符号：`N_SECT|N_EXT` 为全局定义，`N_SECT` 为局部定义；
  `N_UNDF|N_EXT` 为未定义，`N_ABS` 为绝对；
  `N_WEAK_DEF`/`N_WEAK_REF` 映射弱定义/ 弱引用；`N_UNDF` 且 `n_value != 0`
  的公共符号按 `n_desc` 对齐放进 `.bss`；局部符号用 `@<对象序号>.<符号序号>` 唯一化。
- 重定位：`LC_SEGMENT_64` 节的 8 字节项。`X86_64_RELOC_UNSIGNED`（8 字节、
  非 pcrel）→ `S + A`；`SIGNED`/`BRANCH`（4 字节、
  pcrel）→ 字段值归一化为 `A - 4` 后走 `S + A - P`。
  `r_extern=0` 时低 24 位是 1 基节号，目标为“输出节基址 + 输入节在输出节内基址 + 字段值”。
  GOT/TLV/SUBTRACTOR 等类型报 `LK021`。
- 目标节未参与链接的重定位引用报 `LK021`；
  重定位字段越界或落在 zerofill 节同样报 `LK021`。

## 14. Mach-O 64 布局、绑定与签名

- 默认固定基址 `0x100000000`，`--image-base` 可改且必须 4 KiB 对齐（否则 `LK009`）；
  页大小 `0x1000`。段序固定为 `__PAGEZERO`（vmaddr 0、
  vmsize = image_base、不占文件）→ `__TEXT`（头/加载命令、
  `__text`、`__const`、`__stubs`）→ `__DATA`（`__data`、
  `__bss`、`__got`）→ `__LINKEDIT`（bind opcodes、签名）。
- 两种形态都发 `LC_LOAD_DYLINKER(/usr/lib/dyld)`、`LC_MAIN`、
  `LC_BUILD_VERSION(platform macOS, minos 11.0)`、
  `MH_NOUNDEFS` 与 `LC_CODE_SIGNATURE`；
  动态形态另发 `LC_LOAD_DYLIB` 与 `LC_DYLD_INFO_ONLY`，并置 `MH_DYLDLINK|MH_TWOLEVEL`。
- 动态库搜索：`-l system`/`System`/`libSystem` 特判
  `/usr/lib/libSystem.B.dylib`；其他名字先 `-L`，再 `/usr/lib`、
  `/usr/local/lib`、`/System/Library/Frameworks`，候选名为原名、
  `<name>.dylib`、`lib<name>.dylib`、`lib<name>.B.dylib`。
- 导出查询按名线性扫描 `LC_SYMTAB` 的 `nlist_64`：
  `N_SECT` 按所在节判定函数/数据；`N_INDR`（libSystem 一类 reexport 桩）
  按函数处理；`N_ABS` 按数据。只导入函数，数据与 TLS 报 `LK017`。
- 每个导入在 `__TEXT,__stubs` 生成 6 字节 `FF 25 <disp32>` 桩，
  指向 `__DATA,__got` 的 8 字节槽；立即绑定 opcodes 依次为 `SET_DYLIB_ORDINAL_IMM`、
  `SET_SYMBOL_TRAILING_FLAGS_IMM`、`SET_TYPE_IMM(POINTER)`、
  `SET_SEGMENT_AND_OFFSET_ULEB`、`DO_BIND`、
  `DONE`；不写 lazy/weak bind 与 export trie。
- ad-hoc 签名：`LC_CODE_SIGNATURE` 指向 `__LINKEDIT` 末尾的 SuperBlob，
  内含 CodeDirectory（SHA-256、`hashType=2`、页大小 4 KiB、
  `codeLimit` = 签名起始、identifier `tatum-link`、5 个特殊槽）、
  空 Requirements 与空 Entitlements；签名数据自身不计入页哈希。
- 布局或签名构造失败报 `LK022`，不产出“看起来成功但无法运行”的文件。

## 15. 32 位三格式（TC-311）

- 位宽模型：`LinkImage.bits` 由首个输入决定（COFF 机器、
  ELF class、Mach-O magic）；后续输入不一致报 `LK023`。
  一条链接命令只产出一个位宽，不做零扩展或重新汇编。
- 默认基址：PE32 `0x400000`、ELF32 `0x08048000`、
  Mach-O 32 `0x1000`；`--image-base` 显式给出时仍按格式校验（PE32 必须落在 32 位内，
  ELF/Mach-O 仍须 4 KiB 对齐）。
- COFF I386：接受 `DIR32(0x0006)`、`DIR32NB(0x0007)`、`REL32(0x0014)`、
  `SECTION`、`SECREL`；`REL32` 仍按 `S + A - (P + 4)`。
- PE32：可选头 magic `0x10B`、大小 `0xE0`、`BaseOfData`、
  32 位 `ImageBase`，数据目录从 `+96` 开始；机器 `0x014C`，
  特性 `EXECUTABLE|32BIT_MACHINE|RELOCS_STRIPPED`。
  ILT/IAT 槽与终止项均为 4 字节，桩为 `FF 25 <IAT 绝对 VA>`。
- ELF32 读取：`ELFCLASS32`、`ELFDATA2LSB`、`ET_REL`、`EM_386`；
  节头 40 字节、符号 16 字节；接受 `SHT_REL`（隐式加数从字段读）与 `SHT_RELA`；
  `R_386_32/PC32/PLT32/16/8`，GOT 系列报 `LK016`。
- ELF32 输出：52 字节头、32 字节程序头、40 字节节头；
  默认解释器 `/lib/ld-linux.so.2`；动态节为 `.rel.plt`（`SHT_REL`，
  8 字节项）、16 字节 `.dynsym`、8 字节 `.dynamic` 与 4 字节 GOT 槽（前 3 个保留），
  `DT_PLTREL = DT_REL(17)`、`R_386_JMP_SLOT(7)`，
  桩为 `FF 25 <GOT 槽绝对 VA>`。库搜索追加 `i386-linux-gnu`、
  `lib32` 等目录，并按 ELF class 过滤。
- Mach-O 32：`MH_MAGIC(0xFEEDFACE)`、`CPU_TYPE_I386(7)`、
  `LC_SEGMENT`（56 字节命令、68 字节节头）、12 字节 `nlist`；
  通用 `VANILLA(0)` 重定位按 `pcrel`/`length` 映射为绝对 32/16/8 与 PC32，
  pcrel 加数仍归一化为 `A - 4`。
  输出 `__TEXT`/`__DATA`/`__LINKEDIT` 32 位布局，`__got` 槽 4 字节、
  `__stubs` 为 `FF 25 <绝对 VA>`；
  `LC_BUILD_VERSION` 的 minos 取 10.13。现代 macOS 不运行 i386，因此只做结构验证。
- 32 位与 64 位分支共享节合并、符号表、
  重定位应用与诊断；差异只在头/命令格式、槽宽与桩寻址方式。

## 16. 16 位 OMF、MZ 与 .COM（TC-312、TC-313、TC-317、TC-318）

- 输入判定：首字节 `0x80`（THEADR）走 OMF；本节只述 16 位路径，32 位见 §17。
  32 位段（P=1）或 32 位长度在 16 位模块中报 `LK025`。
  OMF 与 32/64 位格式混用报 `LK013`；16 位 OMF 下 `--subsystem`、
  `--dynamic-linker`、`--image-base` 报 `LK009`，`-l` 用于静态库（D14）。
- 记录读取：`type(1) + length(2 小端，含 checksum) + data + checksum(1)`；
  长度与文件尾不符、整条记录字节和 mod 256 非零（checksum 为 0 视为未校验）
  报 `LK024`。首条必须是 `THEADR`，缺少 `MODEND` 报 `LK024`。
  识别 `THEADR(0x80)`、`LNAMES(0x96)`、`SEGDEF(0x98)`、
  `GRPDEF(0x9A)`、`EXTDEF(0x8C)`、`COMDEF(0xB0)`、`PUBDEF(0x90)`、
  `LEDATA(0xA0)`、`LIDATA(0xA2)`、`FIXUPP(0x9C)`、
  `MODEND(0x8A)`；`COMENT(0x88/0x89)` 跳过，其余记录类型报 `LK025`。
- 组：`GRPDEF` 的组名 + `0xFF <SEGDEF 索引>` 成员映射到输出节，
  按组名合并；一个节只能属于一个组。布局前按 D10 自动重排：
  每个组是一个块（成员按原下标升序），非组节为单节块，
  块按块内最小原下标排序，因此组员在最终节序中必然连续；重排后同步符号、
  重定位与组成员下标。组结构无效（成员越界/重叠）报 `LK027`。
- 索引字段变长：`< 0x80` 一字节，否则 `0x80|高 7 位` + 低 8 位。
  适用于 SEGDEF 的名字/类/overlay、PUBDEF 的 group/segment、
  EXTDEF/PUBDEF 的 type、FIXUPP 的 frame/target datum。索引越界报 `LK024`。
- 重复数据（ADR-0223 D13）：`LIDATA(0xA2)` 的体为段索引 + 16
  位偏移 + 一个或多个 iterated data block。
  块是 `Repeat Count(2) + BlockCount(2)`；
  `Block Count == 0` 时后跟 `count(1) + count` 字节字面数据，
  整体按 `Repeat Count` 重复；非 0 时后跟该数量的嵌套块，整体再重复。
  展开长度上限 `0xFFFF`（16 位段长）；`Repeat Count == 0`、字面 `count == 0`、
  截断、嵌套超过 32 层、展开越界或目标为 BSS 报 `LK024`。最近数据记录（`last`）
  以展开后的起点与长度登记，紧随的 `FIXUPP` 按展开后偏移定位。32 位 `A3` 报 `LK025`。
- 段合并：按 SEGDEF 名合并同名段，基址 `align_up(前一输出段末, 段对齐)`（16
  位按 paragraph，即 16 字节）；`A/C/B/P` 组合都接受，
  长度累加。输出节同时记 16 位长度，超过 64 KiB 报 `LK027`。
- 符号：`EXTDEF` 登记外部名（重复定义由通用符号表报 `LK004`）；
  `PUBDEF` 段必须给出，group 字段允许非 0（组索引）
  但只作校验，绝对 PUBDEF 报 `LK025`。局部符号本来就不发布，
  FIXUPP 直接指向其 SEGDEF，目标偏移留在字段里。
- 公共符号（ADR-0223 D11）：`COMDEF(0xB0)` 按
  `name + type index +data type 0x61(near) + communal length + alignment`
  逐个读取，登记为“未定义 + common + size/align”（`size = length × alignment`）。
  外部索引空间先 `EXTDEF` 后 `COMDEF`，`FIXUPP` 的外部目标按合并序号查名。
  同名多个公共声明取最大 `size` 与最严 `align`；
  真实 `PUBDEF` 优先并清除 common 标记。
  布局前把仍为公共的符号按各自对齐分配进专用 BSS 输出节 `.common`（paragraph 对齐，
  追加在输入节之后），符号值即节内偏移；若镜像只有一个组，`.common` 追加为该组最后成员（D12），
  16 位偏移与 `SEG` 以组基址为 frame；无组或多组保持独立节。
  超过 64 KiB 报 `LK027`。far COMDEF（data type `0x62`）
  与非法对齐报 `LK025`/`LK024`。`.COM` 因多出 `.common` 节报 `LK028`。
- FIXUPP：接受 `LOC=1`（16 位偏移）、`LOC=2`（段基址，ADR-0223 D7）
  与 `LOC=3`（16:16 远指针，ADR-0229）；`THREAD` 子记录与 `LOC=0`（8 位）
  /`LOC=9/11/13` 报 `LK025`。`FRAME` 接受 `TARGET`、
  `GRPDEF`（D9）与 `SEGDEF`；外部 frame、绝对 frame（FRAME=2/3）
  报 `LK026`。`TARGET` 为段时转成内部 `LINK_R_ABS16`（`M=1`）
  或 `LINK_R_PC16`（`M=0`，用于近 call/jmp），`sym=NULL`、
  `target_sec` 与 `addend` 记录目标偏移；
  `TARGET` 为外部符号时按 EXTDEF 名建 `LINK_R_ABS16`/`LINK_R_PC16`；
  `TARGET` 为组（`0x55`）只允许 `LOC=2`，登记 frame=组的 `LINK_R_SEG16`。
  `LOC=2` 要求 `M=1` 且无目标位移（P=1，否则 `LK026`），
  登记 `LINK_R_SEG16`（段目标记 `target_sec`，外部符号按名，
  组目标记 `frame_grp`），加数 0。`LOC=3` 要求 `M=1`，字段为 2 字节偏移 + 2 字节选择子，
  登记 `LINK_R_FAR16`；frame 沿用 `LOC=1` 的组/节/目标三种模型。
- 布局：MZ 输出段按 16 字节段落对齐，`size_of_image` 为末节尾部按 16 向上对齐；
  入口必须是已定义符号（`LK010`），未定义报 `LK005`。
  `.COM` 输出要求恰好一个输出段（否则 `LK028`），文件即段数据（DOS 装入到 `PSP:0x100`，
  文件内不加前缀），入口 IP = `0x100 + 入口偏移`。
- 重定位回填：frame=target 时取目标所在组的基址（目标在组内）或目标节基址，
  frame=group/section 时取组/节基址。`LINK_R_ABS16` 写 `S + A - frame`，
  `.COM` 额外加 `0x100`；`LINK_R_PC16` 写 `S + A - (P + 2)`，
  目标与字段不在同一段报 `LK026`；`LINK_R_SEG16` 写 `frame / 16 + A`，
  `.COM` 报 `LK028`；
  `LINK_R_FAR16` 在偏移字段写 `S + A - frame`、
  选择子字段写 `frame / 16`，`.COM` 报 `LK028`。16 位越界报 `LK027`。
- MZ 重定位表项由 `LINK_R_SEG16` 与 `LINK_R_FAR16`
  的选择子半条（字段位置 `offset + 2`）产生；组 frame 不改变表项位置。
- MZ 头（至少 512 字节、`e_cparhdr=0x20`；
  重定位表超出 `0x200` 字节时按 paragraph 扩展，镜像随头后移）：
  `e_cblp`/`e_cp` 由文件长度算出，`e_crlc` 为段基址表项数，表在 `0x1C`，
  每项 `{段内偏移, 所在节段号}`（`e_lfarlc=0x1C`）；`e_minalloc=0x100`、
  `e_maxalloc=0xFFFF`，`SS=(镜像末段+1)`、`SP=0x1000`，
  `CS:IP` 为入口，`e_ovno=0`。镜像从头之后开始，尾部补齐到段落边界。写文件失败报 `LK011`。
- 静态库（ADR-0223 D14）：`-l <name>` 读 Microsoft Library（`!<arch>` 归档）；
  参数含路径分隔符或以 `.lib` 结尾按路径打开，否则依次尝试 `<name>.lib`、
  `<name>`（先 `-L` 目录，后当前目录）。归档头后是 60 字节成员头（名/日期/uid/gid/权限/十进制大小，
  以反引号加 LF 结束），数据按偶数填充；名 `/` 为链接成员（第一个大端、第二个小端），
  `//` 为长名表，`/<偏移>` 引用长名。字典优先第二链接成员，缺失时按结构探测回退第一链接成员；
  都没有报 `LK029`。成员偏移指向成员头起点。读取命令行的 `.obj` 后按 `-l` 顺序反复扫描，
  只拉“未定义且非 common”的符号所在成员并只拉一次，直到一轮无新成员；
  成员首字节不是 `THEADR` 报 `LK030`，重复定义沿用 `LK004`。
  链接器不产 `.LIB`；归档由 `tatum-ar` 负责（ADR-0226/0227，
  §18），不做 COFF 成员、`u`/`q`/`s` 与整库拉取。
- 批次 2/3/5/6/7 已完成 `SEG`、MZ 重定位表、`GRPDEF`/`DGROUP`、
  `COMDEF` 与唯一组时公共符号并入组（D12）、`LIDATA` 读写（D13）；
  批次 8 完成 Microsoft Library 按需拉取（D14）。32 位 OMF 见 §17。

## 17. 32 位 OMF → PE32（TC-320）

- 位宽判定：预扫描 `SEGDEF` 的 P 位，任一 P=1 即 32 位模块；
  同一模块同时出现 P=1 与 P=0 的段报 `LK025`。链接位宽由首个输入决定，
  16/32 位 OMF 混链报 `LK023`，与其他格式混用仍报 `LK013`。
- 记录接受面：`SEGDEF(0x98/0x99)`、`GRPDEF(0x9A/0x9B)`、
  `PUBDEF(0x90/0x91)`、`LEDATA(0xA0/0xA1)`、
  `LIDATA(0xA2/0xA3)`、`FIXUPP(0x9C/0x9D)`、
  `MODEND(0x8A/0x8B)`。数值字段宽度由记录类型决定（`0x99` 段长、
  `0x91` 符号偏移、`0xA1/0xA3` 块偏移与 Repeat Count、`0x9D` 目标位移为 4 字节）；
  32 位模块允许窄记录零扩展。`B` 位（big segment）报 `LK025`。
- 节映射：按段类名 `CODE→.text`、`CONST→.rdata`、
  `BSS/STACK→.bss`、`DATA→.data`，
  类名未知时按段名（含/不含前导点）回退，否则归 `.data`；同名段合并，
  对齐取 ACBP 的 A 字段。`GRPDEF` 只校验，平坦 PE 不做组重排。
- 公共符号：32 位模块的 `COMDEF` 上限 `0xFFFFFFFF`；
  布局前把仍为公共的符号按各自对齐分配进 `.bss`，符号值即节内偏移；
  真实 `PUBDEF` 优先，far COMDEF 仍报 `LK025`。
- FIXUPP：32 位模块接受 `LOC=9`（32 位偏移）、`LOC=11`（48 位远指针，
  ADR-0229）、`LOC=2`（选择子半条，ADR-0229）与 `LOC=13`（32 位段基址，
  ADR-0230）；`M=1` 为 `LINK_R_ADDR32`（VA）
  /`LINK_R_FAR32`/`LINK_R_BASE32`，
  `M=0` 为 `LINK_R_REL32`（`S + A - (P + 4)`）。
  `M=1` 的段内目标只接受 `FRAME=TARGET`（显式组/节 frame 报 `LK026`）；
  外部目标的显式 frame 允许并忽略（NASM 远调用的偏移半），
  `LOC=2` 的选择子半条与 `LOC=13` 同样不约束外部目标的 frame。`M=0` 与 frame 无关，
  允许 NASM 发出的显式节 frame。字段宽 4 字节，`P=1` 无目标位移、`P=0` 目标位移 4 字节。
  `LOC=11` 占 6 字节（4 偏移 + 2 选择子），`LOC=2` 占 2 字节，`LOC=13` 占 4 字节。
  `LOC=13` 的 `M=0`、`P=0` 与组目标报 `LK026`。其余 LOC 报 `LK025`。
- 内部目标以 `target_sec + addend` 登记，
  外部目标按 `EXTDEF/COMDEF` 名登记并标记 `used`；
  `link_relocs_apply()` 对 `sym == NULL` 且 `target_sec >= 0`
  的 `ADDR32/REL32/FAR32` 取目标节 RVA。`FAR32` 写 `S + A` 的 4 字节偏移、
  选择子字段写 0；`SEG32` 只校验目标并把 2 字节选择子写 0（平坦 PE 无选择子语义）；
  `BASE32`（`LOC=13`）同样只校验目标并把 4 字节基址字段写 0。
- 阶段：读对象 → 按需拉取静态库 → 分配公共 → `link_imports_resolve`（建
  `.idata` 与 `FF 25` 桩）→ `link_layout` →
  `link_import_fixup` → 重定位回填 → `link_pe_write_file`。
- `-l`：名字以 `.dll` 结尾（大小写不敏感）走 PE 导出表导入，无路径时去掉后缀按 `-L` →
  `SystemRoot/System32` → 当前目录搜索，找不到报 `LK006`；其余按 OMF 静态库（`<name>.lib` → `<name>`，
  先 `-L` 后当前目录）按需拉取，找不到报 `LK029`，成员位宽不一致报 `LK023`。
- CLI：默认镜像基址 `0x400000`，接受 `--subsystem` 与 `--image-base`（必须落在 32 位内）；
  `--dynamic-linker` 与 `.com` 输出报 `LK009`。
- 不做的：4 GByte 段、16 位模块的 `LOC=13`、
  `LOC=5/6` 加载器解析、`LOC=1` 在 32 位模块中的平坦映射、
  overlay、LE/LX/PharLap 输出、PE 的 `.reloc` 与 ASLR。

## 18. 归档工具 tatum-ar（TC-321 / TC-322）

- 独立可执行目标，只产出 Microsoft Library（`!<arch>` 归档），
  成员必须是 16 或 32 位 OMF；同一归档允许混放（位宽由链接器拉取时判定）。
- CLI：`tatum-ar r <archive> <object>...`（归档不存在则创建，
  存在则合并）、`tatum-ar d <archive> <member>...`（删除指定成员）、
  `tatum-ar t <archive>`（每行一个成员名）、
  `tatum-ar x <archive> [member...]`（提取到当前目录）；
  退出码 0/1/2，诊断前缀 `AR001`–`AR008`。
- 布局：全局头后依次是第一链接成员（大端：符号数、成员偏移、
  NUL 结尾符号名）、第二链接成员（小端：成员数、成员偏移、
  符号数、1 基成员序号、符号名）、可选 `//` 长名表、普通成员。
  成员头 60 字节，数据偶数补 `\n`；
  时间/uid/gid/权限固定 `0`，成员偏移指向成员头起点，保证逐字节可复现。
- 合并（`r`）：保留既有成员的原顺序，
  同名成员**原位替换**（数据与符号取新文件），新成员按命令行顺序追加到末尾；
  字典整体重建；同一命令行内 basename 重复报 `AR005`。
  归档不存在时从零创建，字节与 ADR-0226 一致。
- 删除（`d`）：按名字精确匹配，剩余成员保持原顺序重建字典；
  任一成员不存在报 `AR008` 且不写文件；允许删空（只有两个链接成员，140 字节）。
- 写归档先写同目录 `<archive>.tmp` 再原子替换，
  校验失败不破坏既有归档（`AR003` 报写入失败）。
- 成员名取输入 basename；≤ 15 字节直接写，
  超过写 `//` 长名表并用 `/偏移` 引用；同名成员报 `AR005`。
- 符号索引只收**定义**：`PUBDEF(0x90/0x91)` 与 near `COMDEF(0xB0)`；
  `EXTDEF` 是引用，不入；同成员去重，跨成员同名报 `AR006`。
- 输入校验：记录框架（类型最高位、长度、校验和）、首 `THEADR`、
  末 `MODEND`；其余记录只做框架校验后跳过，
  记录接受面仍由链接器在拉取成员时判定。合并与删除时既有成员同样要过这道校验。
- `x` 只写 basename，拒绝空名、
  `.`/`..` 与含路径分隔符的成员名（`AR007`）；指定成员不存在报 `AR008`。
- 不做：`u`/`q`/`s`（归档时间字段固定 `0`，没有 mtime 可比较）、
  COFF/ELF/Mach-O 成员、跨成员重复公共符号。

## 27. P30 Batch 3D：数据/TLS 导入与 Mach-O/OMF 工具（ADR-0283 / TC-466）

本批新增数据导入、ELF64 本地执行 TLS、Darwin 归档与 Mach-O/OMF 符号列印。不引入新诊断码；
`LK017`、`LK035`、`AR002`、`AR008`、`NM003`、`NM004` 原地扩写描述与文案。

- **数据导入（D1/D2/D3）**：PE `__imp_<name>` 解析为 IAT 槽 VA，不生成 `.text` 桩；ELF64 `OBJECT`
  导入要求全部引用为 `GOTPCREL`，使用清零 `.got` 槽与 `.rela.dyn` 中的 `R_X86_64_GLOB_DAT`；
  Mach-O `OBJECT` 导入使用 8 字节 `__got` 指针槽与立即 `POINTER` 绑定，不生成 `__stubs` 项。
  TLS 导入在各格式均报 `LK017`，ELF32 数据导入报 `LK017`。
- **ELF64 本地执行 TLS（D4/D5）**：`.tdata`/`.tbss` 为 `SHF_TLS` 节，符号为 `STT_TLS`；
  `wrt ..tpoff` 生成 `R_X86_64_TPOFF32`（宽 4、非 PC、仅 ELF64；宽度/PC 错误为 `AS256`，
  含 ELF32 的其他格式为 `AS020`）。链接器把 `.tdata`/`.tbss` 排在 RW `PT_LOAD` 的 `.bss` 前，
  生成 `PT_TLS`，并按 `(S + A) − 块起始 VMA − align_up(p_memsz, p_align)` 计算；`-shared`
  报 `LK035`，非 TLS 目标或溢出报 `LK008`。
- **Mach-O 归档（D6/D7）**：`tatum-ar` 读写 BSD/Darwin 归档，含 `__.SYMDEF SORTED` 索引、
  `#1/<len>` 长名、8 字节对齐与确定性头字段；字节布局见 §18。
- **`tatum-nm`（D8）**：新增 Mach-O 64/32 与 OMF 16/32 读取器、ELF `.tdata`/`.tbss` 字母
  （`D`/`B`），以及独立文件与归档成员按内容魔数的分派（ELF、COFF、Mach-O、OMF），归档头为
  `member:`/`path:member:`；损坏或不支持输入报 `NM003`/`NM004`。
- **验证**：`data_import_e2e`、`tls_local_exec_e2e`、扩展的 `ar_e2e` 与 `nm_e2e`，以及单元测试
  `test_link_pe`、`test_link_elf_dyn`、`test_link_macho_dyn`。不含数据导入、TLS 或 Mach-O/OMF
  输入的既有输出保持逐字节不变。
