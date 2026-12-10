---
card_id: TC-320
title: 32 位 OMF 读入与 PE32 链接
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-11
confirmed: 2026-12-11
related_adr: [ADR-0225]
related_task: TC-319
related_inv: [INV-01, INV-02, INV-08]
---

# TC-320 32 位 OMF 读入与 PE32 链接

## 目标

- `tatum-link` 读入全 `use32` 的 OMF-386（`0x99/0x9B/0x91/0xA1/0xA3/0x9D/0x8B`
  与 `LOC=9`），合并后写 PE32。
- `-l` 在 OMF 模式下按后缀识别：`.dll` 走 PE 导出表导入，其余按
  Microsoft Library 静态库按需拉取。
- 16 位 OMF → MZ/`.COM` 路径字节与诊断零变化；模块内 16/32 混位宽
  节拒绝（用户选定）。
- 用户已选定：输出 PE32；`-l` 按后缀识别；拒绝混位宽节。

## 依据

- ADR-0225（本批次）
- ADR-0223（16 位 OMF 读写、D11 公共符号、D14 库）
- ADR-0224（32 位 OMF writer 与记录形状）
- ADR-0222（32 位链接、PE32 布局）、ADR-0219（链接器）
- 外部判据：Intel OMF 1.1 / OS/2 32-bit OMF（Use32、`LOC=9`、数值
  字段宽度）与 NASM 3.02 `-f obj` 实测

## 变更级别与理由

L2：新增一种目标文件读入位宽与输出格式组合（OMF-386 → PE32），
改变 `-l` 在 OMF 模式下的语义与 CLI 选项适用范围；按
`change-control.md` §1 需 `Accepted` ADR 与 `Confirmed` 任务卡。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/link/link_omf.c`：位宽预扫描；SEGDEF/PUBDEF/LEDATA/LIDATA/
  FIXUPP/MODEND 的 32 位形状；`LOC=9` 登记为 `LINK_R_ADDR32`/
  `LINK_R_REL32`；32 位公共符号分配进 `.bss`；节类名映射。
- `src/link/link_internal.h`：新增 `link_omf_sniff_bits()`、
  `link_omf32_alloc_commons()` 等内部原型（按实现需要）。
- `src/link/link_main.c`：OMF 位宽探测；32 位分支的加载、静态库/
  DLL 分类、布局、导入、重定位与 PE32 写出；`--subsystem`/
  `--image-base`/`.com` 的门控。
- `src/link/link_pe.c`：`link_relocs_apply()` 支持 `sym == NULL` 且
  `target_sec >= 0` 的 `ADDR32/REL32`。
- `tests/unit/test_link_omf.c`：32 位记录、混位宽、`LOC` 宽度、
  公共符号与 PE32 结构用例。
- `tests/link/omf32_link.py`（新增）：tatum/NASM 双侧 OMF-386 →
  PE32 端到端；Windows 运行断言退出码；NASM 缺失时只跳过对拍子项。
- `tests/link/fixtures/omf32_app.asm`、`omf32_lib.asm`（新增）。
- `tests/test-cases.cmake`、`tests/CMakeLists.txt`：注册新脚本。
- 文档：`docs/adr/0225-omf32-linking.md`（新增）、
  `docs/adr/README.md`、`docs/adr/0223-omf-dos-linking.md`、
  `docs/adr/0224-omf32-writer.md`、`docs/design-linker.md`、
  `docs/05-high-level-design.md`、`docs/development-status.md`、
  `docs/development-log.md`、`docs/test-cases.md`（生成）。
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡。

### 2. 取向

- **位宽**：模块任一 `SEGDEF` P=1 → 32 位；同模块 P=0 与 P=1 并存
  报 `LK025`；链接位宽由首输入决定，不同位宽报 `LK023`。
- **记录**：宽度由记录类型决定（见 ADR-0225 D3）；32 位模块允许
  `0x98/0x90/0xA0/0xA2/0x9C` 的窄记录（零扩展）。
- **节**：32 位按类名映射 `CODE→.text`、`CONST→.rdata`、
  `BSS/STACK→.bss`、`DATA→.data`，未知类按段名回退；组只校验不
  参与布局。
- **重定位**：`LOC=9` `M=1→ADDR32`、`M=0→REL32`；`M=1` 仅
  `FRAME=TARGET`，`M=0` 允许显式节 frame（frame 不参与计算）；
  字段与目标位移均 4 字节；`LOC=1/2` 报 `LK025`。
- **公共符号**：32 位 `COMDEF` 上限 `0xFFFFFFFF`，布局前分配进
  `.bss`；真实定义优先。
- **`-l`**：`.dll` → `resolve_dll` + `link_dll_load_file`；其余 →
  `resolve_omf_lib` + `link_lib_load_file` + `link_lib_resolve_omf`。
- **流程**：读对象 → 拉静态库 → 分配公共 → 解析导入（建桩与
  `.idata`）→ `link_layout` → `link_import_fixup` → 重定位 → 写 PE32。
- **CLI**：32 位 OMF 接受 `--subsystem`/`--image-base`（默认
  `0x400000`），`--dynamic-linker` 与 `.com` 报 `LK009`；16 位不变。

### 3. 兼容性与影响面

- 16 位 OMF 的记录解析、MZ/`.COM` 字节与 `LK024/025/026/027/028`
  路径不变；`dos_omf_e2e` 与 `test_link_omf` 既有断言应零改动通过。
- COFF/ELF/Mach-O 路径不读 OMF 新字段；`link_pe.c` 的重定位分支只
  新增 `sym == NULL` 情况，COFF 行为不变。
- `-l` 在非 OMF 模式语义不变；OMF 模式的 `.dll` 识别为新增能力。
- 诊断码数量不变；`docs/diagnostics.md` 无需新增条目。

### 4. 被否决的方案与理由

- 输出 ELF32/Mach-O 32：与 OMF-386 来源和既有 PE32 导入路径不匹配
  （见 ADR-0225 §3）。
- `-l` 全按静态库或新增 `--dll`：前者无法调用系统 API，后者扩大
  CLI 契约；后缀识别可复现且与现有解析器一致。
- 允许 16/32 混位宽节零扩展：会把 16 位代码静默放进 PE32。
- 支持 `LOC=1/2` 平坦映射：无等价语义，截断会静默出错。

### 5. 验证方式

- 红：先在现状二进制上复现 `tatum-link` 对 32 位 OMF 报 `LK025`，
  `omf32_link.py` 失败。
- 绿（单测）：
  1. `0x98/0x99`、`0x90/0x91`、`0xA0/0xA1`、`0xA2/0xA3`、`0x9D`
     的字段宽度与 `LOC=9` 的 M/LOC/目标位移；
  2. 32 位模块中的窄记录零扩展；
  3. `LOC=1` 在 32 位模块报 `LK025`，显式 frame 报 `LK026`；
  4. 同模块 P=0/P=1 并存报 `LK025`，16/32 模块混链报 `LK023`；
  5. 公共符号 > 64 KiB 分配进 `.bss` 且偏移正确；
  6. 类名映射（CODE/CONST/BSS/STACK/DATA/未知）；
  7. `link_pe_build` 的 PE32 头、节表、IAT 槽宽与 `FF 25` 绝对桩。
- 绿（e2e）：`tatum -f omf` 与 `nasm -f obj` 各自汇编 32 位夹具，
  `tatum-link` 链接后校验 PE32 头/导入/桩；Windows 宿主运行并断言
  退出码；负例覆盖 `LK005/009/010/023/025/026/029`。
- 全量 Debug/Release ctest 与五项文档门禁。

## 白名单

- `src/link/link_omf.c`、`src/link/link_internal.h`、
  `src/link/link_main.c`、`src/link/link_pe.c`、`src/link/link_lib.c`
- `src/diag_codes.def`（`LK023/025/027/030` 文案随 32 位 OMF 支持同步）
- `src/diag_codes_table.h`（由 `tests/gen_diag_codes.py` 重新生成）
- `tests/unit/test_link_omf.c`、`tests/link/omf32_link.py`（新增）、
  `tests/link/fixtures/omf32_app.asm`、`tests/link/fixtures/omf32_lib.asm`
- `tests/test-cases.cmake`、`tests/CMakeLists.txt`
- `docs/adr/0225-omf32-linking.md`（新增）、`docs/adr/README.md`、
  `docs/adr/0223-omf-dos-linking.md`、`docs/adr/0224-omf32-writer.md`
- `docs/design-linker.md`、`docs/05-high-level-design.md`、
  `docs/development-status.md`、`docs/development-log.md`、
  `docs/test-cases.md`（生成）
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡

## 风险

- **位宽探测**：只看首个记录会漏掉后续 `SEGDEF`；必须先完整扫描
  模块再决定 16/32，并用混位宽用例钉住。
- **记录宽度**：`0x9D` 的目标位移固定 4 字节，而字段宽度由 LOC
  决定（`LOC=9` 为 4 字节）；两者混淆会让 `dw sym` 类记录错位。
- **公共符号顺序**：必须在导入解析前分配，否则未定义引用会被误判
  为 DLL 导入或报 `LK005`。
- **内部绝对目标**：writer 把符号偏移写进字段且 `P=1`，与外部
  `P=1` 形态不同；单测同时覆盖两种。
- **节类名映射**：NASM 段名去掉前导点，必须按类名而非段名判定
  `.text/.data`，否则 PE 节属性错误。

## DoD

- [x] ADR-0225 `Accepted`，本卡 `Confirmed`
- [x] 先写失败测试并记录命令与失败现象（现状 `LK025`）
- [x] 32 位记录读入、`LOC=9`、公共符号与节映射实现
- [x] `-l` 后缀识别与静态库/DLL 两条路径
- [x] PE32 布局、导入、重定位与写出
- [x] 16 位路径零回归（`test_link_omf`/`dos_omf_e2e`）
- [x] 新增单测与 `omf32_link.py` 通过
- [x] 全量 Debug/Release ctest 与五项门禁通过
- [x] 未提交改动等待授权

## 实际改动 / 偏离项（完成后填写）

- 实际改动与验证见 `docs/development-log.md` 的 TC-320 条目与
  `.ai/sessions/SESSION-20261211-09.md`。
- 偏离项 1：`LOC=9` 的 frame 门控由“一律 `FRAME=TARGET`”改为
  “`M=1` 才要求 `TARGET`；`M=0` 允许显式节 frame”。原因：NASM
  对外部 `call` 写显式节 frame，`M=0` 与 frame 无关。已同步 ADR-0225
  D5 与设计文档。
- 偏离项 2：白名单追加 `src/link/link_lib.c`、`src/diag_codes.def`、
  `src/diag_codes_table.h`、`docs/diagnostics.md`。原因：静态库需
  放行 32 位成员；`LK023/025/027/030` 旧文案在 32 位 OMF 落地后不
  准确，按生成物流程重新生成，未新增诊断码。
- 偏离项 3：`resolve_dll` 对带 `.dll` 后缀的名字不做搜索，OMF 路径
  先剥后缀再调用；已写入 ADR-0225 D7 与设计文档 §17。

