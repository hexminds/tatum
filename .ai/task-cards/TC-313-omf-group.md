---
card_id: TC-313
title: 16 位 OMF 组（GRPDEF / DGROUP）
level: L2
status: Done
owner: funnyddq
created: 2026-12-11
confirmed: 2026-12-11
related_adr: [ADR-0223]
related_task: TC-312
related_inv: [INV-01, INV-02, INV-05, INV-06, INV-07]
---

# TC-313 16 位 OMF 组（GRPDEF / DGROUP）

## 目标

- `tatum -f omf --syntax nasm` 接受 `group <name> <sec> [<sec>...]`，
  写出 `GRPDEF` 与带组索引的 `PUBDEF`。
- 组名可作段值使用（`mov ax, dgroup`）；组内符号的 16 位偏移修正
  以组为 frame，`SEG sym` 指向组。
- `tatum-link` 读 `GRPDEF`，把组内符号解析为组基址相对值；MZ 段
  基址表项仍只对应 `SEG` 修正。

## 依据

- [ADR-0223](../docs/adr/0223-omf-dos-linking.md) D9（批次 3）、D1–D6
- 上游：TC-312（批次 2）已提交并推送 `25d5b3e`
- NASM 3.02 `-f obj` 实测字节（`build/nasm_group_probe/`，不入库）

## 变更级别与理由

L2：新增语言可见的 `group` 语句、OMF 记录与链接语义，按
`change-control.md` §1 需 `Accepted` ADR（ADR-0223 D9）。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/lang_obj.h`、`src/lang_obj.c`：新增 `LangObjGroup`（组名 +
  成员节下标）与 `LangObj.groups`；组符号用节下标哨兵 `-3`，`offset`
  存组下标；新增 `lang_obj_add_group`。
- `src/lang_asm_directive.c`：`--syntax nasm` + `-f omf` 解析
  `group`，校验成员已存在、不重复、组名不冲突；其余方言/格式报
  `AS282`/`AS284`。
- `src/lang_asm_symbol.c`、`lang_asm_internal.h`、`lang_asm.c`：登记组
  符号到符号表，供 `mov ax, dgroup` 解析；不进入普通全局符号列表。
- `src/lang_asm_eval.c`：`dgroup` 与组内 `SEG` 映射到组符号并产出
  `LANG_R_SEG16`（字段 0）；组内普通符号保持 `LANG_R_X86_64_16`。
- `src/lang_obj_omf.c`：`LNAMES` 加组名；`SEGDEF` 后写 `GRPDEF(0x9A)`
  （`0xFF + SEGDEF 索引`）；`PUBDEF` 写组索引；`FIXUPP` 写组 frame
  （`0x14` + 组索引 + 段/符号索引）与组 target（`0x55` + 组索引）。
- `src/diag_codes.def`、`src/diag_codes_table.h`：新增 `AS284`；更新
  `LK026` 文案（组 frame 已支持）。
- `src/link/link_internal.h`：新增 `LinkGroup` 与 `LinkImage.groups`；
  `LinkReloc` 增 `frame_kind`/`frame_sec`/`frame_grp`（默认 target）。
- `src/link/link_omf.c`：解析 `GRPDEF(0x9A)`、组 frame（0/1/5）与组
  target；合并同名组；布局前检查组员连续（否则 `LK027`）；回填组基址。
- `src/link/link_merge.c`：仅当需要共用组查找/加入辅助时改动。
- `tests/unit/test_lang_omf.c`、`test_link_omf.c`：`group` 记录字节、
  组 frame/target、`PUBDEF` 组索引、组员不连续、`.COM` 拒绝。
- `tests/link/fixtures/omf16_group.asm`、`tests/link/dos_omf_e2e.py`：
  单模块 DGROUP 与跨模块外部组引用结构 Golden。
- `tests/test-cases.cmake`、`tests/CMakeLists.txt`：注册用例与描述。
- 文档：ADR-0223、ADR 索引、design-object-files、design-linker、
  syntax-v0.1、testing、05/09、guide、diagnostics、test-cases、status、
  log、external-tools/nasm-bugs（NASM 3.02 `group` 不接受 `.data`）、
  本卡与交接记录。

### 2. 取向

- 组是**节集合**，不是输出节；成员按 `LangObj.section` 下标保存，
  writer 输出时转成 1 基 `SEGDEF` 索引。
- 组符号用 `section == -3` 的 `LangObjSym` 表示，`offset` 为组下标；
  只在 OMF 路径出现，其它 writer 不会遇到。
- 组内普通符号的 16 位偏移：writer 查该节所属组，`FIXUPP` 写
  `FRAME=1` + 组索引，target 仍为节/外部符号，字段保留符号偏移。
- `SEG` 组内符号与裸组名：target 改为组，`FixDat=0x55`，字段 0。
- 链接器 frame=target 时按 target 的“frame”取值：target 在组内取组
  基址，否则取节基址；这样外部符号的组关系由定义模块的 `GRPDEF`
  自动生效。
- 组员连续：按最终节序检查 `[min,max]` 全为成员；不连续报 `LK027`，
  不自动重排。
- MZ 表项位置不变：只由 `LINK_R_SEG16` 生成，`e_seg` 是字段所在节
  的 `rva/16`。

### 3. 兼容性与影响面

- 无 `group` 时所有字节不变；`PUBDEF` 的 group 字段仍为 0。
- `group` 只在 `--syntax nasm` + `-f omf` 生效；MASM 方言仍 `AS282`。
- 32/64 位对象与链接行为零变化；`LinkImage.groups` 为空时布局路径
  与现实现一致。
- `LK026` 文案变化只影响 OMF 错误路径；需同步诊断文档与 Golden。

### 4. 被否决的方案与理由

- 只做 `SEG`、不做组 frame：组内非首段的偏移会错，DGROUP 必然错。
- 自动重排节以满足组连续：会改节序与符号/重定位下标，风险大；先用
  `LK027` 明确拒绝，后续另案。
- 用绝对节地址冒充组内偏移：DOS 按 DGROUP 装载 DS 时地址会偏。
- 把 MASM `GROUP` 一并放开：方言与 `.MODEL` 语义牵连大，超出本卡。

### 5. 验证方式

- NASM 3.02 oracle：`GRPDEF` 记录 `0x9A` + `05 FF 01 FF 02`；
  `mov ax, dgroup` → `C8 <off> 55 <grp>`；组内 `mov dx, msg` →
  `C4 <off> 14 <grp> <seg>`；组内全局 `PUBDEF` 首字节为组索引。
- 单元：`test_lang_omf` 核对记录字节、校验和、组索引、`SEG`/偏移
  frame、`AS284`；`test_link_omf` 核对组解析、frame=target/组/段、
  外部组引用、组员不连续 `LK027`、`.COM` `LK028`。
- e2e：单模块 `omf16_group.asm`（`group dgroup data bss`，`data` 非
  首成员）与跨模块外部组引用；Python 解析 MZ 头、表项与字段值。
- 手动运行：生成 MZ/COM 与命令交给用户，在 DOSBox 中验证；本卡不
  直接启动 DOSBox。
- 全量 Debug/Release ctest 与文档门禁。

## 白名单

- `src/lang_obj.h`、`src/lang_obj.c`、`src/lang_obj_internal.h`
- `src/lang_obj_omf.c`
- `src/lang_asm.c`、`src/lang_asm_internal.h`、`src/lang_asm_directive.c`
- `src/lang_asm_symbol.c`、`src/lang_asm_eval.c`、`src/lang_asm_encode.c`
- `src/lang_asm_data.c`、`src/lang_asm_output.c`
- `src/lang_parser.c`、`src/lang_parser.h`（仅当 `group` 需要解析层配合）
- `src/link/link_internal.h`、`link_omf.c`、`link_merge.c`、`link_main.c`
- `src/diag_codes.def`、`src/diag_codes_table.h`、`src/CMakeLists.txt`
- `tests/unit/test_lang_omf.c`、`test_link_omf.c`、`tests/unit/CMakeLists.txt`
- `tests/link/dos_omf_e2e.py`、`tests/link/fixtures/omf16_*.asm`
- `tests/CMakeLists.txt`、`tests/test-cases.cmake`
- `docs/adr/0223-omf-dos-linking.md`、`docs/adr/README.md`
- `docs/design-object-files.md`、`docs/design-linker.md`、`docs/testing.md`
- `docs/syntax-v0.1.md`、`docs/05-high-level-design.md`、
  `docs/09-operations.md`、`docs/guide-user-manual.md`
- `docs/development-status.md`、`docs/development-log.md`、
  `docs/diagnostics.md`、`docs/test-cases.md`
- `docs/external-tools/nasm-bugs.md`
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡

## 风险

- `FIXUPP` 的 frame/target 位域与索引顺序易写反；以 NASM 字节 Golden
  与单元测试双重核对。
- 组 frame 的“target 的 frame”语义若实现成“target 的节”，跨模块
  外部符号会静默错位；e2e 必须覆盖 `data` 非首成员与外部引用。
- 组员连续性检查若放在 RVA 分配之后会算出错误基址；必须在布局前。
- NASM 3.02 的 `group` 不接受 `.data`；oracle 用无点节名，不能把
  NASM 的限制当成 Tatum 的限制。

## DoD

- [x] ADR-0223 D9 `Accepted`，本卡 `Confirmed`
- [x] 先写失败测试并记录命令与失败数（`test_lang_omf` 63 检查中 8 失败，`GRPDEF` 缺失）
- [x] `group` 能产 `GRPDEF`/`PUBDEF` 组索引/组 `FIXUPP`
- [x] 链接器支持组 frame/组 target/跨模块外部组引用
- [x] 组员不连续报 `LK027`，`.COM` 段基址仍报 `LK028`
- [x] 全量 Debug/Release ctest（304/304）与文档门禁通过
- [x] 无新增编译警告；产物与命令交用户手动 DOSBox 验证
- [x] 未提交改动等待授权

## 实际改动 / 偏离项（完成后填写）

- 实际改动：
  - `LangObj` 增 `LangObjGroup`/`groups` 与 `lang_obj_add_group`/`lang_obj_group_add_sec`；组符号 `section == LANG_SEC_GROUP`。
  - `lang_asm` 增 `AsmGroup`、`asm_group`（nasm+omf、成员校验、重名）、组符号登记与 `finalize` 拷贝；`asm_eval` 对组符号占位 0，`eval_write` 在 16 位段值上下文产出 `LANG_R_SEG16`。
  - `lang_obj_omf.c` 写 `GRPDEF(0x9A)`、`PUBDEF` 组索引、组内 ABS16 的 `FIXDAT=0x14` 组 frame、组 `SEG` 的 `0x55` 组 target。
  - `LinkImage` 增 `LinkGroup`/`groups` 与组基址辅助；`LinkReloc` 增 frame 三元组；`link_omf.c` 解析 `GRPDEF`/组 frame/组 target，布局前检查连续（`LK027`），回填按 frame；`PUBDEF` group 字段放行。
  - 新增 `AS284`，更新 `LK026`/`LK027` 文案；生成物由脚本重生成。
  - 测试：`test_lang_omf` 67 检查、`test_link_omf` 289 检查；新增 `omf16_group.asm`/`omf16_group_lib.asm` 与 e2e 断言、AS284 负例。
- 偏离项：无。NASM 3.02 的 `group` 不接受带点节名，已记入 `docs/external-tools/nasm-bugs.md` BUG-016；本仓仍接受。
- 验证：Debug/Release ctest 各 304/304；`check_docs.py`、`gen_test_docs.py --check`、`doc_version.py --check` 全通过。
- 未提交：等待用户授权。
