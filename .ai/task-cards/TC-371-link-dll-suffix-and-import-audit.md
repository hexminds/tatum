---
card_id: TC-371
title: P23-M2 audit and fix bare -l <name>.dll search in PE/COFF linking
level: L0
status: Completed
owner: funnyddq
created: 2026-12-15
confirmed: 2026-12-15
completed: 2026-12-15
related_adr: [ADR-0219]
related_inv: [INV-01, INV-08]
---

# TC-371 P23-M2: Audit SDK-Free Linking & Fix `-l <name>.dll` Search in COFF/PE

## Goal

Close P23-M2 (`matum` SDK-free Windows DLL linking):
1. Verify `matum` `stage2.exe` linked with `tatum-link -L C:\Windows\System32 -l kernel32` (zero Windows SDK `.lib`) runs `matumc.mtm` and produces `stage2.asm == stage1.asm` (already verified: `rc=0`, SHA-256 match).
2. Fix `src/link/link_main.c` so bare `-l <name>.dll` (e.g. `-l kernel32.dll`) searches `-L` / `SystemRoot/System32` in COFF/PE mode just like in OMF mode, and free `dlls[n_dlls]` on load failure.
3. Add E2E regression coverage for `-l kernel32.dll` in `tests/link/pe64_e2e.py`.

## Basis

- `docs/plan/roadmap.md` §13 (Phase P23 M2)
- `src/link/link_main.c` (`resolve_dll`, OMF vs COFF/PE `-l` handling)

## Change Level & Rationale

L0: Unifies bare `.dll` suffix handling in `resolve_dll()` across OMF and COFF/PE without changing any CLI option or output format contract.

## Design Scheme (Required Before Coding)

### 1. Changes and Files

- `src/link/link_main.c`: Handle bare `has_dll_suffix(name)` inside `resolve_dll()` (strip `.dll` into a local copy before searching `-L` / `System32` / CWD), simplify the OMF caller to call `resolve_dll()` directly, and call `link_dll_free(&dlls[n_dlls])` on COFF/PE DLL load failure.
- `tests/link/pe64_e2e.py`: Add a `-l kernel32.dll` E2E link + run check.

### 2. Approach

Move the bare-`.dll` suffix stripping from the OMF caller (`link_main.c:577-584`) into `resolve_dll()` itself so both OMF and COFF/PE share one code path without duplication.

### 3. Compatibility & Impact

Existing `-l kernel32` and explicit-path `dir/foo.dll` behavior is unchanged; bare `-l kernel32.dll` now succeeds instead of failing with `LK006`.

### 4. Rejected Alternative

Duplicating the 7-line `.dll`-stripping block into the COFF/PE loop was rejected to avoid code duplication.

### 5. Verification

1. Add `-l kernel32.dll` check to `tests/link/pe64_e2e.py` and confirm it fails before the fix.
2. Apply fix, rebuild Debug/Release `tatum-link`, run `pe64_e2e.py` and Release/Debug `ctest`.

## Whitelist

- `src/link/link_main.c`
- `tests/link/pe64_e2e.py`
- `.ai/task-cards/TC-371-link-dll-suffix-and-import-audit.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/*`
- `.ai/sessions/INDEX.md`
- `docs/development-status.md`
- `docs/zh-Hans/development-status.md`
- `docs/development-log.md`
- `docs/zh-Hans/development-log.md`

## Actual Changes & Deviations

- `src/link/link_main.c`: Unified bare `.dll` suffix stripping inside `resolve_dll()` for both OMF and COFF/PE, and added `link_dll_free(&dlls[n_dlls])` on COFF/PE DLL load failure.
- `tests/link/pe64_e2e.py`: Added `-l kernel32.dll` E2E link + run test.
- Verified:
  - `pe64_e2e.py` failed before fix (`LK006`), passed in Debug and Release after fix.
  - Debug and Release `ctest -E "^web_demo_smoke$"`: 308/308 passed (`elf64_e2e`/`macho64_e2e`/`elf32_e2e` skipped on Windows).
  - SDK-free `matum` `stage2.exe` (`-L C:\Windows\System32 -l kernel32`) compiled `matumc.mtm` -> `stage2.asm == stage1.asm` (`rc=0`, SHA-256 `14553AE1B26044BA5661A54D7311D8D2AAF9D3CE1759D8DE996FB1A03A8DD047`).
