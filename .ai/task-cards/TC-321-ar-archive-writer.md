---
card_id: TC-321
title: OMF 归档工具 tatum-ar
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-11
confirmed: 2026-12-11
related_adr: [ADR-0226]
related_task: TC-320
related_inv: [INV-01, INV-02, INV-07, INV-08]
---

# TC-321 OMF 归档工具 tatum-ar

## 目标

- 新增可执行目标 `tatum-ar`，把 `tatum -f omf` 产出的 16/32 位 OMF
  目标文件打包成 Microsoft Library，供 `tatum-link -l` 直接消费。
- 子命令 `r`（创建，从零重建）、`t`（列成员）、`x`（提取），用户已
  选定；跨成员重复公共符号报错拒绝（用户选定）。
- `tatum`、`tatum-dbg`、`tatum-link` 的 CLI、产物与诊断不变。

## 依据

- ADR-0226（本批次）
- ADR-0223 D14（Microsoft Library 读取与按需拉取）
- ADR-0224/ADR-0225（16/32 位 OMF 记录形状）
- 外部判据：Microsoft Library/COFF 归档格式、`lib.exe` 与 `llvm-lib`
  的产物结构，以及 `tests/link/dos_omf_e2e.py` 的 `build_ms_lib`
  构造器（作为独立实现的格式对照）

## 变更级别与理由

L2：新增可执行目标与公开 CLI 契约，新增归档生成物契约与诊断前缀；
按 `change-control.md` §1 需 `Accepted` ADR 与 `Confirmed` 任务卡。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/ar/ar_internal.h`（新增）：归档成员、符号、读写原型的内部模型。
- `src/ar/ar_omf.c`（新增）：OMF 记录框架校验，收集 `PUBDEF`/`COMDEF`
  符号名。
- `src/ar/ar_lib.c`（新增）：Microsoft Library 写出（两个链接成员、
  长名表、成员头）与读取（`t`/`x`）。
- `src/ar/ar_main.c`（新增）：`r`/`t`/`x` 子命令、参数校验、退出码。
- `src/CMakeLists.txt`：新增 `tatum-ar` 目标与输出目录设置。
- `src/diag_codes.def`：新增 `AR001`–`AR008`。
- `src/diag_codes_table.h`、`docs/diagnostics.md`：由
  `tests/gen_diag_codes.py` 重新生成。
- `tests/gen_diag_codes.py`：`PREFIXES` 登记 `AR`。
- `tests/unit/test_ar_lib.c`（新增）、`tests/unit/CMakeLists.txt`：
  单元测试。
- `tests/link/ar_e2e.py`（新增）、`tests/CMakeLists.txt`、
  `tests/test-cases.cmake`：端到端用例与说明。
- `docs/test-cases.md`（生成）。
- 文档：`docs/adr/0226-ar-archive-writer.md`（新增）、
  `docs/adr/README.md`、`docs/design-linker.md`（静态库产出一节）、
  `docs/05-high-level-design.md`、`docs/09-operations.md`、`README.md`、
  `docs/development-status.md`、`docs/development-log.md`。
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡。

### 2. 取向

- **归档布局**：`!<arch>\n` + 第一链接成员（大端）+ 第二链接成员
  （小端）+ 长名表 + 成员；字段固定 `0`，成员按命令行顺序，数据偶数
  补 `\n`，字典偏移指向成员头起点（与 `link_lib.c` 一致）。
- **成员名**：输入 basename；≤ 15 字节直接写，超过写 `//` 长名表并
  用 `/偏移` 引用；同名成员报 `AR005`。
- **符号**：`PUBDEF` + `COMDEF` 名入索引，`EXTDEF` 不入；同成员去重，
  跨成员同名报 `AR006`；顺序按首次出现。
- **输入校验**：记录框架（类型最高位、长度、校验和）、首 `THEADR`、
  末 `MODEND`；只解析符号记录，其它记录跳过，非 OMF 报 `AR002`。
- **CLI**：`r <archive> <object>...`、`t <archive>`、
  `x <archive> [member...]`；退出码 0/1/2；`t` 只写 stdout。
- **提取**：成员名必须是安全 basename；`r` 写入前拒绝（`AR007`），
  `x` 只写 basename，拒绝空名/`.`/`..`/含路径分隔符；指定成员缺失
  报 `AR008`。
- **诊断**：新前缀 `AR`；`AR001` 用法、`AR002` OMF 非法、`AR003`
  写归档失败、`AR004` 读归档失败、`AR005` 成员名重复、`AR006` 符号
  重复、`AR007` 提取失败、`AR008` 成员不存在。

### 3. 兼容性与影响面

- 新目标不进入 `tatum_core`，既有三个可执行目标的链接输入不变。
- 仅新增诊断码，不改既有码的文案或语义；`docs/diagnostics.md` 的
  覆盖率数字由生成器重算。
- 不改变 `link_lib.c` 的读取行为；`tatum-ar` 的产物是它的合法输入。
- 不引入运行时依赖（C11 标准库 + `tatum_core`）。

### 4. 被否决的方案与理由

- 只做 `r`：无法直接核对成员名与字典，见 ADR-0226 §3。
- `r` 合并旧归档：读写互操作面变大，本批固定从零重建。
- 允许重复公共符号：用户选定拒绝，且会让 `link_lib.c` 的首次命中
  依赖成员顺序。
- 复用 `link_lib.c` 做 `t`/`x`：绑定 `LK` 诊断与 `LinkLib` 模型。
- 归档 COFF/ELF/Mach-O 成员：现有 `-l` 只拉 OMF 成员。

### 5. 验证方式

- 红：`tatum-ar` 尚不存在，`ar_e2e.py` 与 `test_ar_lib` 无法运行；
  先落测试并记录失败。
- 绿（单测）：
  1. 归档全局头、两个链接成员的端序/计数/偏移、偶数填充；
  2. 长名表与 `/偏移` 引用（16 字节边界）；
  3. 符号索引（`PUBDEF`/`COMDEF`、`EXTDEF` 不入、同成员去重）；
  4. 跨成员重复符号 `AR006`、同名成员 `AR005`；
  5. 非 OMF、校验和错误、缺 `THEADR`/`MODEND` 报 `AR002`；
  6. 读取路径的成员名、`t` 顺序、`x` 不安全名 `AR007`、
     指定成员缺失 `AR008`。
- 绿（e2e）：`omf16_app.asm` + `omf16_lib.asm` 与
  `omf32_app.asm` + `omf32_lib.asm` 分别汇编、归档、链接；与直接
  传 `.obj` 的链接产物逐字节比较；`t` 输出成员名；`x` 还原逐字节
  相同；负例覆盖 `AR001/002/005/006/008`。
- 全量 Debug/Release ctest 与五项文档门禁。

## 白名单

- `src/ar/ar_internal.h`、`src/ar/ar_omf.c`、`src/ar/ar_lib.c`、
  `src/ar/ar_main.c`（新增）
- `src/CMakeLists.txt`
- `src/diag_codes.def`、`src/diag_codes_table.h`（生成）
- `tests/gen_diag_codes.py`
- `tests/unit/test_ar_lib.c`（新增）、`tests/unit/CMakeLists.txt`
- `tests/link/ar_e2e.py`（新增）、`tests/CMakeLists.txt`、
  `tests/test-cases.cmake`
- `docs/adr/0226-ar-archive-writer.md`（新增）、`docs/adr/README.md`
- `docs/03-requirements.md`（FR-105）、`docs/07-traceability.md`
- `docs/design-linker.md`、`docs/05-high-level-design.md`、
  `docs/09-operations.md`、`README.md`
- `docs/diagnostics.md`、`docs/test-cases.md`（生成）
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡

## 风险

- **字典偏移**：必须指向成员头起点而不是数据起点；与 `build_ms_lib`
  的差异会让 `tatum-link` 全部报 `LK029`。
- **第二链接成员**：成员序号是 1 基，且顺序与符号名串必须一一对应；
  错位会让链接器拉错成员。
- **长名阈值**：16 字节字段最后一位是空格时，15 字节名仍可直接写；
  按 `> 15` 切长名表，避免与读取器的尾随空格裁剪冲突。
- **校验和**：OMF 记录校验和为 0 时既有读取器跳过校验；归档工具必须
  采用同一口径，否则会拒绝链接器本可接受的输入。
- **提取安全**：恶意归档可用 `../` 成员名越界写文件；必须只写
  basename 并拒绝路径分隔符。

## DoD

- [x] ADR-0226 `Accepted`，本卡 `Confirmed`
- [x] 先落失败测试并记录现象
- [x] `tatum-ar` 的 `r`/`t`/`x` 与 `AR001`–`AR008`
- [x] 单元测试与 `ar_e2e.py` 通过
- [x] 既有三个可执行目标与 ctest 零回归
- [x] 全量 Debug/Release ctest 与五项门禁通过
- [x] 未提交改动等待授权

## 实际改动 / 偏离项（完成后填写）

- 实现与方案一致：新增 `src/ar/*` 四个文件、`tatum-ar` 目标、
  `AR001`–`AR008`、`test_ar_lib`（85 检查）与 `ar_e2e`。
- 偏离 1：白名单补 `docs/03-requirements.md` 与 `docs/07-traceability.md`
  ——新增工具属新需求，按“先立 FR”补 `FR-105` 与追踪行。
- 偏离 2：首轮单测与 e2e 在 `str_dup` 处崩溃，根因是 `ar_main.c` 与
  单测未包含 `strutil.h`（隐式声明返回 `int` 截断指针）；改为显式
  包含，未改契约。已记入 `.ai/handoff-practices.md`。
- 偏离 3：`ar_e2e` 初版误以为 `app.obj` 定义 `other/msg`；实际只有
  `start`，链接成员偏移修正为 `[app, lib, lib]`、序号 `[1,2,2]`，
  归档实现未改。
- 验证：`test_ar_lib` 85 检查通过；`ar_e2e` PASS；Debug ctest
  308/308（3 项按 77 SKIP）；Release ctest 与五项门禁见
  `.ai/sessions/SESSION-20261211-10.md`。
