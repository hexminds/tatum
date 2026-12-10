---
card_id: TC-310
title: tatum-link 第 3 阶段：Mach-O 64 静态与 libSystem 动态链接
level: L2
status: Done
owner: funnyddq
created: 2026-12-10
confirmed: 2026-12-10
related_adr: [ADR-0221, ADR-0219]
related_task: ADR-0219 D5 第 3 阶段
related_inv: [INV-01, INV-02, INV-05, INV-06, INV-07, INV-08]
---

# TC-310 `tatum-link` 第 3 阶段：Mach-O 64 静态与 libSystem 动态链接

## 目标

让 `tatum-link` 把 `tatum -f macho64` 产出的一个或多个 Mach-O 64
`MH_OBJECT` 链接为 macOS x86-64 可执行文件：

- 静态：不给 `-l`，合并对象与重定位，产出不依赖 libSystem、可用 BSD
  `syscall` 退出的 `MH_EXECUTE`。
- 动态：给 `-l system`，从 `/usr/lib/libSystem.B.dylib` 的 `nlist_64`
  解析未定义函数，生成 `__stubs`/`__got`、`LC_LOAD_DYLIB` 与
  `LC_DYLD_INFO_ONLY` 的立即绑定 opcodes，由 dyld 在加载时绑定。
- 两种形态都写 `LC_LOAD_DYLINKER`、`LC_MAIN`、`LC_BUILD_VERSION` 与
  ad-hoc 代码签名（`LC_CODE_SIGNATURE`）。

完成后在 macOS 上应能运行：

```sh
build/bin/tatum -f macho64 -o app.o app.asm
build/bin/tatum-link -o app -e _start app.o              # 静态
build/bin/tatum-link -o app -e _start -l system app.o    # 动态（libSystem）
./app
```

`tatum` / `tatum-dbg` 的 CLI、产物与行为零变化；PE32+ 与 ELF64 输出及
既有 Golden 零变化。

## 依据

- ADR：[ADR-0221](../docs/adr/0221-macho64-linking.md)（L2，必须
  `Accepted` 后本卡才能转 `Confirmed`）、ADR-0219（D4 动态链接、
  D5 第 3 阶段）
- 设计：`docs/design-object-files.md` §8（Mach-O 64 目标文件的节、
  重定位与符号）；`docs/design-linker.md`（本阶段追加 Mach-O 章节）
- 上游计划：第 1 阶段 TC-308、第 2 阶段 TC-309 已完成并推送

## 变更级别与理由

L2：新增 Mach-O 64 可执行文件输出契约、dyld 绑定与代码签名行为、
`LK018`–`LK022` 诊断码，并改动 `src/link/` 核心代码与验证矩阵。
按 `docs/process/change-control.md` §1 必须有 `Accepted` 的 ADR
（ADR-0221）。不修改宪章与项目定位，因此不是 L3。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/link/link_internal.h`：扩充分派与数据模型——新增
  `LINK_R_MACHO_SIGNED`/`LINK_R_MACHO_BRANCH`（或复用 `LINK_R_PC32`
  并记录 Mach-O 语义）、Mach-O 输入/动态库结构、绑定记录与原型。
- `src/link/link_macho.c`（新增）：读取 `MH_OBJECT` 的
  `LC_SEGMENT_64`/`LC_SYMTAB`/节/重定位，按段名与节属性合并。
- `src/link/link_macho_dyn.c`（新增）：读取 `.dylib` 的
  `LC_SYMTAB`/`LC_DYSYMTAB` 导出，按名解析函数导入。
- `src/link/link_macho_out.c`（新增）：`MH_EXECUTE` 段/节布局、
  `LC_MAIN`、`__stubs`/`__got`、`LC_DYLD_INFO_ONLY` bind opcodes、
  `LC_CODE_SIGNATURE` 与文件写出。
- `src/link/link_sha256.c`（新增）：C11 的 SHA-256，供 CodeDirectory
  页哈希与特殊槽使用；不引入外部依赖。
- `src/link/link_main.c`：按魔数识别 Mach-O、`--subsystem`/
  `--dynamic-linker` 校验、Mach-O 的 `-l` 搜索与阶段编排。
- `src/CMakeLists.txt`：把四个新源文件加入 `tatum-link` 目标。
- `src/diag_codes.def`：新增 `LK018`–`LK022`。
- `tests/unit/test_link_macho.c`（新增）：`MH_OBJECT` 读取、合并、
  `UNSIGNED/SIGNED/BRANCH` 重定位、错误码。
- `tests/unit/test_link_macho_dyn.c`（新增）：假 `.dylib` 导出、
  `__stubs`/`__got` 字节、bind opcodes、签名覆盖范围、可复现性。
- `tests/link/macho64_e2e.py` + 夹具（新增）：结构 Golden 在所有宿主
  运行；macOS 上追加运行断言，非 macOS 返回 77。
- `tests/unit/CMakeLists.txt`、`tests/CMakeLists.txt`、
  `tests/test-cases.cmake`：注册用例与说明。
- 文档：ADR-0221、`design-linker.md`、`design-object-files.md`（如
  Mach-O 输入口径需补）、`testing.md`、`05-high-level-design.md`、
  `09-operations.md`、`guide-user-manual.md`、`development-status.md`、
  `development-log.md`、`docs/diagnostics.md`、`docs/test-cases.md`。

### 2. 取向

- 数据结构：复用 `LinkImage`/`LinkOutSection`/`LinkSym`/`LinkReloc`，
  Mach-O 只新增读取、动态库与写出模块；Mach-O 的 pcrel 语义在读取时
  归一化为 `S + A - P`（字段值减 4）。
- 段/节：固定 `__PAGEZERO → __TEXT → __DATA → __LINKEDIT`；
  `__TEXT` 覆盖头、`__text`、`__const`、`__stubs`；`__DATA` 覆盖
  `__data`、`__bss`、`__got`；`__LINKEDIT` 覆盖 bind opcodes 与签名。
- 动态：立即绑定；每个导入一个 `__got` 槽与一个 `__stubs` 桩；
  bind opcode 按导入顺序生成。
- 签名：CodeDirectory 的 `codeLimit` 取签名数据起始偏移，页哈希覆盖
  `[0, codeLimit)`；签名数据自身不计入哈希。
- 复用：`link_sym_add`/`link_reloc_add`/`link_image_add_needed`；
  诊断走 `diag_error_c`，退出码与 PE/ELF 一致。

### 3. 兼容性与影响面

- `tatum`/`tatum-dbg` 的 CLI 与产物不变；`tatum-link` 的 PE32+ 与
  ELF64 分支不变（仅 `link_main.c` 增加格式分派）。
- 新 CLI 专用选项校验只影响 Mach-O 输入；既有 `LK` 码语义不改变。
- 生成物 `docs/diagnostics.md`、`docs/test-cases.md` 会变化。
- 不修改宪章、ADR-0219 的非目标与 32/16 位范围。

### 4. 被否决的方案与理由

- 只做静态：不满足 ADR-0219 D4 的系统库与动态链接要求。
- `LC_UNIXTHREAD` 静态入口：需硬编码线程状态与初始栈，无法复用
  `LC_MAIN`。
- 惰性绑定：首批只需立即绑定，`__stub_helper` 增加 dyld 状态与验证面。
- 调外部 `codesign`：违反 INV-05，且非 macOS 宿主不可用。
- 数据符号导入：本仓 macho64 writer 不产生 GOT 重定位，留后续批次。

### 5. 验证方式

- 单元测试：`test_link_macho`（读取/合并/重定位/错误码）、
  `test_link_macho_dyn`（导出/桩/GOT/bind/签名/可复现）。
- 结构端到端：`macho64_e2e.py` 解析头、`LC_SEGMENT_64`、入口、
  `__stubs`/`__got`、bind opcodes 与签名 blob；所有宿主运行。
- 运行端到端：仅 macOS 执行静态与 `-l system` 动态，断言退出码 42；
  非 macOS 返回 77，SKIP 不计通过。
- 全量 Debug/Release ctest 与 `check_docs`、`gen_test_docs --check`、
  `gen_diag_codes --check`、`doc_version --check`。

## 白名单

- `src/link/link_internal.h`
- `src/link/link_main.c`
- `src/link/link_macho.c`、`link_macho_dyn.c`、`link_macho_out.c`
- `src/link/link_sha256.c`
- `src/CMakeLists.txt`
- `src/diag_codes.def`、`src/diag_codes_table.h`
- `tests/unit/test_link_macho.c`、`test_link_macho_dyn.c`
- `tests/unit/CMakeLists.txt`
- `tests/link/macho64_e2e.py`、`tests/link/fixtures/macho64_*.asm`
- `tests/CMakeLists.txt`、`tests/test-cases.cmake`
- `docs/adr/0221-macho64-linking.md`、`docs/adr/README.md`
- `docs/design-linker.md`、`docs/design-object-files.md`、`docs/testing.md`
- `docs/05-high-level-design.md`、`docs/09-operations.md`
- `docs/guide-user-manual.md`、`docs/development-status.md`
- `docs/development-log.md`、`docs/diagnostics.md`、`docs/test-cases.md`
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡

## 风险

- 本机为 Windows，Mach-O 运行验证只能在 macOS 补跑；结构 Golden
  无法证明 dyld 与签名一定被接受。
- ad-hoc CodeDirectory 的字段、页哈希与特殊槽必须精确；任何布局变化
  都要重算，调试成本高于 PE/ELF。
- 本仓 macho64 writer 不支持 GOT/TLV 重定位，本阶段只能导入函数；
  数据符号导入、PIE、arm64 与 chained fixups 留后续。

## DoD

- [x] ADR-0221 置 `Accepted`，本卡置 `Confirmed`
- [x] 红阶段：先写失败测试并记录命令与失败数
- [x] 绿阶段：实现后相关测试全绿并记录命令与通过数
- [x] 按 `AGENTS.md` §2.2「编码器/核心代码」行执行完整 Debug/Release ctest
- [x] `docs/diagnostics.md`、`docs/test-cases.md` 已重生成并通过检查
- [x] 受控文档已升版且本卡只做一轮 `+0.1`
- [x] 标题/提交信息含 `TC-310`
- [x] 无新增编译警告

## 实际改动 / 偏离项（完成后填写）

- **已完成**：`link_macho.c`（MH_OBJECT 节/符号/重定位读取与合并）、
  `link_macho_dyn.c`（MH_DYLIB 导出、`__stubs`/`__got` 导入）、
  `link_macho_out.c`（MH_EXECUTE 布局、bind opcodes、ad-hoc 签名与
  写出）、`link_sha256.c`（C11 SHA-256）；`link_main.c` 增加 Mach-O
  格式分派、`-l` 搜索与 `--subsystem`/`--dynamic-linker` 校验；新增
  `LK018–LK022`；`src/CMakeLists.txt`、单元测试与 CTest 注册同步。
- **红/绿阶段**：先落地 `test_link_macho` 与 `test_link_macho_dyn` 并
  运行；首轮出现读取失败（`LK021`）、节尺寸/符号偏移与 MH_EXECUTE
  布局断言失败。修复重定位节号、`ncmds`/`sizeofcmds` 与 dylinker
  命令长度后，两项分别 **61/61**、**39/39** 通过；`macho64_e2e`
  结构检查通过，非 macOS 返回 77。
- **验证**：`ctest --test-dir build -C Debug -j 8` 与 Release 均
  **298/298** 通过（`elf64_e2e`、`macho64_e2e` 在 Windows 按 77 SKIP）；
  `check_docs`、`gen_test_docs --check`、`gen_diag_codes --check`、
  `doc_version --check` 全部通过；无新增编译警告。
- **偏离项**：动态库导出按名线性扫描全部 `nlist_64`，并把 `N_INDR`
  视作可导入函数，以覆盖 libSystem 的 reexport 桩；`LC_DYSYMTAB`
  未作为唯一导出范围来源。ad-hoc 签名尾部补零到 16 字节对齐，
  SuperBlob length 含填充。CodeDirectory `flags` 取 `CS_ADHOC(0x2)`，
  以明确 ad-hoc 语义；ADR-0221 D4 已同步修正。其余与 ADR-0221 一致。
- **限制**：macOS 运行验证需在 macOS 宿主补跑；惰性绑定、weak bind、
  export trie、`chained fixups`、arm64、PIE 与数据符号导入未做。
