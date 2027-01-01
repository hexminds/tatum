---
card_id: TC-528
title: "Fix BUG-093: keep NOBITS `.bss` out of the ELF64 static output file stream"
level: L0
status: Done
owner: funnyddq
created: 2027-01-02
updated: 2027-01-02
related_fr: [FR-020]
related_inv: [INV-01, INV-05, INV-08]
related_adr: []
related_bugs: [BUG-093]
whitelist:
  - src/link/link_elf_out.c
  - tests/link/elf64_e2e.py
  - tests/test-cases.cmake
  - docs/test-cases.md
  - tracking/bug-log.md
  - tracking/task-cards/INDEX.md
  - .ai/handoff-practices.md
  - .ai/sessions/SESSION-20270102-07.md
  - .ai/STATUS.md
  - .ai/sessions/INDEX.md
---

# TC-528 Fix BUG-093: Keep NOBITS `.bss` Out of the ELF64 Static Output File Stream

## Goal

Static ELF64/ELF32 output must never write file bytes for a NOBITS section: `tatum-link`
on `.text` + an unaligned `.data` + an aligned `.bss` produces a well-formed section
header table (no shifted headers), and `tatum-link -g` on the same input succeeds instead
of failing `LK011`. The output of links without NOBITS sections stays byte-identical.

## Basis

- Design clause: `docs/design-linker.md` §11 (two `PT_LOAD` segments; `.bss` counts only
  toward `p_memsz`); `docs/charter.md` §5 `INV-01`.
- Cross-repo handoff: `MATUM-20270101-tatum-link-elf64-bss-layout.md` (matum `BUG-174`,
  blocks matum `CM-10` Linux GDB source-line verification). Reproduced locally on the
  Windows Debug build: `repro_g: error[LK011]: cannot build ELF image` and shifted
  section headers in `repro_nog`.
- Bug: `BUG-093` (`Open`) in [`tracking/bug-log.md`](../../tracking/bug-log.md).

## Change Level and Rationale

L0: fixes a real defect that violates an existing definition (NOBITS sections have no
file content). No new option, diagnostic, format or contract. Task card only; no ADR.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `src/link/link_elf_out.c`: in the alloc-section emission loops of
     `link_elf_build_debug()` and `link_elf_build()`, skip `s->bss` sections before the
     `out->len` check / `put_zero` padding (same rule the PE writer already applies).
   - `tests/link/elf64_e2e.py`: extend `parse_elf()` to return `shoff`/`shentsize`/`shnum`,
     add `assert_section_table_sane()`, and add the minimal `.data` 3 bytes + aligned
     `.bss` layout linked both without and with `-g`.
   - `tests/test-cases.cmake` + `docs/test-cases.md`: extend the `elf64_e2e` PURPOSE/RESULTS.
   - `tracking/bug-log.md`: register `BUG-093` as `Fixed`.
2. **Approach**: keep `set_section_offsets()` untouched — `.bss` keeps its aligned memory
   offset (so `p_memsz` and `sh_addr` are unchanged); only the file-stream writer skips
   NOBITS sections entirely, mirroring `link_pe.c` (`if (s->bss) continue;`).
3. **Compatibility and impact**: outputs with no NOBITS section are byte-identical (the
   control build in the test is unchanged). Outputs with `.bss`/`.tbss` get a correct
   section header table and shrink back to `rw_file_end` before `.symtab`/`.shstrtab`;
   their `sh_addr`/`p_memsz` values are unchanged. No Golden covers these link outputs.
4. **Rejected alternatives**:
   - *Clamp `bss`'s `file_off` to `rw_file_end`*: hides the padding symptom but breaks
     `file_off ≡ rva` congruence and mixes two offset meanings in one field.
   - *Pad only up to `rw_file_end`*: equivalent to skipping the section for file bytes but
     leaves a misleading "pad to a NOBITS offset" code shape.
5. **Verification**: red phase — new assertions fail against the old writer (reproduced
   with the pre-fix `tatum-link.exe`: `assert sh["name"]` fails on section 1); green phase
   — `elf64_e2e` passes and the probe `tatum-link -g` exits 0 with `.debug_*`/`.symtab`/
   `.strtab` present; then `python tools/verify.py --force` and Release ctest.

## Explicitly Forbidden

- Changing ELF layout semantics for file-backed sections, `p_memsz`, or section ordering.
- Adding a CLI option, diagnostic code/message, or changing output for NOBITS-free inputs.
- Touching files outside the whitelist.

## Acceptance

- [x] Red phase reproduced and recorded (old writer: `elf64_e2e` failed at
      `assert sh["name"]` on section 1; probe `tatum-link -g` exited 1 with LK011).
- [x] Green phase tests pass (`elf64_e2e: PASS`), probe `repro_g` links rc=0 and its
      section headers parse cleanly; no-`.bss` control unchanged.
- [x] Full verification (`python tools/verify.py --force`, Debug + Release CTest).

## Actual Changes / Deviations (fill in when done)

- `src/link/link_elf_out.c`: both alloc emission loops now `if (s->bss) continue;` before
  the position check/padding (comment references BUG-093); PE writer already did this.
- `tests/link/elf64_e2e.py`: `parse_elf()` returns `shoff`/`shentsize`/`shnum`;
  `assert_section_table_sane()` checks header-table bounds, name resolution and
  non-overlapping non-NOBITS spans; new layout block covers default and `-g` links.
- `tests/test-cases.cmake` / `docs/test-cases.md`: `elf64_e2e` PURPOSE/RESULTS extended,
  regenerated (350 cases).
- `tracking/bug-log.md`: `BUG-093` `Fixed`.
- Deviations: none.
