---
card_id: TC-369
title: Fix use-after-free in resolve_dll() when -L matches <dir>/<name>.dll
level: L0
status: Completed
owner: funnyddq
created: 2026-12-15
confirmed: 2026-12-15
completed: 2026-12-15
related_adr: [ADR-0219]
related_inv: [INV-01, INV-08]
---

# TC-369 Fix Use-After-Free in `resolve_dll()` (`BUG-056`)

## Goal

Fix `BUG-056`: in `src/link/link_main.c` `resolve_dll()`, when `-L <dir>` is supplied and `<dir>/<name>.dll` exists, return `q` without freeing it first (eliminating the use-after-free in `link_dll_load_file()` and double-free `0xC0000374` `STATUS_HEAP_CORRUPTION` in `main()`).

## Basis

- `docs/plan/roadmap.md` §13 (Phase P23 M2)
- `.ai/bug-log.md` `BUG-056`

## Change Level & Rationale

L0: Bug fix in `tatum-link` `-L` DLL search path handling, restoring intended behavior with no CLI or format contract change.

## Design Scheme (Required Before Coding)

### 1. Changes and Files

- `src/link/link_main.c`: Fix `resolve_dll()` `-L` search loop so `file_exists(q)` returns `q` directly without `free(q)`.
- `tests/link/pe64_e2e.py`: Add an E2E check linking with `-L <SystemRoot>/System32 -l kernel32` and running the produced executable.

### 2. Approach

Mirror the existing `SystemRoot/System32` branch in `resolve_dll()` (`src/link/link_main.c:298-303`): if `file_exists(q)` is true, return `q` directly; otherwise compute `join3(paths->items[i], "/", name)`, `free(q)`, and return the joined path.

### 3. Compatibility & Impact

Zero impact on existing artifacts, CLI options, or Golden outputs; fixes crash/failure when `-L` is explicitly passed for DLL resolution.

### 4. Rejected Alternative

Copying `q` with `str_dup(q)` before `free(q)` was rejected as an unnecessary extra allocation when `q` is already heap-allocated for return.

### 5. Verification

1. Add `-L <SystemRoot>/System32 -l kernel32` link + run check in `tests/link/pe64_e2e.py` and confirm it fails before the fix.
2. Apply fix, rebuild Debug and Release, and run full Debug & Release `ctest`.
3. Verify `tatum-link.exe` links `matum`'s `bootstrap_test.obj` with `-L C:\Windows\System32 -l kernel32` (no Windows SDK `LIB`) and runs cleanly (`10 / 10 ALL TESTS PASSED`).

## Whitelist

- `src/link/link_main.c`
- `tests/link/pe64_e2e.py`
- `.ai/task-cards/TC-369-link-resolve-dll-uaf.md`
- `.ai/task-cards/INDEX.md`
- `.ai/bug-log.md`
- `.ai/sessions/*`
- `.ai/sessions/INDEX.md`
- `docs/development-status.md`
- `docs/zh-Hans/development-status.md`
- `docs/development-log.md`
- `docs/zh-Hans/development-log.md`

## Actual Changes & Deviations

- `src/link/link_main.c`: Updated `resolve_dll()` `-L` search loop to `if (file_exists(q)) return q;` before `free(q)`.
- `tests/link/pe64_e2e.py`: Added `-L <SystemRoot>/System32 -l kernel32` link + execution test.
- Verified:
  - `pe64_e2e.py` failed before fix (`UnicodeDecodeError` / `LK006`), passed in Debug and Release after fix.
  - Linker CTest suite (`-R "test_link_|link_pe"`, 10/10) passed in both Debug and Release.
  - SDK-free linking of `matum` `bootstrap_test.asm` (`10 / 10 ALL TESTS PASSED`) and `stage1.asm` -> `stage2.exe` (`rc=0`) via `-L C:\Windows\System32 -l kernel32`.
  - Note: Full `ctest` surfaced two pre-existing failures outside `TC-369` (`diag_codes_check` and `unit_python::test_simplified_model_rejection`).
