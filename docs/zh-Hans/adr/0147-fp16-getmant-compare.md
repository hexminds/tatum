---
title: P20 第二十六批：AVX-512 FP16 收尾补码（getmant / compare）
adr_id: ADR-0147
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0147 P20 第二十六批：AVX-512 FP16 收尾补码（getmant / compare）

- **状态**：Accepted（2026-12-01 用户确认「按方案开工」）
- **日期**：2026-12-01
- **影响范围**：`tools/insns.dat`（6 个形式）、`tools/xref_access.dat`（4 条）、`src/lang_insn_tables.h`（重新生成）、`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`、`docs/syntax-v0.1.md`、`docs/plan/roadmap.md`、`docs/development-status.md`、`docs/development-log.md`、审计报告、`.ai/sessions/`
- **相关**：ADR-0115 D5（候选补码须另开 ADR/TC）、ADR-0133（EVEX map 5/6 地基）、ADR-0140（FP16 比较首批）、ADR-0146（上一批，明确把本族排除在外）

## 1. 背景与问题

ADR-0140 与 ADR-0146 均把 `vgetmantph/sh`、`vcmpph/sh` 排除在各自批次之外。审计报告把 `vcmpph`/`vcmpsh` 列在「未定」（模板未覆盖），`vgetmantph/sh` 未出现在候选表。当前 `bits 64` 下这四条均报 `AS121`：

```
vgetmantph xmm0, xmm1, 0        → AS121
vgetmantsh xmm0, xmm1, xmm2, 0  → AS121
vcmpph k1, xmm2, xmm3, 0        → AS121
vcmpsh k1, xmm2, xmm3, 0        → AS121
```

本批补 **4 个助记符 / 6 个形式**，全部挂**既有** `avx512fp16` 能力键，不新增能力键、CPU 预设、类型词、`BC` 标记或诊断码，不改编码器与反汇编器核心。

| # | 助记符 | 形式数 | 编码 |
| --- | --- | ---: | --- |
| 1 | `vgetmantph` | 2 | `EVEX.SAE.NP.0F3A:26/r+ib.TFV` + `m16bcst` `T2` |
| 2 | `vgetmantsh` | 1 | `EVEX.NDS.LIG.SAE.NP.0F3A:27/r+ib.T2`（三操作数） |
| 3 | `vcmpph` | 2 | `EVEX.NDS.SAE.NP.0F3A:C2/r+ib.TFV` + `m16bcst` `T2` |
| 4 | `vcmpsh` | 1 | `EVEX.NDS.LIG.SAE.F3.0F3A:C2/r+ib.T2` |

## 2. 上游依据与实测字节

SDM（Felix Cloutier 2023-12 快照）的 opcode 行：

- `VGETMANTPH`：`EVEX.128/256/512.NP.0F3A.W0 26 /r ib`，`xmm1{k1}{z}, xmm2/m128/m16bcst, imm8`；512 位列带 `{sae}`；Tuple=Full。
- `VGETMANTSH`：`EVEX.LLIG.NP.0F3A.W0 27 /r ib`，`xmm1{k1}{z}, xmm2, xmm3/m16 {sae}, imm8`；Op/En A 的 Operand 2 是 `EVEX.vvvv (r)`——**三操作数**；Tuple=Scalar。
- `VCMPPH`：`EVEX.128/256/512.NP.0F3A.W0 C2 /r ib`，`k1{k2}, xmm2, xmm3/m128/m16bcst, imm8`；512 位列带 `{sae}`；Tuple=Full。
- `VCMPSH`：`EVEX.LLIG.F3.0F3A.W0 C2 /r ib`，`k1{k2}, xmm2, xmm3/m16 {sae}, imm8`；Tuple=Scalar。

NASM 3.02 实测（`bits 64`，`-f bin`；本批所有对照的唯一字节源）：

| 源码 | 字节 | 关键字段 |
| --- | --- | --- |
| `vgetmantph xmm0, xmm1, 0` | `62 F3 7C 08 26 C1 00` | `NP.0F3A:26`，`L=0` |
| `vgetmantph ymm2, ymm3, 3` | `62 F3 7C 28 26 D3 03` | `L=1` |
| `vgetmantph zmm4, zmm5, 5` | `62 F3 7C 48 26 E5 05` | `L=2` |
| `vgetmantph zmm0, zmm1, {sae}, 5` | `62 F3 7C 18 26 C1 05` | `b=1` |
| `vgetmantph ymm1{k3}{z}, ymm2, 1` | `62 F3 7C AB 26 CA 01` | `aaa=3`、`z=1` |
| `vgetmantph zmm0, word [rax]{1to32}, 2` | `62 F3 7C 58 26 00 02` | `b=1`、`T2` |
| `vgetmantsh xmm0, xmm1, xmm2, 0` | `62 F3 74 08 27 C2 00` | `NDS`，`vvvv=1` |
| `vgetmantsh xmm0, xmm1, xmm2, {sae}, 0` | `62 F3 74 18 27 C2 00` | `b=1` |
| `vgetmantsh xmm0, xmm1, word [rax], 3` | `62 F3 74 08 27 00 03` | `T2` |
| `vgetmantsh xmm3{k2}, xmm4, word [rax], 3` | `62 F3 5C 0A 27 18 03` | `aaa=2` |
| `vcmpph k1, xmm2, xmm3, 0` | `62 F3 6C 08 C2 CB 00` | `NP.0F3A:C2` |
| `vcmpph k2, ymm3, ymm4, 1` | `62 F3 64 28 C2 D4 01` | `L=1`、`NDS` |
| `vcmpph k3, zmm4, zmm5, 2` | `62 F3 5C 48 C2 DD 02` | `L=2` |
| `vcmpph k3, zmm4, zmm5, {sae}, 2` | `62 F3 5C 18 C2 DD 02` | `b=1` |
| `vcmpph k4, zmm6, word [rax]{1to32}, 3` | `62 F3 4C 58 C2 20 03` | `b=1`、`T2` |
| `vcmpph k2, ymm3, word [rax]{1to16}, 1` | `62 F3 64 38 C2 10 01` | `L=1`、`T2` |
| `vcmpph k1{k2}, xmm2, xmm3, 4` | `62 F3 6C 0A C2 CB 04` | `aaa=2` |
| `vcmpsh k1, xmm2, xmm3, 0` | `62 F3 6E 08 C2 CB 00` | `F3.0F3A:C2` |
| `vcmpsh k1, xmm2, xmm3, {sae}, 5` | `62 F3 6E 18 C2 CB 05` | `b=1` |
| `vcmpsh k1, xmm2, word [rax], 0` | `62 F3 6E 08 C2 08 00` | `T2` |
| `vcmpsh k1{k2}, xmm2, word [rax], 5` | `62 F3 6E 0A C2 08 05` | `aaa=2` |

`iced-x86` 1.22 对 AVX512-FP16 不可解（沿用 ADR-0134/0138/0140/0146 先例），本批判据为 NASM 3.02 逐字节 + SDM 字段/元组规则。

## 3. 决策（D1–D5）

**D1 — 纯数据补码，复用 `avx512fp16`。** 只追加 6 行 `insns.dat` 与 4 条 `xref_access.dat`，重新生成 `src/lang_insn_tables.h`；不改编码器、反汇编器、能力键、CPU 预设、类型词、`BC` 标记或诊断码。反汇编因唯一数据源自动获得解码。同助记符的多行必须相邻。

**D2 — 前缀与 map 逐条按 SDM/NASM 实测，不沿用同族直觉。** `vgetmantph`/`vgetmantsh`/`vcmpph` 是 `NP.0F3A`（`P0 = F3`、`pp = 00`），只有 `vcmpsh` 是 `F3.0F3A`（`pp = 10`）。不要与上一批 `vgetexpph`（`66.M6`）或 `vfpclassph`（`NP.0F3A`）混为一谈。

**D3 — `vgetmantsh` 按 SDM 三操作数 NDS 登记。** `xmm1, xmm2, xmm3/m16 {sae}, imm8`（vvvv=src1），与 `vgetmantss/sd` 的两操作数口径不同；旧两条不动，本批只按 SDM/NASM 登记新助记符。

**D4 — SAE 只登记标注在 SDM 512/标量行上的形式。** `vgetmantph` 与 `vcmpph` 的 `SAE` 落在 `TFV` 行（编码器既有 `AS224` 规则把非 512 非标量的装饰符拒收，与 NASM 一致）；`vgetmantsh`/`vcmpsh` 为 `LIG.SAE`。广播行不带 SAE（内存广播与 SAE 共用 `EVEX.b`，既有两个比较族同口径拒收）。

**D5 — `vcmpsh` 是 `F3`，不是 `NP`。** 打包 `vcmpph` 用 `NP`、标量 `vcmpsh` 用 `F3`，这是 SDM 的刻意区分；若照抄 `vcmpph` 写 `NP`，NASM 对拍会直接暴露。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| 挂 `avx10-2` 或新建 FP16 能力键 | 本族是 AVX512-FP16；ADR-0138/0140 已明确排除 |
| 把 `vgetmantph` 按 `66.M6` 登记（沿用 `vgetexpph`） | SDM 与 NASM 实测都是 `NP.0F3A:26`，照抄同族 map 会编出错字节 |
| `vcmpsh` 沿用 `vcmpph` 的 `NP` | SDM 写 `F3.0F3A`，NASM 实测 `pp=10` |
| 给广播行登记 SAE | `EVEX.b` 与广播互斥，既有两个比较族的 `AS224` 口径一致拒收 |
| 把 `vminmaxph/sh` 或复数 FMA 混入本批 | 各族门控/操作数不同，混批无法归因，另开批次 |

## 5. 验证方式

- 红阶段先写测试：`test_lang_asm` 逐形式期望字节 + `{sae}`/`{k}{z}`/广播正反例与 `vgetmantsh` 两操作数拒收；`test_lang_disasm` 6 个 DecCase + 整段往返；`nasm_syntax_matrix` 21 条 `same`。
- 绿阶段追加数据行并重生成；`check_insn_tables.py` 全绿。
- 审计重生成并用 `--check` 逐字节复现：`vcmpph`/`vcmpsh` 仍在「未定」（模板零操作数两侧都失败），预计 1142 / 136 / 599 不变。
- Debug/Release 各 0 warning / 0 error，CTest 各 284/284；`check_docs.py` / `doc_version.py --check` / `gen_test_docs.py --check` 全绿。

## 6. 影响与兼容

只追加数据，既有形式字节与行序不变（新行全部落在 `insns.dat` 末尾），不触碰 Golden、`--show-config`、CLI 契约与诊断码。唯一用户可见变化是这 4 个助记符从 `AS121` 变为可汇编；受 `avx512fp16` 能力键门控，未开该能力的 CPU 仍报能力不足。
