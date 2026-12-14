---
title: 宽数据伪指令 dt/do/dy/dz 与保留伪指令 rest/reso/resy/resz
adr_id: ADR-0198
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: false
---

# ADR-0198 宽数据伪指令与保留伪指令

- **状态**：Accepted（2026-12-03 用户在「收窄：res* + 字符串」选项上确认）
- **日期**：2026-12-03
- **影响范围**：`src/lang_asm.c`、`src/lang_asm_data.c`、
  `src/lang_asm_internal.h`、`src/preproc_cond.c`、`src/diag_codes.def`、
  `docs/syntax-v0.1.md`、`docs/diagnostics.md`（生成）、`tests/`、`docs/`
- **相关**：ADR-0078（`%ifdirective` 名字表）、
  ADR-0168（空数据声明）、ADR-0031 D6（节对齐跟内容走）、
  ADR-0074（NASM 方言判据）、INV-01/03/04/08、普查报告 §4「数据宽度伪指令」

## 1. 背景

普查把 `reso/rest/resy/resz` 列为 4 条数据宽度缺口；
`dt/do/dy/dz` 自 ADR-0168 D1 起只接受空写法（0 字节），
带操作数落 `AS121`。TC-279 初版假设四条宽数据伪指令接受整数并按宽度截断，
但 2026-12-03 对 NASM 3.02 逐条实测的结果不同：

| 源码 | NASM 3.02 | 字节 / 诊断 |
| --- | --- | --- |
| `dt 1` / `dt -1` / `dt $` | 拒绝 | `integer supplied as 80-bit data` |
| `do 1` | 拒绝 | `integer supplied as 128-bit data` |
| `dy 1` / `dz 1` | 拒绝 | `integer supplied as 256/512-bit data` |
| `dt 1.0` | 接受 | `00 00 00 00 00 00 00 80 ff 3f` |
| `do 1.0` | 接受 | 16 字节二进制 128 位浮点 |
| `dy 1.0` / `dz 1.0` | 拒绝 | `no 256/512-bit floating-point format supported` |
| `dt 'abc'` | 接受 | `61 62 63` + 7 个 0 |
| `do 'abc'` | 接受 | `61 62 63` + 13 个 0 |
| `rest 3` / `reso 2` | 接受 | 30 / 32 个 0 |
| `resy 1` / `resz 1` | 接受 | 32 / 64 个 0 |

关键事实：这四条宽数据伪指令**不接受整数**；`dy/dz` **没有浮点格式**，
只接受字符串；`dt/do` 的 80/128 位浮点初值是唯一未覆盖的能力。

## 2. 决策

### D1 `rest/reso/resy/resz` 与 `resb` 共用保留路径

`res_width` 扩展为 10/16/32/64，`is_res_directive` 同步；
分派继续走 `asm_res`，计数、负数、溢出、`nobits` 与 struc 绝对偏移语义与
`resb/resw/resd/resq` 完全一致。空计数仍报 `AS128`（NASM 报
`invalid combination of opcode and operands`，两侧都拒绝）。

### D2 `dt/do/dy/dz` 空写法保持 0 字节

沿用 ADR-0168 D1：无操作数直接成功，不写字节、不抬 `max_align`、
不置 `seen_stmt`。非空写法才进入 `asm_data`。

### D3 字符串按元素宽度零填充

复用 `asm_data` 的既有字符串路径：引号记号解码后逐字节写出，
宽度 > 1 时零填充到元素宽度的整数倍；空串不产字节。
该规则同时适用于 `dt/do/dy/dz`（`dt 'abc'` 10 字节、`do 'abc'` 16 字节）。

### D4 整数初值拒绝（`AS275`）

宽度 > 8 时，非浮点操作数先按既有表达式路径求值：未定义符号仍由 `asm_eval` 报原有诊断；
求值成功后**不写字节**，报新码
`AS275`（`integer supplied as N-bit data` 的 Tatum 表述）。
这与 NASM 的拒绝面一致，避免把 NASM 不接受的源码编出字节。

### D5 `dt/do` 浮点初值登记为缺口（`AS276`）

`dt/do` 需要 80/128 位浮点位模式。
现有的 `eval_float_bits` 只覆盖 1/2/4/8 字节；
用 `strtod` 或 `long double` 近似会在低位与 NASM 产生静默字节差，
且 Windows 的 `long double` 只有 53 位精度，违反 INV-08。故本轮：

- `dt 1.0` / `do 1.0` 报 `AS276`，不写字节，登记为已登记缺口；
- `dy 1.0` / `dz 1.0` 同样报
  `AS276`（NASM 本身也没有 256/512 位浮点格式）；
- 任意精度十进制→80/128 位转换另立 ADR/TC。

（2026-12-03 补记：ADR-0199 / TC-281 已补上该缺口——新增
`src/lang_wide_float.c` 精确完成十进制/十六进制→80/128 位转换，
`dt/do` 的浮点初值逐字节对齐 NASM 3.02；
`dy/dz` 的浮点仍按本条报 `AS276`。本条的整数拒绝面不变。）

### D6 节对齐取元素宽度的最大 2 的幂因子

ADR-0031 D6 的「元素宽度即自然对齐」
对 10 字节的 `dt` 会得到 `sh_addralign = 10`，而 ELF 规范要求该字段是 0、
1 或 2 的幂。实现改为 `width & -width`：`dt` 得 2，
`do/dy/dz` 得 16/32/64，既有 `db/dw/dd/dq` 不变。平二进制字节不受影响。

### D7 `%ifdirective` 跟随分派链

`ASM_DIR_NAMES` 增补 `dt/do/dy/dz/rest/reso/resy/resz`；
这 8 个名字的 `%ifdirective` 由 0 变 1。ADR-0078 D2 的差异表同步删除该行。

## 3. 后果

- 普查的 4 条 `reso/rest/resy/resz` 转 `same`；
  `dt/do/dy/dz` 的空写法与字符串写法逐字节相同。
- 新增 `AS275`、`AS276`；`docs/diagnostics.md` 重新生成。
- `dt/do` 浮点初值仍是缺口，但以专用诊断显式暴露，
  不再落入 `AS121` 的「未知指令」歧义。
- `%ifdirective` 的 8 个名字口径变化；ADR-0078 的差异表缩短。
- 风险：`%ifdirective` 名字表与 `asm_body()` 分派链仍需手工同步；
  缓解方式沿用 ADR-0078：为每个新名字补一条单元测试。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| 把 `dt/do/dy/dz` 的整数按宽度截断 | 与 NASM 3.02 实测相反，会把拒绝的源码编出字节（静默 diff） |
| 用 `strtod` / `long double` 生成 80/128 位 | Windows 精度只有 53 位，`dt 0.1` 一类低位字节与 NASM 不同，违反 INV-08 |
| 本轮实现任意精度十进制→80/128 位 | 是新能力，需独立的舍入/溢出/位数测试；用户 2026-12-03 选择收窄，另立任务 |
| `dt/do` 浮点继续报 `AS121` | `dt` 已能处理字符串，再用「unsupported instruction」掩盖具体缺口会误导 |
| 让 `dt` 的 `sh_addralign` 取 10 | ELF 要求对齐是 2 的幂；取 2 是能整除 10 的最大 2 的幂 |

## 5. 验证与风险

- 单元测试：`rest/reso/resy/resz` 长度与全零；`dt/do/dy/dz` 字符串补零；
  整数与浮点拒绝；空写法 0 字节；`%ifdirective` 8 个名字。
- NASM 语法矩阵：`tc279-*` 正例 `same`、
  整数与 `dy/dz` 浮点 `nasm_err`、`dt/do` 浮点 `gap:AS276`。
- 生成物与文档门禁：`gen_diag_codes.py --check`、`check_docs.py`、
  `gen_test_docs.py --check`、`doc_version.py --check`。
- 完整 Debug / Release ctest。
