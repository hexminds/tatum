---
card_id: TC-540
title: "tatum-objcopy core (P31 M2): ELF32/64 emitters, flat binary conversion, section payload ops, stripping, and OC diagnostics"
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
  - src/objtools/objld_elf.c
  - src/objtools/objst.h
  - src/objtools/objst_elf.c
  - src/objtools/objst_bin.c
  - src/objtools/objcopy_main.c
  - src/CMakeLists.txt
  - src/diag_codes.def
  - src/diag_codes_table.h
  - tests/gen_diag_codes.py
  - tests/objtools/objcopy_e2e.py
  - tests/objtools/README.md
  - tests/CMakeLists.txt
  - tests/test-cases.cmake
  - docs/diagnostics.md
  - docs/test-cases.md
  - docs/high-level-design.md
  - docs/zh-Hans/high-level-design.md
  - docs/traceability.md
---

# TC-540 — `tatum-objcopy` Core: ELF32/64 & Flat Binary (P31 M2)

## Goal

Implement milestone M2 of `ADR-0314` D7: build the standalone `tatum-objcopy` executable covering lossless ELF32/ELF64 same-format rewrite (byte-identical round-trip for `tatum`-emitted objects), ELF ↔ flat-binary conversion, section selection/attribute/payload operations, stripping (`-S`, `-g`, `--strip-unneeded`), and the `OC` diagnostic prefix.

> Note on card numbering: `ADR-0314` D7 listed `TC-538` as a placeholder for M2, which was already assigned to PE `-g/--emit-symtab` (`TC-538`) and the Windows console fix (`TC-539`); M2 therefore takes `TC-540`.

## Design Proposal (AGENTS.md §2.1)

1. **Changes and files**:
   - `src/objtools/tobj.h`: add `elf_type` (`uint16_t`), `elf_osabi` (`uint8_t`), `elf_abiversion` (`uint8_t`), and `elf_shstrndx` (`uint32_t`) to `Tobj` so ELF headers survive load/emit without loss.
   - `src/objtools/objld_elf.c`: record `e_type`, `e_ident[7]`, `e_ident[8]`, and `e_shstrndx` when loading ELF32/64.
   - `src/objtools/objst.h`: declare `objst_emit_elf()` and `objst_emit_bin()` sharing `TobjError` and `SBuf` output.
   - `src/objtools/objst_elf.c`: serialize `Tobj` back to ELF32/ELF64 (LE/BE) matching `tatum`'s canonical layout (`Ehdr` → section payloads aligned to `sh_addralign` → `Shdr[]` aligned to 8/4), preserving program headers when present.
   - `src/objtools/objst_bin.c`: flatten `SHF_ALLOC` / non-`NOBITS` sections (ordered by VMA/file offset) to a raw binary stream, with zero-padding between gaps.
   - `src/objtools/objcopy_main.c`: GNU-compatible option parser using shared `OptSpec`/`opt_next`; handles `-I`/`-O`/`-F`, `-B`, `-j`, `-R`, `--rename-section`, `--set-section-flags`, `--set-section-alignment`, `--add-section`, `--update-section`, `--dump-section`, `-S`, `-g`, `--strip-unneeded`, `-p`, `-i`, `--help`, `--version`, and `OC` diagnostics.
   - `src/CMakeLists.txt`: add `tatum-objcopy` target linking `tatum_util` (no assembler/linker dependency).
   - `src/diag_codes.def`, `tests/gen_diag_codes.py`: register `OC` prefix (`OC001`–`OC012`) and regenerate `src/diag_codes_table.h` and `docs/diagnostics.md`.
   - `tests/objtools/objcopy_e2e.py`, `tests/objtools/README.md`, `tests/CMakeLists.txt`, `tests/test-cases.cmake`: add `objcopy_e2e` and regenerate `docs/test-cases.md`.

2. **Approach**:
   - Reuse the existing `Tobj` model and `objld_*` loaders from `TC-537`. No changes to `lang_obj_*` or `LinkImage`.
   - **Section edits & index remapping**: when sections are removed (`-R`/`-j`) or stripped (`-S`/`-g`/`--strip-unneeded`), build an `old_idx → new_idx` map, drop orphaned relocation sections targeting removed sections, filter `.symtab` entries whose defining section was removed (keeping `STN_UNDEF`, `SHN_ABS`, `SHN_COMMON`, and remapping surviving `st_shndx`), update `sh_link`/`sh_info` and `e_shstrndx`, and rebuild `.shstrtab` (and `.symtab`/`.rela.*`/`.rel.*` if symbols or relocations changed).
   - **Round-trip fidelity**: when no section/symbol/relocation mutation is performed, `objst_elf.c` still emits every field from `Tobj` (not `memcpy(o->raw)`), placing sections in `Tobj.secs[]` order with the same alignment rule as `src/lang_obj_elf.c` so `tatum -f elf64` / `elf32` outputs round-trip byte-for-byte.
   - **Cross-format policy**: same-format ELF32→ELF32 / ELF64→ELF64, ELF→binary, and binary→ELF32/ELF64 (`-B i386|x86-64`) are supported in M2. Unimplemented targets (`win32`/`win64`/`macho32`/`macho64`/`omf`/`srec`/`ihex`) fail cleanly with `OC010` until M3–M5.
   - **CLI & exit codes**: `0` success, `1` runtime error, `2` usage error; stdout clean, diagnostics on stderr with `OC` prefix (`INV-06`, `INV-07`).

3. **Compatibility and impact**:
   - Purely additive executable (`tatum-objcopy`) plus 4 small metadata fields added to `Tobj` in `tobj.h` (zero-initialized by `tobj_init`). No existing Golden bytes, `tatum` CLI flags, or `tatum-objdump` output are affected.
   - `tatum-objcopy` install/CPack/`version_e2e.py` wiring is deferred to M6 per `ADR-0314` D7.

4. **Rejected alternatives and reasons**:
   - *Copy `o->raw` verbatim when unmodified*: rejected because it would bypass `Tobj` and fail to verify the lossless model invariant (`ADR-0314` D5).
   - *Reuse `lang_obj_elf.c` writer*: rejected per `ADR-0314` D3; `lang_obj_*` is shaped for assembler synthesis and lacks raw `sh_link`/`sh_info`/`entsize`, arbitrary section order, program headers, and unknown section passthrough.
   - *Implement PE/Mach-O/OMF/srec/ihex in the same card*: rejected per `ADR-0314` D7 staged milestones (M3–M5) to keep M2 focused and reviewable.

5. **Verification**:
   - `python tests/gen_diag_codes.py --check` (`OC` codes registered, 100% coverage).
   - `python tools/gen_test_docs.py --check`.
   - `python tests/objtools/objcopy_e2e.py` (CTest: `objcopy_e2e`):
     - ELF64 & ELF32 byte-identical round-trip (`tatum -f elf64/elf32` → `tatum-objcopy` → byte compare).
     - ELF64 → `binary` → verify extracted bytes against `.text`.
     - `binary` → ELF64 (`-I binary -O elf64 -B x86-64`) → inspect with `tatum-objdump -h`.
     - `-j` / `-R` section selection and removal (with relocation/symtab consistency checked via `tatum-objdump`).
     - `--rename-section`, `--set-section-flags`, `--set-section-alignment`.
     - `--add-section`, `--update-section`, `--dump-section`.
     - `-S`, `-g`, `--strip-unneeded`.
     - `--info`, `--help`, `--version`, and error paths (`OC001`, `OC002`, `OC004`, `OC010`).
   - Full `python tools/verify.py` (gates + Debug/Release builds + CTest).

## DoD Checklist

- [x] `Tobj` preserves `elf_type`, `elf_osabi`, `elf_abiversion`, `elf_shstrndx`
- [x] `objst_elf.c` and `objst_bin.c` implemented and byte-identical ELF64/32 round-trip verified
- [x] `objcopy_main.c` implements M2 CLI options and section/strip operations
- [x] `OC` diagnostic codes registered and generated artifacts synced
- [x] `objcopy_e2e` added, registered in CTest, and `docs/test-cases.md` regenerated
- [x] Build + `format.py` + `verify.py` pass with 0 warnings

## Deviations

*(None yet.)*
