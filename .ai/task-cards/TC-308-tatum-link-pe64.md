---
card_id: TC-308
title: tatum-link 首批：Windows PE32+ 链接器
level: L3
status: Confirmed
owner: funnyddq
created: 2026-12-10
confirmed: 2026-12-10
related_adr: [ADR-0219, ADR-0045, ADR-0056]
related_task: ADR-0219 D5 第 1 阶段（用户 2026-12-10 选定首批 Windows PE64）
related_inv: [INV-01, INV-02, INV-05, INV-06, INV-07, INV-08]
---

# TC-308 `tatum-link` 首批：Windows PE32+ 链接器

## 目标

新增可执行文件 `tatum-link`，把 `tatum -f win64` 产出的一个或多个 COFF AMD64
目标文件链接成可在 Windows x64 运行的 PE32+ 控制台程序。未定义符号从
`-l <dll>` 指定的系统 DLL 导出表按名字解析，生成 IAT 与跳转桩；入口由
`-e` 指定；不依赖 CRT。`tatum` / `tatum-dbg` 的 CLI、产物与行为零变化。

完成后应能运行：

```sh
build/bin/tatum -f win64 -o app.obj app.asm
build/bin/tatum-link -o app.exe -e start -l kernel32 app.obj
build/bin/app.exe
```

## 依据

- 宪章：`docs/01-charter.md` §3 第 2 条（本卡随 ADR-0219 一起修改）
- ADR：ADR-0219（L3，必须 `Accepted`）、ADR-0045（COFF AMD64 写出）、
  ADR-0056（诊断码）
- 设计：`docs/design-object-files.md` §7（COFF 对象布局）；本卡新增
  `docs/design-linker.md`
- 上游计划：ADR-0219 D5 第 1 阶段

## 变更级别与理由

L3：修改宪章 §3 非目标（新增链接器），并新增独立可执行产物与 `LK` 诊断
号段。先决条件：ADR-0219 置 `Accepted`、宪章 §3 完成修订、本卡置
`Confirmed`。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/link/link_internal.h`：链接器内部数据模型与模块接口（输入、节、符号、
  重定位、导入、映像）。
- `src/link/link_main.c`：入口、选项循环、阶段编排与退出码。
- `src/link/link_opts.c`：`tatum-link` 选项表与校验（复用 `src/opts.c`）。
- `src/link/link_coff.c`：COFF AMD64 目标文件读取（头、节、重定位、符号、
  字符串表）。
- `src/link/link_merge.c`：按名/属性合并节；全局/局部符号解析与重复定义检测。
- `src/link/link_import.c`：PE DLL 导出表读取、导入描述、IAT 与跳转桩生成。
- `src/link/link_pe.c`：PE32+ 头部、节表、导入目录与文件写出。
- `src/CMakeLists.txt`：新增 `tatum-link` 目标（`src/link/*.c` + `opts.c`），
  输出到 `build/bin/`，与既有目标一致。
- `src/diag_codes.def`：新增 `LK001`–`LK011` 诊断码。
- `tests/unit/test_link_coff.c`、`test_link_merge.c`、`test_link_pe.c`：读取、
  合并、导出表与头部写出的单元测试。
- `tests/link/pe64_e2e.py`、`tests/link/fixtures/pe64_exit.asm`：汇编→链接→
  运行端到端测试与固定输入。
- `tests/unit/CMakeLists.txt`、`tests/CMakeLists.txt`、`tests/test-cases.cmake`：
  注册新测试（运行测试非 Windows 时 SKIP 77）。
- 文档：`docs/adr/0219-linker-introduction.md`、`docs/adr/README.md`、
  `docs/design-linker.md`（新增）、`docs/00-index.md`、`docs/01-charter.md`、
  `docs/03-requirements.md`、`docs/05-high-level-design.md`、
  `docs/07-traceability.md`、`docs/09-operations.md`、
  `docs/guide-user-manual.md`、`docs/keywords.md`、`docs/testing.md`、
  `docs/development-status.md`、`docs/development-log.md`、
  `docs/diagnostics.md`（生成物）、`docs/test-cases.md`（生成物）。

### 2. 取向

- **数据模型**：`LinkSection`（名字、特征、对齐、字节、大小、输出 RVA/偏移）、
  `LinkSymbol`（名字、定义状态、所属节、节内偏移、绑定）、`LinkReloc`
  （节、偏移、类型、符号下标）、`LinkImport`（DLL、名字、IAT 槽、桩地址）。
  所有下标稳定，读取阶段结束后不再增长。
- **解析**：一次读入全部输入到内存，按节名 + 特征合并；`.text`/`.rdata`/
  `.data`/`.bss` 固定顺序输出，其他自定义节按首现顺序追加，同类节保持
  输入顺序（确定性，满足 INV-08）。
- **符号**：每个输入对象维护独立符号表；定义符号映射到合并后的节 + 偏移；
  未定义符号先查其他对象，再查 `-l` 导入表；强定义重复报错，弱符号取
  首个强定义或首个弱定义。
- **布局**：默认 ImageBase `0x140000000`，SectionAlignment `0x1000`，
  FileAlignment `0x200`，头区 `0x400`；`.text` 从 `0x1000` 起，后续节按
  对齐递增；`.bss` 不占文件字节；`.idata` 放在初始化数据之后。
- **重定位**：内部统一为 `LINK_R_ADDR64`、`LINK_R_ADDR32`、`LINK_R_ADDR32NB`、
  `LINK_R_REL32`、`LINK_R_SECTION`、`LINK_R_SECREL`。COFF 输入映射为
  `ADDR64/ADDR32/ADDR32NB/REL32/SECTION/SECREL`；`REL32` 按
  `S + A - (P + 4)` 计算，`A` 从字段读出；未知类型报 `LK008`。
- **导入**：不解析 `.lib`，直接读 `-l` 对应的 DLL（先 `-L` 目录，再
  `%SystemRoot%\System32`）的导出目录；按名字查导出，构造
  `IMAGE_IMPORT_DESCRIPTOR`、ILT/IAT、hint/name 表；每个导入在 `.text`
  末尾生成 6 字节桩 `FF 25 <rel32>`，调用点 `REL32` 重定位到桩。
  `kernel32` 等 DLL 的导出可能是转发字符串（`DLL.Function`，如指向
  `KernelBase`），需递归跟随并设深度上限（8 层），循环或超限报 `LK007`。
- **输出**：PE32+ 固定基址，`IMAGE_FILE_RELOCS_STRIPPED`，不生成 `.reloc`，
  不启用 ASLR；Subsystem 默认 `console`（3），可用 `--subsystem` 覆盖；
  时间戳、校验和写 0，保证可复现。
- **入口**：`-e <symbol>` 必需；解析为 `节 RVA + 节内偏移`；找不到报
  `LK010`。
- **退出码**：0 成功、1 链接错误、2 用法错误；诊断一律 stderr。

### 3. 兼容性与影响面

- 只新增 `tatum-link` 目标与 `src/link/` 源文件；`tatum` / `tatum-dbg` 的
  源码、CLI、产物字节与既有 Golden 零变化。
- `diag_codes.def` 新增 `LK` 号段，诊断总数增加，`docs/diagnostics.md`
  需重新生成；既有 `AS/PA/CL/OB/DB` 码不变。
- `CMakeLists.txt` / `tests/*` 新增目标与用例，既有 288 条 CTest 不变。
- 宪章 §3 修改后，`03-requirements.md` 与 `07-traceability.md` 增加链接器
  相关 FR；不改变既有 FR 的验收口径。

### 4. 被否决的方案与理由

- 调用系统 `link.exe`：与「自有链接器」目标冲突，且覆盖率与行为不可控。
- 首批解析 `.lib` 导入库：需要额外的归档格式与导入描述解析；直接读 DLL
  导出表即可覆盖 `kernel32`/`msvcrt` 等系统库，范围更小。
- 首批生成 `.reloc` 并启用 ASLR：需要完整基址重定位遍历与测试；固定基址
  加 `RELOCS_STRIPPED` 足以运行，ASLR 留后续批次。
- 自动 CRT 启动：链接器职责是合并与重定位，不是运行时；入口由用户显式
  指定，避免隐式初始化语义。
- 三平台同时开工：动态链接差异大，PE64 可在本机闭环，先打通一个平台。

### 5. 验证方式

- `test_link_coff`：手工构造 COFF 字节，校验节、符号、重定位、字符串表读取；
  期望值来源为 PE/COFF 规范与 `docs/design-object-files.md` §7。
- `test_link_merge`：两个对象合并，校验全局符号、局部符号、重复定义与未定义
  符号；期望值为手工推导的合并偏移。
- `test_link_pe`：固定输入生成 PE，解析头部与导入表，校验 Machine、
  SizeOfImage、AddressOfEntryPoint、导入 DLL/函数名、IAT 槽；并与第二次
  运行的产物逐字节比较（可复现）。
- `pe64_e2e.py`（仅 Windows）：汇编夹具 → 链接 → 运行，断言退出码 42；
  用 Python 标准库 `struct` 解析 PE 头与导入目录，断言 `kernel32.dll` 与
  `ExitProcess`；非 Windows 返回 77。
- 负例：重复定义（`LK004`）、未定义符号（`LK005`）、DLL 打不开（`LK006`）、
  导出名不存在（`LK007`）、不支持的重定位（`LK008`）、入口缺失（`LK010`）、
  未知选项（`LK009`）；均断言退出码与 stderr 码。
- 回归：`AGENTS.md` §2.2「编码器/核心代码」行——完整 Debug/Release
  CTest、无新增警告；文档门禁 `check_docs`、`gen_test_docs --check`、
  `doc_version --check`。

## 允许改动的文件（白名单）

- `src/link/link_internal.h`、`src/link/link_main.c`、`src/link/link_opts.c`、
  `src/link/link_coff.c`、`src/link/link_merge.c`、`src/link/link_import.c`、
  `src/link/link_pe.c`
- `src/CMakeLists.txt`、`src/diag_codes.def`
- `tests/unit/test_link_coff.c`、`tests/unit/test_link_merge.c`、
  `tests/unit/test_link_pe.c`、`tests/unit/CMakeLists.txt`
- `tests/link/pe64_e2e.py`、`tests/link/fixtures/pe64_exit.asm`
- `tests/CMakeLists.txt`、`tests/test-cases.cmake`、`tests/gen_diag_codes.py`
  （源码诊断调用点扫描扩到 `src/**/*.c`）
- `docs/adr/0219-linker-introduction.md`、`docs/adr/README.md`
- `docs/design-linker.md`、`docs/00-index.md`、`docs/01-charter.md`、
  `docs/03-requirements.md`、`docs/05-high-level-design.md`、
  `docs/07-traceability.md`、`docs/09-operations.md`、
  `docs/guide-user-manual.md`、`docs/keywords.md`、`docs/testing.md`
- `docs/development-status.md`、`docs/development-log.md`
- `docs/diagnostics.md`（生成物，重新生成）、`docs/test-cases.md`（生成物，
  重新生成）
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡

## 明确禁止

- 修改 `tatum` / `tatum-dbg` 的选项、退出码、stdout/stderr 分流或产物字节。
- 修改既有 `AS/PA/CL/OB/DB` 诊断码含义或既有 Golden。
- 手改 `docs/diagnostics.md`、`docs/test-cases.md` 等生成物。
- 引入第三方库或运行时依赖（INV-05）。
- 用 `link.exe`、`lld-link` 等外部链接器完成核心功能。
- 为通过测试放宽断言、跳过用例或把 SKIP 当作通过。
- 实现 `.reloc`/ASLR、CRT、归档库、调试信息（均留后续批次）。

## 测试计划（先于实现填写）

- 新增测试：`test_link_coff`、`test_link_merge`、`test_link_pe`、
  `tests/link/pe64_e2e.py`；CTest 名称分别为 `test_link_coff`、
  `test_link_merge`、`test_link_pe`、`link_pe64_e2e`。
- 红阶段命令与预期失败：
  `cmake --build build --config Debug --target test_link_coff` 先因源文件不存在
  或断言失败；记录失败用例名与断言差异。
- 失败路径：`LK004`–`LK010` 各至少一条负例；非 Windows 上 `link_pe64_e2e`
  返回 77。
- 运行证据：Windows 上 `link_pe64_e2e` 退出码 42；`test_link_pe` 两次产物
  逐字节相同。

## 验收

- [ ] 红阶段：先写测试并看到失败（记录命令 + 失败数）
- [ ] 绿阶段：实现后相关测试全绿（记录命令 + 通过数）
- [ ] 按 `AGENTS.md` §2.2「编码器/词法/解析器/执行器核心代码」行执行完整验证
- [ ] 生成物已重新生成并通过检查脚本（`docs/diagnostics.md`、
      `docs/test-cases.md`）
- [ ] 受控文档已升版且本卡只做一轮 `+0.1`
- [ ] 提交信息含 type 前缀与编号锚点（如 `feat(ld): TC-308 ...`）
- [ ] 无新增编译警告

## 需要同步的文档

- [ ] `docs/01-charter.md` §3 非目标修订、§2 能力表
- [ ] `docs/adr/0219-linker-introduction.md`（置 Accepted）、`docs/adr/README.md`
- [ ] `docs/design-linker.md`（新增：模块、数据流、PE64 布局、导入机制）
- [ ] `docs/00-index.md`、`docs/03-requirements.md`、`docs/05-high-level-design.md`、
      `docs/07-traceability.md`、`docs/09-operations.md`
- [ ] `docs/guide-user-manual.md`、`docs/keywords.md`、`docs/testing.md`
- [ ] `docs/development-status.md`（快照）、`docs/development-log.md`（编年）
- [ ] `.ai/sessions/` 交接记录、`.ai/handoff-practices.md`

## 实际改动 / 偏离项（完成后填写）

- **已完成**：`tatum-link` 可执行文件、COFF AMD64 读入、节/符号合并、
  DLL 导出解析、IAT 与 `FF 25` 桩、PE32+ 布局/重定位/写出；新增
  `test_link_coff`（17）、`test_link_merge`（19）、`test_link_pe`（50）
  与 `link_pe64_e2e`；CTest 288→292。
- **白名单追加 `tests/gen_diag_codes.py`**：诊断覆盖门禁原先只扫描
  `src/*.c`，`tatum-link` 位于 `src/link/`，需要扩到 `src/**/*.c` 才能
  覆盖 `LK` 码；扫描语义不变。
- **偏离 1（空节）**：`ensure_sections` 仍保留 `.rdata/.data/.bss` 以
  维持符号与布局模型，但 `build_order` 不把零尺寸节写进 PE；实测
  零尺寸节会让 Windows 加载器报「不是有效的 Win32 应用程序」。
- **偏离 2（导入转发）**：不自行展开 `DLL.Function` 转发，只校验转发
  字符串可读并仍从原 DLL 导入；系统加载器负责实际解析。
- **偏离 3（ILT/IAT 单位）**：ILT/IAT 槽写 hint/name 的 RVA；首版曾
  写 VA，导致加载器把 0x40005048 当作 RVA 而拒绝，已修正。
- **限制**：固定基址、无 ASLR、不生成 `.reloc`；无 CRT、无归档库、
  无共享库、无调试信息/异常表；不按序号导入；32/16 位与 ELF64/
  Mach-O 64 留后续阶段。
