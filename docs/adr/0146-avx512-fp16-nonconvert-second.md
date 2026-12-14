---
title: P20 Batch 25: AVX-512 FP16 leftover non-conversion instructions (second batch)
adr_id: ADR-0146
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0146 P20 Batch 25: AVX-512 FP16 leftover non-conversion instructions (second batch)

- **Status**: Accepted (2026-12-01, user confirmed "start work per the plan": 11 mnemonics / 20 forms, all under the existing `avx512fp16` key)
- **Date**: 2026-12-01
- **Scope**: `tools/insns.dat` (20 forms), `tools/xref_access.dat` (10 entries), `src/lang_insn_tables.h` (regenerated), `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`, audit report, `.ai/sessions/`
- **Related**: ADR-0115 D5 (each candidate gap-fill needs its own ADR/TC), ADR-0133 (EVEX map 5/6 foundation), ADR-0134 (AVX512-FP16 FMA), ADR-0140 (first batch of this family, which explicitly excluded these items), ADR-0145 (previous batch)

## 1. Background and problem

When ADR-0140 §1 filled the AVX-512 FP16 compare/reduce/complex-multiply forms, it explicitly listed `vgetexp*`/`vscalef*`/`vfpclass*` and others as "not doing, open a separate ADR". The `avx512fp16` section of `insns.dat` now covers arithmetic, conversion, FMA and the first non-conversion batch, but all eleven mnemonics of this batch are missing and report `AS121` under `bits 64`:

```
vgetexpph xmm0, xmm1      → AS121
vgetexpsh xmm0, xmm1, xmm2 → AS121
...
vmovsh xmm0, word [rax]    → AS121
```

This batch adds **11 mnemonics / 20 forms**, all under the **existing** `avx512fp16` capability key, with no new capability key, CPU preset, type word, `BC` marker or diagnostic code.

| # | Mnemonic | Forms | Encoding |
| --- | --- | ---: | --- |
| 1 | `vgetexpph` | 2 | `EVEX.SAE.66.M6:42/r.TFV` + `m16bcst` `T2` |
| 2 | `vgetexpsh` | 1 | `EVEX.NDS.LIG.SAE.66.M6:43/r.T2` (three operands) |
| 3 | `vscalefph` | 2 | `EVEX.NDS.ER.66.M6:2C/r.TFV` + `m16bcst` `T2` |
| 4 | `vscalefsh` | 1 | `EVEX.NDS.LIG.ER.66.M6:2D/r.T2` |
| 5 | `vrcpph` | 2 | `EVEX.66.M6:4C/r.TFV` + `m16bcst` `T2` |
| 6 | `vrcpsh` | 1 | `EVEX.LIG.66.M6:4D/r.T2` |
| 7 | `vrsqrtph` | 2 | `EVEX.66.M6:4E/r.TFV` + `m16bcst` `T2` |
| 8 | `vrsqrtsh` | 1 | `EVEX.LIG.66.M6:4F/r.T2` |
| 9 | `vfpclassph` | 4 | `EVEX.NP.0F3A:66/r+ib.TFV` + 3 `L0/L1/L2` `BC8/16/32` broadcast `T2` rows |
| 10 | `vfpclasssh` | 1 | `EVEX.LIG.NP.0F3A:67/r+ib.T2` |
| 11 | `vmovsh` | 3 | `EVEX.NDS.LIG.F3.M5:10/r.T2`, `EVEX.LIG.F3.M5:10/r.T2`, `EVEX.LIG.F3.M5:11/s.T2` |

## 2. Upstream basis and measured bytes

Opcode lines from SDM (Felix Cloutier 2023-12 snapshot):

- `VGETEXPPH`: `EVEX.128/256/512.66.MAP6.W0 42 /r`, `xmm1{k1}{z}, xmm2/m128/m16bcst`, with `{sae}` in the 512-bit row; Tuple=Full.
- `VGETEXPSH`: `EVEX.LLIG.66.MAP6.W0 43 /r`, `xmm1{k1}{z}, xmm2, xmm3/m16 {sae}`, Operand 2 of Op/En A is `EVEX.vvvv (r)` — **three operands**; Tuple=Scalar.
- `VSCALEFPH`: `EVEX.128/256/512.66.MAP6.W0 2C /r`, `xmm1{k1}{z}, xmm2, xmm3/m128/m16bcst`, with `{er}` in the 512-bit row; `VSCALEFSH`: `2D /r`, scalar with `{er}`.
- `VRCPPH`/`VRSQRTPH`: `EVEX.128/256/512.66.MAP6.W0 4C/4E /r`, `m16bcst` broadcast; **no `{sae}`/`{er}` in SDM**; scalar `4D/4F /r` likewise.
- `VFPCLASSPH`: `EVEX.128/256/512.NP.0F3A.W0 66 /r ib`, `k1{k2}, xmm1/m128/m16bcst, imm8`; `VFPCLASSSH`: `67 /r ib`, `k1{k2}, xmm1/m16, imm8`, Tuple=Scalar.
- `VMOVSH`: `EVEX.LLIG.F3.MAP5.W0 10 /r` (load / three-operand register), `11 /r` (store), `m16`, Tuple=Scalar; the three-operand register form is isomorphic to `vmovss` (`xmm1{k1}{z}, xmm2, xmm3`).

Measured with NASM 3.02 (`bits 64`, `-f bin`; the sole byte source for all comparisons in this batch):

| Source | Bytes | Key fields |
| --- | --- | --- |
| `vgetexpph xmm0, xmm1` | `62 F6 7D 08 42 C1` | `M6`, `L=0` |
| `vgetexpph ymm0, ymm1` | `62 F6 7D 28 42 C1` | `L=1` |
| `vgetexpph zmm0, zmm1` | `62 F6 7D 48 42 C1` | `L=2` |
| `vgetexpph zmm0, zmm1, {sae}` | `62 F6 7D 18 42 C1` | `b=1` |
| `vgetexpph zmm1{k3}{z}, zmm2` | `62 F6 7D CB 42 CA` | `aaa=3`, `z=1` |
| `vgetexpph zmm0, word [rax]{1to32}` | `62 F6 7D 58 42 00` | `b=1`, `T2` |
| `vgetexpsh xmm0, xmm1, xmm2` | `62 F6 75 08 43 C2` | `NDS`, `vvvv=1` |
| `vgetexpsh xmm0, xmm1, xmm2, {sae}` | `62 F6 75 18 43 C2` | `b=1` |
| `vgetexpsh xmm0, xmm1, word [rax]` | `62 F6 75 08 43 00` | `T2` |
| `vgetexpsh xmm1{k1}{z}, xmm2, xmm3` | `62 F6 6D 89 43 CB` | `aaa=1`, `z=1` |
| `vscalefph xmm0, xmm1, xmm2` | `62 F6 75 08 2C C2` | `NDS`, `pp=66` |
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
| `vfpclassph k1, zmm0, 1` | `62 F3 7C 48 66 C8 01` | `NP`, `0F3A` |
| `vfpclassph k1{k2}, zmm0, 1` | `62 F3 7C 4A 66 C8 01` | `aaa=2` |
| `vfpclassph k1, word [rax]{1to32}, 1` | `62 F3 7C 58 66 08 01` | `BC32` |
| `vfpclassph k1, word [rax]{1to16}, 1` | `62 F3 7C 38 66 08 01` | `BC16` |
| `vfpclassph k1, word [rax]{1to8}, 1` | `62 F3 7C 18 66 08 01` | `BC8` |
| `vfpclasssh k1, xmm0, 1` | `62 F3 7C 08 67 C8 01` | `67` |
| `vfpclasssh k1, word [rax], 1` | `62 F3 7C 08 67 08 01` | `T2` |
| `vmovsh xmm0, xmm1, xmm2` | `62 F5 76 08 10 C2` | `NDS.F3.M5` |
| `vmovsh xmm1{k1}{z}, xmm2, xmm3` | `62 F5 6E 89 10 CB` | `aaa=1`, `z=1` |
| `vmovsh xmm0, word [rax]` | `62 F5 7E 08 10 00` | load |
| `vmovsh xmm1{k1}{z}, word [rax]` | `62 F5 7E 89 10 08` | load + mask |
| `vmovsh word [rax], xmm0` | `62 F5 7E 08 11 00` | store |
| `vmovsh word [rax]{k1}, xmm1` | `62 F5 7E 09 11 08` | store + mask |

`iced-x86` 1.22 cannot decode this group of AVX512-FP16 instructions (following the precedent of ADR-0134/0138/0140); the criteria for this batch are NASM 3.02 bytes plus SDM field/tuple rules.

## 3. Decisions (D1–D6)

**D1 — Pure data gap-fill, reuse `avx512fp16`.** Append only 20 rows to `insns.dat` and 10 entries to `xref_access.dat`, then regenerate `src/lang_insn_tables.h`; no change to the encoder, disassembler, capability keys, CPU presets, type words, `BC` markers or diagnostic codes. Disassembly gains decoding automatically from the single data source. Multiple rows of one mnemonic must stay adjacent (generator constraint).

**D2 — The map is 6, not 5.** `P0 = F6` for `vgetexp*`/`vscalef*`/`vrcp*`/`vrsqrt*`; under this repository's byte model ("the low three bits are the map") that is **M6**, unlike the arithmetic family's `vaddph` (`F5` = M5). Tuples are `T2` for 16-bit elements and `TFV` for packed forms.

**D3 — Register only SAE/ER that can be verified byte-for-byte and is supported by SDM.** `vgetexpph`/`vgetexpsh` accept `{sae}` (measured with NASM, 512-bit/scalar), and `vscalefph`/`vscalefsh` accept `{rn,rd,ru,rz}-sae` (`ER`); the encoder's existing `AS224` rule rejects decorators outside 512-bit/scalar forms, consistent with NASM. The SDM rows for `vrcpph`/`vrcpsh`/`vrsqrtph`/`vrsqrtsh` have **no** `{sae}`; although NASM 3.02 accepts `vrcpsh xmm0, xmm1, {sae}` (`62 F6 7D 18 4D C1`), it is not registered here — "an EVEX prefix does not imply a usable decorator", so SDM narrows the scope.

**D4 — `vgetexpsh` is registered as a three-operand NDS form per SDM, and the existing two-operand convention of `vgetexpss/sd` is unchanged.** SDM's `VGETEXPSH` is `xmm1, xmm2, xmm3/m16` (vvvv=src1), and NASM 3.02 likewise accepts only three operands; this batch registers per SDM/NASM so bytes can be diffed with NASM. The current sentence in `syntax-v0.1.md` saying "`vgetexp*` scalar forms are two-operand with vvvv reserved" holds only for the already-registered `vgetexpss/sd`; a qualification is added there and recorded as an **already registered deviation** (noted in `comparison/nasm-gap-analysis` §7), to be evaluated separately rather than changing old bytes in this batch.

**D5 — `vfpclassph` uses NP, not 66.** FP16's `VFPCLASSPH` is `EVEX.NP.0F3A.W0 66`, unlike `vfpclassps`'s `66`; `vfpclasssh` is `NP.0F3A:67` (also unlike `vfpclassss/sd`'s `66`). With a `k` destination the width cannot be inferred, so broadcast rows must write `L0/L1/L2` and `BC8/BC16/BC32` explicitly, with tuple `T2` (following the existing `vfpclassbf16` convention).

**D6 — Three data rows for `vmovsh`; the two-operand register shorthand is not separate.** `NDS.F3.M5:10/r` (three-operand register), `LIG.F3.M5:10/r` (load), `LIG.F3.M5:11/s` (store), tuple `T2`, accepting `{k}{z}`. NASM's two-operand shorthand `vmovsh xmm0, xmm1` is rejected in this repository under the same convention as `vmovss` (existing behaviour, not a defect of this batch) and is not registered in the matrix. SDM's `11 /r` three-operand alias (Op/En D) likewise has no separate data row, as with `vmovss`.

## 4. Rejected alternatives

| Alternative | Why rejected |
| --- | --- |
| Attach to `avx10-2` or create a new FP16 capability key | This family is AVX512-FP16 and ADR-0138/0140 explicitly exclude it; a new key would distort existing model presets |
| Register `{sae}` for `vrcpsh`/`vrsqrtsh` following NASM | SDM has no such decorator and NASM's acceptance is its own extension; registering it would create non-portable encodings |
| Keep `vgetexpsh` two-operand with vvvv reserved, as for `vgetexpss/sd` | SDM and NASM both use three-operand NDS; adding another encoding with vvvv=1111 would enlarge the existing deviation |
| Fold `vgetmantph/sh`, `vcmpph/sh`, `vminmaxph/sh` into this batch | Gating, operands and tuple rules differ per family; a mixed batch makes red/green failure counts unattributable, so use another batch |
| Add type words beyond `m16` or new `BC` markers | Existing `m16`/`m16bcst`/`BC8..32` already cover these cases, so no structural extension is needed |

## 5. Verification

- Red stage first: `test_lang_asm` expected bytes per form plus positive/negative cases for `{sae}`/`{er}`/ `{k}{z}`/broadcast and rejection of two-operand `vgetexpsh`; `test_lang_disasm` eleven DecCases plus a full round trip; 21 `same` entries in `nasm_syntax_matrix` (broadcast uses only zero displacement; the two-operand memory load of `vmovsh` is limited by the existing two-operand shorthand rule in the NASM syntax front end, the same convention as `vmovss`, so it is not in the matrix).
- Green stage: append data rows and regenerate; `check_insn_tables.py` all green.
- Regenerate the audit and reproduce byte-for-byte with `--check`: none of the eleven mnemonics is in the candidate table, and the measured successes on both sides 1142 / candidates 136 / undecided 599 are **all unchanged** (the templates do not cover these forms), which is recorded in the report and `development-status.md`.
- Debug/Release: 0 warnings / 0 errors each, CTest 284/284 each; `check_docs.py` / `doc_version.py --check` / `gen_test_docs.py --check` all green.

## 6. Impact and compatibility

Data-only additions; existing form bytes and row order are unchanged (all new rows go at the end of `insns.dat`), and Golden files, `--show-config`, the CLI contract and diagnostic codes are untouched. The only user-visible change is that these eleven mnemonics go from `AS121` to assemblable; they remain gated by `avx512fp16`, so CPUs without the capability still report an insufficient-capability error.
