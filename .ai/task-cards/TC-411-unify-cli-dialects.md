---
card_id: TC-411
title: Unify CLI around --syntax dialects, remove --frontend/-a/--assemble, add native -D/-E/--no-preprocess
level: L2
status: Done
owner: funnyddq
created: 2026-12-23
related_adr: [ADR-0260]
related_task: []
related_inv: [INV-07]
---

# TC-411 Unify CLI around `--syntax` dialects and remove `--frontend`/`-a`/`--assemble`

## Goal

After this card, `--syntax` (`tatum`/`nasm`/`masm`/`asm86`) is the single selector binding a dialect to its
macro/expansion pipeline: `tatum` runs hygienic `#` expansion (supporting CLI `-D` defines and `-E` expanded-text
output), `nasm`/`masm`/`asm86` run their text preprocessor then assemble in one command. `--frontend`, `-a`, and
`--assemble` are removed (exit 2). `--no-preprocess` assembles pre-expanded input for the three text-preprocessed
dialects. `TatumOptions.frontend`/`TATUM_FRONTEND_*` are replaced by `TatumOptions.mode`/`TATUM_MODE_*` with
zero = assemble native tatum source.

## Basis

- ADR: ADR-0260 (Accepted 2026-12-23) — this card states only the implementation approach.
- Supersedes ADR-0006 / ADR-0071 / ADR-0072 (marked Superseded in this batch).
- Related: ADR-0074 (`--syntax=nasm`), ADR-0162 (`asm86`), ADR-0217 (`masm`), ADR-0259 (extensions/`CL025`).

## Change Level and Rationale

L2 — public CLI contract (INV-07) and public C API (`include/tatum/tatum.h`), language-visible behavior
(macro isolation, native `-D`/`-E`), and a test-suite migration.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `include/tatum/tatum.h` — replace `TATUM_FRONTEND_*`/`frontend` with `TATUM_MODE_ASSEMBLE` (0),
     `TATUM_MODE_PREPROCESS` (1), `TATUM_MODE_ASSEMBLE_NO_PREPROC` (2) and `int mode`.
   - `src/cli_args.c` / `src/cli_internal.h` — drop `--frontend`/`-a`/`--assemble`, add `--no-preprocess`;
     update `usage()` text.
   - `src/cli_run.c` — normalize `-E` / `--no-preprocess` into `mode`; validate combinations (CL006/CL007);
     update `--emit-doc`/`--debug-info`/`--format` checks to dialect/mode language.
   - `src/preproc.c` — `dispatch_run()` on `(mode, syntax)`; enable `pp_set_masm` for `masm` **and** `asm86`;
     `bind_diag()` sets the error limit for all lang paths.
   - `src/lang_exec.c` — inject CLI `-D` defines as top-level `#const` bindings for native tatum.
   - `src/lang_lexer.{c,h}` / `src/lang_run.c` — `meta_enabled` gates `LANG_TOK_META`; disabled for
     `nasm`/`masm`/`asm86`.
   - `src/lang_asm.c` — `AS165` guidance for `%` directives under tatum only; generic message otherwise.
   - `src/diag_codes.def` (+ regenerated `src/diag_codes_table.h`, `docs/diagnostics.md`) — update
     `CL001`/`CL002`/`CL007`/`AS165` descriptions.
   - `tests/` — golden harness default injection becomes `--syntax=nasm -E`; `--frontend=lang` cases become
     explicit `--syntax=tatum`; `--frontend=asm`/`--assemble` → `--syntax=nasm` (or `masm`);
     pre-expanded `.pp` second stages use `--syntax=nasm --no-preprocess`; new CLI/behavior tests per ADR D7;
     `tests/fuzz/fuzz_tatum.c` uses `opt.mode`; scripts (`lexer_dfa_diff.py`, `compare_nasm/*.py`,
     `masm_pp_e2e.py`, `unit_tests_disasm.py`, `gen_test_report.py`) updated.
   - `docs/` — `design-frontends.md`, `keywords.md` §7, `macro-system.md` §1, `high-level-design.md`,
     `guide-user-manual.md`, `requirements.md`, `traceability.md`, `syntax-v0.1.md` §9.5, zh-Hans mirrors.
2. **Approach**: dispatch stays in `preproc.c` (`dispatch_run`), no new module. Harness default injection in
   `run_case.cmake`/`run_fail.cmake`/`run_pipeline*.cmake`/`unit_tests.py` becomes `--syntax=nasm -E`
   (legacy `%` preprocessor cases are NASM-dialect); tatum-native harness cases carry an explicit
   `--syntax=tatum` marker (which also suppresses injection). Unit tests calling the binary directly drop
   `--frontend=lang` and rely on the new default.
3. **Compatibility and impact**: breaking CLI/C API change as listed in ADR-0260 §4. Native tatum sources
   previously assembled through `-a --syntax=tatum` now use the hygienic `#` path; emitted bytes for
   `#`-free sources are unchanged. `asm86` now shares the MASM preprocessor: IBM PC 5150 BIOS ROM
   regression outputs must stay byte-identical.
4. **Rejected alternatives and why**: keep deprecated aliases (carries the two-axis confusion); auto-select
   `--syntax` from extension (implicit magic, ADR-0259 rejected); build a separate hygienic text preprocessor
   (third macro system, ADR-0260 §3).
5. **Verification method**: new golden/unit tests — removed flags fail exit 2; `--syntax=nasm` expands `%macro`
   and assembles in one step; `--syntax=masm|asm86` run the MASM preprocessor; `-D` defines visible in
   `#if`; `tatum -E` emits pure assembly without `#`; `--no-preprocess` assembles `.pp` under nasm and fails
   `CL007` under tatum; `#macro` under nasm/masm does not execute; `%macro` under tatum reports `AS165`.
   Full Debug/Release `ctest`, `gen_diag_codes.py --check`, `gen_test_docs.py --check`, doc gates.

## Files Allowed to Change (whitelist)

- `include/tatum/tatum.h`
- `src/cli_args.c`, `src/cli_internal.h`, `src/cli_run.c`, `src/preproc.c`, `src/lang_asm.c`,
  `src/lang_asm_data.c`, `src/lang_exec.c`, `src/lang_lexer.c`, `src/lang_lexer.h`, `src/lang_run.c`
- `src/diag_codes.def`, `src/diag_codes_table.h` (regenerated), `docs/diagnostics.md` (regenerated)
- `tests/golden/run_*.cmake`, `tests/golden/CMakeLists.txt`, `tests/unit_tests.py`, `tests/unit_tests_disasm.py`,
  `tests/unit/*.c`, `tests/masm/masm_pp_e2e.py`, `tests/compare_nasm/*.py`, `tests/lexer_diff/diff_lexer_dfa.py`,
  `tests/fuzz/fuzz_tatum.c`, `tests/fuzz/fuzz_smoke.py`, `tests/gen_test_report.py`, `tests/test-cases.cmake`,
  `docs/test-cases.md` (regenerated)
- `docs/design-frontends.md`, `docs/keywords.md`, `docs/macro-system.md`, `docs/high-level-design.md`,
  `docs/guide-user-manual.md`, `docs/requirements.md`, `docs/traceability.md`, `docs/syntax-v0.1.md`,
  `docs/adr/README.md`, `docs/adr/0006-*.md`, `docs/adr/0071-*.md`, `docs/adr/0072-*.md`,
  `docs/adr/0260-*.md`, `docs/adr/digests/0233-0282.md`, `docs/zh-Hans/` mirrors
- `docs/development-status.md`, `docs/development-log.md`
- `.ai/task-cards/TC-411-*.md`, regenerated `.ai/task-cards/INDEX.md`, `.ai/sessions/` handoff

## Explicitly Forbidden

- No hand edits to generated artifacts — regenerate (`gen_diag_codes.py`, `gen_test_docs.py`, `gen_ai_index.py`).
- No rename of internal `src/lang_*.c` files or internal `lang_*` functions (ADR-0260 D5).
- No change to instruction encoding data, parser, or emitted bytes (AGENTS.md §8).

## Test Plan (fill in before implementation)

- Red phase: new CLI behavior tests fail against the pre-ADR binary (old flags still accepted; `-D` ignored;
  `--no-preprocess` unknown; `#macro` executes under nasm).
- Green phase: new tests pass; migrated suites pass under Debug and Release.
- Failure paths: `CL002`/`CL011` on removed flags; `CL006`/`CL007` on invalid combinations; `AS165` on `%`
  under tatum; clean diagnostic on `#` under nasm/masm/asm86.

## Acceptance

- [ ] Red phase: not re-verified in this continuation session (implementation and tests were already in the worktree when the session started; only the green phase could be observed)
- [x] Green phase: `TestDialectCli` 8/8, `TestLangImportNamespaces` 5/5, `python tests/unit_tests.py -q` 500 tests OK
- [x] Full verification run per the matching row of `AGENTS.md` §2.2 (CLI option/diagnostic/exit-code row): new golden `golden_lang_cli_invalid_frontend` (`--frontend=lang`, `CL011`, rc 2) plus `TestDialectCli` contracts; Debug/Release build rc 0 with 0 warnings, full ctest 324/324 each (Windows platform skips: `macho64_e2e`, `elf32_e2e`)
- [x] Generated artifacts regenerated and passing their check scripts: `gen_diag_codes.py --check` (597 codes / 1646/1646), `gen_test_docs.py --check` (325 cases), `gen_ai_index.py`, `gen_context_map.py`, `tools/format.py --check` (140 files)
- [x] Controlled documents bumped and this card did only one `+0.1` round (`doc_version.py --check` OK: 26 docs)
- [x] Commit message contains a type prefix and a number anchor (`feat(cli): TC-411 unify CLI on --syntax and remove --frontend/-a/--assemble`; anchor `TC-411 / ADR-0260 / INV-07`)
- [x] No new compiler warnings (build logs: `0 Warning(s)` in Debug and Release)

## Documents to Sync

- [x] `docs/development-status.md` (snapshot)
- [x] `docs/development-log.md` (chronicle entry)
- [x] `docs/diagnostics.md`, `docs/keywords.md`, `docs/design-frontends.md`, `docs/macro-system.md`,
      `docs/guide-user-manual.md`, `docs/high-level-design.md`, `docs/requirements.md`, `docs/traceability.md`,
      `docs/syntax-v0.1.md`
- [x] ADR supersession headers (ADR-0006/0071/0072 -> Superseded by ADR-0260; ADR-0260 accepted at HEAD) and `docs/adr/README.md` (registered at HEAD); digest volume has no ADR-0260 entry (no digest entry required for this accepted ADR in the current index)

## Actual Changes / Deviations (fill in when done)

- Tests: migrated the two `#import` tests in `TestLangImportNamespaces` from NASM-only `NAME equ N` to tatum-native `#const`/`extern`/`type`/`elf64` (ADR-0260 macro isolation forbids mixing `#` meta with `--syntax=nasm`); added `TestDialectCli` (8 cases: removed flags `CL011` rc 2; nasm one-step `%macro`; masm/asm86 one-step `REPT`/`IF` -> `909007`; native `-DDEBUG=3 -DFLAG` -> `03 09`; invalid `-D` `CL002`; tatum `-E` pure assembly; `#macro` under nasm/masm/asm86 -> `LX004`; `%define` under tatum -> `AS165`) and registered it in `INLINE_TEST_CLASSES`.
- Golden harness: `run_case.cmake`/`run_fail.cmake` default injection is `--syntax=nasm -E`; `run_deps.cmake` injects `--syntax=nasm`; `tests/golden/CMakeLists.txt` marks native cases `--syntax=tatum` and migrated `.pp` second stages to `--syntax=nasm --no-preprocess`; `gen_test_report.py` mirrors the same predicate. New fixture `tests/golden/cases/syntax_ttm_warn_plain.ttm`; migrated `syntax_ttm_warn.asm`; regenerated `docs/test-cases.md` (325 cases).
- Docs synced beyond the card's listed files (recorded as an execution deviation; all are live references to the removed flags or affected descriptions): `docs/testing.md`, `docs/onboarding/codebase-tour.md`, `docs/reference/tatum-dbg.md`, `docs/design-disassembler.md`, `docs/design-object-files.md`, `docs/language-specification.md`, `docs/plan/roadmap.md`, `docs/learn/01-foundations.md`, `docs/learn/02-lang-macros.md`, `docs/learn/03-preproc-macros.md`, `docs/learn/README.md`, `docs/index.md`, `docs/charter.md`, `docs/context-map.md` (regenerated; version bumped to 0.9) and `docs/zh-Hans/` mirrors (frontmatter version aligned; `design-frontends.md` §1 and `guide-user-manual.md` core dialect/option/chapter-10 sections translated). Other zh-Hans mirror bodies remain at their earlier translation batch and were not fully retranslated in this session.
- Deviation from ADR-0260 D1 wording: removed `--frontend=lang`/`--assemble` report existing `CL011` unrecognized option (rc 2) and `-a` reports `CL011 invalid option -- 'a'` (rc 2), not `CL002`; the card's Test Plan allows `CL002`/`CL011`. The Accepted ADR was not rewritten; `docs/design-frontends.md` records `CL011`.
- Deviation from ADR-0260 D3 wording: invalid native `-D` names/values report existing `CL002` (rc 1), matching `diag_codes.def` CL002's description, not `CL001`.
- ADR-0260 text aligned in the worktree with the implemented lexer gate name `meta_enabled = 0` (version 0.4); ADR-0006/0071/0072 marked Superseded (already in worktree).
- Roll-up verification (this session): `python tests/unit_tests.py -q` -> Ran 500 tests, OK; `python tests/unit_tests.py -k TestDialectCli -q` -> 8 OK; `TestLangImportNamespaces` -> 5 OK; Debug/Release `cmake --build` rc 0 and `ctest -j 8` 324/324 (2 skips each); `gen_diag_codes.py --check` OK (597 codes / 1646/1646); `gen_test_docs.py --check` OK (325); `check_docs.py` OK (350 docs, 349 unique ids, 1658 links, 7235 id refs, 114 requirements traced, 261 ADRs); `doc_version.py --check` OK; `check_context_budget.py` OK; `format.py --check` OK (140 files).
- Scratch files (`_patch_cli.py`, `_patch_run.py`, `temp/*` scripts/logs) removed before handoff; `tests/golden/cases/syntax_ttm_warn_plain.ttm` kept.
- Commit made: `feat(cli): TC-411 unify CLI on --syntax and remove --frontend/-a/--assemble`.
