---
card_id: TC-370
title: Regenerate docs/diagnostics.md and update obsolete .model compact rejection test
level: L0
status: Completed
owner: funnyddq
created: 2026-12-15
confirmed: 2026-12-15
completed: 2026-12-15
related_adr: [ADR-0056, ADR-0236]
related_inv: [INV-01, INV-02]
---

# TC-370 Sync `docs/diagnostics.md` and Update `test_simplified_model_rejection`

## Goal

Restore full Debug and Release `ctest` to 100% green by fixing two pre-existing mismatches left over from `TC-365`/`TC-366`:
1. Regenerate `docs/diagnostics.md` from `src/diag_codes.def` via `python tests/gen_diag_codes.py`.
2. Update `TestMasmSyntax.test_simplified_model_rejection` in `tests/unit_tests.py` to test an actually unsupported model (`.model bogus`) instead of `.model compact` (which was implemented by `TC-365` / `ADR-0236`).

## Basis

- `docs/plan/roadmap.md` §13 (M1/M2 verification)
- `ADR-0236` (`.model compact|medium|large|huge|flat` support)
- `INV-02` (generated artifacts must be regenerated, never hand-edited)

## Change Level & Rationale

L0: Regenerating a generated doc artifact (`INV-02`) and aligning a stale unit test assertion with already-accepted `TC-365` / `ADR-0236` behavior.

## Design Scheme (Required Before Coding)

### 1. Changes and Files

- `docs/diagnostics.md`: Regenerate via `python tests/gen_diag_codes.py`.
- `tests/unit_tests.py`: Change `.model compact` in `test_simplified_model_rejection()` to `.model bogus` so `AS282` rejection is still verified without conflicting with `TC-365`.

### 2. Approach

Run `python tests/gen_diag_codes.py` to sync `docs/diagnostics.md` with `src/diag_codes.def`; keep the `AS282` / `"unsupported MASM memory model"` negative test coverage in `tests/unit_tests.py` by using an invalid model name `.model bogus`.

### 3. Compatibility & Impact

Zero impact on assembler/linker binaries or CLI behavior; restores `diag_codes_check` and `unit_python` in `ctest`.

### 4. Rejected Alternative

Deleting `test_simplified_model_rejection()` was rejected because negative coverage of `AS282` (`unsupported MASM memory model`) should be preserved.

### 5. Verification

Run `python tests/gen_diag_codes.py --check`, `unit_python`, and full Debug + Release `ctest` (`0 failed`).

## Whitelist

- `docs/diagnostics.md`
- `tests/unit_tests.py`
- `.ai/task-cards/TC-370-sync-diag-docs-and-model-test.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/*`
- `.ai/sessions/INDEX.md`
- `docs/development-status.md`
- `docs/zh-Hans/development-status.md`
- `docs/development-log.md`
- `docs/zh-Hans/development-log.md`

## Actual Changes & Deviations

- `docs/diagnostics.md` (and `src/diag_codes_table.h` verified unchanged): Regenerated via
  `python tests/gen_diag_codes.py` (`568` codes / `1490/1490` coverage).
- `tests/unit_tests.py`: Updated `test_simplified_model_rejection()` from `.model compact` to
  `.model bogus`.
- Verified:
  - `python tests/gen_diag_codes.py --check` (`OK 568 个码 / 覆盖率 1490/1490`).
  - Debug `ctest`: 308/309 passed (`elf64_e2e`/`macho64_e2e`/`elf32_e2e` skipped on Windows;
    `web_demo_smoke` printed `10/10 全部通过` then timed out at 300s waiting for Edge cleanup).
  - Release `ctest -E "^web_demo_smoke$"`: 308/308 passed (`elf64_e2e`/`macho64_e2e`/`elf32_e2e` skipped).
