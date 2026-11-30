---
title: P20 第二十五批：AVX-512 FP16 遗留非转换（第二批）
adr_id: ADR-0146
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0146 P20 第二十五批：AVX-512 FP16 遗留非转换（第二批）

- **状态**：Accepted（2026-12-01，用户确认「按方案开工」：11 助记符 /
  20 形式，全部复用 `avx512fp16`）
- **日期**：2026-12-01
- **影响范围**：`tools/insns.dat`（20 个形式）、`tools/xref_access.dat`
  （10 条）、`src/lang_insn_tables.h`（重新生成）、
  `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`docs/syntax-v0.1.md`、
  `docs/design-insn-tables.md`、`docs/plan/roadmap.md`、
  `docs/development-status.md`、`docs/development-log.md`、审计报告、
  `.ai/sessions/`
- **相关**：ADR-0115 D5（候选补码须另开 ADR/TC）、ADR-0133（EVEX
  map 5/6 地基）、ADR-0134（AVX512-FP16 FMA）、ADR-0140（同族第一批，
  明确把本族排除在外）、ADR-0145（上一批）

## 1. 背景与问题

ADR-0140 §1 在补 AVX-512 FP16 比较/归约/复数乘时，明确把
`vgetexp*`/`vscalef*`/`vfpclass*` 等列入「不做，另开 ADR」。当前
`insns.dat` 的 `avx512fp16` 段已覆盖算术、转换、FMA 与首批非转换，
但本批 11 个助记符全部缺失，`bits 64` 下均报 `AS121`：

```
vgetexpph xmm0, xmm1      → AS121
vgetexpsh xmm0, xmm1, xmm2 → AS121
...
vmovsh xmm0, word [rax]    → AS121
```

本批补 **11 个助记符 / 20 个形式**，全部挂**既有** `avx512fp16`
能力键，不新增能力键、CPU 预设、类型词、`BC` 标记或诊断码。

| # | 助记符 | 形式数 | 编码 |
| --- | --- | ---: | --- |
| 1 | `vgetexpph` | 2 | `EVEX.SAE.66.M6:42/r.TFV` + `m16bcst` `T2` |
| 2 | `vgetexpsh` | 1 | `EVEX.NDS.LIG.SAE.66.M6:43/r.T2`（三操作数） |
| 3 | `vscalefph` | 2 | `EVEX.NDS.ER.66.M6:2C/r.TFV` + `m16bcst` `T2` |
| 4 | `vscalefsh` | 1 | `EVEX.NDS.LIG.ER.66.M6:2D/r.T2` |
| 5 | `vrcpph` | 2 | `EVEX.66.M6:4C/r.TFV` + `m16bcst` `T2` |
| 6 | `vrcpsh` | 1 | `EVEX.LIG.66.M6:4D/r.T2` |
| 7 | `vrsqrtph` | 2 | `EVEX.66.M6:4E/r.TFV` + `m16bcst` `T2` |
| 8 | `vrsqrtsh` | 1 | `EVEX.LIG.66.M6:4F/r.T2` |
| 9 | `vfpclassph` | 4 | `EVEX.NP.0F3A:66/r+ib.TFV` + 3 条 `L0/L1/L2` `BC8/16/32` 广播 `T2` |
| 10 | `vfpclasssh` | 1 | `EVEX.LIG.NP.0F3A:67/r+ib.T2` |
| 11 | `vmovsh` | 3 | `EVEX.NDS.LIG.F3.M5:10/r.T2`、`EVEX.LIG.F3.M5:10/r.T2`、`EVEX.LIG.F3.M5:11/s.T2` |

## 2. 上游依据与实测字节

SDM（Felix Cloutier 2023-12 快照）的 opcode 行：

- `VGETEXPPH`：`EVEX.128/256/512.66.MAP6.W0 42 /r`，
  `xmm1{k1}{z}, xmm2/m128/m16bcst`，512 位列带 `{sae}`；Tuple=Full。
- `VGETEXPSH`：`EVEX.LLIG.66.MAP6.W0 43 /r`，
  `xmm1{k1}{z}, xmm2, xmm3/m16 {sae}`，Op/En A 的 Operand 2 是
  `EVEX.vvvv (r)`——**三操作数**；Tuple=Scalar。
- `VSCALEFPH`：`EVEX.128/256/512.66.MAP6.W0 2C /r`，
  `xmm1{k1}{z}, xmm2, xmm3/m128/m16bcst`，512 位列带 `{er}`；
  `VSCALEFSH`：`2D /r`，标量带 `{er}`。
- `VRCPPH`/`VRSQRTPH`：`EVEX.128/256/512.66.MAP6.W0 4C/4E /r`，
  `m16bcst` 广播；**SDM 无 `{sae}`/`{er}`**；标量 `4D/4F /r` 同。
- `VFPCLASSPH`：`EVEX.128/256/512.NP.0F3A.W0 66 /r ib`，
  `k1{k2}, xmm1/m128/m16bcst, imm8`；`VFPCLASSSH`：`67 /r ib`，
  `k1{k2}, xmm1/m16, imm8`，Tuple=Scalar。
- `VMOVSH`：`EVEX.LLIG.F3.MAP5.W0 10 /r`（load / 三操作数寄存器）、
  `11 /r`（store），`m16`，Tuple=Scalar；三操作数寄存器形与
  `vmovss` 同构（`xmm1{k1}{z}, xmm2, xmm3`）。

NASM 3.02 实测（`bits 64`，`-f bin`；本批所有对照的唯一字节源）：

| 源码 | 字节 | 关键字段 |
| --- | --- | --- |
| `vgetexpph xmm0, xmm1` | `62 F6 7D 08 42 C1` | `M6`，`L=0` |
| `vgetexpph ymm0, ymm1` | `62 F6 7D 28 42 C1` | `L=1` |
| `vgetexpph zmm0, zmm1` | `62 F6 7D 48 42 C1` | `L=2` |
| `vgetexpph zmm0, zmm1, {sae}` | `62 F6 7D 18 42 C1` | `b=1` |
| `vgetexpph zmm1{k3}{z}, zmm2` | `62 F6 7D CB 42 CA` | `aaa=3`、`z=1` |
| `vgetexpph zmm0, word [rax]{1to32}` | `62 F6 7D 58 42 00` | `b=1`、`T2` |
| `vgetexpsh xmm0, xmm1, xmm2` | `62 F6 75 08 43 C2` | `NDS`，`vvvv=1` |
| `vgetexpsh xmm0, xmm1, xmm2, {sae}` | `62 F6 75 18 43 C2` | `b=1` |
| `vgetexpsh xmm0, xmm1, word [rax]` | `62 F6 75 08 43 00` | `T2` |
| `vgetexpsh xmm1{k1}{z}, xmm2, xmm3` | `62 F6 6D 89 43 CB` | `aaa=1`、`z=1` |
| `vscalefph xmm0, xmm1, xmm2` | `62 F6 75 08 2C C2` | `NDS`，`pp=66` |
| `vscalefph zmm0, zmm1, zmm2` | `62 F6 75 48 2C C2` | `L=2` |
| `vscalefph zmm0, zmm1, zmm2, {rn-sae}` | `62 F6 75 18 2C C2` | `b=1` |
| `vscalefph zmm0, zmm1, word [rax]{1to32}` | `62 F6 75 58 2C 00` | `T2` |
| `vscalefsh xmm0, xmm1, xmm2` | `62 F6 75 08 2D C2` | `2D` |
| `vscalefsh xmm0, xmm1, xmm2, {rn-sae}` | `62 F6 75 18 2D C2` | `b=1` |
| `vscalefsh xmm0, xmm1, word [rax]` | `62 F6 75 08 2D 00` | `T2` |
| `vrcpph xmm0, xmm1` | `62 F6 7D 08 4C C1` | `4C` |
| `vrcpph zmm0, zmm1` | `62 F6 7D 48 4C C1` | `L=2` |
| `vrcpph zmm0, word [rax]{1to32}` | `62 F6 7D 58 4C 00` | `T2` |
| `vrcpsh xmm0, xmm1` | `62 F6 7D 08 4D C1` | `4D` |
| `vrcpsh xmm0, word [rax]` | `62 F6 7D 08 4D 00` | `T2` |
| `vrsqrtph xmm0, xmm1` | `62 F6 7D 08 4E C1` | `4E` |
| `vrsqrtph zmm0, zmm1` | `62 F6 7D 48 4E C1` | `L=2` |
| `vrsqrtph zmm0, word [rax]{1to32}` | `62 F6 7D 58 4E 00` | `T2` |
| `vrsqrtsh xmm0, xmm1` | `62 F6 7D 08 4F C1` | `4F` |
| `vrsqrtsh xmm0, word [rax]` | `62 F6 7D 08 4F 00` | `T2` |
| `vfpclassph k1, zmm0, 1` | `62 F3 7C 48 66 C8 01` | `NP`、`0F3A` |
| `vfpclassph k1{k2}, zmm0, 1` | `62 F3 7C 4A 66 C8 01` | `aaa=2` |
| `vfpclassph k1, word [rax]{1to32}, 1` | `62 F3 7C 58 66 08 01` | `BC32` |
| `vfpclassph k1, word [rax]{1to16}, 1` | `62 F3 7C 38 66 08 01` | `BC16` |
| `vfpclassph k1, word [rax]{1to8}, 1` | `62 F3 7C 18 66 08 01` | `BC8` |
| `vfpclasssh k1, xmm0, 1` | `62 F3 7C 08 67 C8 01` | `67` |
| `vfpclasssh k1, word [rax], 1` | `62 F3 7C 08 67 08 01` | `T2` |
| `vmovsh xmm0, xmm1, xmm2` | `62 F5 76 08 10 C2` | `NDS.F3.M5` |
| `vmovsh xmm1{k1}{z}, xmm2, xmm3` | `62 F5 6E 89 10 CB` | `aaa=1`、`z=1` |
| `vmovsh xmm0, word [rax]` | `62 F5 7E 08 10 00` | load |
| `vmovsh xmm1{k1}{z}, word [rax]` | `62 F5 7E 89 10 08` | load + mask |
| `vmovsh word [rax], xmm0` | `62 F5 7E 08 11 00` | store |
| `vmovsh word [rax]{k1}, xmm1` | `62 F5 7E 09 11 08` | store + mask |

`iced-x86` 1.22 对 AVX512-FP16 的这批指令不可解（沿用 ADR-0134/0138/
0140 先例），本批判据为 NASM 3.02 逐字节 + SDM 字段/元组规则。

## 3. 决策（D1–D6）

**D1 — 纯数据补码，复用 `avx512fp16`。** 只追加 20 行 `insns.dat` 与
10 条 `xref_access.dat`，重新生成 `src/lang_insn_tables.h`；不改编码器、
反汇编器、能力键、CPU 预设、类型词、`BC` 标记或诊断码。反汇编因唯一
数据源自动获得解码。同助记符的多行必须相邻（生成器硬约束）。

**D2 — map 是 6，不是 5。** `vgetexp*`/`vscalef*`/`vrcp*`/`vrsqrt*` 的
`P0 = F6`，按本仓「低三位即 map」的字节模型是 **M6**；与同族算术
`vaddph`（`F5` = M5）不同。元组按 16 位元素取 `T2`，打包形式 `TFV`。

**D3 — SAE/ER 只登记可逐字节核验且 SDM 支持的部分。**
`vgetexpph`/`vgetexpsh` 收 `{sae}`（NASM 实测接受，512/标量），
`vscalefph`/`vscalefsh` 收 `{rn,rd,ru,rz}-sae`（`ER`）；编码器的
既有 `AS224` 规则把非 512 非标量的装饰符拒收，与 NASM 一致。
`vrcpph`/`vrcpsh`/`vrsqrtph`/`vrsqrtsh` 的 SDM 行**没有** `{sae}`，
虽然 NASM 3.02 接受 `vrcpsh xmm0, xmm1, {sae}`（`62 F6 7D 18 4D C1`），
本批仍不登记——「EVEX 前缀不等于能用装饰符」，按 SDM 收窄。

**D4 — `vgetexpsh` 按 SDM 三操作数 NDS 登记，既有
`vgetexpss/sd` 的两操作数口径不动。** SDM 的 `VGETEXPSH` 是
`xmm1, xmm2, xmm3/m16`（vvvv=src1），NASM 3.02 同样只认三操作数；
本批按 SDM/NASM 登记，可与 NASM 逐字节对拍。`syntax-v0.1.md` 现有
「`vgetexp*` 标量形式是两操作数、vvvv 保留」一句只对已登记的
`vgetexpss/sd` 成立；本次在该处补一条限定，并把它登记为**既有已注册
偏离**（`comparison/nasm-gap-analysis` §7 已记），另案评估是否修正，
不在本批改旧字节。

**D5 — `vfpclassph` 是 NP 前缀，不是 66。** FP16 的 `VFPCLASSPH` 为
`EVEX.NP.0F3A.W0 66`，与 `vfpclassps` 的 `66` 不同；`vfpclasssh` 是
`NP.0F3A:67`（与 `vfpclassss/sd` 的 `66` 也不同）。目的为 `k` 时
宽度不可推导，广播行必须显式写 `L0/L1/L2` 与 `BC8/BC16/BC32`，
元组 `T2`（照 `vfpclassbf16` 的既有写法）。

**D6 — `vmovsh` 三条数据行，两操作数寄存器简写不单列。**
`NDS.F3.M5:10/r`（三操作数寄存器）、`LIG.F3.M5:10/r`（load）、
`LIG.F3.M5:11/s`（store），元组 `T2`，收 `{k}{z}`。NASM 的
`vmovsh xmm0, xmm1` 两操作数寄存器简写在本仓与 `vmovss` 同口径
拒收（既有行为，不是本批缺陷），矩阵不登记。SDM 的 `11 /r` 三操作数
别名（Op/En D）与 `vmovss` 一样不单列数据行。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| 挂 `avx10-2` 或新建 FP16 能力键 | 本族是 AVX512-FP16；ADR-0138/0140 已明确排除，新键会让既有型号预设失真 |
| 跟随 NASM 给 `vrcpsh`/`vrsqrtsh` 登记 `{sae}` | SDM 无该装饰符，NASM 接受属其自身扩展；登记会制造不可移植编码 |
| `vgetexpsh` 沿用 `vgetexpss/sd` 的两操作数、vvvv 保留 | SDM 与 NASM 都是三操作数 NDS；再新增一条 vvvv=1111 的编码会把既有偏离扩大化 |
| 把 `vgetmantph/sh`、`vcmpph/sh`、`vminmaxph/sh` 一并塞进本批 | 各族门控、操作数与元组规则不同，混批会让红/绿失败数无法归因；另开批次 |
| 新增 `m16` 之外的类型词或 `BC` 标记 | 既有 `m16`/`m16bcst`/`BC8..32` 已覆盖，无需扩结构 |

## 5. 验证方式

- 红阶段先写测试：`test_lang_asm` 逐形式期望字节 + `{sae}`/`{er}`/
  `{k}{z}`/广播正反例与 `vgetexpsh` 两操作数拒收；`test_lang_disasm`
  11 个 DecCase + 整段往返；`nasm_syntax_matrix` 21 条 `same`
  （广播只用零位移；`vmovsh` 两操作数内存 load 在 NASM 语法前置端
  受既有两操作数简写限制，与 `vmovss` 同口径，不入矩阵）。
- 绿阶段追加数据行并重生成；`check_insn_tables.py` 全绿。
- 审计重生成并用 `--check` 逐字节复现：本批 11 个助记符均不在
  候选表，实测两侧成功 1142 / 候选 136 / 未定 599 **均不变**
  （模板未覆盖这批形态），已记入报告与 `development-status.md`。
- Debug/Release 各 0 warning / 0 error，CTest 各 284/284；
  `check_docs.py` / `doc_version.py --check` / `gen_test_docs.py --check`
  全绿。

## 6. 影响与兼容

只追加数据，既有形式字节与行序不变（新行全部落在 `insns.dat`
末尾），不触碰 Golden、`--show-config`、CLI 契约与诊断码。唯一
用户可见变化是这 11 个助记符从 `AS121` 变为可汇编；受
`avx512fp16` 能力键门控，未开该能力的 CPU 仍报能力不足。
