---
title: P20 Batch 20: AVX-512 FP16 leftover non-conversion instructions
adr_id: ADR-0140
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0140 P20 Batch 20: AVX-512 FP16 leftover non-conversion instructions

- **Status**: Accepted (2026-11-30, user confirmed "start work per the plan": 10 mnemonics / 14 forms, all under `avx512fp16`)
- **Date**: 2026-11-30
- **Scope**: `tools/insns.dat` (14 forms), `tools/xref_access.dat` (10 entries), `src/lang_insn_tables.h` (regenerated), `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`, audit report, `.ai/sessions/`
- **Related**: ADR-0115 D5 (each candidate gap-fill needs its own ADR/TC), ADR-0133 (EVEX map 5/6), ADR-0134 (AVX512-FP16 FMA), ADR-0138 (explicitly excludes this family from AVX10.2), ADR-0139 (previous batch)

## 1. Background and problem

ADR-0138 §3 explicitly excludes the leftover non-conversion AVX512-FP16 items from the AVX10.2 batch; the "Next steps" section of `docs/development-status.md` and the audit report list `vcomish`, `vrndscaleph` and others as pending. The 52 `avx512fp16` mnemonics currently in `insns.dat` cover only arithmetic, conversion and FMA; all ten mnemonics of this family are missing.

This batch adds 10 mnemonics / 14 forms, all attached to the **existing** `avx512fp16` capability key:

1. **Scalar compare (2 / 2)**: `vcomish`, `vucomish`, `EVEX.LIG.NM.SAE.NP.M5` `2F`/`2E`, `xmm,xmm/m16`, with `NM`, no write mask, optional `{sae}`, tuple `T2`.
2. **Reduce and scale (4 / 6)**: `vreduceph`/`vrndscaleph` with two rows each (`vzx,vzx/mvzx` uses `TFV`, `vzx,m16bcst` uses `T2`), `vreducesh`/`vrndscalesh` with one row each (`xmm,xmm/m16,imm8`, `T2`), `EVEX.NP.0F3A` `56`/`57`/`08`/`0A`, with `imm8`, accepting `{k}{z}`.
3. **Complex multiply (4 / 6)**: `vfcmulcsh`/`vfmulcsh` with one row each (`xmm,xmm,xmm/m32`, `T4`), `vfcmulcph`/`vfmulcph` with two rows each (`TFV` and `m32bcst` `T4`), `EVEX.MAP6` `D7`/`D6`, `F2` for the conjugated version and `F3` for the non-conjugated version, accepting `{k}{z}`.

Five audit candidates can be closed: `vcomish`, `vfcmulcsh`, `vfmulcph`, `vfmulcsh`, `vrndscaleph` (the audit assembles with `--syntax nasm`, and the two-operand shorthand is covered by the existing NASM omitted-operand path). `vucomish`/`vreduceph` are "fail on both sides" undecided items under the fixed template and remain undecided after the fill; no defect is inferred from them.

**Not doing**: `vgetexpph`/`vgetmantph`/`vfpclassph`/`vcmpsh`/`vcmpph`/ `vscalefph`, complex FMA (`vfcmaddcsh` etc.), AMX, KeyLocker and `movrs`; these belong to other families or need their own ADR, so mixing them in would blur the gating baseline.

## 2. Upstream basis and measured bytes

Opcode lines from SDM/Felix Cloutier:

- `VCOMISH`/`VUCOMISH`: `EVEX.LLIG.NP.MAP5.W0 2F/2E /r`, `xmm1, xmm2/m16 {sae}`, Tuple=Scalar, no write mask.
- `VREDUCEPH`/`VREDUCESH`: `EVEX.NP.0F3A.W0 56/57 /r ib`, `{sae}` in the 512-bit row; `VRNDSCALEPH`/`VRNDSCALESH`: `08/0A /r ib`.
- `VFCMULCPH`/`VFMULCPH`: `EVEX.F2/F3.MAP6.W0 D6 /r`, `m32bcst` broadcast, `{er}` in the 512-bit row; scalar version `D7 /r`, `m32` source.

Measured with NASM 3.02 (`bits 64`, `-f bin`; the sole byte source for all comparisons in this batch):

| Source | Bytes | Key fields |
| --- | --- | --- |
| `vcomish xmm0, xmm1` | `62 F5 7C 08 2F C1` | `LIG.NM.NP.M5`, `b=0` |
| `vcomish xmm0, xmm1, {sae}` | `62 F5 7C 18 2F C1` | `b=1` |
| `vcomish xmm0, word [rax]` | `62 F5 7C 08 2F 00` | `T2` |
| `vucomish xmm0, xmm1` | `62 F5 7C 08 2E C1` | same as above, `2E` |
| `vreduceph zmm0, zmm1, 1` | `62 F3 7C 48 56 C1 01` | `NDS.NP.0F3A`, `TFV` |
| `vreduceph ymm0, ymm1, 1` | `62 F3 7C 28 56 C1 01` | `L=256` |
| `vreduceph xmm0, xmm1, 1` | `62 F3 7C 08 56 C1 01` | `L=128` |
| `vreduceph zmm1 {k1} {z}, zmm2, 1` | `62 F3 7C C9 56 CA 01` | `z=1` |
| `vreducesh xmm0, xmm1, 1` | `62 F3 7C 08 57 C1 01` | `57` |
| `vrndscaleph zmm0, zmm1, 1` | `62 F3 7C 48 08 C1 01` | `08` |
| `vrndscalesh xmm0, xmm1, 1` | `62 F3 7C 08 0A C1 01` | `0A` |
| `vfcmulcsh xmm0, xmm1, xmm2` | `62 F6 77 08 D7 C2` | `NDS.F2.MAP6` |
| `vfcmulcsh xmm0, xmm1` | `62 F6 7F 08 D7 C1` | two-operand shorthand, `vvvv=dest` |
| `vfmulcsh xmm0, xmm1, xmm2` | `62 F6 76 08 D7 C2` | `NDS.F3.MAP6` |
| `vfcmulcph zmm0, zmm1, zmm2` | `62 F6 77 48 D6 C2` | `D6` |
| `vfmulcph zmm0, zmm1, zmm2` | `62 F6 76 48 D6 C2` | `F3` |
| `vfmulcph zmm1 {k1}, zmm2, [rax]` | `62 F6 6E 49 D6 08` | `m32bcst`, `T4` |

The bytes of the two-operand shorthand are exactly the same as for the three-operand `dest, dest, src` form (`vvvv` is the inverted field, `vvvv=0000` in `62 F6 7F`), so **no** separate data row is needed for the shorthand; the existing NASM omitted-operand path of ADR-0074 D3 already covers it.

## 3. Decisions (D1–D5)

**D1 — Pure data gap-fill, reuse `avx512fp16`.** Append 14 rows to `insns.dat` and 10 entries to `xref_access.dat`, then regenerate `src/lang_insn_tables.h`; no change to the encoder, disassembler, capability keys, CPU presets, type words, `BC` markers or diagnostic codes. Disassembly gains decoding automatically from the single data source. The two rows for a given mnemonic must stay adjacent (generator constraint).

**D2 — The compare family uses `NM.SAE`, not a mask.** SDM states there is no write mask, and NASM also rejects `vcomish xmm0{k1}, xmm1, xmm2` with `invalid combination`. `{sae}` is the only use of EVEX.b, so a single `xmm,xmm/m16` row covers both the presence and absence of `sae`.

**D3 — Reduce/scale does not accept `{sae}`/`{er}`.** SDM lists `{sae}` only in the 512-bit row, but NASM 3.02 rejects it in every position (after the source, after the immediate); this matches the table convention already used for `vreduceps`/`vrndscaleps` — decorators that cannot be verified byte-for-byte are not registered. SDM's `{sae}` support is recorded as a known gap, not fixed as a defect.

**D4 — The broadcast unit of complex multiply is 32 bits.** A pair of FP16 values occupies 32 bits, so `m32bcst` uses `T4`; the scalar `m32` source also uses `T4`. The 512-bit `{er}` is deferred for the same reason as D3 (NASM reports `unsupported mode decorator`). The #UD constraint (destination equal to either source) is outside this batch's checks: it is runtime semantics that the data table cannot express, and is recorded as uncovered.

**D5 — Evidence hierarchy.** Bytes follow NASM 3.02; fields and tuples follow SDM (evidence hierarchy ADR-0054); `iced-x86` 1.22 cannot decode this group of AVX512-FP16 instructions and is not a criterion (following the precedent of ADR-0134/0138). The matrix uses only zero displacements or displacements explicitly verifiable from SDM; unverified non-zero `T2` disp8 values are not registered.

## 4. Rejected alternatives

| Alternative | Why rejected |
| --- | --- |
| Attach to `avx10-2` or create a new FP16 capability key | This family is AVX512-FP16 and ADR-0138 explicitly excludes it; a new key would distort the existing `sapphirerapids` preset |
| Add separate two-operand data rows for complex multiply following NASM's short form | Would create matching paths duplicating the three-operand rows; ADR-0074 D3 already reproduces the same bytes exactly |
| Add `{sae}`/`{er}` decorators to follow SDM | NASM 3.02 has no corresponding syntax, so there is no byte-for-byte criterion; wait for a real use case and open a new ADR |
| Fold the remaining FP16 leftovers such as `vgetexpph` into this batch | Gating, tuples and broadcast rules differ; a mixed batch makes red/green stage failure counts unattributable |
| Change the encoder to check the #UD rule of complex multiply | Runtime semantics that the data table and current encode path cannot express; outside this batch's "pure data" scope |

## 5. Verification

- Red stage first: `test_lang_asm` expected bytes per form plus positive/negative cases for `{sae}`/`{k}{z}`/broadcast; `test_lang_disasm` ten DecCases plus a full round trip; about ten `same` entries in `nasm_syntax_matrix` (including the two-operand shorthand).
- Green stage: append data rows and regenerate; `check_insn_tables.py` all green.
- Regenerate the audit and reproduce byte-for-byte with `--check`: successes on both sides 1104→**1109**, candidates 174→**169**, undecided unchanged at 599 (actual figures are measurement-based).
- Debug/Release `--clean-first`: 0 warnings / 0 errors each, CTest 284/284 each; `check_docs.py` / `doc_version.py --check` / `gen_test_docs.py --check` all green.

## 6. Impact and compatibility

Data-only additions; existing form bytes and row order are unchanged (all new rows go at the end of `insns.dat`), and Golden files, `--show-config`, the CLI contract and diagnostic codes are untouched. The only user-visible change is that these ten mnemonics go from `AS121` to assemblable; they remain gated by `avx512fp16`, so CPUs without the capability still report an insufficient-capability error.
