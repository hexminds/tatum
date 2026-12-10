---
card_id: TC-309
title: tatum-link 第 2 阶段：ELF64 静态与 glibc 动态链接
level: L2
status: Done
owner: funnyddq
created: 2026-12-10
confirmed: 2026-12-10
related_adr: [ADR-0220, ADR-0219]
related_task: ADR-0219 D5 第 2 阶段
related_inv: [INV-01, INV-02, INV-05, INV-06, INV-07, INV-08]
---

# TC-309 `tatum-link` 第 2 阶段：ELF64 静态与 glibc 动态链接

## 目标

让 `tatum-link` 把 `tatum -f elf64` 产出的一个或多个 ELF64 ET_REL 目标文件
链接为 Linux x86-64 可执行文件：

- 静态：不给 `-l`，合并对象与重定位，产出无解释器、无 `.dynamic` 的
  `ET_EXEC`，可直接运行。
- 动态：给 `-l c`，从未定义函数据 glibc 的 `.dynsym` 解析，生成
  `.interp`、`.plt`、`.got.plt`、`.dynsym`、`.dynstr`、`.rela.plt`、
  `.dynamic` 与 `PT_INTERP`/`PT_DYNAMIC`，运行时由 `ld-linux` 解析。

完成后在 Linux 上应能运行：

```sh
build/bin/tatum -f elf64 -o app.o app.asm
build/bin/tatum-link -o app -e _start app.o            # 静态
build/bin/tatum-link -o app -e _start -l c app.o       # 动态（glibc）
./app
```

`tatum` / `tatum-dbg` 的 CLI、产物与行为零变化；PE32+ 输出与既有 Golden
零变化。

## 依据

- ADR：[ADR-0220](../docs/adr/0220-elf64-linking.md)（L2，必须 `Accepted`
  后本卡才能转 `Confirmed`）、ADR-0219（D4 动态链接、D5 第 2 阶段）
- 设计：`docs/design-object-files.md` §5（ELF64 ET_REL 的节/符号/重定位）；
  `docs/design-linker.md`（数据流与诊断约定，本阶段追加 ELF64 章节）
- 上游计划：ADR-0219 D5 第 2 阶段；第 1 阶段 TC-308 已完成并通过验证

## 变更级别与理由

L2：新增 ELF64 可执行文件输出契约、新增公共 CLI 选项
`--dynamic-linker`、新增 `LK012`–`LK017` 诊断码，并改动 `src/link/` 核心
代码与验证矩阵。按 `docs/process/change-control.md` §1 必须有 `Accepted`
的 ADR（ADR-0220）。不修改宪章与项目定位，因此不是 L3。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/link/link_internal.h`：扩充分发与数据模型——新增
  `LINK_R_PC32`/`LINK_R_ABS32S`/`LINK_R_ABS16`/`LINK_R_ABS8`，
  符号增加类型（函数/数据/未知），新增 ELF 输入与动态库结构及原型。
- `src/link/link_elf.c`（新增）：ELF64 ET_REL 读取（头、节、`.symtab`/
  `.strtab`、`.rela.*`），按 `sh_flags` 分类到 `.text/.rodata/.data/.bss`。
- `src/link/link_elf_dyn.c`（新增）：ELF64 ET_DYN 读取与导出名查找；
  `.dynsym/.dynstr/.rela.plt/.plt/.got.plt/.dynamic` 的布局与填充。
- `src/link/link_elf_out.c`（新增）：ET_EXEC 节序、程序头、地址与文件
  偏移分配、重定位应用、节头与文件写出。
- `src/link/link_main.c`：输入魔数探测与格式分派、`--dynamic-linker`、
  ELF64 下 `-l` 的 `.so` 搜索、`--subsystem` 仅限 PE 的校验。
- `src/CMakeLists.txt`：把三个新源文件加入 `tatum-link` 目标。
- `src/diag_codes.def`：新增 `LK012`–`LK017`。
- `tests/unit/test_link_elf.c`（新增）：ET_REL 读取、合并、静态布局与
  重定位、GOT 重定位负例。
- `tests/unit/test_link_elf_dyn.c`（新增）：动态表结构、`JUMP_SLOT`、
  PLT 字节、可复现性。
- `tests/unit/CMakeLists.txt`：注册两个单元测试。
- `tests/link/elf64_e2e.py`（新增）：静态与动态端到端，仅 Linux 运行。
- `tests/link/fixtures/elf64_static_exit.asm`、`elf64_libc_exit.asm`
  （新增）：`syscall` 退出 42 与 `getpid` + `syscall` 退出 42（另含
  不可达的 `puts` 导入）两个夹具。
- `tests/CMakeLists.txt`、`tests/test-cases.cmake`：注册 `elf64_e2e`。
- 文档：`docs/adr/0220-elf64-linking.md`（置 Accepted）、
  `docs/adr/README.md`（索引状态）、`docs/design-linker.md`（追加
  ELF64 章节）、`docs/testing.md`（链接器验证行覆盖 ELF64）、
  `docs/09-operations.md`（产物说明）、`docs/05-high-level-design.md`
  （`link` 模块补 ELF64）、`docs/guide-user-manual.md`
  （§11.4 增补 ELF64 用法）、`docs/development-status.md`、
  `docs/development-log.md`、`docs/diagnostics.md`（生成物）、
  `docs/test-cases.md`（生成物）。

### 2. 取向

- **复用而非重写**：继续用 `LinkImage`/`LinkSection`/`LinkSym`/
  `LinkReloc`；`link_merge.c` 的全局/局部/弱符号合并与重复定义检测
  原样复用；ELF64 只新增读取、动态库与写出三个编译单元。
- **重定位模型**：内部枚举补齐 ELF 需要的 `PC32`（`S + A - P`）、
  `ABS32S`、`ABS16`、`ABS8`；`PLT32` 在目标为动态导入时改指 PLT 桩，
  为已定义符号时等同 `PC32`；GOT 系列直接报 `LK016`。
- **格式分派**：`link_main.c` 读首个输入的前 4 字节，`\x7fELF` 走 ELF64
  路径，否则走既有 COFF 路径；混用报 `LK013`；不新增 `-f` 选项。
- **动态库**：`-l <name>` 依次在 `-L` 目录与固定系统目录中找原样、
  `lib<name>.so`、`lib<name>.so.6`、`lib<name>.so.1`，跳过链接脚本；
  优先节头 `SHT_DYNSYM`，缺节头时经 `PT_DYNAMIC` 计算符号范围后线性
  扫描；只查导出名，不实现哈希表。
- **动态表**：`.dynsym[0]` 为空；导入函数各占一项 `GLOBAL|FUNC`、
  `SHN_UNDEF`；`.rela.plt` 为 `JUMP_SLOT`（`r_info = sym << 32 | 7`）；
  PLT 桩 6 字节 `FF 25 disp32`；`.dynamic` 采用立即绑定
  （`DT_FLAGS = DF_BIND_NOW`、`DT_BIND_NOW`），不实现惰性 `PLT0`。
- **布局**：基址默认 `0x400000`，页对齐 `0x1000`；两个 `PT_LOAD`
  （R+X：头/`.interp`/`.text`/`.plt`/`.rodata`；R+W：`.data`/`.bss`/
  动态节），加 `PT_GNU_STACK`；动态时加 `PT_INTERP`/`PT_DYNAMIC`；
  `.bss` 只计内存大小；空节不写节表。
- **可复现**：无时间戳字段，不写绝对路径；同一输入两次链接逐字节一致。
- **错误处理**：所有新增失败路径落到 `LK012`–`LK017` 或既有 `LK005`/
  `LK009`/`LK010`/`LK011`，诊断走 stderr，退出码 0/1/2 不变。

### 3. 兼容性与影响面

- PE32+ 输出路径只被「格式分派」包了一层，既有字节与 Golden 零变化；
  `test_link_coff`/`test_link_merge`/`test_link_pe`/`link_pe64_e2e`
  必须继续通过。
- CLI：既有选项语义不变；新增 `--dynamic-linker` 仅影响 ELF64 动态产物；
  `--subsystem` 在 ELF64 下报 `LK009`，属新增的失败路径。
- 诊断总数增加 6 条（`LK012`–`LK017`），`docs/diagnostics.md` 需重新
  生成，`gen_diag_codes.py --check` 覆盖率须仍为 100%。
- CTest 总数 292 → 295（`test_link_elf`、`test_link_elf_dyn`、
  `elf64_e2e`）；非 Linux 宿主上 `elf64_e2e` 返回 77，不计通过。
- `03-requirements.md` 的 FR-104 状态保持「进行中」（本阶段是其一部分，
  不新增 FR）；`07-traceability.md` 无需改行。

### 4. 被否决的方案与理由

- 输出 PIE（`ET_DYN`）：需要完整 GOT 与 `R_X86_64_RELATIVE` 模型，
  固定基址 ET_EXEC 已能闭环。
- 惰性绑定：需要复刻 `PLT0` 与 `GOT[1]/[2]` 协议，立即绑定行为确定。
- 数据符号导入（copy relocation）：需要复制空间与初始化时序，首版只做
  函数导入，数据符号报 `LK017`。
- 解析 `ld.so.cache`：需要二进制缓存格式；固定目录列表加 `-L` 足够。
- 新增 `-f elf64` 选项：输出格式可由输入魔数唯一确定，多一个选项只会
  增加不一致状态。
- 复用 PE 布局代码：两种格式段/节语义差异大，共用会让两边都难验证。

### 5. 验证方式

- `test_link_elf`：手工构造 ET_REL 字节，校验节/符号/重定位读取；两个
  对象合并后的节偏移与符号地址（手工推导）；静态布局的基址、入口、
  `PT_LOAD` 边界；`64/PC32/PLT32/32/32S/16/8` 重定位结果（按 ABI 公式
  手算）；`GOTPCREL` 报 `LK016`；非 x86-64 或非 ET_REL 报 `LK012`。
- `test_link_elf_dyn`：手工构造含 `.dynsym` 的 ET_DYN，校验导出名查找；
  断言 `.dynamic` 标签序列与取值、`.rela.plt` 的 `r_offset`/`r_info`、
  PLT 桩字节、`DT_NEEDED` 字符串；两次链接逐字节一致；缺符号报
  `LK015`、库格式错误报 `LK014`。
- `elf64_e2e`（仅 Linux）：静态夹具 `mov eax,60; mov edi,42; syscall`
  → 链接 → 运行，断言退出码 42；动态夹具 `call getpid` + `syscall 60`
  （另含不可达的 `puts` 导入）以 `-l c` 链接，断言退出码 42；其余平台
  返回 77。
- 负例：`LK012`/`LK013`/`LK014`/`LK015`/`LK016`/`LK017` 各至少一条，
  并复测 `LK005`/`LK010`/`LK011` 在 ELF64 路径下的行为。
- 回归：`AGENTS.md` §2.2「编码器/词法/解析器/执行器核心代码」行——
  完整 Debug/Release CTest、无新增警告；文档门禁
  `check_docs`、`gen_test_docs --check`、`doc_version --check`、
  `gen_diag_codes --check`、`check_context_budget`。

## 允许改动的文件（白名单）

- `src/link/link_internal.h`、`src/link/link_main.c`、
  `src/link/link_elf.c`、`src/link/link_elf_dyn.c`、
  `src/link/link_elf_out.c`
- `src/CMakeLists.txt`、`src/diag_codes.def`
- `tests/unit/test_link_elf.c`、`tests/unit/test_link_elf_dyn.c`、
  `tests/unit/CMakeLists.txt`
- `tests/link/elf64_e2e.py`、`tests/link/fixtures/elf64_static_exit.asm`、
  `tests/link/fixtures/elf64_libc_exit.asm`
- `tests/CMakeLists.txt`、`tests/test-cases.cmake`
- `docs/adr/0220-elf64-linking.md`、`docs/adr/README.md`
- `docs/design-linker.md`、`docs/testing.md`、`docs/09-operations.md`、
  `docs/05-high-level-design.md`、`docs/guide-user-manual.md`、
  `docs/development-status.md`、`docs/development-log.md`
- `docs/diagnostics.md`（生成物，重新生成）、`docs/test-cases.md`
  （生成物，重新生成）
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡

## 明确禁止

- 修改 `tatum` / `tatum-dbg` 的选项、退出码、stdout/stderr 分流或产物字节。
- 改变 PE32+ 输出字节或既有 `test_link_*` 的期望值。
- 修改既有 `LK001`–`LK011` 的触发语义；只允许在文档中泛化对两种格式的
  描述。
- 手改 `docs/diagnostics.md`、`docs/test-cases.md` 等生成物。
- 引入第三方库或运行时依赖（INV-05）。
- 实现 PIE、copy relocation、归档库、静态 glibc、调试信息、惰性绑定、
  符号版本（均属 ADR-0220 D7 范围外）。
- 为通过测试放宽断言、跳过用例或把 SKIP 当作通过。

## 测试计划（先于实现填写）

- 新增测试：`test_link_elf`、`test_link_elf_dyn`、`elf64_e2e`；CTest 名称
  同名。
- 红阶段命令与预期失败：
  `cmake --build build --config Debug --target test_link_elf` 先因源文件
  不存在而失败；补齐桩代码后因断言失败（未实现读取/布局）；记录失败
  用例名与断言差异。
- 失败路径：`LK012`–`LK017` 各至少一条负例；非 Linux 上 `elf64_e2e`
  返回 77。
- 运行证据：Linux 上 `elf64_e2e` 静态与动态两条路径退出码均为 42；
  `test_link_elf_dyn` 两次链接产物逐字节相同。

## 验收

- [x] 前置：ADR-0220 置 `Accepted`，本卡置 `Confirmed` 后才写实现
- [x] 红阶段：先写测试并看到失败（`test_link_elf` 先因重定位应用与
      16/8 位期望值失败；`test_link_elf_dyn` 因 `.got.plt` 保留槽位移
      断言失败）
- [x] 绿阶段：实现后相关测试全绿（`test_link_elf` 44 项、
      `test_link_elf_dyn` 52 项，均通过）
- [x] 按 `AGENTS.md` §2.2「编码器/词法/解析器/执行器核心代码」行执行完整验证
- [x] 生成物已重新生成并通过检查脚本（`docs/diagnostics.md`、
      `docs/test-cases.md`）
- [x] 受控文档已升版且本卡只做一轮 `+0.1`
- [x] 标题/提交信息含编号锚点（如 `feat(cli): TC-309 ...`）
- [x] 无新增编译警告

## 需要同步的文档

- [ ] `docs/adr/0220-elf64-linking.md`（置 Accepted）、`docs/adr/README.md`
- [ ] `docs/design-linker.md`（追加 ELF64 读入、布局、动态表、诊断）
- [ ] `docs/testing.md`（链接器验证行覆盖 ELF64 与 `elf64_e2e`）
- [ ] `docs/09-operations.md`（ELF64 产物与平台说明）、
      `docs/05-high-level-design.md`（`link` 模块补 ELF64）、
      `docs/guide-user-manual.md` §11.4（用法与限制）
- [ ] `docs/development-status.md`（快照：CTest 数、产物、测试数）、
      `docs/development-log.md`（编年条目）
- [ ] `.ai/sessions/` 交接记录、`.ai/handoff-practices.md`

## 实际改动 / 偏离项（完成后填写）

- **已完成**：`link_elf.c`（ET_REL 读取与合并）、`link_elf_dyn.c`
  （ET_DYN 导出与 PLT 导入）、`link_elf_out.c`（ET_EXEC 布局、重定位、
  程序头/节头与写出）、`link_main.c` 的格式分派与 `--dynamic-linker`；
  新增 `test_link_elf`（44 项）、`test_link_elf_dyn`（52 项）、
  `elf64_e2e`；CTest 292→295。
- **偏离 1（节序）**：`.bss` 从 ADR-0220 D4 原文的 `.data` 之后改放到
  文件末尾（`.dynamic` 之后、`.shstrtab` 之前），避免 `.bss` 夹在中间
  造成后续文件段填充空洞。ADR-0220 已同步升到 0.2。
- **偏离 2（动态标签）**：没有 `.rela.dyn`，因此不写
  `DT_RELA/DT_RELASZ/DT_RELAENT`，只用 `DT_JMPREL/DT_PLTRELSZ/
  DT_PLTREL` 描述 `.rela.plt`。
- **偏离 3（重定位溢出诊断）**：`R_X86_64_32/32S/16/8` 与 PC32 的取值
  越界改报既有 `LK008`；`LK016` 只表示不支持的 ELF 重定位类型（GOT
  系列等）。ADR-0220 D2/D6 已同步措辞。
- **偏离 4（可执行位）**：非 Windows 写出后用 `chmod 0755` 补执行位，
  否则 `fopen` 新建文件不带 `x`，无法按卡内示例直接 `./app`。
- **限制**：固定基址、无 PIE、无 copy relocation、无符号版本、无惰性
  绑定、无归档库/调试信息；数据与 TLS 符号导入报 `LK017`。
