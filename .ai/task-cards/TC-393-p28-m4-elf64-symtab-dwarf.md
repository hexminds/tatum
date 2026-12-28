---
card_id: TC-393
title: P28-M4 — tatum-link ELF64 .symtab/.strtab emission and DWARF .debug_* passthrough
level: L2
status: Done
owner: funnyddq
created: 2026-12-17
completed: 2026-12-18
related_adr: [ADR-0247, ADR-0220, ADR-0245, ADR-0246]
related_task: [P28-M4]
related_inv: [INV-01, INV-04, INV-07]
---

# TC-393 P28-M4: ELF64 .symtab/.strtab and DWARF .debug_* passthrough

> **Status Confirmed** (2026-12-17): ADR-0247 is Accepted. This card is the D1–D9 contract of
> ADR-0247 expressed as file-level work; `src/` edits may now begin.

## Goal

Add opt-in `-g` / `--emit-symtab` to `tatum-link` for **static ELF64 `ET_EXEC`**: emit a merged
`.symtab` + `.strtab` (real names, bind/type/size, final `st_value`/`st_shndx`) and preserve +
concatenate + relocate the input `.debug_abbrev`/`.debug_info`/`.debug_line`/`.debug_aranges`
sections as non-alloc sections outside `PT_LOAD`, so `gdb -ex "symbol-file kernel.elf"` resolves
function names, addresses, and backtraces for the linked kernel.

Acceptance criteria:

- `tatum-link -g -o kernel.elf a.o b.o` (static ELF64) emits `.symtab`/`.strtab` with every local
  and global function/object symbol at its final linked VMA, plus non-alloc `.debug_*` sections
  whose `DW_AT_low_pc`/`DW_AT_high_pc`/`DW_LNE_set_address`/aranges fields hold final VMAs.
- Without `-g`, every existing ELF64/ELF32/PE/Mach-O/OMF/binary output is byte-for-byte identical
  to `HEAD` (no `.symtab`, no `.debug_*`, unchanged section headers).
- `-g` with `-l`/`--dynamic-linker`, ELF32, COFF/PE, Mach-O, OMF, or `--oformat=binary` reports
  `LK009` (exit 2).

## Basis

- `docs/adr/0247-elf64-symtab-dwarf-passthrough.md` (D1–D9).
- `docs/plan/p28-os-kernel-toolchain.md` §3 M4; `matum` roadmap T-20/T-21/T-22.
- ELF64 linking: ADR-0220; boundary symbols: ADR-0245; flat binary: ADR-0246; DWARF generation in
  the assembler: TC-136/ADR-0101.
- Code entry points: `src/link/link_main.c` (option table ~402–409, `-g` gating near ~610–630,
  dispatch ~813–855), `src/link/link_internal.h` (`LinkImage` 110–152, `LinkOutSection` ~49–63,
  `LinkSym` ~65–81), `src/link/link_elf.c` (`link_elf_load_mem` ELF64 reader: alloc pass ~558–590,
  symbol pass ~601–720, relocation pass ~710–780), `src/link/link_elf_out.c` (`collect` ~50,
  `set_section_offsets` ~99, `link_elf_relocs_apply` ~331, `link_elf_build` ~449),
  `src/link/link_merge.c` (`link_image_init` 19, `link_image_free` 25).

## Change Level and Rationale

**L2.** Adds a public CLI option (`-g`/`--emit-symtab`) and new output sections (`.symtab`/
`.strtab`/`.debug_*`) to the ELF64 writer; `AGENTS.md` classifies public CLI contract and
artifact-layout changes as L2, so ADR-0247 is mandatory. No assembler change, no new diagnostic
code, no object-format reader semantic change beyond opt-in debug-section mapping.

## Design Scheme (Required Before Coding)

### 1. Change Points and Files

- `src/link/link_main.c`:
  - Add `{"emit-symtab", 'g', false}` to `specs[]`; parse `-g`/`--emit-symtab` into a local
    `bool emit_debug`.
  - Gate (ADR-0247 D2): when `emit_debug` and (`libs.n > 0` OR `fmt != FMT_ELF` OR `bits != 64`
    OR `binary_output`) → `LK009` (exit 2). Transfer `img.emit_debug = emit_debug` before loading
    inputs (alongside `section_first`).
- `src/link/link_internal.h`: add `bool emit_debug;` to `LinkImage`; add `bool debug;` to
  `LinkOutSection`; add `LinkDbgSym` struct + `LinkDbgSym *dbg_syms; size_t n_dbg_syms,
  cap_dbg_syms;` to `LinkImage`; declare `link_dbg_sym_add()` and the writer's
  `link_elf_emit_symtab()` (or an internal-only static in `link_elf_out.c`).
- `src/link/link_merge.c`: zero `dbg_syms` in `link_image_init()`; free each `dbg_syms[i].name`
  and the array in `link_image_free()`; add `link_dbg_sym_add(LinkImage*, const LinkDbgSym*)`
  (deep-copy name).
- `src/link/link_elf.c` (ELF64 reader only, under `img->emit_debug`):
  - Parse `e_shstrndx` unconditionally under `emit_debug` (like the `section_first` path), and in a
    **second pass after the alloc pass**, map each input section whose real name starts with
    `.debug_` (`SHT_PROGBITS`, `!SHF_ALLOC`) via `link_section_find_or_add(img, real_name,
    /*flags*/0, /*align*/1, /*bss*/false)` + `link_section_append`, then set `img->secs[out].debug =
    true` and fill `map[i]` (out/base/size). Malformed (out-of-range) debug sections → `LK012`.
  - In the symbol pass, when `emit_debug`, additionally call `link_dbg_sym_add` for every
    non-`STT_SECTION` symbol with its real name, `bind`/`type`, resolved `sec` (`map[shndx].out`,
    `-2` abs, `-1` undef/common) + `off` (`map[shndx].base + value`, `value` for abs), `size`, and
    common align.
- `src/link/link_elf_out.c`:
  - `link_elf_build()`: under `img->emit_debug && img->bits == 64`, after the alloc sections and
    before `.shstrtab`, emit the `.debug_*` sections (non-alloc, `sh_addr = 0`, `SHT_PROGBITS`,
    `sh_addralign = 1`), then `.symtab` (`SHT_SYMTAB`, `sh_link` → `.strtab`, `sh_info` = first
    non-local index, `sh_entsize = 24`) and `.strtab` (`SHT_STRTAB`); update `e_shstrndx` and the
    section-header count. Without `emit_debug`, take the exact existing path.
  - A small `.symtab` builder walks `img->dbg_syms` and, in `LinkImage.secs` order, emits
    `Elf64_Sym` entries with `st_value = image_base + sec->rva + off` (defined) / `off` (abs) / `0`
    (undef) / align (common) and `st_shndx` = the output section-header index (computed from the
    writer's header table), `SHN_UNDEF`/`SHN_ABS`/`SHN_COMMON` as applicable.
- `tests/unit/CMakeLists.txt` / `tests/test-cases.cmake`: register `test_link_elf_symtab_dwarf`
  (extend `test_link_elf.c` or a new `tests/unit/test_link_elf_debug.c`).
- `tests/link/elf64_e2e.py` (existing) + `tests/CMakeLists.txt`: add a `-g` structural case.
- `docs/design-linker.md`: document `-g`/`--emit-symtab`; bump version.

### 2. Approach

Follow ADR-0247 D1–D9. New logic is (a) one CLI option and its gating, (b) a debug-section mapping
pass + a per-symbol debug record in the ELF64 reader, (c) `.symtab`/`.strtab`/`.debug_*` emission in
the writer. The relocation math is unchanged: `.rela.debug_*` tables are processed by the existing
relocation pass once their targets are mapped, and their only relocation kinds (`R_X86_64_64`/
`R_X86_64_32` against `.text`) resolve through `link_elf_relocs_apply`. Debug sections are never
relocation targets, so their `rva = 0` is safe. No change to ELF32/PE/Mach-O/OMF/binary writers.

### 3. Compatibility and Impact

- No `-g` → identical bytes, identical section headers, identical dispatch.
- No new `LK` code; `LK008`/`LK009`/`LK012`/`LK016` reused.
- Dynamic ELF (`-l`), ELF32, PE, Mach-O, OMF, and binary outputs are untouched; they reject `-g`.
- CTest count grows by one unit target and one e2e case; existing counts unchanged.

### 4. Rejected Alternatives and Why

- **`.symtab` by default** — rejected; breaks byte-exact goldens (ADR-0247 D1).
- **`-g` on all formats** — rejected; spreads M4 across five writers (D2).
- **Re-emit `STT_SECTION` symbols** — rejected; no GDB benefit for function/backtrace resolution.
- **Patch `DW_AT_stmt_list` by parsing DWARF in the linker** — rejected; a DWARF parser is a
  subsystem; the constant is recorded as ADR-0247 D7 limitation.
- **New diagnostic code** — rejected; `LK012`/`LK016`/`LK008`/`LK009` already cover every failure.
- **Separate `--emit-symtab`-only and `-g` flags** — rejected; one opt-in turns both on.

### 5. Verification Method

Instruction-encoder row does not apply; linker C code → failing tests first, module tests, full
Debug/Release `ctest`.

1. Red: add unit cases asserting `.symtab`/`.strtab`/`.debug_*` presence before the writer emits
   them; observe missing sections/entries.
2. Green: implement D1–D9; rerun the new unit target plus `test_link_elf` to confirm the default
   path is unchanged.
3. E2E: `tests/link/elf64_e2e.py` `-g` case (structural byte checks on all hosts).
4. Full Debug and Release `ctest -E "^web_demo_smoke$"`.
5. Document gates: `check_docs.py`, `gen_test_docs.py --check`, `doc_version.py --check`,
   `gen_ai_index.py --check`, `check_context_budget.py`, `format.py --check`.

Expected results:

- `-g` output ELF64 contains `.symtab`/`.strtab` (non-empty) and non-alloc `.debug_*` sections
  with `sh_addr = 0`, outside `PT_LOAD`; `DW_AT_low_pc`/aranges fields equal final VMAs.
- `.symtab` local + global function entries carry final `st_value` = `image_base + rva + off`.
- Non-`-g` output is byte-identical to `HEAD`.
- `-g` with `-l`/ELF32/PE/Mach-O/OMF/binary reports `LK009` (exit 2).

## Files Allowed to Change (whitelist)

- `src/link/link_main.c`
- `src/link/link_internal.h`
- `src/link/link_elf.c`
- `src/link/link_elf_out.c`
- `src/link/link_merge.c`
- `tests/unit/CMakeLists.txt`
- `tests/unit/test_link_elf.c` (or new `tests/unit/test_link_elf_debug.c`)
- `tests/link/elf64_e2e.py`
- `tests/CMakeLists.txt`
- `tests/test-cases.cmake`
- `docs/design-linker.md`
- `docs/adr/0247-elf64-symtab-dwarf-passthrough.md` (status `Proposed` → `Accepted`)
- `docs/adr/README.md` (index status)
- `docs/plan/roadmap.md` (§18 M4 status)
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-393-p28-m4-elf64-symtab-dwarf.md`
- `.ai/sessions/SESSION-20261217-16.md` (new)
- `.ai/handoff-practices.md`
- `.ai/task-cards/INDEX.md` (generated)
- `.ai/sessions/INDEX.md` (generated)

## Explicitly Forbidden

- No assembler or DWARF-generator change (no `stmt_list` relocation, no new DWARF sections).
- No new diagnostic code; no `docs/diagnostics.md` change.
- No ELF32/PE/Mach-O/OMF/binary writer change.
- No dynamic-ELF (`-l`) `.symtab` support in this batch.
- No hand-editing generated artifacts; no `docs/zh-Hans/` edits.
- General prohibitions in `AGENTS.md` §8.

## Test Plan (fill in before implementation)

- Unit (`test_link_elf.c` or `test_link_elf_debug.c`): `test_elf64_symtab_entries` (local + global
  names, final `st_value`/`st_shndx`/`st_size`/bind/type), `test_elf64_symtab_null_first`,
  `test_elf64_debug_sections_present_nonalloc`, `test_elf64_debug_lowpc_relocated`,
  `test_elf64_emit_debug_off_unchanged` (byte-identical to default), `test_elf64_dbg_sym_abs_common`.
- `test_link_elf.c` regression: default ELF64 static link unchanged (no `.symtab`).
- `elf64_e2e.py`: `-g` structural case (section headers + `.symtab` + relocated `.debug_*`),
  negative `-g` cases (`-l`, ELF32, `--oformat=binary`) assert `LK009`/exit 2.
- Red phase expected: `.symtab`/`.debug_*` symbols missing; `-g` negative cases fail at option
  parse (before this batch `-g` is an unknown option → `LK009`).

## Acceptance

- [x] ADR-0247 is `Accepted` and this card is `Confirmed` before any `src/` edit
- [x] `-g` emits `.symtab`/`.strtab` and non-alloc relocated `.debug_*` for static ELF64
- [x] Non-`-g` ELF64/ELF32/PE/Mach-O/OMF/binary outputs remain byte-identical
- [x] `-g` negative gates report `LK009` (exit 2) _(implemented in `main`; e2e-covered in `elf64_e2e.py`)_
- [x] Unit tests green _(folded into `test_link_elf`, 117 → 178 checks; no new CTest target — see Deviations)_
- [x] `elf64_e2e.py` `-g` structural case + negative gates backfilled and passing
- [x] Document gates green; `git status` shows only whitelisted files
- [ ] Commit message carries a type prefix and a number anchor (pending commit authorization)

## Actual Changes

- `src/link/link_main.c`: `{"emit-symtab", 'g', false}` added to `specs[]`; parsed into local
  `emit_debug`; gates (`fmt != FMT_ELF`, `bits != 64`, `libs.n > 0`, `binary_output`) → `LK009`
  exit 2; `img.emit_debug = emit_debug` transferred before input load; help text added.
- `src/link/link_internal.h`: `LinkOutSection.debug`; `LinkDbgSym` struct (`name`/`sec`/`off`/
  `bind`/`type`/`size`); `LinkImage.emit_debug` + `dbg_syms`/`n_dbg_syms`/`cap_dbg_syms`;
  `link_dbg_sym_add()` declaration.
- `src/link/link_merge.c`: zero/free `dbg_syms` in `link_image_init`/`link_image_free`;
  `link_dbg_sym_add()` (deep-copy name, grow-on-demand).
- `src/link/link_elf.c` (ELF64 reader, under `img->emit_debug`): second-pass debug-section mapping
  (`.debug_*` `SHT_PROGBITS` `!SHF_ALLOC` → `link_section_find_or_add` flags 0/align 1, set
  `debug`, fill `map`, `LK012` on malformed); symbol pass additionally records
  `link_dbg_sym_add()` for every non-`STT_SECTION` symbol with resolved `sec` (`-2` abs, `-1`
  undef, common → `.bss`) + `off`/`bind`/`type`/`size`.
- `src/link/link_elf_out.c`: new `link_elf_build_debug()` emits `.debug_*` (non-alloc, `sh_addr=0`,
  `SHT_PROGBITS`, align 1) then `.symtab` (`SHT_SYMTAB`, `sh_link`→`.strtab`, `sh_info`=first
  non-local, `sh_entsize=24`) then `.strtab` (`SHT_STRTAB`) before `.shstrtab`; updates
  `e_shstrndx` and section-header count. `put_elf64_dbg_sym()` resolves `st_value =
  image_base + rva + off` (defined) / `off` (abs) / 0 (undef) and `st_shndx` from the header
  table (`SHN_ABS`/`SHN_UNDEF` as applicable). `link_elf_build()` dispatches to the debug path
  only when `emit_debug`; the default path is byte-identical. `.rela.debug_*` relocations resolve
  through the existing `link_elf_relocs_apply()` once targets are mapped.
- `tests/unit/test_link_elf.c`: `test_elf64_emit_debug` + `test_elf64_emit_debug_off` (61 checks;
  total 117 → 178). No new CTest target, no `tests/unit/CMakeLists.txt` change.
- `tests/link/elf64_e2e.py`: `-g` structural case (`.symtab`/`.strtab`/non-alloc `.debug_*`,
  `_start` final `st_value`/`st_shndx`/bind, `DW_AT_low_pc`/`DW_LNE_set_address`/aranges 回填)
  + 4 negative gates (`-l`/ELF32/PE/`--oformat=binary` → `LK009` exit 2).
  `tests/test-cases.cmake` `elf64_e2e` PURPOSE/CONDITIONS/RESULTS updated to mention `-g`.
- Docs: `design-linker.md` §21 + version 0.22 → 0.23; `adr/0247-*.md` Accepted + `adr/README.md`
  index + version; `plan/roadmap.md` §18 M4; `development-status.md` + `development-log.md`.

## Deviations

- **No new CTest target.** The card's Test Plan allowed "extend `test_link_elf.c` or a new
  `test_link_elf_debug.c`"; the extend path was chosen, so the 6 named unit cases were
  consolidated into `test_elf64_emit_debug` + `test_elf64_emit_debug_off`, and the CTest count is
  unchanged (311). The `SHN_ABS`/`SHN_COMMON` (`test_elf64_dbg_sym_abs_common`) emission paths are
  implemented in `link_elf.c` but not directly unit-tested.

## Documents to Sync

- [x] `docs/design-linker.md` (new §21 + version bump)
- [x] `docs/adr/0247-elf64-symtab-dwarf-passthrough.md` + `docs/adr/README.md`
- [x] `docs/plan/roadmap.md` §18 M4
- [x] `docs/development-status.md` + `docs/development-log.md`
- [x] `.ai/task-cards/INDEX.md` (generated) + `.ai/sessions/SESSION-20261217-16.md`
