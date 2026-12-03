---
card_id: TC-279
title: 实现 DT/DO/DY/DZ 与 REST/RESO/RESY/RESZ
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-02
confirmed: 2026-12-03
related_adr: ADR-0198（新立；ADR-0078 / ADR-0168 补记）
related_task: 指令覆盖普查 2026-12（TC-273…TC-279）
related_inv: INV-01, INV-03, INV-04, INV-08
---

# TC-279 实现 DT/DO/DY/DZ 与 REST/RESO/RESY/RESZ

## 目标

补齐普查中的 4 条数据宽度缺口 `rest/reso/resy/resz`，并让
`dt/do/dy/dz` 按 NASM 3.02 的实测语义接受操作数：

- `dt/do/dy/dz`：空写法产 0 字节；字符串按元素宽度零填充；
  整数操作数**拒绝**；`dy/dz` 的浮点操作数**拒绝**。
- `dt/do` 的 80/128 位浮点初值本轮**不做**，登记为已登记缺口
  （`AS276`），另立后续 ADR/TC。
- `rest/reso/resy/resz`：预留 10/16/32/64 字节元素，走既有 `resb`
  保留路径。

## 依据（2026-12-03 实测 NASM 3.02，更正本卡初版）

本卡初版假设 `dt/do/dy/dz` 接受整数并按宽度截断，与实测不符：

| 源码 | NASM 3.02 | 结论 |
| --- | --- | --- |
| `dt 1` / `dt -1` / `dt $` | error: integer supplied as 80-bit data | 整数一律拒绝 |
| `do 1` | error: integer supplied as 128-bit data | 同上 |
| `dy 1` / `dz 1` | error: integer supplied as 256/512-bit data | 同上 |
| `dt 1.0` | `00 00 00 00 00 00 00 80 ff 3f` | 仅 80 位浮点 |
| `do 1.0` | 16 字节二进制 128 位浮点 | 仅 128 位浮点 |
| `dy 1.0` / `dz 1.0` | error: no 256/512-bit floating-point format supported | 无浮点格式 |
| `dt 'abc'` | `61 62 63` + 7 个 0 | 字符串按 10 字节元素补零 |
| `do 'abc'` | `61 62 63` + 13 个 0 | 字符串按 16 字节元素补零 |
| `rest 3` / `reso 2` | 30 / 32 个 0 | 宽度 10 / 16 |
| `resy 1` / `resz 1` | 32 / 64 个 0 | 宽度 32 / 64 |

ADR-0078 D2 的「Tatum 0 / NASM 1」行因此需要同步改为 Tatum 1；
ADR-0168 D1 的「带浮点/串不支持」需要补记本轮扩展。

## 设计方案

### 1. 改动点与文件

- `src/lang_asm_data.c`：
  - `data_width` 扩展 `dt/do/dy/dz` 为 10/16/32/64；
  - `res_width` 扩展 `rest/reso/resy/resz` 为 10/16/32/64，
    `is_res_directive` 同步；
  - `asm_data` 对宽度 > 8 的非字符串操作数走新分支：浮点（`dt/do`）
    报 `AS276`，`dy/dz` 报 `AS276`；整数先求值（保留未定义符号诊断）
    再报 `AS275`；
  - 元素宽度抬升 `max_align` 时取「能整除元素宽度的最大 2 的幂」，
    `dt` 得 2 而不是 10，避免 ELF `sh_addralign` 出现非 2 的幂。
- `src/lang_asm.c`：删除 `is_wide_data_directive` 的「只放行空写法」
  短路；非空宽数据交给 `asm_data`，空写法仍直接成功且不置
  `seen_stmt`（保持 ADR-0168 D1）；struc 内带操作数的宽数据按
  `AS247` 拒绝。
- `src/preproc_cond.c`：`ASM_DIR_NAMES` 增补 8 个名字，
  `%ifdirective` 跟随分派链返回 1。
- `src/diag_codes.def`：新增 `AS275`（整数初值）、`AS276`（浮点初值
  暂不支持）；重新生成 `docs/diagnostics.md`。
- `docs/syntax-v0.1.md` §9.2：补宽度、字符串补零、整数/浮点口径与
  已登记缺口。
- `docs/adr/0198-wide-data-directives.md`（新立）、`docs/adr/README.md`
  索引、ADR-0078 D2 表与 ADR-0168 D1 补记。
- `tests/unit/test_lang_asm.c`、`tests/unit/test_directives.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`。
- `docs/development-status.md`、`docs/development-log.md`、
  `.ai/sessions/`。

### 2. 取向

- 字符串复用 `asm_data` 既有路径：解码后逐字节写出，宽度 > 1 时
  零填充到元素宽度整数倍；空串不产字节。
- `res*` 复用 `asm_res`：宽度乘数 10/16/32/64，计数/负数/溢出规则
  与 `resb` 完全一致；`nobits` 节只推进 size。
- 整数拒绝不新增求值路径：先 `asm_eval` 让未定义符号按既有诊断报出，
  成功后只发 `AS275`，不写字节。
- `dt/do` 浮点初值明确报 `AS276`，不静默写近似位模式。

### 3. 兼容性与影响面

- 新增语言可见指令行为，属 L2；`%ifdirective` 对 8 个名字由 0 变 1，
  需同步 ADR-0078 与单元测试。
- 既有 `db/dw/dd/dq/resb/resw/resd/resq` 的字节、值域与对齐规则不变；
  `dt/do/dy/dz` 的空写法行为不变。
- `dt` 的 `max_align` 取 2（而非 10）只影响 ELF 节对齐元数据，不改
  平二进制字节；`do/dy/dz` 取 16/32/64，与既有「元素宽度即自然对齐」
  口径一致。
- `rest` 无计数仍按 `AS128` 报错（NASM 报 invalid combination，
  两侧都拒绝，类别一致）。

### 4. 被否决的方案与理由

- **按初版设计把整数按宽度截断**：与 NASM 实测相反；会把 NASM 拒绝的
  源码编成字节，属静默差异。
- **用 `strtod`/`long double` 近似生成 80/128 位浮点**：Windows 的
  `long double` 只有 53 位精度，`dt 0.1` 一类会与 NASM 差低位字节，
  违反 INV-08 与逐字节判据。
- **本轮实现任意精度十进制→80/128 位转换**：是新能力（ADR-0168 D1
  已明确排除），需要独立的位数/舍入/溢出测试；按用户 2026-12-03
  选择收窄，另立后续任务。
- **把 `dt/do` 浮点继续报 `AS121`**：`dt` 已能处理字符串，再用
  「unsupported instruction」掩盖具体缺口会误导；改用专用 `AS276`。

### 5. 验证方式

- `tests/unit/test_lang_asm.c`：
  - `rest 3` / `reso 2` / `resy 1` / `resz 1` 的长度与全零断言；
  - `dt 'abc'`（10 字节）、`do 'abc'`（16 字节）、`dy/dz` 字符串；
  - `dt 1` / `do 1` / `dy 1` / `dz 1` 报 `AS275`；
  - `dt 1.0` / `do 1.0` 报 `AS276`；`dy 1.0` / `dz 1.0` 报 `AS276`；
  - 空 `dt/do/dy/dz` 仍 0 字节。
- `tests/unit/test_directives.c`：`%ifdirective dt/do/dy/dz/rest/reso/resy/resz`
  返回 1。
- `tests/compare_nasm/nasm_syntax_matrix.py`：`tc279-*` 正例标 `same`，
  整数与 `dy/dz` 浮点标 `nasm_err`，`dt/do` 浮点标 `gap:AS276`。
- `python tests/gen_diag_codes.py --check`、`check_docs.py`、
  `gen_test_docs.py --check`、`doc_version.py --check`。
- 完整 Debug / Release ctest。

## 允许改动的文件

- `src/lang_asm_internal.h`、`src/lang_asm.c`、`src/lang_asm_data.c`、
  `src/preproc_cond.c`、`src/diag_codes.def`
- `docs/syntax-v0.1.md` §9.2、`docs/diagnostics.md`（重新生成）
- `docs/adr/0198-wide-data-directives.md`（新立）、`docs/adr/README.md`、
  `docs/adr/0078-cond-misc-directives.md`、`docs/adr/0168-empty-data-and-standalone-oprefix.md`
- `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`
- `tests/unit/test_lang_asm.c`、`tests/unit/test_directives.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`

## 明确禁止

- 手改生成物；跳过文档同步。
- 改既有 `db/dw/dd/dq/resb/resw/resd/resq` 的字节、值域或对齐规则。
- 用 `strtod`/`long double` 近似伪造 80/128 位浮点。
- 用 `times`/宏在源码层伪造宽度而不实现真伪指令。

## 验收

- 普查中 4 条 `reso/rest/resy/resz` 转为 `same`；`dt/do/dy/dz`
  的空写法、字符串用法可用，整数按 NASM 拒绝。
- 初值拒绝、字符串补零、保留长度、空写法四类用例通过。
- `dt/do` 浮点缺口以 `AS276` 显式登记，不产生字节。
- ADR 状态与文档一致；完整 Debug/Release ctest 通过。

## 实际改动 / 偏离项

### 实际改动

| 文件 | 改动 |
| --- | --- |
| `src/lang_asm_data.c` | `data_width` 增 10/16/32/64；`res_width`/`is_res_directive` 增 4 个名字；`emit_wide_data_value` 拒绝整数（AS275）与浮点（AS276）；`asm_data` 的节对齐改为元素宽度的最大 2 的幂因子；宽数据分支接入 |
| `src/lang_asm.c` | 删除宽数据「只放行空写法」短路；非空宽数据交给 `asm_data`；空写法仍直接成功且不置 `seen_stmt`；struc 内带操作数按 `AS247` 拒绝 |
| `src/preproc_cond.c` | `ASM_DIR_NAMES` 增补 8 个名字，`%ifdirective` 跟随分派链 |
| `src/diag_codes.def` | 新增 `AS275`、`AS276` |
| `src/diag_codes_table.h` | 由 `gen_diag_codes.py` 重新生成 |
| `docs/syntax-v0.1.md` | §9.2 补宽度、字符串补零、整数/浮点口径；1.82→1.83 |
| `docs/adr/0198-wide-data-directives.md` | 新立 Accepted |
| `docs/adr/README.md` | 1.127→1.128，新增 ADR-0198 索引 |
| `docs/adr/0078-cond-misc-directives.md` | 0.4→0.5，差异表移除 8 个名字并加补记 |
| `docs/adr/0168-empty-data-and-standalone-oprefix.md` | 0.2→0.3，D1 加 ADR-0198 补记 |
| `docs/diagnostics.md` | 重新生成：515→517 码、902→908 调用点 |
| `docs/development-status.md` | 2.173→2.174，新增 TC-279 行与诊断数字 |
| `docs/development-log.md` | 0.355→0.356，新增 TC-279 条目 |
| `tests/unit/test_lang_asm.c` | res* 长度/零填充；dt/do/dy/dz 字符串补零、整数/浮点拒绝、空写法 |
| `tests/unit/test_directives.c` | `%ifdirective` 8 个名字 |
| `tests/compare_nasm/nasm_syntax_matrix.py` | `tc279-*` 19 条；整数与 dy/dz 浮点标 `nasm_err`，dt/do 浮点标 `gap:AS276` |

### 偏离项

1. `dt/do` 的 80/128 位浮点初值未实现，报 `AS276`；这是 ADR-0198 D5
   登记的缺口，另立后续任务。（2026-12-03 补记：TC-281 / ADR-0199
   已补上该缺口。）
2. `dy/dz` 浮点按 NASM 报 `AS276`（NASM 自身也没有 256/512 位浮点格式）。
3. `rest -1` 仍按既有 `resb` 语义报 `AS130`；NASM 3.02 接受负数并产
   0 字节。该差异源于 `resb` 的既有口径，本卡不单独改。
4. `dt` 的 `max_align` 取 2（元素宽度的最大 2 的幂因子），不是 10；
   只影响 ELF 节对齐元数据。
5. 未新增独立 CTest 用例名；矩阵与 C 单元测试挂在既有 CTest 下。
6. 未提交：本轮无 Git 授权。
