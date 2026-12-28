---
task_id: TC-448
title: "ADR-0270 Slice D: ELF64 GOT-family relocations and .got synthesis"
status: Done
owner: funnyddq
change_level: L2
adr: ADR-0270
created: 2026-12-27
completed: 2026-12-27
---

# TC-448 — ADR-0270 Slice D: ELF64 GOT-family relocations and `.got` synthesis

## Goal & Traceability
- **ADR**: `ADR-0270` (Accepted, 2026-12-27) — Slice D
- **Scope**: Replace `LK016` rejection of `R_X86_64_GOTPCREL` (9), `R_X86_64_GOTPCRELX` (41), `R_X86_64_REX_GOTPCRELX` (42), `R_X86_64_GOTPC32` (26), and `R_X86_64_GOTOFF64` (25) with synthesized `.got` section slots in `src/link/link_elf.c` and `src/link/link_elf_out.c`.

## Design Plan
1. **Files & changes**:
   - `src/link/link_internal.h`: add `LINK_R_GOTPCREL`, `LINK_R_GOTPC32`, `LINK_R_GOTOFF64` to `LinkRelocKind`; add `LinkGotEntry` (`sym`, `slot_off`) array on `LinkImage`.
   - `src/link/link_image.c`: free `img->got_entries` in `link_image_free()`.
   - `src/link/link_elf.c`: accept `GOTPCREL`/`GOTPCRELX`/`REX_GOTPCRELX`/`GOTPC32`/`GOTOFF64` in `reloc_kind()`.
   - `src/link/link_elf_out.c`: add `".got"` to `k_order` (R+W segment); synthesize `.got` entries in `link_elf_layout()`; patch `.got` slot values and apply `GOTPCREL`/`GOTPC32`/`GOTOFF64` formulas in `link_elf_relocs_apply()`.
   - `tests/unit/test_link_elf.c`: switch `test_errors()` `LK016` check to still-unsupported `R_X86_64_GOT64` (27), and add `test_elf64_got_relocs()` verifying `.got` slot contents and all three formulas.
2. **Approach**: Static GOT synthesis inside existing `.text`/R+W `PT_LOAD` segment layout with zero external toolchain dependencies.
3. **Compatibility & impact**: Existing non-GOT ELF executables are byte-for-byte unchanged. Per `ADR-0270` §4, `test_errors()` moves its `LK016` negative check from `GOTPCREL` (now supported) to `GOT64` (still unsupported).
4. **Rejected alternative**: Emitting `R_X86_64_GLOB_DAT` dynamic relocations for `-shared`/PIE — deferred to Wave 3 (`-shared`/PIE ADR).
5. **Verification**: `test_link_elf` (positive GOT layout + slot values + negative `GOT64` `LK016`), full Debug/Release `ctest`.

## Deviations
None.
