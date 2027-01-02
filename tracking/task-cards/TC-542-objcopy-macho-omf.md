---
card_id: TC-542
title: "tatum-objcopy Mach-O/OMF (P31 M4): lossless Mach-O 32/64 and OMF emitters, binary extraction, and archive rejection"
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
  - src/objtools/objld_macho.c
  - src/objtools/objst.h
  - src/objtools/objst_macho.c
  - src/objtools/objst_omf.c
  - src/objtools/objcopy_main.c
  - src/CMakeLists.txt
  - tests/objtools/objcopy_e2e.py
  - tests/objtools/README.md
  - docs/high-level-design.md
---

# TC-542 — `tatum-objcopy` Mach-O 32/64 & OMF (P31 M4)

## Goal

Implement milestone M4 of `ADR-0314` D7: add lossless Mach-O 32/64 and OMF (16-bit and 32-bit)
rewriting to `tatum-objcopy`, flat-binary extraction from Mach-O/OMF, Mach-O section/strip edits,
and explicit archive-rewriting rejection tests (`OC011`).

> Note on card numbering: `ADR-0314` D7 listed `TC-540` as a placeholder for M4; `TC-539` was
> assigned to the console crash fix, `TC-540` to M2, and `TC-541` to M3, so M4 takes `TC-542`.

## Design Proposal (AGENTS.md §2.1)

1. **Changes and files**:
   - `src/objtools/tobj.h`, `src/objtools/tobj.c`: add Mach-O lossless metadata fields
     (`macho_raw_word1`/`has_macho_raw` on `TobjReloc`; `macho_segname`, `macho_align_pow`,
     `macho_reserved1/2/3`, `macho_reloff` on `TobjSection`; `macho_cpusubtype`,
     `macho_symtab_raw`/`macho_symtab_n`, `macho_strtab_raw`/`macho_strtab_len` on `Tobj`) and
     `omf_modified` on `Tobj`. Free raw Mach-O buffers in `tobj_free()`.
   - `src/objtools/objld_macho.c`: record `o->big_endian`, `o->macho_cpusubtype`, per-section
     `macho_segname`/`macho_align_pow`/`macho_reserved1/2/3`/`macho_reloff`, raw relocation
     `word1` (using endian-aware `rd32`), and raw `LC_SYMTAB` nlist + string table slices.
   - `src/objtools/objst.h`, `src/objtools/objst_macho.c`: declare and implement
     `objst_emit_macho()` for Mach-O 32/64 (LE/BE). Preserves load command order, verbatim
     unknown commands, exact section offsets/relocs/symtab/strtab when unmodified (for
     byte-identical round-trips), and packs updated payloads/relocs/symtab when modified.
   - `src/objtools/objst_omf.c`: declare and implement `objst_emit_omf()`. Emits preserved raw
     OMF records verbatim when unmodified (`!o->omf_modified`), and rejects unsupported
     record-level mutations loudly with `OC010` instead of silently dropping records.
   - `src/objtools/objcopy_main.c`: enable `macho32`, `macho64`, `omf` targets and
     `Mach-O/OMF → binary` extraction; reject cross-format conversions with `OC010`; add
     `macho_compact_sections()` for `-j`/`-R`/`-S`/`-g` on Mach-O; track `macho_modified` and
     `omf_modified`; update `print_info()`.
   - `src/CMakeLists.txt`: add `objtools/objst_macho.c` and `objtools/objst_omf.c` to
     `tatum-objcopy`.
   - `tests/objtools/objcopy_e2e.py`, `tests/objtools/README.md`: add `macho64`/`macho32`
     byte-identical round-trips, `macho64 → binary`, Mach-O section/strip edits, `omf` 16/32-bit
     byte-identical round-trips, `omf → binary`, cross-format rejections (`OC010`), archive
     rejection (`OC011`), and optional `otool`/`dumpbin` cross-checks (skip when absent).
   - `docs/high-level-design.md`: document `objst_macho.c` and `objst_omf.c`.

2. **Approach**:
   - **Lossless Mach-O preservation**: keep `o->cmds[]` verbatim, keep raw `LC_SYMTAB` nlist and
     string tables verbatim, and keep raw packed relocation `word1` (`pcrel`, `length`, `extern`,
     `type`, `symbolnum`). When no structural edits occur, place payloads, relocations, symtab,
     and strtab at their original offsets so `tatum-objcopy a.o b.o` is byte-identical.
   - **Lossless OMF preservation**: `objld_omf.c` already validates every record and keeps
     `o->raw` / `o->omf_recs`. Emitting the raw bytes verbatim guarantees byte-identical
     round-trips for both 16-bit and 32-bit OMF modules (`THEADR`, `COMENT`, `LNAMES`, `SEGDEF`,
     `GRPDEF`, `PUBDEF`, `EXTDEF`, `COMDEF`, `LEDATA`, `LIDATA`, `FIXUPP`, `MODEND`).
   - **Archives**: per `ADR-0314` D6, archive rewriting is owned by `tatum-ar` and rejected by
     `tatum-objcopy` with `OC011`; `tatum-objdump` already inspects archive members.

3. **Compatibility and impact**:
   - Purely additive emitters (`objst_macho.c`, `objst_omf.c`) plus zero-initialized fields in
     `Tobj`/`TobjSection`/`TobjReloc`.
   - Existing `tatum`, `tatum-link`, `tatum-objdump`, ELF, and PE/COFF outputs are unchanged.
   - Reuses existing `OC001`–`OC012` diagnostic codes.

4. **Rejected alternatives and reasons**:
   - *Reconstruct Mach-O relocations from normalized `TobjReloc.type`/`sym` alone*: rejected
     because `pcrel` and `length` bits would be lost, breaking round-trip fidelity (D5).
   - *Synthesize new OMF records on every copy*: rejected because `COMENT`, `LIDATA`, and exact
     `LNAMES`/`FIXUPP` ordering would diverge from the input, violating D5.
   - *Add archive member rewriting to `tatum-objcopy`*: rejected per `ADR-0314` D6 (`tatum-ar`
     owns archives; `OC011`).

5. **Verification**:
   - `python tests/objtools/objcopy_e2e.py` (CTest: `objcopy_e2e`):
     - `macho64`/`macho32` byte-identical round-trips (`tatum -f macho64/macho32` → `tatum-objcopy`).
     - `macho64 → binary` and section edits (`--dump-section`, `--rename-section`,
       `--set-section-alignment`, `--update-section`, `-R`, `-S`).
     - `omf` 16-bit and 32-bit byte-identical round-trips and `omf → binary`.
     - Cross-format rejections (`macho64 → elf64`, `omf → elf32`, `OC010`).
     - Archive rewriting rejection (`tatum-ar` `.a` → `tatum-objcopy`, `OC011`).
     - Optional `otool` verification on Mach-O outputs when available.
   - `python tools/format.py ...` on touched C/H files.
   - `python tools/verify.py -c both --force`.

## DoD Checklist

- [x] `Tobj` and `objld_macho.c` preserve Mach-O header, section, reloc, and symtab metadata
- [x] `objst_macho.c` and `objst_omf.c` implemented with byte-identical round-trips
- [x] `objcopy_main.c` enables `macho32`/`macho64`/`omf`, Mach-O section/strip edits, and `OC010` on unsupported OMF edits
- [x] `objcopy_e2e.py` extended and passing for Mach-O, OMF, and archive rejection
- [x] `docs/high-level-design.md` and `tests/objtools/README.md` updated
- [x] `format.py` + `verify.py -c both --force` pass with 0 warnings (docs gates + `clang-format` + Debug 353/353 + Release 353/353 CTest passed)

## Deviations

- `objld_omf.c` did not previously assign `o->raw = data; o->raw_len = len;`; added those two lines so `objst_emit_omf()` can emit validated OMF modules verbatim.
- `objst_macho.c` uses `tatum_xmalloc` + `memset` instead of `tatum_xcalloc` (which is not part of `alloc.h`).
