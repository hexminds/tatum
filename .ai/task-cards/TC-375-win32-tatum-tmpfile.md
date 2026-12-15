---
card_id: TC-375
title: Replace CRT tmpfile() with tatum_tmpfile() using GetTempPathA on Windows
level: L0
status: Completed
owner: funnyddq
created: 2026-12-15
confirmed: 2026-12-15
completed: 2026-12-15
related_adr: [ADR-0071]
related_inv: [INV-05, INV-08]
---

# TC-375 Replace CRT `tmpfile()` with `tatum_tmpfile()` (`BUG-057`)

## Goal

Fix `BUG-057`: when `tatum.exe` is launched via `CreateProcessA` (e.g. from `matum` `compiler_mtm -o`) with a minimal environment or non-writable drive root, MSVC CRT `tmpfile()` attempts to create files in `\` (`C:\`) and fails with `error[IO007]: cannot create temporary file`. Replace all `tmpfile()` calls in `src/preproc.c` and `src/preproc_stdmac.c` with `tatum_tmpfile()`, which uses `GetTempPathA` + `GetTempFileNameA` + `CreateFileA(FILE_FLAG_DELETE_ON_CLOSE)` on Windows.

## Basis

- Cross-repo report from `matum`: `compiler_mtm -o` via `CreateProcessA` -> `tatum.exe` hits `IO007`.
- `.ai/bug-log.md` `BUG-057`

## Change Level & Rationale

L0: Fixes Windows temporary file creation failure without changing CLI, output bytes, or public contracts.

## Design Scheme (Required Before Coding)

### 1. Changes and Files

- `src/outfile.h`, `src/outfile.c`: Add `FILE *tatum_tmpfile(void)` using `GetTempPathA` + `GetTempFileNameA` + `CreateFileA(FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE)` + `_open_osfhandle` + `_fdopen(..., "w+b")` on `_WIN32`, and `tmpfile()` on POSIX.
- `src/preproc.c`, `src/preproc_stdmac.c`: Replace all 3 `tmpfile()` calls with `tatum_tmpfile()`.
- `tests/unit_tests.py`: Add a Windows subprocess test running `tatum.exe` with minimal env (`SystemRoot` only) and verifying exit code 0 without `IO007`.

### 2. Approach

Reuse `src/outfile.c` (which already encapsulates `_WIN32` `<windows.h>`/`<io.h>`/`<fcntl.h>` file handling) to provide `tatum_tmpfile()` with automatic kernel delete-on-close semantics.

### 3. Compatibility & Impact

Zero change to generated object/binary bytes or CLI behavior; eliminates `IO007` under `CreateProcessA` / restricted environments.

### 4. Rejected Alternative

Replacing the intermediate file in `run_pipeline()` with an in-memory `FILE *` (`fmemopen`) was rejected because `fmemopen` is POSIX-only (`INV-05` / C11 on Windows lacks `fmemopen`).

### 5. Verification

1. Add minimal-env `tatum.exe` test in `tests/unit_tests.py` and confirm it fails with `IO007` before the fix.
2. Implement `tatum_tmpfile()`, rebuild Debug/Release, verify `unit_python` and full Debug/Release `ctest -E "^web_demo_smoke$"`.

## Whitelist

- `src/outfile.h`
- `src/outfile.c`
- `src/preproc.c`
- `src/preproc_stdmac.c`
- `tests/unit_tests.py`
- `.ai/task-cards/TC-375-win32-tatum-tmpfile.md`
- `.ai/task-cards/INDEX.md`
- `.ai/bug-log.md`
- `.ai/sessions/*`
- `.ai/sessions/INDEX.md`
- `docs/development-status.md`
- `docs/zh-Hans/development-status.md`
- `docs/development-log.md`
- `docs/zh-Hans/development-log.md`

## Actual Changes & Deviations

- `src/outfile.h`, `src/outfile.c`: Added `tatum_tmpfile()` and `tatum_tmpfile_near(hint_path)` on
  `_WIN32` trying `GetTempPathA`, `dirname(hint_path)`, and `"."` with `GetTempFileNameA` +
  `CreateFileA(FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE)` before falling back to
  `tmpfile()`.
- `src/preproc.c`, `src/preproc_stdmac.c`: Replaced all 3 `tmpfile()` calls with
  `tatum_tmpfile_near(output ? output : input_name)` / `tatum_tmpfile()`.
- `tests/unit_tests.py`: Added `test_tmpfile_minimal_env()`.
- Verified: `test_tmpfile_minimal_env` failed with `IO007` before the fix and passed in Debug/Release
  after; full Debug & Release `ctest -E "^web_demo_smoke$"` passed 308/308 (`elf64_e2e`/
  `macho64_e2e`/`elf32_e2e` skipped on Windows).
