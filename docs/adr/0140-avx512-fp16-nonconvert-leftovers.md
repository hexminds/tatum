---
title: P20 第二十批：AVX-512 FP16 遗留非转换指令
adr_id: ADR-0140
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# ADR-0140 P20 第二十批：AVX-512 FP16 遗留非转换指令

- **状态**：Accepted（2026-11-30，用户确认「按方案开工」：10 助记符 /
  14 形式，全部复用 `avx512fp16`）
- **日期**：2026-11-30
- **影响范围**：`tools/insns.dat`（14 个形式）、
  `tools/xref_access.dat`（10 条）、`src/lang_insn_tables.h`（重新生成）、
  `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`docs/syntax-v0.1.md`、
  `docs/design-insn-tables.md`、`docs/plan/roadmap.md`、
  `docs/development-status.md`、`docs/development-log.md`、审计报告、
  `.ai/sessions/`
- **相关**：ADR-0115 D5（候选补码须另开 ADR/TC）、ADR-0133（EVEX
  map 5/6）、ADR-0134（AVX512-FP16 FMA）、ADR-0138（明确把本族排除在
  AVX10.2 之外）、ADR-0139（上一批）

## 1. 背景与问题

ADR-0138 §3 明确把 AVX512-FP16 遗留的非转换项排除在 AVX10.2 批次外；
`docs/development-status.md` §「下一步」与审计报告把
`vcomish`、`vrndscaleph` 等列为待办。当前 `insns.dat` 的 52 个
`avx512fp16` 助记符只覆盖算术、转换与 FMA，本族 10 个助记符全部缺失。

本批补 10 个助记符 / 14 个形式，全部挂**既有** `avx512fp16` 能力键：

1. **标量比较（2 / 2）**：`vcomish`、`vucomish`，`EVEX.LIG.NM.SAE.NP.M5`
   的 `2F`/`2E`，`xmm,xmm/m16`，`NM`、无掩码、`{sae}` 可选，元组 `T2`。
2. **归约与缩放（4 / 6）**：`vreduceph`/`vrndscaleph` 各 2 行
   （`vzx,vzx/mvzx` 用 `TFV`，`vzx,m16bcst` 用 `T2`），
   `vreducesh`/`vrndscalesh` 各 1 行（`xmm,xmm/m16,imm8`，`T2`），
   `EVEX.NP.0F3A` 的 `56`/`57`/`08`/`0A`，`imm8`，收 `{k}{z}`。
3. **复数乘法（4 / 6）**：`vfcmulcsh`/`vfmulcsh` 各 1 行
   （`xmm,xmm,xmm/m32`，`T4`），`vfcmulcph`/`vfmulcph` 各 2 行
   （`TFV` 与 `m32bcst` `T4`），`EVEX.MAP6` 的 `D7`/`D6`，
   共轭版 `F2`、非共轭版 `F3`，收 `{k}{z}`。

审计候选可消掉 5 条：`vcomish`、`vfcmulcsh`、`vfmulcph`、`vfmulcsh`、
`vrndscaleph`（审计以 `--syntax nasm` 汇编，两操作数简写会由既有
NASM 省略操作数路径补齐）。`vucomish`/`vreduceph` 在固定模板下属
「两侧均失败」的未定项，补码后仍未定，不据此判缺陷。

**不做**：`vgetexpph`/`vgetmantph`/`vfpclassph`/`vcmpsh`/`vcmpph`/
`vscalefph`、复数 FMA（`vfcmaddcsh` 等）、AMX、KeyLocker、`movrs`；
这些属另外的族或需另开 ADR，避免混批模糊门控基线。

## 2. 上游依据与实测字节

SDM/Felix Cloutier 的 opcode 行：

- `VCOMISH`/`VUCOMISH`：`EVEX.LLIG.NP.MAP5.W0 2F/2E /r`，
  `xmm1, xmm2/m16 {sae}`，Tuple=Scalar，无写掩码。
- `VREDUCEPH`/`VREDUCESH`：`EVEX.NP.0F3A.W0 56/57 /r ib`，
  512 位列 `{sae}`；`VRNDSCALEPH`/`VRNDSCALESH`：`08/0A /r ib`。
- `VFCMULCPH`/`VFMULCPH`：`EVEX.F2/F3.MAP6.W0 D6 /r`，
  `m32bcst` 广播，512 位列 `{er}`；标量版 `D7 /r`，`m32` 源。

NASM 3.02 实测（`bits 64`，`-f bin`；本批所有对照的唯一字节源）：

| 源码 | 字节 | 关键字段 |
| --- | --- | --- |
| `vcomish xmm0, xmm1` | `62 F5 7C 08 2F C1` | `LIG.NM.NP.M5`，`b=0` |
| `vcomish xmm0, xmm1, {sae}` | `62 F5 7C 18 2F C1` | `b=1` |
| `vcomish xmm0, word [rax]` | `62 F5 7C 08 2F 00` | `T2` |
| `vucomish xmm0, xmm1` | `62 F5 7C 08 2E C1` | 同上，`2E` |
| `vreduceph zmm0, zmm1, 1` | `62 F3 7C 48 56 C1 01` | `NDS.NP.0F3A`，`TFV` |
| `vreduceph ymm0, ymm1, 1` | `62 F3 7C 28 56 C1 01` | `L=256` |
| `vreduceph xmm0, xmm1, 1` | `62 F3 7C 08 56 C1 01` | `L=128` |
| `vreduceph zmm1 {k1} {z}, zmm2, 1` | `62 F3 7C C9 56 CA 01` | `z=1` |
| `vreducesh xmm0, xmm1, 1` | `62 F3 7C 08 57 C1 01` | `57` |
| `vrndscaleph zmm0, zmm1, 1` | `62 F3 7C 48 08 C1 01` | `08` |
| `vrndscalesh xmm0, xmm1, 1` | `62 F3 7C 08 0A C1 01` | `0A` |
| `vfcmulcsh xmm0, xmm1, xmm2` | `62 F6 77 08 D7 C2` | `NDS.F2.MAP6` |
| `vfcmulcsh xmm0, xmm1` | `62 F6 7F 08 D7 C1` | 两操作数简写，`vvvv=dest` |
| `vfmulcsh xmm0, xmm1, xmm2` | `62 F6 76 08 D7 C2` | `NDS.F3.MAP6` |
| `vfcmulcph zmm0, zmm1, zmm2` | `62 F6 77 48 D6 C2` | `D6` |
| `vfmulcph zmm0, zmm1, zmm2` | `62 F6 76 48 D6 C2` | `F3` |
| `vfmulcph zmm1 {k1}, zmm2, [rax]` | `62 F6 6E 49 D6 08` | `m32bcst`，`T4` |

两操作数简写的字节与三操作数 `dest, dest, src` 完全相同（`vvvv` 是
反码字段，`62 F6 7F` 的 `vvvv=0000`），所以**不需要**为简写新增数据行；
既有 ADR-0074 D3 的 NASM 省略操作数路径自然覆盖。

## 3. 决策（D1–D5）

**D1 — 纯数据补码，复用 `avx512fp16`。** 只追加 14 行 `insns.dat` 与
10 条 `xref_access.dat`，重新生成 `src/lang_insn_tables.h`；不改编码
器、反汇编器、能力键、CPU 预设、类型词、`BC` 标记或诊断码。反汇编
因唯一数据源自动获得解码。同助记符的 2 行必须相邻（生成器硬约束）。

**D2 — 比较族用 `NM.SAE`，不用掩码。** SDM 明确无写掩码；NASM 对
`vcomish xmm0{k1}, xmm1, xmm2` 也报 `invalid combination`。`{sae}`
是唯一的 EVEX.b 用途，因此 `xmm,xmm/m16` 一行即可覆盖有无 `sae`。

**D3 — 归约/缩放不收 `{sae}`/`{er}`。** SDM 只在 512 行列 `{sae}`，
但 NASM 3.02 对所有位置（源后、立即数后）都拒绝；与既有
`vreduceps`/`vrndscaleps` 的表格口径一致——不登记不可逐字节核验的
装饰符。SDM 的 `{sae}` 支持登记为「已知未覆盖」，不按缺陷修。

**D4 — 复数乘法的广播单位是 32 位。** 一对 FP16 占 32 位，
`m32bcst` 用 `T4`；标量 `m32` 源同样用 `T4`。512 位的 `{er}` 与
D3 同理暂不登记（NASM 报 `unsupported mode decorator`）。#UD
约束（目的与任一源同寄存器）不在本批校验，属运行时语义，数据表
无法表达，登记为未覆盖。

**D5 — 判据层级。** 字节以 NASM 3.02 为准，字段与元组以 SDM
为准（取证层级 ADR-0054）；`iced-x86` 1.22 对 AVX512-FP16 的这批
指令不可解，不作为判据（沿用 ADR-0134/0138 先例）。矩阵只用零位移
或 SDM 明确可验证的位移，不登记未证实的非零 `T2` disp8。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| 挂 `avx10-2` 或新建 FP16 能力键 | 本族是 AVX512-FP16，ADR-0138 已明确排除；新键会让既有 `sapphirerapids` 预设失真 |
| 按 NASM 的短形式给复数乘法单独加 2 操作数数据行 | 会产生与三操作数行重复的匹配路径；现有 ADR-0074 D3 已能逐字节复现同一编码 |
| 跟随 SDM 补 `{sae}`/`{er}` 装饰符 | NASM 3.02 无对应语法，无法给出逐字节判据；等真实场景再开 ADR |
| 把 `vgetexpph` 等其余 FP16 遗留一并塞进本批 | 门控、元组与广播规则各不相同，混批会让红/绿阶段失败数无法归因 |
| 改编码器支持复数乘法的 #UD 检查 | 属于运行时语义，数据表与现有编码路径无法表达，超出本批「纯数据」范围 |

## 5. 验证方式

- 红阶段先写测试：`test_lang_asm` 逐形式期望字节 + `{sae}`/`{k}{z}`/
  广播正反例；`test_lang_disasm` 10 个 DecCase + 整段往返；
  `nasm_syntax_matrix` 约 10 条 `same`（含两操作数简写）。
- 绿阶段追加数据行并重生成；`check_insn_tables.py` 全绿。
- 审计重生成并用 `--check` 逐字节复现：两侧成功 1104→**1109**、
  候选 174→**169**、未定 599 不变（实际数字以实测为准）。
- Debug/Release `--clean-first` 各 0 warning / 0 error，CTest 各
  284/284；`check_docs.py` / `doc_version.py --check` /
  `gen_test_docs.py --check` 全绿。

## 6. 影响与兼容

只追加数据，既有形式字节与行序不变（新行全部落在 `insns.dat`
末尾），不触碰 Golden、`--show-config`、CLI 契约与诊断码。唯一
用户可见变化是这 10 个助记符从 `AS121` 变为可汇编；受
`avx512fp16` 能力键门控，未开该能力的 CPU 仍报能力不足。
