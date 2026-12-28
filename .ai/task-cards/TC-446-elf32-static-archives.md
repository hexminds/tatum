---
task_id: TC-446
title: "ADR-0270 Slice B: ELF32 .a static archives in tatum-ar and tatum-link"
status: Done
owner: funnyddq
change_level: L2
adr: ADR-0270
created: 2026-12-27
completed: 2026-12-27
---

# TC-446 — ADR-0270 Slice B: ELF32 `.a` static archives in `tatum-ar` and `tatum-link`

## Goal & Traceability
- **ADR**: `ADR-0270` (Accepted, 2026-12-27) — Slice B
- **Scope**: Extend `tatum-ar` (`ar_elf_scan`) and `tatum-link` (`link_lib_resolve_elf`, `link_run_elf`) to handle ELF32 (`EM_386`, little-endian, `ET_REL`) static `.a` archives symmetrically with ELF64 (`ADR-0248`).

## Design Plan
1. **Files & changes**:
   - `src/ar/ar_elf.c`: branch on `EI_CLASS` (`buf[4] == 1` ELF32 `EM_386` vs `buf[4] == 2` ELF64 `EM_X86_64`) in `ar_elf_scan()`.
   - `src/link/link_lib.c`: allow `img->bits == 32 || img->bits == 64` in `link_lib_resolve_elf()` and validate member class/machine matches `img->bits`.
   - `src/link/link_main.c`: enable `resolve_elf_archive()` fallback for `img->bits == 32` in `link_run_elf()`.
   - `tests/unit/test_link_elf.c`: add `test_elf32_archive_pull()` and negative mismatched-class test.
2. **Approach**: Keep a single `AR_KIND_ELF` archive kind and validate class/machine consistency at link time (`LK030` on mismatch). Reuse existing `link_elf_load_mem()` which already dispatches ELF32.
3. **Compatibility & impact**: Existing ELF64 `.a` archives behave identically; 32-bit ELF `-l` now falls back to `lib<name>.a` when `.so` is not found.
4. **Rejected alternative**: Adding a separate `AR_KIND_ELF32` enum value — rejected as unnecessary duplication in `ar_coff.c` and archive writer logic.
5. **Verification**: `test_link_elf` (ELF32 archive pull byte-exact vs direct link, class mismatch `LK030`), `test_ar_lib`, full Debug/Release `ctest`.

## Deviations
None.
