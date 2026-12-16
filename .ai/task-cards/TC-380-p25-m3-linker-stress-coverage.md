---
card_id: TC-380
title: "P25-M3 linker stress & edge-case coverage (L0)"
level: L0
status: Completed
owner: funnyddq
created: 2026-12-17
confirmed: 2026-12-17
completed: 2026-12-17
---

# TC-380: P25-M3 Linker Stress & Edge-Case Coverage

## Goal

Close the P25-M3 acceptance criterion by adding regression coverage for the three
named areas that had no test: multi-function SEH `.pdata`/`.xdata`, COFF long
symbol names, and independent static + import COFF libraries resolved together.
This is pure test coverage (L0); the linker implementation already supports all
three cases — no product-code change was needed.

## Audit Result (read-only, before writing tests)

- `test_link_pe.c::test_pdata_seh`: one RUNTIME_FUNCTION, one `.xdata` record —
  multi-entry arrays were uncovered.
- `coff_name()` (`src/link/link_coff.c:57-87`) handles both `"/<offset>"` and
  `<0,0,0,0><offset>` long-name forms, but COFF unit tests only used 8-byte short
  names (`Exit`, `helper`).
- `test_coff_lib` packed object + short-import into one archive; `ar_e2e.py` had a
  single COFF64 archive. Two independent libraries passed to one
  `link_lib_resolve_coff(..., n_libs=2)` call were uncovered.

## Changes and Files

- `tests/unit/test_link_pe.c`: add `test_pdata_multi` (three RUNTIME_FUNCTIONs,
  two `.xdata` records; asserts Exception Directory size = 36, all nine ADDR32NB
  fields relocated to the expected RVAs, two-build byte equality) and
  `test_coff_two_libs` (one static obj library + one short-import library resolved
  together via `n_libs=2`, both symbols defined, PE built).
- `tests/unit/test_link_coff.c`: add `test_long_symbols` (both `"/4"` and
  `<zeros><offset=4>` forms resolve to the full name in the symbol table and the
  REL32 relocation; the stale short name no longer resolves).
- `tests/link/pe64_e2e.py`: add a two-`PROC FRAME` runtime SEH case — both functions
  are looked up via `RtlLookupFunctionEntry`; Exception Directory must hold >= 2
  entries. Verified with the real toolchain: source assembles rc=0 and emits
  `.pdata` size 24 (2 entries) / `.xdata` size 16.
- `tests/test-cases.cmake` + regenerated `docs/test-cases.md`: update the three
  affected case descriptions (test_link_coff 17→43 checks, test_link_pe 50→155,
  link_pe64_e2e P25-M3 scope).

## Approach / Rejected Alternatives

- Reused the existing in-memory COFF/archive builders rather than introducing
  fixture files: keeps these unit tests dependency-free on every host and matches
  the established `test_link_*` style.
- Rejected adding a real `.lib` file to the unit tests — that would require an
  external `tatum-ar` invocation and break the "no external tool" CONDITIONS
  contract; the file-level mixed-link path is already covered by `ar_e2e.py`.

## Verification

- `test_link_coff` 43/43, `test_link_pe` 155/155 (Debug), individual runs.
- Debug and Release full builds: zero new warnings; `ctest -E "^web_demo_smoke$"`
  **308/308** in both.
- All eight doc/budget gates pass (`check_docs`, `doc_version`, `gen_test_docs`,
  `gen_ai_index`, `format`, `context_budget`, `gen_diag_codes`, `check_insn_tables`).
- The one red phase during development was a self-inflicted false negative:
  a hand-written archive header with a wrong name field; fixed by reusing
  `ar_put_hdr`. No product defect was found.

## Whitelist

- `tests/unit/test_link_pe.c`
- `tests/unit/test_link_coff.c`
- `tests/link/pe64_e2e.py`
- `tests/test-cases.cmake`
- `docs/test-cases.md` (generated)

## Actual Changes & Deviations

(none — implementation matches the plan)
