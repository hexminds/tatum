---
card_id: TC-311
title: tatum-link 第 4 阶段：PE32 / ELF32 / Mach-O 32 链接
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-10
confirmed: 2026-12-10
related_adr: [ADR-0222, ADR-0219]
related_task: ADR-0219 D5 第 4 阶段
related_inv: [INV-01, INV-02, INV-05, INV-06, INV-07, INV-08]
---

# TC-311 `tatum-link` 第 4 阶段：PE32 / ELF32 / Mach-O 32 链接

## 目标

让 `tatum-link` 在既有 64 位链路之外接受 32 位目标文件并产出对应
可执行文件：

- `-f win32` COFF i386 → PE32；`-l kernel32` 经 DLL 导出表解析导入。
- `-f elf32` ET_REL i386 → ELF32 ET_EXEC；静态与 `-l c` glibc 动态。
- `-f macho32` MH_OBJECT i386 → MH_EXECUTE；静态与 `-l system` 动态。

一条链接命令只产出一个位宽；32/64 位混链报 `LK023`。`tatum` /
`tatum-dbg` 的 CLI、产物与行为零变化；PE32+、ELF64、Mach-O 64 的
既有输出与 Golden 零变化。

## 依据

- ADR：[ADR-0222](../docs/adr/0222-32bit-linking.md)（本卡开工前已
  `Accepted`）、ADR-0219 D5 第 4 阶段
- 设计：[`design-object-files.md`](../docs/design-object-files.md)
  §7/§8/§9（32 位目标文件）、[`design-linker.md`](../docs/design-linker.md)
  §3–§14（本阶段追加 32 位小节）
- 上游：TC-308（PE32+）、TC-309（ELF64）、TC-310（Mach-O 64）已完成

## 变更级别与理由

L2：新增 32 位可执行文件输出契约、ELF32 动态链接布局、`LK023` 诊断，
并改动 `src/link/` 核心代码与验证矩阵。按 `change-control.md` §1 必须
有 `Accepted` ADR（ADR-0222）。不修改宪章与项目定位，不是 L3。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/link/link_internal.h`：`LinkImage` 增加 `bits`；新增 32 位
  输出原型（PE32 复用 `link_pe_*`，ELF32/Mach-O 32 新增函数）。
- `src/link/link_main.c`：按位宽选择默认基址与解释器；`--image-base`
  校验按格式与位宽；`LK023` 混链检测；帮助文案。
- `src/link/link_coff.c`：接受 `0x014C`；I386 重定位映射；位宽登记。
- `src/link/link_import.c`：4/8 字节槽宽、PE32 绝对桩与 RVA 回填。
- `src/link/link_pe.c`：PE32 可选头（`0x10B`/`0xE0`/`BaseOfData`）。
- `src/link/link_elf.c`：ELF32 节头/符号/REL 读取（隐式加数）。
- `src/link/link_elf_dyn.c`：ELF32 `.dynsym`/`.rel.plt`/`.got.plt`
  尺寸与导入解析。
- `src/link/link_elf_out.c`：ELF32 布局、动态节、程序头、节头与写出。
- `src/link/link_macho.c`：MH_MAGIC/LC_SEGMENT/nlist 12 读取。
- `src/link/link_macho_dyn.c`：32 位 dylib 导出读取与 4 字节 GOT。
- `src/link/link_macho_out.c`：32 位 MH_EXECUTE 布局、段/节命令、
  绝对桩与写出。
- `src/diag_codes.def`：新增 `LK023`，并修正 `LK003/LK012/LK018`
  文案以覆盖 32 位。
- `tests/unit/test_link_coff.c`、`test_link_pe.c`、`test_link_elf.c`、
  `test_link_macho.c`：新增 32 位用例（读取、重定位、布局、头部、
  槽宽、可复现、混链错误）。
- `tests/link/pe32_e2e.py`、`elf32_e2e.py`、`macho32_e2e.py` 与
  `tests/link/fixtures/*32*.asm`：结构端到端与宿主运行断言。
- `tests/CMakeLists.txt`、`tests/test-cases.cmake`：注册三个 e2e。
- 文档：`docs/adr/0222-32bit-linking.md`、`docs/adr/README.md`、
  `docs/design-linker.md`、`docs/testing.md`、`docs/05-high-level-design.md`、
  `docs/09-operations.md`、`docs/guide-user-manual.md`、
  `docs/development-status.md`、`docs/development-log.md`、
  `docs/diagnostics.md`、`docs/test-cases.md`。

### 2. 取向

- 位宽由输入魔数/class 决定，存 `LinkImage.bits`；首个输入定宽，
  后续不一致即 `LK023`。读取阶段只做校验，不转换字节。
- 重定位复用现有 `LinkRelocKind`：PE32 的 `DIR32/REL32` 与 ELF32 的
  `R_386_32/PC32/PLT32/16/8` 映射到 `ADDR32/REL32/PC32/PLT32/ABS16/
  ABS8`；隐式加数在读取时从合并后的字段读入。
- 布局沿用「固定基址、虚拟地址 = 基址 + 文件偏移」；ELF32 与 Mach-O
  32 的差异只在头/命令/槽宽，算法与 64 位一致。
- PE32/Mach-O 32 的导入桩统一为 `FF 25 abs32`；ELF32 为
  `FF 25 <GOT 槽 VA>`，配合 `R_386_JMP_SLOT` 与立即绑定。
- 复用现有 `link_sym_add`/`link_reloc_add`/`link_image_add_needed`；
  诊断仍走 `diag_error_c`。

### 3. 兼容性与影响面

- 64 位分支行为、字节与 Golden 不变；`link_main` 仅在未显式给出
  基址时按位宽调整默认值。
- `tatum`/`tatum-dbg` 零变化；新增 `LK023` 只影响混链错误路径。
- 生成物 `docs/diagnostics.md`、`docs/test-cases.md` 会变化。
- 不修改宪章、ADR-0219 的非目标与 16 位范围。

### 4. 被否决的方案与理由

- 另立 32 位专用工具：分裂 CLI 与符号合并核心。
- 32 位输入零扩展后走 64 位链路：改变地址语义，产物非法。
- ELF32 使用 RELA 与 24 字节 dynsym：不符合 i386 ABI。
- Mach-O 32 写运行断言：现代 macOS 无 i386 运行时。
- PE32 写 `.reloc` 并启用 ASLR：首版固定基址即可，范围过大。

### 5. 验证方式

- 单元测试：四项扩展用例，断言 32 位头部字段、槽宽、重定位结果、
  可复现与 `LK023`。
- 结构端到端：三个 `*32_e2e.py` 解析头、段、导入/动态节与桩字节。
- 运行端到端：PE32 在 Windows x64 跑退出码 42；ELF32 静态在 Linux
  跑退出码 42，动态部分仅在 i386 glibc 与解释器存在时跑；Mach-O 32
  只结构验证；非宿主返回 77。
- 全量 Debug/Release ctest 与四项文档门禁。

## 白名单

- `src/link/link_internal.h`、`link_main.c`、`link_coff.c`、
  `link_import.c`、`link_pe.c`、`link_elf.c`、`link_elf_dyn.c`、
  `link_elf_out.c`、`link_macho.c`、`link_macho_dyn.c`、`link_macho_out.c`
- `src/diag_codes.def`、`src/diag_codes_table.h`
- `tests/unit/test_link_coff.c`、`test_link_pe.c`、`test_link_elf.c`、
  `test_link_macho.c`
- `tests/link/pe32_e2e.py`、`elf32_e2e.py`、`macho32_e2e.py`、
  `tests/link/fixtures/pe32_exit.asm`、`elf32_static_exit.asm`、
  `elf32_libc_exit.asm`、`macho32_static_exit.asm`、
  `macho32_system_exit.asm`
- `tests/CMakeLists.txt`、`tests/test-cases.cmake`
- `docs/adr/0222-32bit-linking.md`、`docs/adr/README.md`
- `docs/design-linker.md`、`docs/testing.md`、`docs/05-high-level-design.md`、
  `docs/09-operations.md`、`docs/guide-user-manual.md`
- `docs/development-status.md`、`docs/development-log.md`、
  `docs/diagnostics.md`、`docs/test-cases.md`
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡

## 风险

- 本机只有 Windows：ELF32 动态与 Mach-O 32 的运行无法在本机验证，
  只能结构验证；ELF32 静态依赖 Linux 内核 IA32 兼容。
- i386 glibc 的 PLT/GOT 与 REL 语义必须精确，否则链接成功但运行失败。
- 32 位 ELF 的虚拟地址 = 基址 + 文件偏移依赖基址页对齐；默认
  `0x08048000` 满足，自定义基址需校验。

## DoD

- [x] ADR-0222 置 `Accepted`，本卡置 `Confirmed`
- [ ] 红阶段：先写失败测试并记录命令与失败数（**偏离**：本轮先实现后补测试，未保留红阶段记录）
- [x] 绿阶段：实现后相关测试全绿并记录命令与通过数
- [x] 按 `AGENTS.md` §2.2「编码器/核心代码」行执行完整 Debug/Release ctest（各 301/301）
- [x] `docs/diagnostics.md`、`docs/test-cases.md` 已重生成并通过检查
- [x] 受控文档已升版且本卡只做一轮 `+0.1`
- [ ] 标题/提交信息含 `TC-311`（未提交）
- [x] 无新增编译警告

## 实际改动 / 偏离项（完成后填写）

- 实际改动与「改动点与文件」一致，未新增源文件；32 位分支内嵌在既有
  模块中。
- 偏离 1：未严格先写失败测试；测试与实现同批完成，首次运行暴露两处
  测试期望错误（PE32 节数应为 3、Mach-O 32 本地节重定位 ext 位），
  修正后全绿。后续正确性任务应先落失败用例。
- 偏离 2：PE32 的 `LK009` 基址越界检查放在读取输入后、布局前，退出码
  按用法错误 `2`。
- 偏离 3：ELF32 库搜索新增 i386 目录并按 ELF class 过滤；64 位搜索
  结果不变。
- 验证：`test_link_coff` 27、`test_link_pe` 77、`test_link_elf` 66、
  `test_link_elf_dyn` 94、`test_link_macho` 107；`link_pe32_e2e` 在
  Windows 运行退出码 42；`elf32_e2e`/`macho32_e2e` 结构通过，
  Windows 上前者按 77 SKIP。
- 未提交（未获 §9 授权）。
