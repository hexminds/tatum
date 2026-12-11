---
card_id: TC-325
title: OMF 32 位段基址重定位 LOC=13
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-11
confirmed: 2026-12-11
related_adr: [ADR-0230]
related_task: TC-324
related_inv: [INV-01, INV-03, INV-06, INV-08]
---

# TC-325 OMF 32 位段基址重定位 `LOC=13`

## 目标

- `tatum --syntax nasm -f omf` 的 32 位节中，`SEG sym` 的 4 字节字段
  （`dd seg sym`、`mov eax, seg sym` 等）写 `LOC=13`（`FIXUPP32`）。
- `tatum-link` 32 位模块接受 `LOC=13`，PE32 回填写 4 字节 0；NASM 的
  `LOC=2` 零扩展对象继续可用。
- 16 位节 4 字节字段、组目标与其它格式保持既有诊断。

## 依据

- ADR-0230（本批次，待确认后改 `Accepted`）
- ADR-0223（16 位 OMF `LOC=2` 与 frame 模型）
- ADR-0224（32 位 writer 记录宽度与 `LOC=9`）
- ADR-0225（32 位读入 → PE32、M/frame 门控）
- ADR-0229（远指针 `LOC=11/3`，§4 留 `LOC=13`）
- 外部判据：Intel OMF 的 `LOC=13`（32-bit base）字段定义；
  NASM 3.02 `-f obj` 实测（`use32` 下 `dd seg foo` 写 `LOC=2` 并
  警告 `zext-reloc`，2026-12-11 本批取证）

## 变更级别与理由

L2：32 位节 `dd seg sym` 从报 `AS020` 变为接受，新增 OMF 重定位
`LOC=13` 的产出与链接器接受面；按 `change-control.md` §1 需
`Accepted` ADR 与 `Confirmed` 任务卡。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/lang_obj.h`：新增 `LANG_R_SEG32 = 1015`。
- `src/lang_asm_eval.c`：`reloc_type_supported()` 放行 `SEG32`
  （仅 OMF + 32 位节）；`eval_seg()` 的文案改为按位宽描述；
  组目标保持 `SEG16` 提示。
- `src/lang_asm_data.c`：`hint == LANG_R_SEG16` 分支按字段宽度
  升级——宽度 2 保持 `SEG16`，宽度 4 且当前 32 位改用 `SEG32`，
  其余报 `AS020`；组目标不升级。
- `src/lang_asm_encode.c`：`SEG` 立即数分支与上条同规则。
- `src/lang_obj_omf.c`：`omf_reloc_width()` 返回 4；
  `omf_emit_fixups()` 写 `LOC=13`、`M=1`、`P=1`、`FIXDAT=0x54/0x56`，
  字段 0；1 KiB 边界锁定 4 字节。
- `src/link/link_internal.h`：新增 `LINK_R_BASE32`（4 字节基址）。
- `src/link/link_omf.c`：32 位模块接受 `LOC=13`；校验 `M=1`、
  `P=1` 与 frame（段内目标 `FRAME=TARGET`、外部目标显式 frame
  忽略、组 frame 报错）；登记 `LINK_R_BASE32`。
- `src/link/link_pe.c`：`LINK_R_BASE32` 写 4 字节 0，宽度 4。
- `src/diag_codes.def`：更新 `LK025`/`LK026` 文案；
  `src/diag_codes_table.h` 与 `docs/diagnostics.md` 重新生成。
- `tests/unit/test_lang_omf.c`、`tests/unit/test_link_omf.c`：
  记录字节、接受面、负例与 PE32 回填。
- `tests/link/omf32_writer.py`、`tests/link/omf32_link.py`：
  32 位 `dd seg sym` 结构 Golden 与 NASM 语义归一后的链接对拍。
- 文档：`docs/adr/0230-omf-seg32-loc13.md`、`docs/adr/README.md`、
  `docs/design-object-files.md` §10、`docs/design-linker.md` §17、
  `docs/syntax-v0.1.md` §9.7、`docs/07-traceability.md`、
  `docs/development-status.md`、`docs/development-log.md`、
  `docs/test-cases.md`（生成物）。
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡。

### 2. 取向

- **汇编**：`eval_seg()` 仍把「段基址」表达为 `LANG_R_SEG16` 提示；
  由数据/指令的发射层按字段宽度与当前位宽决定最终类型。宽度 4 且
  `bits 32` → `LANG_R_SEG32`；组目标与 16 位节不升级。避免在
  `eval_seg()` 里引入字段宽度参数。
- **writer**：`SEG32` 只映射 `LOC=13`，字段 0，与 `SEG16` 的
  `FIXDAT` 规则同构；不拆成多条修正。
- **linker**：新增 `LINK_R_BASE32` 与既有 `LINK_R_SEG32`（`LOC=2`
  半条，2 字节）并存，避免宽度判断互相污染；PE32 两者都写 0。
- **范围**：不改 `LOC=9/11/2/1/3` 的既有语义与字节；不新增诊断码；
  不改 CLI、配置与 64 位路径。

### 3. 兼容性与影响面

- 既有 16/32 位 OMF 对象：记录形状、字段与 FIXUPP 字节零变化；
  `test_lang_omf`、`test_link_omf`、`omf32_writer`、`omf32_link`、
  `dos_omf_e2e` 的既有断言应零改动通过。
- 32 位节 `dd seg sym`：此前报 `AS020`，现在产出对象；这是有意
  扩大接受面，登记在 ADR-0230 D1/D2。
- 组目标与 16 位节 4 字节字段仍报 `AS020`；NASM 接受并零扩展，
  登记为偏离。
- 生成物：`src/diag_codes_table.h` 与 `docs/diagnostics.md` 由生成器
  重出；诊断码数量不变。

### 4. 被否决的方案与理由

- 跟随 NASM 写 `LOC=2` 零扩展：不产出规范 `LOC=13`，且需同时放开
  16 位节；用户选定按规范单条。
- 只做 linker 接受、writer 不产：文档登记的缺口不关闭。
- 组目标也写 `LOC=13`：平坦 PE32 不解析组 frame，扩大未验证面。
- 复用 `LINK_R_SEG32` 表示 4 字节基址：会破坏 NASM `LOC=2` 半条的
  2 字节回填。
- 接受 `LOC=13` 的 `P=0` 目标位移：没有源级构造，接受未验证形态。

### 5. 验证方式

- 红：现状树上 `tatum --syntax nasm -f omf` 汇编
  `bits 32` + `dd seg foo` 报 `AS020`（已实测，2026-12-11）。
- 绿（单测）：
  1. `test_lang_omf`：32 位节 `dd seg sym` 产生 `LOC=13`、
     `M=1`、`P=1`、`FIXDAT=0x54/0x56`、4 字节字段 0；
     `dw seg sym` 仍 `LOC=2`；1 KiB 边界与 LIDATA 旁路。
  2. `test_link_omf`：`LOC=13` → `LINK_R_BASE32`；PE32 写 4 字节 0；
     M=0、P=0、组 frame、16 位模块 `LK025` 负例。
- 绿（e2e）：`omf32_writer.py` 对 32 位 `dd seg sym` 做结构 Golden，
  并把 NASM 的 `LOC=2` 零扩展归一后比较；`omf32_link.py` 把 tatum
  `LOC=13` 与 NASM 对象分别链接为 PE32，按语义归一后逐字节比较。
- 全量 Debug/Release ctest 与五项门禁（`check_docs`、
  `gen_diag_codes --check`、`gen_test_docs --check`、
  `doc_version --check`、`check_context_budget --boot`）。

## 白名单

- `src/lang_obj.h`、`src/lang_asm_eval.c`、`src/lang_asm_data.c`、
  `src/lang_asm_encode.c`、`src/lang_obj_omf.c`
- `src/link/link_internal.h`、`src/link/link_omf.c`、`src/link/link_pe.c`
- `src/diag_codes.def`、`src/diag_codes_table.h`（重新生成）
- `tests/unit/test_lang_omf.c`、`tests/unit/test_link_omf.c`
- `tests/link/omf32_writer.py`、`tests/link/omf32_link.py`
- `docs/adr/0230-omf-seg32-loc13.md`、`docs/adr/README.md`、
  `docs/design-object-files.md`、`docs/design-linker.md`、
  `docs/syntax-v0.1.md`、`docs/diagnostics.md`、
  `docs/07-traceability.md`、`docs/development-status.md`、
  `docs/development-log.md`、`docs/test-cases.md`
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡

## 明确禁止

- 不得改 `LOC=9/11/2/1/3` 的既有字节与语义；不得放开 16 位节
  4 字节字段或组目标的 `LOC=13`。
- 不得手改 `docs/diagnostics.md`、`docs/test-cases.md` 与
  `src/diag_codes_table.h`，只能重新生成并跑 `--check`。
- 通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

- `test_lang_omf`：新增 32 位 `LOC=13` 记录断言与 1 KiB 边界。
- `test_link_omf`：新增 `LOC=13` 接受、PE32 回填与三条负例。
- `omf32_writer.py`：新增 `dd seg sym` 夹具，结构 Golden + NASM 归一。
- `omf32_link.py`：新增 tatum/NASM 双侧链接对拍。
- 全量 ctest 与门禁。

## 风险

- **宽度判断错位**：`LOC=13` 字段 4 字节，若 `link_relocs_apply()`
  误按 2 字节写，会留下半个旧值；用 `test_link_omf` 的 4 字节
  断言钉住。
- **组目标误升级**：发射层的宽度升级若未排除组目标，会让组基址
  走 `LOC=13` 并被链接器拒绝；用 `dd dgroup` 的 `AS020` 负例钉住。
- **NASM 零扩展归一**：对拍脚本必须把 4 字节 0 与「2 字节 0 +
  后续 2 字节 0」视为等价，否则会把已登记差异误判为失败。
- **1 KiB 边界**：4 字节字段必须整体留在同一 `LEDATA` 块内。

## DoD

- [x] ADR-0230 改 `Accepted`，本卡改 `Confirmed`
- [x] 先写失败测试并记录命令与失败现象
- [x] 汇编、writer、linker 读入与回填全部实现
- [x] 16 位路径与既有 `LOC=9/11/2` 字节零回归
- [x] tatum 与 NASM 双侧链接对拍通过
- [x] 全量 Debug/Release ctest 与五项门禁通过
- [x] 文档、追踪、状态、交接同步完成
- [ ] 未提交改动等待授权

## 实际改动 / 偏离项

### 实际改动

| 文件 | 改动 |
| --- | --- |
| `src/lang_obj.h` | 新增 `LANG_R_SEG32 = 1015` |
| `src/lang_asm_eval.c` | `eval_seg()` 对非组目标 + `bits 32` 返回 `SEG32` 提示；`reloc_type_supported()` 放行 OMF 的 `SEG32`（仅 32 位节） |
| `src/lang_asm_data.c` | `emit_data_value()` 的段基址分支按宽度升级：2 → `SEG16`，4 且 `SEG32` → `SEG32`，其余 `AS020` |
| `src/lang_asm_encode.c` | `emit_gpr_form()` 的段基址分支同上规则 |
| `src/lang_obj_omf.c` | `omf_reloc_width()` 对 `SEG32` 返回 4；`omf_emit_fixups()` 写 `LOC=13`、`M=1`、`P=1`、段/外部 `0x54/0x56`，组目标失败 |
| `src/link/link_internal.h` | 新增 `LINK_R_BASE32` |
| `src/link/link_omf.c` | 32 位模块接受 `LOC=13`，校验 `M=1`/`P=1`/frame，登记 `LINK_R_BASE32` |
| `src/link/link_pe.c` | `LINK_R_BASE32` 写 4 字节 0，宽度 4 |
| `src/diag_codes.def` | `LK025`/`LK026` 文案更新 |
| `tests/unit/test_lang_omf.c` | `test_bits32_seg32_loc13`、`test_bits32_seg32_chunk` |
| `tests/unit/test_link_omf.c` | `test_omf32_seg32_loc13`、`test_omf32_seg32_bad`（M=0/P=0/显式 frame/16 位 `LK025`） |
| `tests/link/omf32_writer.py` | `dd seg sym` 结构 Golden + NASM `LOC=2` 归一 |
| `tests/link/omf32_link.py` | tatum `LOC=13` 与 NASM `LOC=2` 双侧链接 PE32 逐字节比较 |

### 偏离项

- 任务卡原写 `eval_seg()` 文案「按位宽描述」；实际实现只把文案里的
  「16-bit OMF」改成「OMF」，位宽提示放到 `reloc_type_supported()`
  的 `AS282`（`'SEG' requires %d-bit OMF output`）与发射层 `AS020`。
  理由：`eval_seg()` 拿不到字段宽度，按宽度分文案会误报。
- 卡内写 `omf_emit_fixups()` 写 `FIXDAT=0x54/0x56`；实际复用既有
  组/段/外部三分支，只把 `SEG32` 并入 `SEG16` 分支并在组目标处失败。
- 白名单未列 `src/diag_codes_table.h` 的改动，实际它由生成器重出，
  `gen_diag_codes.py --check` 通过（565 码 / 1363 调用点）。
- 未改 `test_lang_asm`：非 OMF 与 16 位节的 4 字节拒绝由
  `omf32_writer.py` 的负例与 `test_lang_omf` 的宽度分支覆盖，避免
  重复夹具。
- 1 KiB 边界用例把 `LEDATA` 分块点前移到字段起点（1022 + 8），
  与卡内「整体留在同一块」一致。
