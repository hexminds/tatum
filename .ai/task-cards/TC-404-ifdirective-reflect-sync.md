---
card_id: TC-404
title: Add `reflect` to the `%ifdirective` assembly-directive table
level: L1
status: Done
owner: funnyddq
created: 2026-12-19
confirmed: 2026-12-19
related_adr: [ADR-0078, ADR-0251]
related_task: [TC-402]
related_inv: []
---

# TC-404 Add `reflect` to the `%ifdirective` assembly-directive table

## Goal

After this task, `%ifdirective reflect` (and `%ifndirective reflect`, `%isdirective(reflect)`)
answers 1, matching the `asm_body()` dispatch chain in which `reflect` is dispatched in the default
tatum dialect. Every other `%ifdirective` answer stays unchanged; no output bytes, CLI, or public
API change.

## Basis

- Specification clause: `%ifdirective` semantics in the preprocessor (manual §5.7.10); the
  capability answer must follow the assembly-directive dispatch chain (ADR-0078 §3 / D2).
- Design section: ADR-0251 §D1 (`reflect` lands in the `asm_body()` dispatch chain, default tatum
  dialect only).
- ADR: ADR-0078 (Accepted; D2 defines the sync contract), ADR-0251 (Accepted).
- Upstream plan item: none — follow-up of TC-402, whose handoff explicitly deferred the `reflect`
  table entry as an out-of-card candidate.

## Change Level and Rationale

**L1.** This changes a language-visible capability answer (`%ifdirective reflect` 0 → 1), but only
to conform to the existing ADR-0078 D2 sync definition — the dispatch chain already contains
`reflect` after TC-402, so this is a drift correction, not a new contract. No new directive, no CLI
option, no new encoding, no public API change, so it is not L2. The drift was recorded as a
follow-up candidate in the TC-402 handoff, not a new design decision.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `src/preproc_cond.c`: append `"reflect"` to `ASM_DIR_NAMES`, the bare assembly-directive name
     table consumed by `cond_dir()`.
   - `tests/unit/test_directives.c`: add `%ifdirective reflect` → 1 and `%ifndirective reflect`
     → 0 cases in the ADR-0078 block.
2. **Approach**: `cond_dir()` already routes a `TK_IDENT` first token through
   `dir_in_list(ASM_DIR_NAMES, …)`; adding one string literal is the whole implementation. No new
   function, no dispatch change, no dialect gating — `ASM_DIR_NAMES` is dialect-agnostic by design
   (the lang-only names `struc`/`istruc`/`at`/`iend`/`type`/`default` already answer 1 in every
   frontend).
3. **Compatibility and impact**: only the `%ifdirective reflect` answer changes (0 → 1); no output
   bytes, no CLI contract, no generated artifacts, no encoder/disassembler effect.
4. **Rejected alternatives and why**: (a) leave it at 0 — keeps the table out of sync with the
   dispatch chain, which is exactly the drift ADR-0078 §3 warns about; (b) make `%ifdirective`
   dialect-aware so `reflect` answers 1 only in the default tatum dialect — changes the whole
   capability-query design and is inconsistent with the existing lang-only names already listed
   dialect-agnostically; out of scope for a one-name sync.
5. **Verification method**: unit cases in `tests/unit/test_directives.c`; expected value derived
   from the ADR-0078 D2 sync source and the `reflect` dispatch in `lang_asm.c` `asm_body()`.

## Files Allowed to Change (whitelist)
- `src/preproc_cond.c`
- `tests/unit/test_directives.c`

## Explicitly Forbidden
- No change to the `asm_body()` dispatch chain, no dialect gating in `cond_dir()`, no change to
  `PP_DIR_NAMES` / `COND_DIRS`, no generated artifacts, no CLI/encoder/output-bytes change.

## Test Plan (fill in before implementation)
- Tests added/modified: `tests/unit/test_directives.c` — two `run_ok` cases
  (`%ifdirective reflect` → 1, `%ifndirective reflect` → 0) in the ADR-0078 block.
- Red-phase command and expected failure:
  `ctest --test-dir build -C Debug -R "^test_directives$" --output-on-failure` — the
  `%ifdirective reflect` case fails (gets `db 2` instead of `db 1`).
- Failure paths: `%ifndirective reflect` must answer 0 (inverse of the positive case).

## Acceptance
- [x] Red phase: tests written first — `test_directives` 2 of 1572 checks failed (the two new
  `%ifdirective reflect` / `%ifndirective reflect` cases, got `db 2` instead of `db 1`).
- [x] Green phase: `ctest --test-dir build -C Debug -R "^test_directives$"` → 1572/1572 pass;
  Release `test_directives` pass too.
- [x] Full verification per `AGENTS.md` §2.2 row 「编码器/词法/解析器核心代码」: full Debug and
  Release `ctest -j 8` → 311/311, 0 failed (2 Windows skips: `elf32_e2e`, `macho64_e2e`).
- [x] Generated artifacts: none under `src/`/`tests/`; AI indexes regenerated via
  `python tools/gen_ai_index.py` and `--check` green.
- [x] Controlled docs bumped, one `+0.1` round each: `development-status` 2.288 → 2.289,
  `development-log` 0.476 → 0.477.
- [x] Commit message carries a type prefix (`feat(preproc)`) and a number anchor (`TC-404`).
- [x] No new compiler warnings; `clang-format` check clean.

## Documents to Sync
- [x] `docs/development-status.md` (snapshot)
- [x] `docs/development-log.md` (chronicle entry)

## Actual Changes / Deviations
- `src/preproc_cond.c`: appended `"reflect"` to `ASM_DIR_NAMES` (single string literal), exactly
  as proposed; no `cond_dir()` / dialect / dispatch change.
- `tests/unit/test_directives.c`: two `run_ok` cases (`%ifdirective reflect` → 1,
  `%ifndirective reflect` → 0) in the ADR-0078 block.
- No deviation from the design proposal; whitelist respected (`git status` shows only the two code
  files, the two controlled docs, this card, and the generated index/session files).
