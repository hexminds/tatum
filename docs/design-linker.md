---
title: Tatum 链接器设计（tatum-link：COFF AMD64 → PE32+）
doc_id: DESIGN-LINK
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: true
---

# Tatum 链接器设计（tatum-link：COFF AMD64 → PE32+）

> 本文档记录 [ADR-0219](adr/0219-linker-introduction.md) 第 1 阶段
> （TC-308）的实现契约：`tatum-link` 如何把 `tatum -f win64` 产出的
> COFF AMD64 目标文件链接为 Windows x64 可执行文件。后续 ELF64、
> Mach-O 64、32 位与 16 位阶段在本文件按批次追加，不另立同名设计文档。

## 1. 范围

- 输入：COFF AMD64（`IMAGE_FILE_MACHINE_AMD64 = 0x8664`）目标文件，
  支持本汇编器与 ABI 兼容的同类对象。
- 输出：PE32+ 控制台或窗口程序，固定基址、无 CRT、无 `.reloc`
  （`IMAGE_FILE_RELOCS_STRIPPED`）。
- 动态链接：从未定义符号名解析到 `-l <dll>` 指定 DLL 的导出表，
  生成 ILT/IAT 与 `FF 25` 跳转桩；导出转发（`DLL.Function`）由系统
  加载器解析，链接器只校验转发字符串存在。
- 不做：归档库、共享库、调试信息、异常/展开表、增量链接、ASLR、
  按序号导入、延迟加载、16 位与 32 位（后续阶段）。

## 2. 模块与数据流

| 模块 | 职责 |
| --- | --- |
| `src/link/link_main.c` | CLI、DLL 搜索、阶段编排、退出码 |
| `src/link/link_coff.c` | COFF 头/节/符号/重定位读取，按节合并 |
| `src/link/link_merge.c` | 输出节、符号表、重定位登记与查找 |
| `src/link/link_import.c` | PE 导出表读取、导入表布局、IAT/桩修补 |
| `src/link/link_pe.c` | 节布局、重定位应用、PE32+ 头部与文件写出 |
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
- 全量 Debug/Release CTest 与文档门禁按 `AGENTS.md` §2.2 执行。
