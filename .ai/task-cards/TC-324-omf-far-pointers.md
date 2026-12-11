---
card_id: TC-324
title: OMF 远指针重定位 LOC=11 / LOC=3
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-11
confirmed: 2026-12-11
related_adr: [ADR-0229]
related_task: TC-320
related_inv: [INV-01, INV-03, INV-06, INV-08]
---

# TC-324 OMF 远指针重定位 `LOC=11` / `LOC=3`

## 目标

- `tatum -f omf` 下 `jmp far <sym>` / `call far <sym>`（可重定位符号）
  在 32 位节写单条 `LOC=11`、16 位节写单条 `LOC=3`。
- `tatum-link` 32 位模块接受 `LOC=11` 单条与 NASM 的 `LOC=9 + LOC=2`
  拆条（选择子写 0）；16 位模块接受 `LOC=3` 单条与既有
  `LOC=1 + LOC=2` 拆条（MZ 回填偏移与段落号）。
- `.COM` 拒绝 `LOC=3`（`LK028`）；组名不得作远指针目标（`AS020`）。
- 用户已选定：按规范做 48 位指针；由可重定位远调用触发；PE32 选择子
  写 0；兼容 NASM 拆条；含 16 位 `LOC=3`。

## 依据

- ADR-0229（本批次）
- ADR-0223（16 位 OMF/MZ/COM、`LOC=2` 与 frame 模型）
- ADR-0224（32 位 OMF writer、记录宽度、`LOC=9`）
- ADR-0225（32 位 OMF 读入 → PE32、`LOC=9` 的 frame 门控）
- ADR-0009 / ADR-0027（远指针语法与编码边界）
- 外部判据：Intel OMF 1.1 的 `LOC=3`（16:16 pointer）与 `LOC=11`
  （48-bit pointer）字段定义；NASM 3.02 `-f obj` 实测（拆条形态，
  2026-12-11 本批取证）

## 变更级别与理由

L2：新增语言可见的 `far <sym>` 接受面与两条 OMF 重定位形态，改变
`tatum-link` 对 OMF FIXUPP 的接受面与 MZ/PE32 回填；按
`change-control.md` §1 需 `Accepted` ADR 与 `Confirmed` 任务卡。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/lang_asm_parse.c`：`far <sym>`（无冒号、单表达式、含可重定位
  符号）在 `-f omf` 且 `bits 16/32` 时构造 `OP_FARPTR`（`fp_seg ==
  NULL`）；带宽度前缀或非 OMF 仍报 `AS058`。
- `src/lang_asm_encode.c`：`emit_far_form()` 新增 `fp_seg == NULL` 分支：
  发射 opcode + 偏移 + 2 字节选择子，第二趟经 `eval_write()` 取字段
  与符号名，`reloc_add()` 挂 `LANG_R_FAR16/FAR32`。
- `src/lang_obj.h`：新增 `LANG_R_FAR16`（1013）与 `LANG_R_FAR32`
  （1014）两个内部重定位类型。
- `src/lang_asm_eval.c`：`reloc_type_supported()` 只允许 OMF 接受这两种
  类型，且 16 位节只收 `FAR16`、32 位节只收 `FAR32`；其余报 `AS020`。
- `src/lang_obj_omf.c`：`omf_reloc_width()` 返回 4/6；`omf_emit_fixups()`
  写 `LOC=3`（`0x9C`）/`LOC=11`（`0x9D`）、`M=1`、`P=1`、
  `FIXDAT=0x54/0x56`；字段填充把「符号偏移 + 加数」写入偏移字段；
  组目标失败。
- `src/link/link_internal.h`：新增 `LINK_R_FAR16`、`LINK_R_FAR32`、
  `LINK_R_SEG32`。
- `src/link/link_omf.c`：`omf_parse_fixupp()` 接受 `LOC=3/11` 与 32 位
  模块的 `LOC=2`；字段宽度 4/6；M/frame 校验；登记三种新 kind；
  `link_omf_relocs_apply()` 支持 `LINK_R_FAR16` 的 MZ 回填。
- `src/link/link_mz.c`：`LINK_R_FAR16` 的选择子字段（`offset + 2`）
  加入 MZ 重定位表。
- `src/link/link_pe.c`：`link_relocs_apply()` 支持 `LINK_R_FAR32`
  （写 VA + 选择子 0）与 `LINK_R_SEG32`（写 0），宽度按 6/2 校验。
- `src/diag_codes.def`：只改 `LK025` 的文案（按实际位宽与 LOC 生成），
  不新增码；`src/diag_codes_table.h` 重新生成。
- `tests/unit/test_lang_omf.c`、`tests/unit/test_link_omf.c`：记录字节、
  解析与回填、负例（`test_lang_asm` 未改，见「偏离项」）。
- `tests/link/omf32_writer.py`：把单条 `LOC=11` 与 NASM 的
  `LOC=9 + LOC=2` 归一为等价后比较。
- `tests/link/omf32_link.py`、`tests/link/dos_omf_e2e.py`、
  `tests/link/fixtures/omf32_far.asm`、`tests/link/fixtures/omf16_far.asm`
  （后两个新增）：tatum/NASM 双侧汇编、链接结果逐字节对拍与负例。
- 文档：`docs/adr/0229-omf-far-pointers.md`（新增）、
  `docs/adr/README.md`、`docs/design-object-files.md`、
  `docs/design-linker.md`、`docs/syntax-v0.1.md`、
  `docs/diagnostics.md`、`docs/development-status.md`、
  `docs/development-log.md`、`docs/07-traceability.md`。
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡。

### 2. 取向

- **语法**：`OP_FARPTR` 增加「无段表达式」状态；`fp_off` 为符号表达式，
  `fp_seg == NULL` 表示段取自符号。只认 `-f omf` + `bits 16/32`；
  其余格式与 64 位模式的既有诊断不变。
- **重定位**：一个远指针只挂一条内部重定位（`FAR16`/`FAR32`），由
  writer 映射成 `LOC=3/11`；不拆成「偏移 + 段基」两条，以产出用户
  选定的单条形态。
- **字段**：偏移字段写「符号偏移 + 加数」、选择子写 0，`P=1`；与
  NASM 的偏移半同口径，链接器把字段值读作加数。
- **记录**：16 位节 `FIXUPP(0x9C)`，32 位节 `FIXUPP32(0x9D)`；
  1 KiB 分块把整个指针锁定，重复串旁路。
- **读入**：LINK 侧同时接受单条与 NASM 拆条。32 位模块的 `LOC=2`
  只作选择子半条（写 0）；`LOC=11` 的外部目标允许显式 frame 并忽略，
  段内目标仍要求 `FRAME=TARGET`。
- **回填**：PE32 的 `FAR32` 偏移 = `S + A`、选择子 0；MZ 的 `FAR16`
  偏移 = 目标相对 frame 的段内偏移、选择子 = `frame 基址 / 16`；
  `.COM` 拒绝 `FAR16`。
- **范围**：不改 `LOC=9/1/2` 的既有语义与字节；不新增诊断码；不改
  CLI、配置与 64 位路径。

### 3. 兼容性与影响面

- 既有 16/32 位 OMF 对象：记录形状、字段与 FIXUPP 字节零变化；
  `test_lang_omf`、`test_link_omf`、`dos_omf_e2e`、`omf32_writer`、
  `omf32_link` 的既有断言应零改动通过。
- 非 OMF 格式：`far sym` 仍按 `AS058` 拒绝，COFF/ELF/Mach-O/bin 的
  产物与诊断不变。
- 32 位模块新增 `LOC=2` 接受面：此前报 `LK025` 的对象现在可链接；
  这是有意扩大接受面，登记在 ADR-0229 D4。
- 生成物：`src/diag_codes_table.h` 只按生成器重出；诊断码数量不变。

### 4. 被否决的方案与理由

- writer 改写成 NASM 的 `LOC=9+LOC=2` 两条：逐字节对齐 NASM，但放弃
  用户选定的 `LOC=11` 产出。
- writer 单条 + linker 只认单条：NASM 远调用对象仍被 `LK025` 拒收。
- 新增 `p48 sym` 数据伪指令：扩大语言可见面，且用户选定远调用触发。
- 选择子写 PE 节号/段落号：平坦 PE32 无选择子语义，占位值误导。
- 本批顺带接受 `LOC=13`：与远指针主题无关，留待单独批次。

### 5. 验证方式

- 红：先在现状树上跑新增单测与 e2e，记录失败现象——
  `call far sym` 在 OMF 下报 `AS058`/`AS067`；含 `LOC=11` 的手工对象
  在 32 位模块报 `LK025`。
- 绿（单测）：
  1. `test_lang_asm`：`far sym` 在 `-f omf` + `bits 32` 编 `9A` +
     4 字节偏移 + 2 字节 0，挂一条 `FAR32`；`bits 16` 挂 `FAR16`；
     非 OMF 报 `AS058`；组名报 `AS020`。
  2. `test_lang_omf`：`LOC=11`/`LOC=3` 的 `FIXDAT`、`M`、记录类型、
     字段值与 1 KiB 边界；外部符号的 `0x56`；`jmp`/`call` 两种
     opcode。
  3. `test_link_omf`：单条 `LOC=11` → `LINK_R_FAR32`；`LOC=2` 半条 →
     `LINK_R_SEG32`；单条 `LOC=3` → `LINK_R_FAR16`；M=0、显式 frame
     的负例；`.COM` 的 `LK028`；MZ 回填偏移与段落号；PE32 的
     `9A/EA + VA + 00 00`。
- 绿（e2e）：`tatum -f omf` 与 `nasm -f obj` 各汇编同一夹具，
  `tatum-link` 链接后 PE32/MZ 产物逐字节比较；负例覆盖
  `LK025/026/028`、`AS020/AS058`。
- 全量 Debug/Release ctest 与五项门禁（`check_docs`、
  `gen_diag_codes --check`、`gen_test_docs --check`、
  `doc_version --check`、`check_context_budget --boot`）。

## 白名单

- `src/lang_asm_parse.c`、`src/lang_asm_encode.c`、`src/lang_asm_eval.c`、
  `src/lang_obj.h`、`src/lang_obj_omf.c`
- `src/link/link_internal.h`、`src/link/link_omf.c`、`src/link/link_mz.c`、
  `src/link/link_pe.c`
- `src/diag_codes.def`、`src/diag_codes_table.h`（重新生成）
- `tests/unit/test_lang_omf.c`、`tests/unit/test_link_omf.c`
- `tests/link/omf32_writer.py`、`tests/link/omf32_link.py`、
  `tests/link/dos_omf_e2e.py`、`tests/link/fixtures/omf32_far.asm`、
  `tests/link/fixtures/omf16_far.asm`
- `docs/adr/0229-omf-far-pointers.md`、`docs/adr/README.md`、
  `docs/design-object-files.md`、`docs/design-linker.md`、
  `docs/syntax-v0.1.md`、`docs/diagnostics.md`、
  `docs/development-status.md`、`docs/development-log.md`、
  `docs/07-traceability.md`
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡

## 风险

- **两趟定长**：`far sym` 第一趟必须写 2/4 + 2 字节占位，第二趟才
  挂重定位；若在第二趟改变长度会让标签整体漂移，用 `test_lang_asm`
  的标签值断言钉住。
- **记录宽度混淆**：`LOC=11` 的字段是 6 字节，但 `0x9D` 的「目标
  位移」仍是 4 字节；两者混淆会让 `P=0` 的夹具错位。单测同时覆盖
  `P=1` 与 `P=0`。
- **NASM 拆条的 frame**：外部目标的偏移半带显式 `FRAME=段`，既有
  32 位 M=1 规则会报 `LK026`；必须只对外部目标放宽，段内目标仍守
  `FRAME=TARGET`，否则会静默接受不等价的跨段偏移。
- **选择子写入 0**：PE32 中远转移不可运行，e2e 只做结构与字节断言，
  不得以「程序能跑」作为验收。
- **1 KiB 边界**：6 字节指针必须整体留在同一 `LEDATA` 块内，否则
  `FIXUPP` 的数据偏移会跨记录；用边界夹具覆盖。

## DoD

- [x] ADR-0229 改 `Accepted`，本卡改 `Confirmed`
- [x] 先写失败测试并记录命令与失败现象
- [x] 语法、编码、writer、linker 读入与回填全部实现
- [x] 16 位 MZ 路径与 16/32 位既有字节零回归
- [x] NASM 拆条与自产单条两条路径的 e2e 对拍通过
- [x] 全量 Debug/Release ctest 与五项门禁通过
- [x] 文档、追踪、状态、交接同步完成
- [x] 未提交改动等待授权

## 实际改动 / 偏离项

- **偏离 1**：`test_lang_asm` 未改。`far sym` 的编码由
  `tests/link/omf32_writer.py`（真实二进制、含 NASM 对拍）与
  `test_lang_omf`（记录字节）覆盖；该文件没有 OMF 对象夹具，新增会
  重复既有断言。
- **偏离 2**：白名单补 `src/link/link_mz.c`（MZ 选择子表项）与
  `docs/diagnostics.md`（生成物），原卡漏列。
- **偏离 3**：`test_omf32_bad_fixups` 的「显式 frame 拒绝」改用段内
  目标（`0x04`），并新增外部目标显式 frame 的正例；这是 ADR-0229 D4
  的有意放宽。
- **实测**：NASM 3.02 的 `call far sym` 写 `LOC=9/1 + LOC=2` 两条，
  与本卡背景一节的假设不同；ADR-0229 §1 已记录。
- **验证**：`test_lang_omf` 157→183、`test_link_omf` 532→579；
  Debug/Release ctest 308/308；`check_docs` 302/6128/229；
  `gen_diag_codes` 565 码/1361 调用点。
