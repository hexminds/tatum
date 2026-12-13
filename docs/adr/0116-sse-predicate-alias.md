---
title: SSE predicate-comparison mnemonic aliases
adr_id: ADR-0116
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0116 SSE predicate-comparison mnemonic aliases

- **Status**: Accepted (2026-11-30T00:33:01+08:00; the user chose "approve the full plan" on the option card, i.e. approved D1–D5 and TC-164 implementation)
- **Date**: 2026-11-30
- **Impact scope**: `src/lang_asm.c` (static alias table and dispatch point, name recognition), `tests/compare_nasm/nasm_syntax_matrix.py` (one criterion case), `tests/unit/test_lang_asm.c`, `docs/syntax-v0.1.md` §9.x
- **Related**: ADR-0115 §2 D5 (candidates are not defects; adding encodings needs a separate card with criteria), TC-163 audit report §candidate gaps, ADR-0054 (evidence hierarchy), ADR-0031 (alias precedent), ADR-0074 §4.3 (NASM byte-level criteria)

## 1. Background and problem

The TC-163 audit report gives 520 candidates that are "listed in the NASM 3.02 manual, accepted by local NASM, rejected by tatum": 350 are VEX/EVEX extensions starting with `v*`, 135 are other new extensions, and adding them one by one is heavy work needing new encoding specs. The remaining 20 `cmp<cc>{ps,pd,ss,sd}` are SSE/SSE2 **predicate-comparison aliases**, a common form in everyday SIMD code; the `movsx`/`movzx` family has only 7 entries but involves CBW/CWDE short-form selection (NASM assembles `movsx ax, al` as `66 98`, tatum as `66 0F BE C0`), semantically equivalent but with different bytes, so it is unsuitable for the same batch as aliases.

A pre-probe (`temp/`, read-only) measured all 20 aliases under `bits 16/32/64`: NASM's `cmp<cc>ps xmm0, xmm1` and tatum's `cmpps xmm0, xmm1, <imm8>` are **60/60 byte-identical**; the imm8 mapping is `eq=0, lt=1, le=2, unord=3, ord=7`. The base mnemonic, CPU gating and encoding specs all exist; only the source-level alias entry point is missing.

## 2. Decisions

- **D1 Scope covers only the 20 predicate aliases**: `cc ∈ {eq, lt, le, unord, ord}` × `{ps, pd, ss, sd}`. Do not add the `movsx`/`movzx` family, the 350 new VEX/EVEX instructions, or reopen the coverage audit for them.
- **D2 Rewrite aliases at the source level; do not change encoding specs**. Reuse the existing hand-written dispatch-family pattern in `src/lang_asm.c` (`STR_INSNS` / `string_lookup()` / `enc_string()`): add a static `CmpPredDef` table `{alias, base mnemonic, imm8,
  CPU feature}`, recognise the alias at the same dispatch point in `asm_stmt_inner()`, inject one imm8 operand at the end of the built
  `OperandList`, and take the normal table encoding path. Zero changes to `tools/insns.dat` and `tools/gen_insn_tables.py`.
- **D3 Criteria follow the current three sets; no new ones**. Add these 20 to the existing `CASES` in `tests/compare_nasm/nasm_syntax_matrix.py` (there is only one case table, shared by the probe and the matrix); the criterion is that `tatum -f bin` and `nasm 3.02 -f bin` are byte-identical; unit tests add positive cases in all three modes plus negative cases (wrong operand count, insufficient CPU, misspelled alias). `lang_is_mnemonic()` recognises the new aliases too, keeping highlight classification consistent with assembly acceptance.
- **D4 Disassembly output is unchanged**. Disassembly still renders the base mnemonic plus imm8, so P12's criterion "disassembly text can reassemble to the same bytes" is unaffected; aliases only go in, never out.
- **D5 Diagnostics and listing keep the alias as written**. Errors point at the alias written in the source, and the listing's source column is not rewritten; CPU gating reuses the base instruction's `sse`/`sse2` markers, adding no codes (reusing the existing `AS` insufficient-capability diagnostic).

## 3. Alternatives and why they were rejected

| Option | Reason for rejection |
| --- | --- |
| Add 20 lines to `insns.dat` and an "implicit immediate" spec to `gen_insn_tables.py` | The encoding spec would need new fields and dispatch branches serving only 20 entries; violates minimal change, and a generator change touches all 2465 forms |
| Add the `movsx`/`movzx` family first | Short-form selection for `movsx ax, al` is a different class of change (encoding-length selection), unrelated to the alias entry point; mixing them in one card would change two criteria at once |
| Add the 350 new VEX/EVEX instructions | Mostly FP16/BF16 and other new extensions needing new type words and CPU features; qualifying them one by one far exceeds this batch and needs a separate audit and ADR |
| Also emit aliases on the disassembly side | Would change the text shape covered by P12's existing round-trip criterion, and aliases share encodings with base forms, creating ambiguity; no benefit |

## 4. Consequences

**Positive**: adds 20 common SIMD mnemonics with a minimal source-level change, criteria reproducible (60/60 measured), no change to the instruction table or disassembly, risk confined to the dispatch point in `lang_asm.c`.

**Negative**: the alias table and base table create two sources of names; if the base instruction's imm8 semantics change later, the alias table must change in sync or a different predicate would be silently assembled. Review trigger: when the encoding or CPU gating of the base `cmpps/pd/ss/sd` changes, this table must be re-verified item by item.

**Acceptance**: all 60 three-mode probe cases become criterion cases; the current three criteria (syntax matrix / macro matrix / corpus) and CTest all green, with zero build warnings.
