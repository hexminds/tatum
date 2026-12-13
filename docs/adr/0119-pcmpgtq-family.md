---
title: The pcmpgtq family (SSE4.2 and VEX) encodings
adr_id: ADR-0119
version: 1.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0119 The pcmpgtq family (SSE4.2 and VEX) encodings

- **Status**: Accepted (2026-11-30T07:39:00+08:00; the user chose "approve and implement this batch" on the option card, i.e. approved D1–D5 and TC-167 implementation)
- **Date**: 2026-11-30
- **Impact scope**: `tools/insns.dat` (2 data rows), `tools/xref_access.dat` (1 access classification), `src/lang_insn_tables.h` (generated), `tests/compare_nasm/nasm_syntax_matrix.py`, `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `docs/syntax-v0.1.md`
- **Related**: ADR-0115 (coverage audit; the report's §candidate gaps lists `pcmpgtq`/`vpcmpgtq`), ADR-0117 (precedent from the same P20 encoding batch), ADR-0054 (evidence hierarchy), ADR-0074 §4.3 (NASM byte-level criteria)

## 1. Background and problem

The TC-163 audit report lists `pcmpgtq xmm0, xmm1` and `vpcmpgtq xmm0, xmm1` as candidates. Re-verification with correct operand forms (a read-only `temp/probe` probe) confirmed these are **real gaps**:

| Form | NASM 3.02 bytes | tatum |
| --- | --- | --- |
| `pcmpgtq xmm0, xmm1` | `66 0f 38 37 c1` | `AS121 unsupported instruction 'pcmpgtq'` |
| `pcmpgtq xmm0, [ebx]` | `67 66 0f 38 37 03` | same as above |
| `vpcmpgtq xmm0, xmm1, xmm2` | `c4 e2 71 37 c2` | `AS110 operand 1 of 'vpcmpgtq' must be a mask register` |
| `vpcmpgtq ymm0, ymm1, [ebx]` | `67 c4 e2 75 37 03` | same as above |
| `pcmpgtq mm0, mm1` | NASM rejects (`invalid combination`) | `AS121` (consistent with the ISA; no MMX form) |

Three pieces of evidence that this is an **omission, not an intentional deviation**:

1. Sibling instructions are all present. `pcmpgtb`/`pcmpgtw`/`pcmpgtd` each have both SSE and MMX forms in `tools/insns.dat` (lines 1180–1185), yet the 64-bit-element `pcmpgtq` is entirely absent.
2. The AVX-512 shape is already in the table. `vpcmpgtq k,vzx,vzx/mvzx` (`W1`, line 2297) landed long ago with a unit test (`test_lang_asm.c` line 5898); only the `W0` VEX three-operand shape and the SSE4.2 two-operand shape are missing.
3. The encoding is fully regular. In the SDM, `PCMPGTQ` is `66 0F 38 37 /r` (SSE4.2) and `VPCMPGTQ` is `VEX.128/256.66.0F38.W0 37 /r`, isomorphic to `vpshufb` (`VEX.NDS.66.0F38:00/r`) and `pcmpistri` (`0F38` section, SSE4.2) already in the table, needing no new spec syntax, `kind` or prefix handling.

`pcmpgtq` is the standard output of GCC/Clang under `-msse4.2` for signed 64-bit packed comparison (`_mm_cmpgt_epi64`); without it, users inevitably hit `AS121` on SSE4.2 code.

## 2. Decisions

- **D1 Scope covers only 2 forms**: the SSE4.2 two-operand `pcmpgtq xmm,xmm/m128` and the VEX three-operand `vpcmpgtq vx,vx,vx/mvx` (`xmm`/`ymm` of equal width). The x87 (`fstcw`/`fbld`/`fbstp`), PCLMUL aliases, TBM, KeyLocker, MOVDIRI/CLDEMOTE and the whole AVX-512 FP16/BF16 families listed in the same audit batch get their own cards.
- **D2 Add data rows only; do not change the generator or source**:

  ```
  pcmpgtq     xmm,xmm/m128    SSE.66.0F38:37/r      sse42
  vpcmpgtq    vx,vx,vx/mvx    VEX.NDS.66.0F38:37/r  avx2
  ```

  Placement: `pcmpgtq` goes at the end of the SSE4.2 section (right after `pcmpistri`, after line 1321); `vpcmpgtq` **must** sit next to the existing `W1` k form (after the AVX-512 section's `vpcmpgtq k,vzx,vzx/mvzx`), because `tools/gen_insn_tables.py` hard-requires a mnemonic's forms to be adjacent (the draft planned to put it beside `vpcmpgtd` in the VEX section, but the generator rejected it, so the placement changed to what the implementation needs — this is a deviation from that point). Zero changes to `src/lang_asm.c` and `tools/gen_insn_tables.py`; disassembly gains decoding automatically because "`insns.dat` is the only source".
- **D3 Row order does not conflict with existing forms**: the VEX row's `W0` and the existing `vpcmpgtq k,...`'s `W1` are mutually exclusive in the bit field, and their destination operand types (`vx` vs `k`) are also mutually exclusive, so neither can steal the match; `pcmpgtq` is a brand-new mnemonic and does not compete in first-match.
- **D4 Memory-access classification**: `pcmpgtq` gains the new key `pcmpgtq - r` (destination register, second operand readable from memory); `vpcmpgtq` already covers the three-operand shape with the existing key `vpcmpgtq - - r`, so it is not registered again (the generator rejects writing the same key twice).
- **D5 Criteria follow the current three sets**: add the 4 to the existing `CASES` in `nasm_syntax_matrix.py`; unit tests add positive cases (bytes identical to NASM in all three modes) and negative cases (MMX form, VEX two-operand form must be rejected); disassembly round-trip covers both `pcmpgtq` and `vpcmpgtq` shapes. No new diagnostic codes.

## 3. Alternatives and why they were rejected

| Option | Reason for rejection |
| --- | --- |
| Hand-write the encoding in `src/lang_asm.c` | Both are regular ModRM instructions fully expressible in the table spec; hand-writing would break "`insns.dat` is the only encoding source" and leave disassembly without decoding |
| Also add the MMX form of `pcmpgtq` | It does not exist in the ISA (NASM rejects it too); adding it would mean inventing an encoding |
| Also add the AVX-512 `vpcmpgtq k,vzx,m64bcst` broadcast shape | The existing k form is already usable, and broadcast is a different review standard (EVEX tuples); mixing batches would change two criteria at once |
| Only register the gap, do not add encodings | This instruction is the standard output of SSE4.2; registering it would still leave users hitting `AS121` on common intrinsics, inconsistent with the goal of "complete 16/32/64 coverage" |

## 4. Consequences

**Positive**: adds the SSE4.2/VEX 64-bit packed comparison with 2 data rows, giving assembly and disassembly the capability at once; the regression surface is limited to the instruction table and generated artifacts.

**Negative**: the instruction-table mnemonic and form counts, matrix case count, and audit-report statistics (candidates 336→334, both-sides success 942→944) change together and must be updated in one pass; `vpcmpgtq` appears in two places in `insns.dat` (the VEX section and the AVX-512 section), so the documentation must explain that their gating differs.

**Review triggers**: if the AVX-512 comparison family (including broadcast/mask semantics) is later reorganised as a whole, the 2 rows must be re-verified.

**Acceptance**: the 4 matrix cases are byte-identical; unit positive/negative cases pass; disassembly round-trips match; the current three criteria and Debug/Release CTest all green, with zero build warnings.
