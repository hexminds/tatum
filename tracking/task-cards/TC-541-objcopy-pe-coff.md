---
card_id: TC-541
title: "tatum-objcopy PE/COFF (P31 M3): lossless COFF/PE emitter, section/strip edits, and PE image header options"
level: L2
status: Done
owner: funnyddq
created: 2027-01-02
updated: 2027-01-02
related_fr: [FR-108]
related_inv: [INV-01, INV-02, INV-03, INV-06, INV-07, INV-08]
related_adr: [ADR-0314]
related_bugs: []
whitelist:
  - src/objtools/tobj.h
  - src/objtools/tobj.c
  - src/objtools/objld_coff.c
  - src/objtools/objst.h
  - src/objtools/objst_coff.c
  - src/objtools/objcopy_main.c
  - src/CMakeLists.txt
  - tests/objtools/objcopy_e2e.py
  - tests/objtools/README.md
  - docs/high-level-design.md
---

# TC-541 — `tatum-objcopy` PE/COFF Objects & PE Image Header Options (P31 M3)

## Goal

Implement milestone M3 of `ADR-0314` D7: add lossless PE/COFF object (`win32`/`win64`) and PE image (`PE32`/`PE32+`) rewriting to `tatum-objcopy`, flat-binary extraction from COFF/PE, COFF section/strip edits, and PE optional header options.

> Note on card numbering: `ADR-0314` D7 listed `TC-539` as a placeholder for M3, which was already assigned to the Windows console crash fix (`TC-539`), and `TC-540` was assigned to M2; M3 therefore takes `TC-541`.

## Design Proposal (AGENTS.md §2.1)

1. **Changes and files**:
   - `src/objtools/tobj.h`, `src/objtools/tobj.c`: add COFF/PE lossless metadata fields (`coff_vsize`, `coff_linenum_off`, `coff_n_linenum` on `TobjSection`; `coff_symtab_raw`/`coff_symtab_n`, `coff_strtab_raw`/`coff_strtab_len`, `pe_dos_stub`/`pe_dos_stub_len`, `pe_opt_raw`/`pe_opt_len` on `Tobj`) and free them in `tobj_free()`.
   - `src/objtools/objld_coff.c`: fix `o->bits` overwrite for 64-bit COFF objects (`win64`/`arm64`), capture COFF `Characteristics` in `o->file_flags`, capture raw symbol/aux table and string table, capture section linenumber fields and PE `vsize`, and capture DOS stub + raw Optional Header bytes for PE images.
   - `src/objtools/objst.h`, `src/objtools/objst_coff.c`: declare and implement `objst_emit_coff()` for both COFF relocatable objects (canonical `Header → SecHdrs → Data → Relocs → Symtab → Strtab` layout matching `src/lang_obj_coff.c`) and PE32/PE32+ images (preserving DOS stub, optional header, section file offsets/alignments, and optional COFF symbol table).
   - `src/objtools/objcopy_main.c`: enable `win32`/`win64` targets and `COFF/PE → binary` conversion, reject cross-format conversions with `OC010`, add COFF section flag/alignment/removal/strip handling, and add PE header CLI options (`--subsystem`, `--image-base`, `--file-alignment`, `--section-alignment`, `--set-start`, `--major-os-version`, `--minor-os-version`, `--major-image-version`, `--minor-image-version`, `--major-subsystem-version`, `--minor-subsystem-version`, `--dll-characteristics`).
   - `src/CMakeLists.txt`: add `objtools/objst_coff.c` to the `tatum-objcopy` target.
   - `tests/objtools/objcopy_e2e.py`, `tests/objtools/README.md`: add `win64`/`win32` byte-identical round-trip tests, `win64 → binary`, COFF section/strip ops, PE image round-trip + header option edits (using `tatum-link`), and cross-format rejection (`OC010`).
   - `docs/high-level-design.md`: document `objst_coff.c` alongside `objst_elf.c`/`objst_bin.c`.

2. **Approach**:
   - **Lossless COFF symbol/aux preservation**: COFF relocations index into the raw 18-byte symbol table including auxiliary records (`.file`, section definitions, weak externals). Keeping `coff_symtab_raw` + `coff_strtab_raw` verbatim guarantees byte-identical round-trips even with `-g` CodeView debug info, COMDAT sections, and long names, without complicating `TobjSymbol` (which `tatum-objdump -t` already consumes).
   - **Lossless PE image preservation**: keep `pe_dos_stub` and `pe_opt_raw` verbatim; patch only the fields controlled by header options (or recomputed `NumberOfSections`, `SizeOfHeaders`, `SizeOfImage`, `AddressOfEntryPoint`) when emitting.
   - **Section edits & stripping on COFF**: when `-R`/`-j`/`-g`/`-S` mutates COFF sections, compact `o->secs[]`, drop symbols pointing to removed sections (Wait: keep raw symbol indices consistent by rewriting `secno` for surviving sections and zeroing/dropping removed section symbols; update relocations referencing surviving symbols), and rebuild `coff_strtab_raw` when names longer than 8 bytes are added or renamed.
   - **Same-format & flat-binary policy**: `win32 → win32`, `win64 → win64`, `win32/win64 → binary` are supported. Cross-format object conversion (`win64 → elf64`, `win32 → win64`, etc.) fails with `OC010`.

3. **Compatibility and impact**:
   - Purely additive emitter (`objst_coff.c`) plus zero-initialized fields in `Tobj`/`TobjSection` and fixing `o->bits` for 64-bit COFF objects in `objld_coff.c`.
   - No existing `tatum`, `tatum-link`, or `tatum-objdump` output bytes change (Wait: check `objdump_e2e` for COFF objects where `o->bits` now correctly reports 64 for `x86-64`!).
   - No new diagnostic codes needed: reuses existing `OC001`–`OC012` codes from `TC-540`.

4. **Rejected alternatives and reasons**:
   - *Reconstruct COFF auxiliary symbol records from `TobjSymbol` alone*: rejected because `TobjSymbol` intentionally skips aux records for `objdump` reporting, so reconstructing `.file` aux, section checksum/COMDAT aux, and raw relocation symbol indices would be lossy.
   - *Reuse `lang_obj_coff.c` writer*: rejected per `ADR-0314` D3; it is assembler-IR-shaped and cannot emit PE images, arbitrary timestamps/characteristics, or unknown sections.
   - *Implement Mach-O/OMF emitters in the same card*: deferred to M4 per `ADR-0314` D7.

5. **Verification**:
   - `python tests/objtools/objcopy_e2e.py` (CTest: `objcopy_e2e`):
     - `win64` and `win32` COFF object byte-identical round-trip (`tatum -f win64/win32` → `tatum-objcopy` → exact byte compare).
     - `win64 → binary` extraction verified against `.text`.
     - `win64` section ops (`-j`, `-R`, `--rename-section`, `--set-section-flags`, `--set-section-alignment`, `--add-section`, `--update-section`, `--dump-section`, `-S`, `-g`).
     - PE32+ image (`tatum -f win64` → `tatum-link`) round-trip and header edits (`--subsystem`, `--image-base`, `--file-alignment`, `--section-alignment`, `--major-os-version`, `--minor-os-version`, `--major-image-version`, `--minor-image-version`, `--major-subsystem-version`, `--minor-subsystem-version`, `--set-start`), inspected via `tatum-objdump -f -p`.
     - Cross-format rejection (`win64 → elf64`, `OC010`).
   - `python tools/format.py ...` on touched C/H files.
   - `python tools/verify.py -c both --force` (gates + Debug/Release build + full CTest including `objdump_e2e` and `objcopy_e2e`).

## DoD Checklist

- [x] `Tobj` and `objld_coff.c` preserve COFF raw symtab/strtab, linenum/vsize, file flags, PE DOS stub, and PE optional header
- [x] `objst_coff.c` implemented and byte-identical `win64`/`win32` round-trip verified
- [x] `objcopy_main.c` enables `win32`/`win64`, COFF section/strip edits, and PE header options
- [x] `objcopy_e2e.py` extended and passing for COFF/PE cases
- [x] `docs/high-level-design.md` and `tests/objtools/README.md` updated
- [x] `format.py` + `verify.py -c both --force` pass with 0 warnings

## Deviations

*(None yet.)*
