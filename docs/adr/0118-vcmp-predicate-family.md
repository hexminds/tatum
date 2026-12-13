---
title: The full vcmp predicate-alias family (a parsed alias entry point)
adr_id: ADR-0118
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0118 The full vcmp predicate-alias family (a parsed alias entry point)

- **Status**: Accepted (2026-11-30T02:13:29+08:00; the user chose "approve ADR-0118 / TC-166" on the option card, i.e. approved D1–D5 and TC-166 implementation)
- **Date**: 2026-11-30
- **Impact scope**: `src/lang_asm.c` (alias parsing and dispatch point, `lang_is_mnemonic()`), `tests/compare_nasm/nasm_syntax_matrix.py`, `tests/unit/test_lang_asm.c`, `docs/syntax-v0.1.md` §9.6
- **Related**: ADR-0116 (TC-164's 20-entry static alias table; this ADR supersedes its table structure), ADR-0115 (audit candidate source), ADR-0054 (evidence hierarchy), ADR-0074 §4.2 (how to write registered deviations)

## 1. Background and problem

The TC-163 audit candidates include 144 `vcmp*` aliases (`vcmpeqps`, `vcmplt_osps`, `vcmpnge_uqpd` …) and 12 legacy SSE aliases (`cmpneq*`/`cmpnlt*`/`cmpnle*`). TC-164 (ADR-0116) added only 20 legacy SSE aliases using a 20-entry static table; adding the other 192 names the same way would bloat the table to 212 rows, and every new predicate would add 4 rows.

A read-only probe (`temp/`, 332 "alias vs base instruction + imm8" pairs) gives three facts:

1. **imm8 is exactly the SDM predicate number**: `EQ_OQ=0 … TRUE_US=31`, consistent across the four types (`ps`/`pd`/`ss`/`sd`), with short names (`eq`/`lt`/`le`/`unord`/`neq`/`nlt`/`nle`/`ord`/`false`/`true`/`ge`/`gt`/`nge`/`ngt`) equivalent to the corresponding canonical names (`eq`≡`EQ_OQ`, `lt`≡`LT_OS` …). All 302 pairs are byte-identical.
2. **Legacy SSE aliases recognise only the 8 short names** (imm 0–7): `cmpgeps`/`cmptrueps`/`cmpfalseps` and 21 other groups (24 in total) are rejected by NASM 3.02 (`invalid combination of
   opcode and operands`), showing that the legacy `cmpps` immediate only accepts 0–7.
3. **NASM 3.02 itself rejects the VEX forms of `vcmpeq_oq*`** (6 groups), but accepts k-destination (EVEX) forms such as `vcmpeq_oqps k1, xmm0, xmm1`; the VEX forms of the other 45 tokens are all accepted and byte-identical to the base instruction.
4. **k-destination forms become available automatically with the base instruction**: after injecting imm8 they are encoded by the EVEX form of `vcmpps k, vzx, vzx,
   imm8`, and `vcmpeqps k1, xmm0, xmm1`=`62 F1 7C 08 C2 C9 00` is
   consistent with NASM (likewise `vcmpnle_uqpd k2, ymm0, ymm1`, `vcmptrue_usss k3, xmm0,
   xmm1`), with no extra operand-class checks.

## 2. Decisions

- **D1 Scope**: legacy SSE gains 12 (`neq`/`nlt`/`nle` × 4 types), making the 8 short predicates available on all four types (32 names in total); VEX gains 45 tokens × 4 types, accepting both xmm/ymm and k-destination operand shapes (the latter encoded automatically by the base instruction's EVEX form, see §1 fact 4).
- **D2 Parse instead of a static table**: replace TC-164's `CMP_PREDS` static table with "prefix match + predicate table":
  - recognise a `cmp` or `vcmp` prefix, take the trailing `ps`/`pd`/`ss`/`sd` as the type, and the middle as the predicate token (case-insensitive);
  - a 46-entry predicate table (32 canonical names + 14 short names), whose value is the imm8;
  - the legacy family accepts only the 8 short names; the VEX family accepts 45 of the 46 entries;
  - under the NASM dialect the VEX family also accepts the two-operand form with the middle omitted (`vcmpeqps xmm0,
    xmm1`), consistent with the existing policy for the base `vcmpps`; the tatum dialect requires three operands;
  - after successful parsing, inject imm8 into the operand list and take the existing encoding path of the base `cmpps/pd/ss/sd` and `vcmpps/pd/ss/sd`. Zero changes to `insns.dat`, the generator and disassembly.
- **D3 Acceptance surface aligned with NASM**: NASM 3.02 rejects the VEX form of `eq_oq` (xmm/ymm destination), and tatum rejects it too with the existing `AS121`; its k-destination form (`vcmpeq_oqps k1, xmm0, xmm1`) is accepted by NASM and was once registered as a **known acceptance gap**, now closed by ADR-0191 / TC-254 (mask destinations only, encoding reusing the base instruction's EVEX form). The other 45 tokens match NASM in both shapes.
- **D4 Criteria follow the current three sets**: add the new names to `nasm_syntax_matrix.py`'s `CASES` under the "NASM accepts" subset (the probe's 302 pairs already proved feasibility); unit tests add negative cases (legacy family with an `_os` suffix, unknown token, VEX `EQ_OQ`, k destination, misspelled type).
- **D5 Display and diagnostics**: `lang_is_mnemonic()` uses the same parsing decision, keeping highlighting consistent with assembly acceptance; diagnostics still use the alias as written; disassembly emits only the base mnemonic + imm8; CPU gating follows the base instruction entirely (`sse`/`sse2`/`avx`).

## 3. Alternatives and why they were rejected

| Option | Reason for rejection |
| --- | --- |
| Keep a static table listing all 212 names | One row per predicate × type, highly repetitive and easy to miss; a new predicate means 4 row changes; the table itself carries no extra semantics |
| Add only the 144 vcmp names from the audit candidates | Other canonical names (e.g. the ss/sd forms of `vcmpeq_uqps`) would have no alias entry, leaving the acceptance surface uneven; one parsing scheme covers the whole family |
| Also add k-destination (EVEX) aliases | The destination register class differs (k1 vs xmm/ymm), requiring operand-class and mask-decorator checks; the criteria are a different matter from the VEX forms, and mixing batches would change two places at once (later implemented as a separate batch under ADR-0191 / TC-254) |
| Add an "implicit immediate" spec to `insns.dat` | Same rejection as ADR-0116: expanding encoding specs for aliases touches all forms and adds ambiguity to disassembly |

## 4. Consequences

**Positive**: one parsing scheme covers 192 new names, with byte-level comparison criteria (302 pairs measured); no change to the instruction table or disassembly; the semantic difference between legacy SSE and legacy VEX (8 vs 45 predicates) is expressed in code rather than row counts.

**Negative**: `lang_is_mnemonic()` goes from "table lookup" to "parsing", so the display path does one extra string split in the worst case, which must be case-insensitive and allocation-free; the mapping between the predicate table and SDM numbers becomes a second piece of knowledge that "must stay in sync with the base instruction" (review trigger: re-verify when the immediate semantics or CPU gating of the base `cmpps`/`vcmpps` change). The k-destination form of `eq_oq` (4 names) has been completed by ADR-0191 / TC-254; remaining acceptance-surface differences must still be reviewed together with NASM's table-structure differences.

**Acceptance**: matrix cases for the new names are byte-identical and all negative cases are rejected; the current three criteria and Debug/Release CTest all green, with zero build warnings; `--check`-style gates unchanged.
