---
card_id: TC-373
title: P23-M4 regression unit test, test-cases doc sync, and close Phase P23
level: L0
status: Completed
owner: funnyddq
created: 2026-12-15
confirmed: 2026-12-15
completed: 2026-12-15
related_adr: [ADR-0219, ADR-0237]
related_inv: [INV-01, INV-02]
---

# TC-373 P23-M4: Regression Unit Test, `test-cases.md` Sync, & Close Phase P23

## Goal

Close Phase P23 (`matum` full-chain self-hosting support):
1. Add `test_pdata_seh()` in `tests/unit/test_link_pe.c` verifying `.pdata`/`.xdata` read-only flags (`0x40000040`), PE32+ `DataDirectory[3]` (`IMAGE_DIRECTORY_ENTRY_EXCEPTION`), and `LINK_R_SECTION` 1-based output section mapping.
2. Update `link_pe64_e2e` in `tests/test-cases.cmake` to reflect the new `-L <SystemRoot>/System32`, `-l kernel32.dll`, and SEH `DataDirectory[3]`/`RtlLookupFunctionEntry` coverage, and regenerate `docs/test-cases.md`.
3. Mark Phase P23 (`M1`–`M4`) as Complete in `docs/plan/roadmap.md` and `docs/zh-Hans/plan/roadmap.md`.

## Basis

- `docs/plan/roadmap.md` §13 (Phase P23 M4)
- `AGENTS.md` §2.2 (`tests/test-cases.cmake` -> `gen_test_docs.py`)

## Change Level & Rationale

L0: Adds unit test coverage and synchronizes controlled test/roadmap documentation.

## Design Scheme (Required Before Coding)

### 1. Changes and Files

- `tests/unit/test_link_pe.c`: Add `test_pdata_seh()`.
- `tests/test-cases.cmake`, `docs/test-cases.md`: Update `link_pe64_e2e` description and regenerate `docs/test-cases.md`.
- `docs/plan/roadmap.md`, `docs/zh-Hans/plan/roadmap.md`: Mark P23 `Complete` (M1–M4).

### 2. Approach

Construct a minimal `LinkImage` with `.text`, `.pdata`, `.xdata`, and `.data`, apply `LINK_R_ADDR32NB` + `LINK_R_SECTION` relocations, write PE32+, and assert `DataDirectory[3]`, section flags (`0x40000040`), and resolved 1-based section index.

### 3. Compatibility & Impact

No production code changes; adds regression protection and closes P23 documentation.

### 4. Rejected Alternative

Skipping unit-level `.pdata`/`LINK_R_SECTION` checks and relying solely on Windows-only `pe64_e2e.py` was rejected because `test_link_pe` runs on all platforms.

### 5. Verification

Run `test_link_pe`, `python tests/gen_test_docs.py --check`, Debug/Release `ctest -E "^web_demo_smoke$"`, and all doc/budget/format gates.

## Whitelist

- `tests/unit/test_link_pe.c`
- `tests/test-cases.cmake`
- `docs/test-cases.md`
- `docs/plan/roadmap.md`
- `docs/zh-Hans/plan/roadmap.md`
- `.ai/task-cards/TC-373-p23-m4-regression-and-closeout.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/*`
- `.ai/sessions/INDEX.md`
- `docs/development-status.md`
- `docs/zh-Hans/development-status.md`
- `docs/development-log.md`
- `docs/zh-Hans/development-log.md`

## Actual Changes & Deviations

- `tests/unit/test_link_pe.c`: Added `test_pdata_seh()`.
- `tests/test-cases.cmake`, `docs/test-cases.md`: Updated `link_pe64_e2e` description and regenerated
  `docs/test-cases.md` (310 cases).
- `docs/plan/roadmap.md`, `docs/zh-Hans/plan/roadmap.md`: Updated to `v0.172`, marking P23 Complete
  (`TC-369`, `TC-371`, `TC-372`, `TC-373`).
- Verified: Debug & Release `test_link_pe`, `link_pe64_e2e`, `test_docs_sync` passed (3/3 each), and
  all doc/budget/format gates passed.
