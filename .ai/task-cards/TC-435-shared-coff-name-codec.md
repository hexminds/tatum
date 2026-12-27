---
card_id: TC-435
title: Share bounded COFF symbol/section Name codec in objfmt and fix divergent readers
level: L1
status: Done
owner: funnyddq
created: 2026-12-27
related_fr: [FR-38]
related_adr: []
related_task: []
---

# TC-435 Shared Bounded COFF Name Codec (`BUG-065`)

## Objective
Consolidate the three divergent COFF 8-byte Name field decoders (`link_coff.c:coff_name`, `nm_coff.c:coff_symbol_name`, `ar_coff.c` inline logic) into one bounded leaf decoder `objfmt_coff_name` in `src/objfmt/`, fixing `link_coff` reading past the declared string-table size when an entry is unterminated and making `tatum-ar` resolve `/N` long symbol names consistently with `tatum-link` and `tatum-nm`.

## Basis
- COFF `IMAGE_SYMBOL.Name` union (`Zeros: u32=0` + `Offset: u32 LE`) and section header `/decimal-offset` ASCII convention (`docs/design-object-files.md` §7/§13.1).
- Root-cause evidence read directly: `src/link/link_coff.c:58` `str_dup` without `memchr` bound; `src/ar/ar_coff.c:55` only checks `objfmt_rd32(sym) != 0`; `src/nm/nm_coff.c:17` strict `memchr` + `/N` digit validation.
- Recorded in `.ai/bug-log.md` as `BUG-065` (tatum `BUG-064` is already taken by the exec byte-store bug).

## Design Proposal (5 Elements)
1. **Change points and files**:
   - `src/objfmt/objfmt.h` and `src/objfmt/objfmt.c`: add `const char *objfmt_coff_name(const uint8_t *raw, const uint8_t *strtab, size_t str_size, char short_name[9])` returning a borrowed NUL-terminated string (into `strtab` or `short_name`) or NULL on invalid long name; pure C11 + `string.h`, lives in `tatum_util` (already linked by `tatum-link`, `tatum-ar`, `tatum-nm` and unit tests).
   - `src/link/link_coff.c`: `coff_name` becomes a thin wrapper calling `objfmt_coff_name` and `str_dup` on non-NULL (ownership unchanged).
   - `src/nm/nm_coff.c`: `coff_symbol_name` delegates to `objfmt_coff_name` (removing local duplicate logic).
   - `src/ar/ar_coff.c`: symbol scan uses `objfmt_coff_name`; on NULL reports existing code `AR002` via `bad_coff(path, "invalid COFF symbol name")`.
   - `tests/unit/test_ar_lib.c`: red tests — (a) `ar_coff_scan` resolves a `/4` long-name external symbol from string table rather than indexing `"/4"`; (b) `link_coff` rejects a string entry whose terminating NUL lies outside declared `str_size` (via `link_coff_load_mem` — needs `link_coff.c` not linked in `test_ar_lib`, so put (b) in `tests/unit/test_link_coff.c` where `link_coff.c` is linked, plus direct `objfmt_coff_name` boundary unit cases in `test_ar_lib.c` / `test_link_coff.c`).
   - `tests/unit/test_link_coff.c`: bounded string-table termination rejection test and direct `objfmt_coff_name` cases (short 8-byte non-NUL name, `<0><off>`, `/N`, `/foo` short fallback, bad offset, missing strtab, unterminated within `str_size`).
   - `.ai/bug-log.md`: append `BUG-065` entry with root cause, fix and verification.
   - `docs/high-level-design.md`: mention COFF name decoder in the `objfmt` bullet (single shared version bump with TC-433 handled by only bumping once relative to HEAD).
2. **Approach**:
   - Decode order: if `rd32(raw) == 0` -> long-name offset `rd32(raw+4)`; else if `raw[0]=='/'` and `raw[1]` is digit and digits end at NUL or byte 8 -> decimal offset; else inline short name (`memcpy` 8 bytes, `short_name[8]='\0'`). Long names require `strtab != NULL`, `4 <= off < str_size`, and `memchr(strtab+off, 0, str_size-off) != NULL`.
   - Overflow-safe decimal accumulation (return NULL on overflow beyond `UINT32_MAX`).
3. **Compatibility and impact**:
   - Valid object bytes, emitted object bytes and public API/CLI unchanged (`INV-07`, `INV-08`).
   - Malformed inputs: `link_coff` now rejects string entries unterminated inside `str_size` instead of over-reading; `ar` now resolves `/N` long symbol names (previously indexed `"/N"` text) and accepts `/foo` as short name. Diagnostic code `LK002`/`NM003`/`AR002` unchanged; no Golden files change.
4. **Rejected alternatives**: (a) returning allocated strings from `objfmt_coff_name` — rejected to keep `objfmt` allocator-free and leaf-simple (`str_dup` stays in `link_coff`); (b) only fixing `ar_coff` and `link_coff` locally without `objfmt` — rejected because three copies caused the divergence in the first place.
5. **Verification method**: expected values derived from Microsoft PE/COFF spec `IMAGE_SYMBOL` Name union and `tatum`'s own `lang_obj_coff.c` writer (`Zeros=0`+offset, section `/N`); NASM COFF reader semantics for long symbols (`<0><off>`). Red command: targeted build + `ctest -R "test_ar_lib|test_link_coff"` (record failing check names/count before implementation). Green: same module tests + `nm_e2e` + full Debug & Release `ctest` at closeout.

## Allowed Files (Whitelist)
- `src/objfmt/objfmt.h`
- `src/objfmt/objfmt.c`
- `src/link/link_coff.c`
- `src/nm/nm_coff.c`
- `src/ar/ar_coff.c`
- `tests/unit/test_ar_lib.c`
- `tests/unit/test_link_coff.c`
- `.ai/bug-log.md`
- `docs/high-level-design.md`

## Test Plan
- Red phase (before source change): run targeted ctest for `test_ar_lib` and `test_link_coff` and capture failing assertions (expected: `ar` `/4` symbol name resolves as `"/4"` instead of long name; `link_coff` accepts unterminated string table entry).
- Existing CTest names reused — no `tests/test-cases.cmake` change.

## Acceptance
- [x] Red failure captured before implementation (`test_link_coff` 3/46 failed; `test_ar_lib` 1/169 failed got `"/4"` want `"long_archive_fn"`)
- [x] Green module tests pass (`test_ar_lib` 169 checks, `test_link_coff` 61 checks, `nm_e2e`) and full Debug & Release `ctest` pass (329/329 each)
- [x] `python tools/format.py --check` passes on all 151 files; zero compiler warnings (`/W4`)

## Actual Changes / Deviations
- Added `objfmt_coff_name()` in `src/objfmt/objfmt.{h,c}` and delegated `link_coff.c`, `nm_coff.c`, and `ar_coff.c` to it.
- Added boundary tests in `tests/unit/test_link_coff.c` (43 → 61 checks) and `/4` long-name scan test in `tests/unit/test_ar_lib.c` (165 → 169 checks).
- Logged `BUG-065` in `.ai/bug-log.md` and updated `docs/high-level-design.md`.
- No deviations.
