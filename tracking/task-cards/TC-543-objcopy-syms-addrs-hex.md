---
card_id: TC-543
title: "tatum-objcopy symbol ops, addresses/padding, and srec/ihex (P31 M5)"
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
  - src/objtools/objst.h
  - src/objtools/objst_bin.c
  - src/objtools/objst_srec.c
  - src/objtools/objst_ihex.c
  - src/objtools/objcopy_main.c
  - src/CMakeLists.txt
  - tests/objtools/objcopy_e2e.py
  - tests/objtools/README.md
  - docs/high-level-design.md
---

# TC-543 — `tatum-objcopy` Symbol Ops, Addresses/Padding & `srec`/`ihex` (P31 M5)

## Goal

Implement milestone M5 of `ADR-0314` D7: add symbol-class and renaming operations, address and
padding edits, and Motorola S-Record (`srec`) / Intel HEX (`ihex`) output emitters to
`tatum-objcopy`.

> Note on card numbering: `ADR-0314` D7 listed `TC-541` as a placeholder for M5; `TC-542` landed
> M4 (Mach-O/OMF), so M5 takes `TC-543`.

## Design Proposal (AGENTS.md §2.1)

1. **Changes and files**:
   - `src/objtools/objst.h`: add `ObjEmitOpts` (`has_pad_to`, `pad_to`, `gap_fill`),
     `objst_emit_bin_opts()`, `objst_emit_srec()`, and `objst_emit_ihex()`.
   - `src/objtools/objst_bin.c`: implement `objst_emit_bin_opts()` honoring `gap_fill` for
     inter-section gaps and `pad_to` for trailing padding; keep `objst_emit_bin()` delegating with
     `NULL`.
   - `src/objtools/objst_srec.c`: new pure emitter for Motorola S-Record (`S0` header, `S1`/`S2`/
     `S3` data records up to 16 bytes, `S9`/`S8`/`S7` termination record, one's complement checksum,
     LF endings, `gap_fill`/`pad_to` support, loud `010` error for addresses > 32 bits).
   - `src/objtools/objst_ihex.c`: new pure emitter for Intel HEX (`04` extended linear address,
     `00` data records up to 16 bytes within 64 KiB pages, optional `05` start linear address when
     `entry != 0`, `01` EOF record, two's complement checksum, LF endings, `gap_fill`/`pad_to`
     support, loud `010` error for addresses > 32 bits).
   - `src/objtools/objcopy_main.c`:
     - Wire `-O srec` / `-O ihex` and update `print_info()` / `usage()`.
     - Add symbol-class options (`-N/--strip-symbol`, `-K/--keep-symbol`,
       `-G/--keep-global-symbol`, `-L/--localize-symbol`, `-W/--weaken-symbol`,
       `--globalize-symbol`, `--strip-unneeded-symbol`) with repeatable and `@file` support.
     - Add renaming options (`--redefine-sym`, `--redefine-syms`, `--prefix-symbols`,
       `--prefix-sections`).
     - Extend `elf_compact_sections()` to apply symbol edits, partition kept symbols into
       `[STB_LOCAL ... | non-local ...]` to preserve the ELF `sh_info` invariant, and remap
       `.rela.*`/`.rel.*` symbol indices.
     - Add address/padding options (`--change-addresses`, `--change-section-address`, `--pad-to`,
       `--gap-fill`).
     - Reject unsupported symbol-class edits on non-ELF containers loudly with `OC010` instead of
       silently ignoring them.
   - `src/CMakeLists.txt`: add `objtools/objst_srec.c` and `objtools/objst_ihex.c` to
     `tatum-objcopy`.
   - `tests/objtools/objcopy_e2e.py`, `tests/objtools/README.md`: add tests for every symbol op
     (`-N`, `-K`, `-G`, `-L`, `-W`, `--globalize-symbol`, `--strip-unneeded-symbol`,
     `--redefine-sym`, `--redefine-syms`, `--prefix-symbols`, `--prefix-sections`, `@file`),
     address/padding edits (`--change-addresses`, `--change-section-address`, `--pad-to`,
     `--gap-fill`), `srec` and `ihex` encoding verification (checksums, record types, entry,
     padding), and non-ELF symbol-op rejection (`OC010`).
   - `docs/high-level-design.md`: document `objst_srec.c` and `objst_ihex.c`.

2. **Approach**:
   - Keep `objst_srec.c` and `objst_ihex.c` as pure leaf serializers over `Tobj`, reusing the same
     loadable-section selection and VMA sorting semantics as `objst_bin.c`.
   - Enforce ELF's local-before-global symbol-table ordering inside `elf_compact_sections()` using
     a two-pass emit so `-L`, `-G`, and `--globalize-symbol` always yield valid ELF objects with
     accurate `sh_info` and remapped relocations.
   - Apply `--change-addresses` and `--change-section-address` to `Tobj` before emitting so
     `binary`, `srec`, `ihex`, and `elf` all see updated addresses uniformly.

3. **Compatibility and impact**:
   - Purely additive emitters and CLI flags; existing byte-identical round-trips for ELF, PE/COFF,
     Mach-O, and OMF are unchanged.
   - No new diagnostic codes required; reuses `OC001`, `OC004`, `OC009`, `OC010`, `OC012`.

4. **Rejected alternatives and reasons**:
   - *Modify `.symtab` bytes in place without reordering*: rejected because changing a symbol's
     binding between `STB_LOCAL` and `STB_GLOBAL`/`STB_WEAK` violates ELF's `sh_info` boundary
     invariant.
   - *Silently ignore symbol-class flags on COFF/Mach-O/OMF*: rejected per `ADR-0314` D5
     ("preserve verbatim or fail loudly").
   - *Emit S-Record/Intel HEX through `objst_bin()` buffer first*: rejected because sparse
     multi-section images would waste memory materializing large gaps instead of emitting
     address-tagged records.

5. **Verification**:
   - `python tests/objtools/objcopy_e2e.py` (CTest: `objcopy_e2e`).
   - `python tools/verify.py -c both --force` (docs gates, clang-format, Debug + Release CTest).

## Deviation Log

- None.
