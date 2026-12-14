---
title: P20 Batch 26: AVX-512 FP16 final gap-fill (getmant / compare)
adr_id: ADR-0147
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0147 P20 Batch 26: AVX-512 FP16 final gap-fill (getmant / compare)

- **Status**: Accepted (2026-12-01, user confirmed "start work per the plan")
- **Date**: 2026-12-01
- **Scope**: `tools/insns.dat` (6 forms), `tools/xref_access.dat` (4 entries), `src/lang_insn_tables.h` (regenerated), `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/syntax-v0.1.md`, `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`, audit report, `.ai/sessions/`
- **Related**: ADR-0115 D5 (each candidate gap-fill needs its own ADR/TC), ADR-0133 (EVEX map 5/6 foundation), ADR-0140 (first FP16 compare batch), ADR-0146 (previous batch, explicitly excluded this family)

## 1. Background and problem

Both ADR-0140 and ADR-0146 excluded `vgetmantph/sh` and `vcmpph/sh` from their batches. The audit report lists `vcmpph`/`vcmpsh` as "undecided" (templates do not cover them), and `vgetmantph/sh` is absent from the candidate table. Under the current `bits 64`, all four report `AS121`:

```
vgetmantph xmm0, xmm1, 0        → AS121
vgetmantsh xmm0, xmm1, xmm2, 0  → AS121
vcmpph k1, xmm2, xmm3, 0        → AS121
vcmpsh k1, xmm2, xmm3, 0        → AS121
```

This batch adds **4 mnemonics / 6 forms**, all under the **existing** `avx512fp16` capability key, with no new capability key, CPU preset, type word, `BC` marker or diagnostic code, and no change to the encoder and disassembler cores.

| # | Mnemonic | Forms | Encoding |
| --- | --- | ---: | --- |
| 1 | `vgetmantph` | 2 | `EVEX.SAE.NP.0F3A:26/r+ib.TFV` + `m16bcst` `T2` |
| 2 | `vgetmantsh` | 1 | `EVEX.NDS.LIG.SAE.NP.0F3A:27/r+ib.T2` (three operands) |
| 3 | `vcmpph` | 2 | `EVEX.NDS.SAE.NP.0F3A:C2/r+ib.TFV` + `m16bcst` `T2` |
| 4 | `vcmpsh` | 1 | `EVEX.NDS.LIG.SAE.F3.0F3A:C2/r+ib.T2` |

## 2. Upstream basis and measured bytes

Opcode lines from SDM (Felix Cloutier 2023-12 snapshot):

- `VGETMANTPH`: `EVEX.128/256/512.NP.0F3A.W0 26 /r ib`, `xmm1{k1}{z}, xmm2/m128/m16bcst, imm8`; `{sae}` in the 512-bit row; Tuple=Full.
- `VGETMANTSH`: `EVEX.LLIG.NP.0F3A.W0 27 /r ib`, `xmm1{k1}{z}, xmm2, xmm3/m16 {sae}, imm8`; Operand 2 of Op/En A is `EVEX.vvvv (r)` — **three operands**; Tuple=Scalar.
- `VCMPPH`: `EVEX.128/256/512.NP.0F3A.W0 C2 /r ib`, `k1{k2}, xmm2, xmm3/m128/m16bcst, imm8`; `{sae}` in the 512-bit row; Tuple=Full.
- `VCMPSH`: `EVEX.LLIG.F3.0F3A.W0 C2 /r ib`, `k1{k2}, xmm2, xmm3/m16 {sae}, imm8`; Tuple=Scalar.

Measured with NASM 3.02 (`bits 64`, `-f bin`; the sole byte source for all comparisons in this batch):

| Source | Bytes | Key fields |
| --- | --- | --- |
| `vgetmantph xmm0, xmm1, 0` | `62 F3 7C 08 26 C1 00` | `NP.0F3A:26`, `L=0` |
| `vgetmantph ymm2, ymm3, 3` | `62 F3 7C 28 26 D3 03` | `L=1` |
| `vgetmantph zmm4, zmm5, 5` | `62 F3 7C 48 26 E5 05` | `L=2` |
| `vgetmantph zmm0, zmm1, {sae}, 5` | `62 F3 7C 18 26 C1 05` | `b=1` |
| `vgetmantph ymm1{k3}{z}, ymm2, 1` | `62 F3 7C AB 26 CA 01` | `aaa=3`, `z=1` |
| `vgetmantph zmm0, word [rax]{1to32}, 2` | `62 F3 7C 58 26 00 02` | `b=1`, `T2` |
| `vgetmantsh xmm0, xmm1, xmm2, 0` | `62 F3 74 08 27 C2 00` | `NDS`, `vvvv=1` |
| `vgetmantsh xmm0, xmm1, xmm2, {sae}, 0` | `62 F3 74 18 27 C2 00` | `b=1` |
| `vgetmantsh xmm0, xmm1, word [rax], 3` | `62 F3 74 08 27 00 03` | `T2` |
| `vgetmantsh xmm3{k2}, xmm4, word [rax], 3` | `62 F3 5C 0A 27 18 03` | `aaa=2` |
| `vcmpph k1, xmm2, xmm3, 0` | `62 F3 6C 08 C2 CB 00` | `NP.0F3A:C2` |
| `vcmpph k2, ymm3, ymm4, 1` | `62 F3 64 28 C2 D4 01` | `L=1`, `NDS` |
| `vcmpph k3, zmm4, zmm5, 2` | `62 F3 5C 48 C2 DD 02` | `L=2` |
| `vcmpph k3, zmm4, zmm5, {sae}, 2` | `62 F3 5C 18 C2 DD 02` | `b=1` |
| `vcmpph k4, zmm6, word [rax]{1to32}, 3` | `62 F3 4C 58 C2 20 03` | `b=1`, `T2` |
| `vcmpph k2, ymm3, word [rax]{1to16}, 1` | `62 F3 64 38 C2 10 01` | `L=1`, `T2` |
| `vcmpph k1{k2}, xmm2, xmm3, 4` | `62 F3 6C 0A C2 CB 04` | `aaa=2` |
| `vcmpsh k1, xmm2, xmm3, 0` | `62 F3 6E 08 C2 CB 00` | `F3.0F3A:C2` |
| `vcmpsh k1, xmm2, xmm3, {sae}, 5` | `62 F3 6E 18 C2 CB 05` | `b=1` |
| `vcmpsh k1, xmm2, word [rax], 0` | `62 F3 6E 08 C2 08 00` | `T2` |
| `vcmpsh k1{k2}, xmm2, word [rax], 5` | `62 F3 6E 0A C2 08 05` | `aaa=2` |

`iced-x86` 1.22 cannot decode AVX512-FP16 (following the precedent of ADR-0134/0138/0140/0146); the criteria for this batch are NASM 3.02 bytes plus SDM field/tuple rules.

## 3. Decisions (D1–D5)

**D1 — Pure data gap-fill, reuse `avx512fp16`.** Append only 6 rows to `insns.dat` and 4 entries to `xref_access.dat`, then regenerate `src/lang_insn_tables.h`; no change to the encoder, disassembler, capability keys, CPU presets, type words, `BC` markers or diagnostic codes. Disassembly gains decoding automatically from the single data source. Multiple rows of one mnemonic must stay adjacent.

**D2 — Prefix and map are taken case by case from SDM/NASM measurements, not from family intuition.** `vgetmantph`/`vgetmantsh`/`vcmpph` are `NP.0F3A` (`P0 = F3`, `pp = 00`), and only `vcmpsh` is `F3.0F3A` (`pp = 10`). Do not confuse them with the previous batch's `vgetexpph` (`66.M6`) or `vfpclassph` (`NP.0F3A`).

**D3 — Register `vgetmantsh` as a three-operand NDS form per SDM.** `xmm1, xmm2, xmm3/m16 {sae}, imm8` (vvvv=src1), unlike the two-operand convention of `vgetmantss/sd`; the two old rows are untouched, and only the new mnemonic is registered per SDM/NASM in this batch.

**D4 — Register SAE only in the forms marked on SDM's 512/scalar rows.** The `SAE` of `vgetmantph` and `vcmpph` sits on the `TFV` row (the encoder's existing `AS224` rule rejects decorators outside 512-bit/scalar forms, consistent with NASM); `vgetmantsh`/`vcmpsh` are `LIG.SAE`. Broadcast rows carry no SAE (memory broadcast and SAE share `EVEX.b`, and the two existing compare families reject that combination under the same convention).

**D5 — `vcmpsh` is `F3`, not `NP`.** Packed `vcmpph` uses `NP` while scalar `vcmpsh` uses `F3`; this is a deliberate SDM distinction, and copying `NP` from `vcmpph` would be caught immediately by the NASM diff.

## 4. Rejected alternatives

| Alternative | Why rejected |
| --- | --- |
| Attach to `avx10-2` or create a new FP16 capability key | This family is AVX512-FP16 and ADR-0138/0140 explicitly exclude it |
| Register `vgetmantph` as `66.M6` (copying `vgetexpph`) | SDM and NASM measurements both give `NP.0F3A:26`; copying a family map would encode wrong bytes |
| Use `NP` for `vcmpsh` as for `vcmpph` | SDM specifies `F3.0F3A` and NASM measures `pp=10` |
| Register SAE on broadcast rows | `EVEX.b` and broadcast are mutually exclusive, and the two existing compare families reject this under `AS224` |
| Fold `vminmaxph/sh` or complex FMA into this batch | Gating and operands differ per family, so a mixed batch cannot be attributed; use another batch |

## 5. Verification

- Red stage first: `test_lang_asm` expected bytes per form plus positive/negative cases for `{sae}`/`{k}{z}`/broadcast and rejection of two-operand `vgetmantsh`; `test_lang_disasm` six DecCases plus a full round trip; 21 `same` entries in `nasm_syntax_matrix`.
- Green stage: append data rows and regenerate; `check_insn_tables.py` all green.
- Regenerate the audit and reproduce byte-for-byte with `--check`: `vcmpph`/`vcmpsh` remain "undecided" (the template fails on both sides with zero operands), with 1142 / 136 / 599 expected to be unchanged.
- Debug/Release: 0 warnings / 0 errors each, CTest 284/284 each; `check_docs.py` / `doc_version.py --check` / `gen_test_docs.py --check` all green.

## 6. Impact and compatibility

Data-only additions; existing form bytes and row order are unchanged (all new rows go at the end of `insns.dat`), and Golden files, `--show-config`, the CLI contract and diagnostic codes are untouched. The only user-visible change is that these four mnemonics go from `AS121` to assemblable; they remain gated by `avx512fp16`, so CPUs without the capability still report an insufficient-capability error.
