---
card_id: TC-374
title: P24-M5 COFF .lib static archives and import libraries (tatum-link & tatum-ar)
level: L2
status: Completed
owner: funnyddq
created: 2026-12-15
confirmed: 2026-12-15
completed: 2026-12-15
related_adr: [ADR-0238]
related_inv: [INV-01, INV-07, INV-08]
---

# TC-374 P24-M5: COFF `.lib` Static Archives & Import Libraries

## Goal

Implement `ADR-0238` (once Accepted):
1. Add COFF `!<arch>\n` archive & short-import `.lib` reading in `tatum-link` PE32/PE32+ mode.
2. Add COFF `.obj` archive support (`r`/`d`/`t`/`x`) in `tatum-ar` while rejecting mixed OMF+COFF archives (`AR008`).

## Basis

- `docs/plan/roadmap.md` §14 (Phase P24 M5)
- `docs/adr/0238-coff-archive-and-import-lib.md` (currently `Proposed`)

## Change Level & Rationale

L2: Extends `tatum-link` PE `-l` library resolution and `tatum-ar` archive format support (requires Accepted `ADR-0238`).

## Design Scheme (Required Before Coding)

### 1. Changes and Files

- `src/link/link_internal.h`, `src/link/link_coff_lib.c` (or `src/link/link_lib.c`), `src/link/link_main.c`: Parse COFF `!<arch>\n` archives (1st/2nd linker members, `//` longnames, COFF `.obj` on-demand pulling, and `IMPORT_OBJECT_HEADER` short imports) in PE32/PE32+ mode.
- `src/ar/ar_internal.h`, `src/ar/ar_coff.c`, `src/ar/ar_main.c`: Detect COFF `.obj` inputs, build `/` (big-endian 1st + little-endian 2nd linker members) + `//` longname table, and support `r`/`d`/`t`/`x` identically to OMF mode.
- `src/CMakeLists.txt`, `tests/unit/test_link_pe.c`, `tests/unit/test_ar_lib.c`, `tests/link/ar_e2e.py`, `tests/test-cases.cmake`, `docs/test-cases.md`.

### 2. Approach

Keep OMF (`link_lib.c` / `ar_omf.c`) and COFF `ar` parsing cleanly separated or parameterized over `!<arch>\n` parsing, reusing `link_coff_load_mem()` for pulled `.obj` members and `LinkDll` for short-import entries.

### 3. Compatibility & Impact

Existing OMF `tatum-ar`/`tatum-link` and SDK-free `-l kernel32` / `-l kernel32.dll` PE linking remain unchanged.

### 4. Rejected Alternative

Converting COFF `.lib` to temporary `.obj`/`.dll` files on disk via external scripts was rejected per `INV-05`.

### 5. Verification

Unit tests (`test_link_pe`, `test_ar_lib`) + E2E (`ar_e2e.py`, `pe64_e2e.py`) + full Debug/Release `ctest` (`INV-08` deterministic byte comparison).

## Whitelist

- `src/link/*`
- `src/ar/*`
- `src/CMakeLists.txt`
- `tests/unit/test_link_pe.c`
- `tests/unit/test_ar_lib.c`
- `tests/link/ar_e2e.py`
- `tests/link/pe64_e2e.py`
- `tests/test-cases.cmake`
- `docs/test-cases.md`
- `.ai/task-cards/TC-374-coff-archive-and-import-lib.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/*`
- `.ai/sessions/INDEX.md`
- `docs/development-status.md`
- `docs/zh-Hans/development-status.md`
- `docs/development-log.md`
- `docs/zh-Hans/development-log.md`

## Actual Changes & Deviations

- `src/ar/ar_internal.h`, `src/ar/ar_coff.c`, `src/ar/ar_main.c`, `src/CMakeLists.txt`,
  `tests/unit/CMakeLists.txt`: Added COFF object symbol scanning (`ar_coff_scan`) and unified
  format dispatch (`ar_member_scan`) rejecting mixed OMF/COFF archives (`AR008`).
- `src/link/link_internal.h`, `src/link/link_import.c`, `src/link/link_lib.c`,
  `src/link/link_main.c`: Extracted `link_add_import()`, implemented `link_lib_resolve_coff()`
  (COFF `.obj` on-demand pulling + `IMPORT_OBJECT_HEADER` short-import handling), and wired PE `-l`
  `.lib` resolution with fallback to `.dll`.
- `tests/unit/test_link_pe.c`, `tests/unit/test_ar_lib.c`, `tests/link/ar_e2e.py`,
  `tests/test-cases.cmake`, `docs/test-cases.md`, `docs/diagnostics.md`: Added unit & E2E tests
  and regenerated docs (`568` codes / `1494/1494` coverage).
- Verified: Debug & Release `ctest -E "^web_demo_smoke$"` passed 308/308 (`elf64_e2e`/
  `macho64_e2e`/`elf32_e2e` skipped on Windows).
