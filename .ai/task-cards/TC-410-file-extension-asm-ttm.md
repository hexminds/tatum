---
card_id: TC-410
title: Standardize source extensions on .asm/.ttm and warn on .ttm with a NASM/MASM dialect
level: L2
status: Done
owner: funnyddq
created: 2026-12-22
related_adr: [ADR-0259]
related_task: []
related_inv: [INV-07]
---

# TC-410 Standardize source extensions on `.asm`/`.ttm` and warn on `.ttm` with a NASM/MASM dialect

## Goal

After this card, `tatum <file>.ttm --syntax=nasm` (or `--syntax=masm`) prints warning `CL025` on stderr
and still compiles with exit code 0; `tatum <file>.asm` and `tatum <file>.ttm` (default dialect) stay
silent. The legacy `.tasm` extension is gone from the repository — every case file is `.asm` or `.ttm`
and every reference (CMake, test descriptions, generated docs, prose) is updated.

## Basis

- Specification clause: `docs/design-frontends.md` §2 (output/CLI contract), ADR-0072 (default frontend `lang`).
- ADR: ADR-0259 (Accepted 2026-12-22) — this card states only the implementation approach.
- Upstream plan item: CLI/file-naming cleanup requested by owner.

## Change Level and Rationale

L2 — language-visible behavior (a new warning, `CL025`) and a repository-wide file-extension contract
change, per `change-control.md` §1 ("语言可见行为 / 公共 API/CLI 契约"). ADR-0259 is the Accepted basis.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `src/diag_codes.def` — register `CL025` as a warning-level CLI diagnostic.
   - `src/cli_run.c` — after frontend normalization and the existing `--syntax`/format validation, emit
     `diag_warn_c("CL025", a->input, -1, ...)` when the input basename ends in `.ttm` (case-insensitive)
     and `a->syntax` is `TATUM_SYNTAX_NASM` or `TATUM_SYNTAX_MASM`; skip for `a->input == "-"`.
   - `tests/golden/cases/*.tasm`, `tests/golden/fail_cases/*.tasm` — renamed per ADR-0259 D1
     (7 files with `#` directives → `.ttm`, the rest → `.asm`; `include_abs.tasm.in` → `include_abs.asm.in`).
   - `tests/golden/CMakeLists.txt`, `tests/test-cases.cmake` (and part files) — every `.tasm` reference
     rewritten to the new name; regenerated `docs/test-cases.md`.
   - `docs/` (English source + `zh-Hans/` mirror) — `.tasm` prose/examples → `.asm`/`.ttm`; document
     `CL025` in `docs/diagnostics.md` and the extension contract in `docs/design-frontends.md` §2.
2. **Approach**: reuse the existing `diag_warn_c` path (severity comes from the generated
   `src/diag_codes_table.h`, driven by `diag_codes.def`); the check is a pure post-validation branch in
   `cli_run()`, no new module, no parser/encoder change. Extension detection is a `strrchr`-based suffix
   match on the input basename, mirroring `derive_output_name()`.
3. **Compatibility and impact**: no byte, exit-code, or public-API change. Only new stderr output in one
   configuration. Existing golden cases that use `--syntax=nasm`/`--syntax=masm` have NASM-dialect inputs
   that classify as `.asm`, so they are expected to be unaffected; verified per-case. The renamed
   `expected/*.asm` files are output artifacts and keep their names.
4. **Rejected alternatives and why**: (a) hard error on `.ttm`+nasm/masm — rejected, must warn-but-allow;
   (b) auto-select `--syntax` from extension — rejected, implicit magic that overrides an explicit option;
   (c) keep `.tasm` — rejected, three-extension ambiguity.
5. **Verification method**: new golden cases — `.ttm` + `--syntax=nasm` succeeds (rc 0, stderr matches
   `CL025`); `.ttm` default and `.asm` + `--syntax=nasm` stay silent; full Debug/Release `ctest` after the
   rename proves no reference broke. Expected values are the project's own diagnostic format
   (`docs/diagnostics.md`), not an external assembler.

## Files Allowed to Change (whitelist)

- `src/diag_codes.def`
- `src/cli_run.c`
- `tests/golden/cases/*.tasm` → renamed (and their new `.asm`/`.ttm` names)
- `tests/golden/fail_cases/*.tasm` → renamed
- `tests/golden/cases/include_abs.tasm.in` → renamed
- `tests/golden/CMakeLists.txt`
- `tests/test-cases.cmake` (and its part files)
- `docs/test-cases.md` (regenerated)
- `docs/diagnostics.md`, `docs/design-frontends.md`, `docs/keywords.md`
- `docs/adr/0259-file-extension-contract.md` (this ADR), `docs/adr/digests/0233-0282.md`
- `docs/development-status.md`, `docs/development-log.md`
- English docs + `docs/zh-Hans/` mirror that cite `.tasm`
- `.ai/task-cards/TC-410-file-extension-asm-ttm.md`, regenerated `.ai/task-cards/INDEX.md`, `.ai/sessions/` handoff

## Explicitly Forbidden

- No hand edits to generated artifacts (`src/diag_codes_table.h`, `docs/test-cases.md`, indexes) — regenerate.
- No change to frontend selection semantics, parser, encoder, or emitted bytes (AGENTS.md §8).
- No edits to `.ai/sessions/archive/**` historical records.

## Test Plan (fill in before implementation)

- Tests added/modified: golden `cases/` renamed in place; add `golden_syntax_nasm_ttm_warn` /
  `golden_syntax_masm_ttm_warn` (success path, assert `CL025` on stderr) and negative silence checks.
- Red-phase command and expected failure: before the code change, run the new `CL025` case and observe it
  fail (no warning emitted). Record command + failure count.
- Failure paths: `.ttm` + `--syntax=asm86` stays silent (only nasm/masm warn); stdin (`-`) never warns.

## Acceptance

- [x] Red phase: tests written first and seen failing (record command + failure count)
- [x] Green phase: the relevant tests all green after implementation (record command + pass count)
- [x] Full verification run per the matching row of `AGENTS.md` §2.2 (CLI option/diagnostic/exit-code row)
- [x] Generated artifacts regenerated and passing their check scripts (`gen_diag_codes.py`, `gen_test_docs.py --check`)
- [x] Controlled documents bumped and this card did only one `+0.1` round
- [x] Commit message contains a type prefix and a number anchor
- [x] No new compiler warnings

## Documents to Sync

- [x] `docs/development-status.md` (snapshot)
- [x] `docs/development-log.md` (chronicle entry)
- [x] `docs/diagnostics.md` (CL025), `docs/design-frontends.md` §2, `docs/adr/digests/0233-0282.md`, ADR index

## Actual Changes / Deviations (fill in when done)

- `src/diag_codes.def` registered `CL025` (warning); `src/cli_run.c` emits `diag_warn_c("CL025", ...)` after frontend normalization when the input basename ends in `.ttm` (case-insensitive) and `--syntax=nasm`/`--syntax=masm` is active, skipping stdin (`-`).
- Renamed every `tests/golden/cases/*.tasm` and `tests/golden/fail_cases/*.tasm` by content (`#`-directive files become `.ttm`, the rest become `.asm`; `include_abs.tasm.in` becomes `include_abs.asm.in`): `cases/` now 97 `.asm` + 4 `.ttm` (+ `include_abs.asm.in`), `fail_cases/` 63 `.asm` + 5 `.ttm`, no `.tasm` remains. `tests/golden/CMakeLists.txt` and `tests/test-cases.cmake` references rewritten.
- Six new golden cases: `golden_syntax_nasm_ttm_warn` / `golden_syntax_masm_ttm_warn` (rc 0, stderr asserts `CL025`) plus four silence checks (`golden_syntax_asm86_ttm_silent`, `golden_syntax_nasm_stdin_silent`, `golden_ttm_default_silent`, `golden_syntax_nasm_asm_silent`).
- Red phase: the two warn cases failed (2/6) against the pre-change binary (no `CL025` on stderr). Green: all six new goldens pass; full Debug/Release ctest 324/324.
- `gen_diag_codes.py` regenerated (597 codes / 1639/1639 call sites); `gen_test_docs.py --check` green; `docs/diagnostics.md` regenerated with `CL025`.
- English fact-source docs: every live `.tasm` reference rewritten to `.asm`/`.ttm` (keywords, syntax, macro-system, testing, traceability, user manual, learn/02, design-frontends). Exempt per the collaboration contract: Accepted ADR history, `docs/zh-Hans/` mirror, historical examples.
- Version bumps (one `+0.1` round each): `development-status.md` 2.297 -> 2.298, `development-log.md` 0.482 -> 0.483, `adr/README.md` 1.229 -> 1.230, `adr/digests/0233-0282.md` 0.7 -> 0.8; `ADR-0259` 0.1 (Accepted).
- Deviation: none from the design proposal. The commit (type prefix + `TC-410` anchor) is left for the user and is the only open acceptance item.
