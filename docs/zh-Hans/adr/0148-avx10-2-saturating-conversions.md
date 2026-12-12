---
title: P20 第二十七批：AVX10.2 饱和转换与 AVX-512F 无符号转换补码
adr_id: ADR-0148
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0148 P20 第二十七批：AVX10.2 饱和转换与 AVX-512F 无符号转换补码

- **状态**：Accepted（2026-12-01 用户确认「按方案开工」）
- **日期**：2026-12-01
- **影响范围**：`tools/insns.dat`（44 个形式）、`tools/xref_access.dat`（14 条）、`src/lang_insn_tables.h`（重新生成）、`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`、`docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成）、`docs/syntax-v0.1.md`、`docs/plan/roadmap.md`、`docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`
- **相关**：ADR-0115 D5（候选补码须另开 ADR/TC）、ADR-0133（EVEX MAP5/MAP6 地基）、ADR-0134/0140/0146/0147（FP16 与转换族先例）、ADR-0125（128 位能力掩码）

## 1. 背景与问题

审计报告（`comparison/nasm-insn-coverage-audit-2026-11.md`，v1.2）的候选表列出 14 个 NASM 3.02 接受而 `tatum --syntax nasm` 拒绝的助记符，全部属转换类：

- AVX10.2 饱和截断：`vcvttpd2dqs`/`vcvttpd2qqs`/`vcvttpd2udqs`/`vcvttpd2uqqs`、`vcvttps2dqs`/`vcvttps2qqs`/`vcvttps2udqs`/`vcvttps2uqqs`、`vcvttsd2sis`/`vcvttsd2usis`/`vcvttss2sis`/`vcvttss2usis`（12 条）。
- AVX-512F 无符号 dword 转换：`vcvtps2udq`、`vcvttps2udq`（2 条）。

当前 `bits 64` 下 14 条均报 `AS121`（`unsupported instruction`）。

本批补 **14 个助记符 / 44 个形式**：12 个 AVX10.2 助记符挂**既有** `avx10-2` 能力键，2 个 AVX-512F 助记符挂既有 `avx512f`。不新增能力键、CPU 预设、类型词、`BC` 标记或诊断码，不改编码器与反汇编器核心。

| # | 助记符 | 行数 | 编码规格 |
| --- | --- | ---: | --- |
| 1 | `vcvttpd2dqs` | 6 | `EVEX.W.L0/L1/L2.NP.M5:6D/r`（`T16/T32/T64`）+ 三档 `m64bcst` `T8`（`BC2/4/8`） |
| 2 | `vcvttpd2qqs` | 2 | `EVEX.W.SAE.66.M5:6D/r.TFV` + `m64bcst` `T8` |
| 3 | `vcvttpd2udqs` | 6 | `EVEX.W.L0/L1/L2.NP.M5:6C/r` + 三档 `m64bcst` `T8` |
| 4 | `vcvttpd2uqqs` | 2 | `EVEX.W.SAE.66.M5:6C/r.TFV` + `m64bcst` `T8` |
| 5 | `vcvttps2dqs` | 2 | `EVEX.SAE.NP.M5:6D/r.TFV` + `m32bcst` `T4` |
| 6 | `vcvttps2qqs` | 6 | `EVEX.L0/L1/L2.66.M5:6D/r`（`T8/T16/T32`）+ 三档 `m32bcst` `T4`（`BC2/4/8`） |
| 7 | `vcvttps2udqs` | 2 | `EVEX.SAE.NP.M5:6C/r.TFV` + `m32bcst` `T4` |
| 8 | `vcvttps2uqqs` | 6 | `EVEX.L0/L1/L2.66.M5:6C/r` + 三档 `m32bcst` `T4` |
| 9 | `vcvttsd2sis` | 2 | `EVEX.[W.]LIG.NM.SAE.F2.M5:6D/r.T8`（`r32`/`r64`） |
| 10 | `vcvttsd2usis` | 2 | `EVEX.[W.]LIG.NM.SAE.F2.M5:6C/r.T8`（`r32`/`r64`） |
| 11 | `vcvttss2sis` | 2 | `EVEX.[W.]LIG.NM.SAE.F3.M5:6D/r.T4`（`r32`/`r64`） |
| 12 | `vcvttss2usis` | 2 | `EVEX.[W.]LIG.NM.SAE.F3.M5:6C/r.T4`（`r32`/`r64`） |
| 13 | `vcvtps2udq` | 2 | `EVEX.ER.NP.0F:79/r.TFV` + `m32bcst` `T4` |
| 14 | `vcvttps2udq` | 2 | `EVEX.SAE.NP.0F:78/r.TFV` + `m32bcst` `T4` |

行数合计 44。同宽形式复用 `TFV`（LL 由目的宽度派生），收窄/加宽形式必须显式 `L0/L1/L2`（目的宽度与源宽度不同，派生 LL 会错）。

## 2. 上游依据与实测字节

NASM 3.02 源码（`nasm/x86/insns.dat`）的 opcode 约束：

- `VCVTTPD2DQS`：`evex.128/256.np.map5.w1 6d /r`；128 目的 `xmm`、256 目的 `xmm`、512 目的 `ymm`，512 带 `sae`，全部 `b64`。
- `VCVTTPD2QQS`：同 map/opcode，`66` 前缀；512 目的 `zmm`。
- `VCVTTPD2UDQS`/`VCVTTPD2UQQS`：opcode `6c`，前缀 `np`/`66`，其余同上。
- `VCVTTPS2DQS`/`VCVTTPS2UDQS`：`evex.*.np.map5.w0 6d/6c`，同宽；`VCVTTPS2QQS`/`VCVTTPS2UQQS`：`66`、`hv`（源半宽）。
- `VCVTTSD2SIS`/`VCVTTSD2USIS`：`evex.lig.f2.map5.w# 6d/6c`，`t1s`，可 `sae`。
- `VCVTTSS2SIS`/`VCVTTSS2USIS`：`evex.lig.f3.map5.w# 6d/6c`，`t1s`，可 `sae`。
- `VCVTPS2UDQ`/`VCVTTPS2UDQ`：`evex.*.np.0f.w0 79/78 /r`，512 带 `er`/`sae`。

NASM 3.02 实测（`bits 64`，`-f bin`；本批所有对照的唯一字节源）：

| 源码 | 字节 | 关键字段 |
| --- | --- | --- |
| `vcvttpd2dqs xmm0, xmm1` | `62 F5 FC 08 6D C1` | `W`、`NP`、`6D`、`L0` |
| `vcvttpd2dqs xmm0, ymm1` | `62 F5 FC 28 6D C1` | `L1`（收窄） |
| `vcvttpd2dqs ymm0, zmm1` | `62 F5 FC 48 6D C1` | `L2`（收窄） |
| `vcvttpd2dqs ymm0, zmm1, {sae}` | `62 F5 FC 18 6D C1` | `b=1`、LL 用作 SAE |
| `vcvttpd2dqs xmm0, [rax]{1to2}` | `62 F5 FC 18 6D 00` | `b=1`、`BC2` |
| `vcvttpd2dqs ymm0, [rax]{1to8}` | `62 F5 FC 58 6D 00` | `L2`、`BC8` |
| `vcvttpd2dqs ymm1{k3}{z}, zmm2` | `62 F5 FC CB 6D CA` | `aaa=3`、`z=1` |
| `vcvttpd2qqs zmm0, zmm1` | `62 F5 FD 48 6D C1` | `W`、`66` |
| `vcvttpd2qqs zmm0, [rax]{1to8}` | `62 F5 FD 58 6D 00` | `BC8` |
| `vcvttpd2udqs ymm0, zmm1` | `62 F5 FC 48 6C C1` | `6C` |
| `vcvttpd2uqqs zmm0, [rax]{1to8}` | `62 F5 FD 58 6C 00` | `66`、`6C` |
| `vcvttps2dqs xmm0, xmm1` | `62 F5 7C 08 6D C1` | `W0` |
| `vcvttps2dqs zmm0, zmm1, {sae}` | `62 F5 7C 18 6D C1` | `b=1` |
| `vcvttps2dqs zmm0, [rax]{1to16}` | `62 F5 7C 58 6D 00` | `BC16` |
| `vcvttps2qqs xmm0, xmm1` | `62 F5 7D 08 6D C1` | `66`、源半宽 |
| `vcvttps2qqs zmm0, ymm1` | `62 F5 7D 48 6D C1` | `L2`、源半宽 |
| `vcvttps2qqs zmm0, [rax]{1to8}` | `62 F5 7D 58 6D 00` | `BC8` |
| `vcvttps2udqs ymm0, ymm1` | `62 F5 7C 28 6C C1` | `6C` |
| `vcvttps2uqqs zmm0, ymm1` | `62 F5 7D 48 6C C1` | `66`、`6C` |
| `vcvttsd2sis eax, xmm1` | `62 F5 7F 08 6D C1` | `F2`、`W0`、`LIG` |
| `vcvttsd2sis rax, xmm1, {sae}` | `62 F5 FF 18 6D C1` | `W1`、`b=1` |
| `vcvttsd2usis eax, xmm1` | `62 F5 7F 08 6C C1` | `6C` |
| `vcvttss2sis eax, xmm1` | `62 F5 7E 08 6D C1` | `F3` |
| `vcvttss2usis rax, [rax]` | `62 F5 FE 08 6C 00` | `W1`、`6C` |
| `vcvtps2udq xmm0, xmm1` | `62 F1 7C 08 79 C1` | `NP`、`0F:79` |
| `vcvtps2udq zmm0, zmm1, {rn-sae}` | `62 F1 7C 18 79 C1` | `b=1`、舍入码 |
| `vcvtps2udq zmm0, [rax]{1to16}` | `62 F1 7C 58 79 00` | `BC16` |
| `vcvttps2udq zmm0, zmm1, {sae}` | `62 F1 7C 18 78 C1` | `b=1` |
| `vcvttps2udq xmm0, [rax]{1to4}` | `62 F1 7C 18 78 00` | `BC4` |

`iced-x86` 1.22 实测：AVX10.2 的 MAP5 12 个助记符返回 `INVALID`（与 ADR-0133/0134 的已知边界同口径），`vcvtps2udq`/`vcvttps2udq` 可正常解码。因此本批判据为 **NASM 3.02 逐字节 + NASM 源码约束**；两条 AVX-512F 形式另加 iced-x86 解码复核。

## 3. 决策（D1–D5）

**D1 — 纯数据补码。** 只追加 44 行 `insns.dat` 与 14 条 `xref_access.dat`，重新生成 `src/lang_insn_tables.h`；不改编码器、反汇编器、能力键、CPU 预设、类型词、`BC` 标记或诊断码。反汇编因唯一数据源自动获得解码。同助记符的多行必须相邻。

**D2 — 前缀与 opcode 按 NASM 源码逐条取，不按“转换族直觉”推。** `6D` 是截断有符号目的、`6C` 是截断无符号目的；`np` 用于 dword 目的（`dqs`/`udqs`）、`66` 用于 qword 目的（`qqs`/`uqqs`）；pd 行 `W1`、ps 行 `W0`；标量 `sd` 用 `F2`、`ss` 用 `F3`。两条 AVX-512F 无符号转换在 `0F` map（`79`/`78`），不要误写成 MAP5。

**D3 — 收窄/加宽形式显式 `L0/L1/L2`，同宽形式复用 `TFV`。** 收窄的 pd 行目的宽度是源的一半（512 源 → `ymm` 目的），加宽的 ps→qq 行源是目的的一半；`form_ll()` 按目的宽度派生会得到错误 LL，必须逐行写 `L0/L1/L2`。同宽（`pd2qqs`、`pd2uqqs`、`ps2dqs`、`ps2udqs`）与两条 AVX-512F 行用 `TFV`，LL 由目的宽度派生。

**D4 — 广播数量用 `BC<N>` 作为匹配条件，元组按内存一侧元素宽度取。** 收窄 pd 行三档 `BC2/4/8`（`m64bcst`、`T8`）；加宽 ps→qq 行三档 `BC2/4/8`（`m32bcst`、`T4`）；同宽 `TFV` 行的广播数量由生成器派生校验（`N × 元素 == 16<<LL`）。广播与 SAE 共用 `EVEX.b`，广播行一律不标 `SAE`。

**D5 — `{sae}`/`{er}` 只登记在 SDM 标注的 512 行上。** 收窄/同宽 512 行标 `.SAE`，两条 AVX-512F 的 512 行分别标 `.ER`（`vcvtps2udq`）与 `.SAE`（`vcvttps2udq`）；标量行按 `LIG.NM.SAE`。非 512 宽度由既有 `AS224` 规则拒收，内存源由 `AS225` 拒收，不新增判据。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| 只补 12 个 AVX10.2 助记符，忽略 `vcvtps2udq`/`vcvttps2udq` | 两条 AVX-512F 无符号转换同在本批候选表内，且与既有 `vcvtpd2udq`/`vcvttpd2udq` 不成套；分开做会让审计候选残留 2 条 |
| 把 AVX10.2 的 `vcvtps2ibs`/`vcvttps2ibs` 等 10 个形式并入本批 | 它们是浮点→int8 的饱和转换，形状/语义与本批不同，审计模板也未覆盖，另开批次 |
| 全部同助记符都用 `vzx` + 自动 LL，不写显式 `L` | 收窄（pd→dqs/udqs）与加宽（ps→qq/uqq）形式的目的/源宽度不同，`form_ll()` 按目的派生会编错 LL |
| 给广播行登记 `SAE`/`ER` | `EVEX.b` 与广播互斥，既有两个比较族与转换族的 `AS224`/`AS225` 口径一致拒收 |
| 把两条 AVX-512F 行也挂 `avx10-2` | 它们是 AVX-512F 既有指令，挂新键会让未开 AVX10.2 的 `avx512f` CPU 误拒 |

## 5. 验证方式

- 红阶段先写测试：`test_lang_asm` 逐形式期望字节（覆盖三宽度、收窄/加宽、广播、`{sae}`/`{rn-sae}`、`{k}{z}`）与负例（门控、非 512 装饰符、广播计数错误、内存源加 `{sae}`）；`test_lang_disasm` 14 个 DecCase + 整段往返；`nasm_syntax_matrix` 30+ 条 `same`。
- 绿阶段追加数据行并重生成；`check_insn_tables.py` 全绿。
- 审计重生成并用 `--check` 逐字节复现：两侧成功 1142 → **1156**、候选 136 → **122**、未定 599 不变。
- 两条 AVX-512F 形式补 iced-x86 解码复核；12 条 AVX10.2 形式登记 iced 不可解。
- Debug/Release 各 0 warning / 0 error，CTest 全绿；`check_docs.py` / `doc_version.py --check` / `gen_test_docs.py --check` 全绿。

## 6. 影响与兼容

只追加数据，既有形式字节与行序不变（新行全部落在 `insns.dat` 末尾），不触碰 Golden、`--show-config`、CLI 契约与诊断码。唯一用户可见变化是这 14 个助记符从 `AS121` 变为可汇编；AVX10.2 部分受 `avx10-2` 门控，`vcvtps2udq`/`vcvttps2udq` 受 `avx512f` 门控。
