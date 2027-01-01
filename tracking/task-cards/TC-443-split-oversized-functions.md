---
card_id: TC-443
title: Split oversized functions body_substitute, enc_insn_db, and emit_insn_form along existing seams
level: L1
status: Done
owner: funnyddq
created: 2026-12-27
related_fr: []
related_adr: []
related_task: []
---

# TC-443 Split Oversized Functions (`body_substitute`, `enc_insn_db`, `emit_insn_form`)

## Objective
Reduce review and maintenance risk by splitting the three largest remaining functions (`body_substitute` ~710 lines in `src/preproc_macro.c`, `enc_insn_db` ~566 lines and `emit_insn_form` ~508 lines in `src/lang_asm_encode.c`) into cohesive named `static` helpers along existing phase/kind seams, with zero behavioral, diagnostic, or byte changes.

## Design Proposal (5 Elements)
1. **Change points and files**:
   - `src/preproc_macro.c`: split `body_substitute` into focused `static` helpers (parameter/token paste handling, local label `%%name` expansion, `%+` concatenation, string/literal passthrough) so each helper stays ≤ 150 lines.
   - `src/lang_asm_encode.c`: split `enc_insn_db` (operand preparation, form-match loop, best-diagnostic selection) and `emit_insn_form` (per-kind emission helpers for `VEX`/`EVEX`/`SSE`/`X87`/`GPR`/`BR`/`FIXED`/etc.) into named `static` helpers.
2. **Approach**: strictly file-local `static` helper extraction (same methodology as `TC-422`), preserving exact evaluation order, error precedence, and `INSN_FORMS` first-match semantics (`INV-04`).
3. **Compatibility and impact**: zero emitted byte, diagnostic code/wording, or public API changes (`INV-07`, `INV-08`).
4. **Rejected alternatives**: (a) rewriting macro substitution or encoding dispatch logic — rejected because refactoring must be behavior-preserving and auditable line-by-line; (b) splitting into new `.c` files — rejected for this batch to keep build graph and symbol visibility unchanged.
5. **Verification method**: `python tools/format.py --check`; full Debug & Release `python tools/verify.py` (329/329 each, including all 15,205 assembler checks, 2,278 NASM syntax matrix cases, and 186 NASM macro matrix cases); `tools/check_inv08_golden.py`.

## Allowed Files (Whitelist)
- `src/preproc_macro.c`
- `src/lang_asm_encode.c`

## Acceptance
- [x] `body_substitute`, `enc_insn_db`, and `emit_insn_form` are each reduced to concise orchestration functions (≤ 200 lines each)
- [x] Full Debug & Release CTest (329/329 each) and `format.py --check` pass with zero warnings

## Actual Changes / Deviations
- `src/lang_asm_encode.c`: split `emit_insn_form` (508 → ~130 lines) into `emit_form_preflight`, `emit_fixed_form`, and `emit_evex_form`; split `enc_insn_db` (566 → ~150 lines) into `enc_validate_prefix_selectors`, `enc_prepare_operands`, and `enc_report_nomatch` with `EncMatchState`.
- `src/preproc_macro.c`: split `body_substitute` (196 → ~80 lines) into `body_sub_tok`, `body_sub_cond_code`, and `body_sub_param`.
- Zero behavioral, diagnostic, or emitted-byte changes.
