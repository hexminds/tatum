---
title: tatum-link 32 位三格式链接（PE32 / ELF32 / Mach-O 32）（L2）
adr_id: ADR-0222
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: true
---

# ADR-0222 `tatum-link` 32 位三格式链接（L2）

- **状态**：Accepted（2026-12-10，
  按 ADR-0219 D5 第 4 阶段与用户「按照原定计划开发」的指示开工）。
- **影响范围**：`tatum-link` 的输入/输出契约、`src/link/` 核心代码、
  `LK` 诊断码、链接器验证矩阵与文档；`tatum` / `tatum-dbg` 零变化。
- **前置**：ADR-0219（链接器总范围与分阶段）、ADR-0048（32 位目标文件）、
  ADR-0220（ELF64）、ADR-0221（Mach-O 64）。

## 1. 背景

ADR-0219 D5 第 4 阶段要求补齐 32 位三格式。
仓库已有 32 位可重定位目标文件 writer（`-f win32` / `elf32` / `macho32`），
但 `tatum-link` 的读取、合并、
布局与写出全部只接受 64 位输入并只产出 64 位可执行文件。本 ADR 定义 32 位链路的契约；
16 位仍按 ADR-0219 D5 第 5 阶段另立目标格式 ADR 后实施。

## 2. 决策

### D1 位宽模型与混用

- `LinkImage` 增加 `bits` 字段（0 未定、32、64）。
  首个输入按魔数与 class 字段置位；后续输入的位宽必须一致，否则报新诊断 `LK023`。
- 同一格式内允许 32/64 两种输入，但一条链接命令只能产出一种位宽。
- 32 位与 64 位对象**不得**混链，也不做自动转换或重新汇编。

### D2 PE32（COFF i386 → PE32）

- 输入：`IMAGE_FILE_MACHINE_I386`（`0x014C`）COFF 对象；
  重定位接受 `DIR32`（`0x0006`）、`DIR32NB`（`0x0007`）、
  `REL32`（`0x0014`）、`SECTION`（`0x000A`）、`SECREL`（`0x000B`）。
- 输出：PE32 可选头 magic `0x10B`、可选头 `0xE0`、`BaseOfData`、
  32 位 `ImageBase`、数据目录从 `+96` 开始；默认基址 `0x400000`。
- 导入：ILT/IAT 槽与终止项均 4 字节；`hint/name` RVA 按 4 字节写；
  `.text` 桩为 `FF 25 <IAT 绝对 VA>`（`jmp dword ptr [abs32]`，6 字节）。
- 特性位：`EXECUTABLE | 32BIT_MACHINE | RELOCS_STRIPPED`（`0x0103`）。

### D3 ELF32（ELF32 ET_REL i386 → ET_EXEC）

- 输入：`ELFCLASS32`、`ELFDATA2LSB`、`ET_REL`、`EM_386`；
  节头 40 字节、符号 16 字节。重定位接受 `SHT_REL`（隐式加数，从字段读取）
  与 `SHT_RELA`（显式加数）；类型接受 `R_386_32`、`R_386_PC32`、
  `R_386_PLT32`、`R_386_16`、`R_386_8`，GOT 系列仍报 `LK016`。
- 输出：ELF32 `ET_EXEC`、`EM_386`、52 字节头、32 字节程序头、
  40 字节节头；默认基址 `0x08048000`，默认解释器 `/lib/ld-linux.so.2`；
  `PT_LOAD` 虚拟地址 = 基址 + 文件偏移。
- 动态：`.rel.plt`（`SHT_REL`，8 字节项）、`DT_PLTREL = DT_REL`、
  `R_386_JMP_SLOT`（7）、`.dynsym` 16 字节、`.dynamic` 8 字节、
  `.got.plt` 槽 4 字节（前 3 个保留）；PLT 桩为 `FF 25 <GOT 槽绝对 VA>`；
  立即绑定（`DT_BIND_NOW` + `DF_BIND_NOW`）。
- 库搜索目录追加 i386 路径（`/lib/i386-linux-gnu`、
  `/usr/lib/i386-linux-gnu` 等），命令行 `-L` 仍优先。

### D4 Mach-O 32（MH_OBJECT i386 → MH_EXECUTE）

- 输入：`MH_MAGIC`（`0xFEEDFACE`）、`CPU_TYPE_I386`（7）、
  `MH_OBJECT`；`LC_SEGMENT`（56 字节命令、68 字节节头）、
  12 字节 `nlist`；重定位为通用 `VANILLA(0)`，
  由 `pcrel` 与 `length` 决定语义（绝对 32/16/8 与 PC 相对 32）。
- 输出：32 位 `MH_EXECUTE`，段序与 64 位一致；
  默认基址 `0x1000`（`__PAGEZERO` 覆盖 `0..0x1000`）；
  `LC_MAIN` 的 `entryoff` 为文件偏移；`__got` 槽 4 字节，
  `__stubs` 为 `FF 25 <GOT 槽绝对 VA>`；绑定 opcodes 与 ad-hoc 签名沿用 ADR-0221 的格式。
- macOS 10.15 起不再运行 i386 可执行文件，
  因此 32 位产物**只做结构验证**，不设运行断言；结构测试在所有宿主执行。

### D5 诊断

- 新增 `LK023`：一条链接命令混用 32 位与 64 位目标文件。
- `LK003`、`LK012`、`LK018` 的文案从「只接受 AMD64 / ELF64 / Mach-O 64」
  改为同时接受对应 32 位，错误仍指向无法识别的机器或 class。
- 其余 `LK` 码语义不变；退出码仍为 `0` 成功、
  `1` 链接错误、`2` 用法错误。

### D6 验证

- 单元测试：扩展现有 `test_link_coff`、`test_link_pe`、
  `test_link_elf`、`test_link_macho`，
  覆盖 32 位读取、重定位、布局、头部字段、导入槽宽与可复现性。
- 结构端到端：`pe32_e2e.py`、`elf32_e2e.py`、
  `macho32_e2e.py` 解析头部与导入/动态结构；所有宿主运行。
- 运行端到端：PE32 在 Windows x64（WOW64）
  运行并断言退出码 42；ELF32 静态在 x86-64 Linux（启用 IA32 兼容）
  运行，动态部分仅在找到 32 位 glibc 与解释器时运行；
  非宿主或缺少运行环境返回 77。SKIP 不计为通过。
- 每阶段按 `AGENTS.md` §2.2「编码器/核心代码」
  行执行完整 Debug/Release ctest，并同步 `test-cases.md` 与文档门禁。

## 3. 被否决的方案

| 方案 | 理由 |
| --- | --- |
| 另立 `tatum-link32` 可执行文件 | 分裂 CLI 与符号合并核心，违背单一工具契约 |
| 32 位输入自动零扩展后走 64 位链路 | 改变字节语义与地址空间，无法产出合法 32 位产物 |
| 只做 PE32、暂缓 ELF32/Mach-O 32 | 不满足 ADR-0219 D5 第 4 阶段的「三格式」范围 |
| ELF32 采用 RELA 与 24 字节 dynsym | i386 ABI 使用 REL 与 16 字节符号，glibc 不接受 |
| 32 位 Mach-O 写运行断言 | 现代 macOS 无 i386 运行时，断言不可执行 |
| PE32 写重定位表并启用 ASLR | 首版固定基址即可，`.reloc` 显著放大范围 |

## 4. 后果与复审

- **正面**：三平台 32 位闭环；位宽模型为后续 16 位链接复用。
- **负面**：每个格式增加一条宽度分支，测试与布局代码量上升；
  ELF32 动态依赖宿主 i386 运行库；Mach-O 32 只能结构验证。
- **复审触发**：需要 32 位 PIE/重定位、GOT 数据导入、
  32 位 ARM、或 macOS 恢复 i386 运行时。
