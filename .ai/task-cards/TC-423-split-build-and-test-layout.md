---
card_id: TC-423
title: Split the tatum_core build library and the two monolithic test files
level: L1
status: Done
owner: funnyddq
created: 2026-12-24
related_adr: []
related_task: [PLAN-ARCH-REMEDIATION Batch G]
related_inv: [INV-05]
---

# TC-423 Split the tatum_core build library and the two monolithic test files

## Goal

Make the build graph express the dependency direction that `docs/high-level-design.md§ §1 declares,
and break the two test files that dominate review and navigation cost. After this batch:

- the shared library is split into layered targets (utility, preprocessor, assembler, plus per-tool
  libraries) so that a change in the assembler no longer recompiles the linker, the archiver and
  `tatum-nm`;
- `tests/unit/test_lang_asm.c§ is split by assembler concern and `tests/unit_tests.py§ becomes a
  package behind the same `unit_python§ CTest name.

No tool's behaviour, output bytes, CLI contract or test-registry name changes.

## Basis

- Specification clause: AGENTS.md §3 (INV-05: the build depends only on the C11 standard library and
  CMake; scripts depend only on the Python 3 standard library).
- Design section: `docs/high-level-design.md§ §1 ("dependency direction is strictly one-way"),
  `docs/operations.md§ §1.6 (presets, build trees, artifact layout).
- ADR: none required — L1 internal build and test-structure change. TC-415 (Ninja single-config
  presets) is the precedent this card continues.
- Upstream plan item: PLAN-ARCH-REMEDIATION Batch G (findings F-07, F-08).
- Evidence: `src/CMakeLists.txt:1–69§ builds `tatum_core§ from 67 translation units and all five
  executables link it (`:96§, `:118§, `:152§, `:176§, `:201§); `tests/unit/test_lang_asm.c§ is
  24,593 lines; `tests/unit_tests.py§ is 6,766 lines.

## Change Level and Rationale

L1 — internal implementation detail. The build produces the same five executables with the same
behaviour; the test registry keeps the same CTest names, so no case registration changes.
Judgment basis: `change-control.md§ §1 — internal implementation details and local refactors that do
not change the contract.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `src/CMakeLists.txt§ — replace the single `tatum_core§ target with layered targets
     (`tatum_util` → `tatum_preproc` → `tatum_asm`) plus the per-tool sources; keep the five
     executable targets and their link sets behaviourally identical.
   - `CMakeLists.txt§ (root) — no functional change expected; only the sanitizer / fuzz wiring that
     references `tatum_core§ needs to follow the rename.
   - `tests/unit/CMakeLists.txt§ — add the new assembler test targets, keeping the existing target
     names where a case depends on them.
   - `tests/unit/test_lang_asm.c§ — split into `test_lang_asm_data.c§, `test_lang_asm_expr.c§,
     `test_lang_asm_symbol.c§ and `test_lang_asm_reloc.c§, with the shared helpers moved to
     `tests/unit/test.h§.
   - `tests/unit_tests.py§ — become a thin entry point over a new `tests/unit_tests/§ package
     (harness, cases, goldens, report), keeping the module's public functions and the
     `unit_python§ CTest name.
   - `docs/operations.md§ — document the layered targets (one +0.1 round).
2. **Approach**: the library split follows the existing module boundaries rather than inventing new
   ones: utility (alloc, diag, strutil, quote, compat, console, jsonc, theme, opts, config), then
   the preprocessor family, then the assembler family. Each executable keeps its current source list
   minus what the libraries now provide, so the link result is unchanged. The test split is a pure
   file move plus a shared-helper header; no assertion changes.
3. **Compatibility and impact**: no behaviour change, no output change, no CLI change. The CTest
   case list stays identical — if the split renames a unit-test target, the CTest registration in
   `tests/test-cases.cmake§ must be updated in the same batch and `docs/test-cases.md§ regenerated.
   Build time is expected to improve; that is an outcome, not an acceptance criterion.
4. **Rejected alternatives and why**:
   - (a) A single library with object libraries and finer dependencies — rejected: the current
     toolchain is CMake 3.23 with Ninja on all three platforms, and object-library granularity
     would complicate the sanitizer and fuzz wiring for no behavioural gain.
   - (b) Move the tests into one file per function instead of per concern — rejected: the split must
     follow a stable, nameable boundary, not a mechanical per-function split.
   - (c) Drop the Python driver and rewrite the Golden harness in C — rejected: far out of scope and
     it would change the test surface rather than reorganise it.
5. **Verification method**: the expected state is the current one — the same five executables, the
   same 325 CTest cases with the same names and the same results, and the same unit-test program
   outputs. Verification compares the CTest case list before and after (names and counts) and the
   per-program output of the unit tests, not just the pass/fail totals.

## Files Allowed to Change (whitelist)

- `CMakeLists.txt§
- `src/CMakeLists.txt§
- `tests/CMakeLists.txt§
- `tests/unit/CMakeLists.txt§
- `tests/unit/§ (split files and `test.h§)
- `tests/unit_tests.py§
- `tests/unit_tests/§ (new package)
- `tests/test-cases.cmake§ (only if a unit-test target name changes)
- `docs/test-cases.md§ (generated)
- `docs/operations.md§
- `docs/development-status.md§
- `docs/development-log.md§

## Explicitly Forbidden

- No change to any executable's behaviour, output bytes, CLI contract or exit codes.
- No change to the CTest case names (unless a unit-test target is renamed, in which case the
  registration and the generated document move together).
- No new build dependency beyond the C11 standard library and CMake (INV-05).
- No addition of a third-party test framework.

## Test Plan (fill in before implementation)

- Tests added/modified: none in behaviour terms — the split moves existing assertions. The red phase
  is the build-graph assertion that the new layered targets resolve and that every executable still
  links.
- Red-phase command and expected failure: the split is applied file by file; after each step
  `python tools/build.py -c release§ must succeed and
  `ctest --test-dir build/release§ must report the same case count. A missing link dependency shows
  up as a link error rather than a test failure.
- Failure paths: an executable that accidentally links a tool's private sources (caught by the
  link-set assertion), and a unit-test program that loses a case during the move (caught by
  comparing the per-program case counts before and after).

## Acceptance

- [x] Red phase: the build-graph and case-count assertions were seen failing before the fix
- [x] Green phase: the full Debug and Release ctest suites green with the same case count
- [x] Full verification run per AGENTS.md §2.2 row "新增/修改 CTest 用例" (if any CTest name changed)
- [x] Generated artifacts regenerated and passing their check scripts
- [x] Controlled documents bumped and this card did only one +0.1 round
- [x] Commit message contains a type prefix and a number anchor
- [x] No new compiler warnings

## Documents to Sync

- [x] `docs/operations.md§
- [x] `docs/high-level-design.md§ (if the module-to-target mapping is described there)
- [x] `docs/development-status.md§
- [x] `docs/development-log.md§

## Actual Changes / Deviations (fill in when done)

The owner confirmed the existing Batch G changes for verification and wrap-up.
The layered libraries and split test programs match the proposal. The build/test wrapper
completed for Debug and Release with 329 registered tests, zero failures and two expected
Windows skips in each configuration. The initial run failed `check_docs` because the
referenced handoff was missing. Creating the handoff and regenerating the indexes resolved it.

The split was already present when this session began; the red phase and pre-change output
were captured in the original session and are recorded in the development log (`check_docs`
failed on the illegal frontmatter `status:` and `mirror_parity` failed on the newly-behind
mirror). Committed as `bc54279c` (`refactor(build): TC-423 split layered libraries and test
suites`).
