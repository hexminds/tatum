---
title: "tatum-link ELF64 .symtab/.strtab emission and DWARF .debug_* passthrough (L2)"
adr_id: ADR-0247
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-17
category: decision
source_of_truth: true
---

# ADR-0247 tatum-link ELF64 .symtab/.strtab emission and DWARF .debug_* passthrough (L2)

- **Status**: Accepted (2026-12-17)
- **Date**: 2026-12-17
- **Scope**: `tatum-link` opt-in `.symtab`/`.strtab` emission and DWARF `.debug_*` section
  preservation & relocation for **static ELF64 `ET_EXEC`** output. No change to ELF32, PE,
  Mach-O, OMF, flat-binary, or dynamic-ELF output.
- **Related**: PLAN-P28 §3 M4; ADR-0220 (ELF64 linking), ADR-0240 (bare-metal bases),
  ADR-0245 (boundary symbols), ADR-0246 (flat binary); `tatum` DWARF generation TC-136/ADR-0101;
  `matum` roadmap T-20/T-21/T-22.

## 1. Background and problem

`tatum -g -f elf64` already emits DWARF 3 into relocatable objects: `.debug_abbrev`,
`.debug_info`, `.debug_line`, `.debug_aranges`, each with a `.rela.debug_*` table whose address
fields (`DW_AT_low_pc`/`DW_AT_high_pc`, `DW_LNE_set_address`, aranges `low_pc`) carry
`R_X86_64_64`/`R_X86_64_32` relocations against the input `.text` **section symbol**. But
`tatum-link` today:

1. Maps only `SHF_ALLOC` `SHT_PROGBITS`/`SHT_NOBITS` input sections (`link_elf.c` step 1), so every
   `.debug_*` section is silently dropped (`map[target].out < 0` makes the reader skip the
   `.rela.debug_*` tables too).
2. Emits **no `.symtab`/`.strtab`** in the linked `ET_EXEC`, so `gdb -ex "symbol-file kernel.elf"`
   cannot resolve function names, addresses, or backtraces for the linked kernel.

This blocks `QEMU + GDB` source-level debugging of `#PF` faults, context switches, and Ring-3
transitions (P28-M4). This ADR pins the minimal static-ELF64 `.symtab` emitter plus a non-alloc
`.debug_*` passthrough with relocation, without a DWARF parser.

## 2. Decision

### D1. Opt-in `-g` / `--emit-symtab` on `tatum-link`

Add a new `tatum-link` option pair `-g` (short) and `--emit-symtab` (long), synonyms with no value.
Default is **off**: with neither flag, every existing output is byte-for-byte identical to today
(ADR-0220/0245/0246 outputs untouched). This reuses the `-g` spelling already established by the
`tatum` assembler frontend for "attach debug information".

### D2. Static ELF64 only

`-g` is accepted **only** for static ELF64 output. The following combinations report `LK009`
(exit 2), so a debug request never silently degrades:

- `-g` with `-l` / `--dynamic-linker` (dynamic ELF64); dynamic symbols already flow through
  `.dynsym`, and `.debug_*` passthrough for dynamic executables is deferred;
- `-g` with ELF32, COFF/PE, Mach-O, OMF, or `--oformat=binary` inputs/outputs.

The existing mixing guards (`LK013` format mix, `LK023` bit-width mix) are unchanged.

### D3. `.symtab` + `.strtab` synthesis

The ELF64 reader already reads every input symbol's real name, `st_info`, `st_shndx`,
`st_value`, and `st_size` while building `LinkImage.syms` (it currently discards the real local
name via `link_sym_local_name` and discards `st_size`). Under `-g`, the reader additionally records
a faithful per-symbol debug record (see D9) so the writer can re-emit a merged `.symtab`:

- `.symtab[0]` is the NULL entry; `.strtab[0]` is `'\0'`.
- For every non-`STT_SECTION` input symbol (local, global, weak): emit an `Elf64_Sym` with
  - `st_name` = offset of the **real name** in `.strtab` (deduplicated; locals keep their real name,
    not the synthesized unique key),
  - `st_info` = `(bind << 4) | type` (bind/type preserved from input),
  - `st_other = 0`,
  - `st_shndx` = the output section-header index of the resolved section, or `SHN_UNDEF` (0),
    `SHN_ABS` (0xfff1), `SHN_COMMON` (0xfff2),
  - `st_value` = final linked value: `image_base + sec->rva + off` for a defined symbol, `off` for
    `SHN_ABS`, `0` for undefined, alignment for `SHN_COMMON`,
  - `st_size` = the input `st_size` (common symbols keep their size).
- `STT_SECTION` symbols are **not** re-emitted; function/object symbols suffice for GDB name,
  address, and backtrace resolution (a section-symbol requirement is a review trigger, not M4).

The `.symtab` section header sets `SHT_SYMTAB`, `sh_link` → `.strtab`, `sh_info` = index of the
first non-local symbol, `sh_entsize = 24`.

### D4. `.debug_*` passthrough

Under `-g`, the ELF64 reader maps, in a **second pass after the alloc pass**, every input section
whose real name begins with `.debug_` (`SHT_PROGBITS`, `!SHF_ALLOC`) into a distinct output section
keyed by its **real name** (`.debug_abbrev`, `.debug_info`, `.debug_line`, `.debug_aranges` are the
four `tatum` emits today), concatenating same-name sections in input order exactly as alloc sections
merge. `tatum` emits exactly these four names; the `.debug_` prefix rule is forward-compatible and
explicitly excludes `.debug_str`/`.debug_ranges` etc. if a future DWARF form adds them.

Output debug sections are **non-alloc** (`sh_addr = 0`, `sh_flags = 0`, `sh_addralign = 1`),
placed after the alloc sections and **outside every `PT_LOAD`**, so they add no runtime memory
image and no page-alignment cost.

### D5. `.rela.debug_*` relocation

Once D4 maps the debug sections, the reader's existing relocation pass (which today skips tables
whose `map[target].out < 0`) processes `.rela.debug_info`/`.rela.debug_line`/
`.rela.debug_aranges` unchanged. `tatum`'s ELF DWARF emits **only** `R_X86_64_64`/`R_X86_64_32`
against the input `.text` section symbol (see §1); those resolve through the existing
`link_elf_relocs_apply` math (`S = base + sec->rva + off`, addend already includes
`map[shndx].base`), so the relocated `DW_AT_low_pc`/`DW_AT_high_pc`/`DW_LNE_set_address`/
aranges fields hold final VMAs. Debug sections are **never relocation targets** (no
`.debug_*`-section-relative relocation is emitted), so their `rva = 0` never affects resolution.

### D6. Layout and section headers

The writer extends `link_elf_build()` to, under `-g`, emit in order:

1. existing alloc sections and program headers (unchanged);
2. `.debug_*` sections, each at `sh_offset` = its file position (computed after the alloc file
   image, before `.symtab`), `sh_addr = 0`;
3. `.symtab`, `.strtab`, then `.shstrtab` last.

`e_shstrndx` points to `.shstrtab`'s new index; the section-header table enumerates
NULL + alloc + debug + `.symtab` + `.strtab` + `.shstrtab`. Without `-g`, the writer takes the
exact existing path (no extra sections, byte-identical).

### D7. `DW_AT_stmt_list` limitation (recorded)

`tatum`'s DWARF writer emits `DW_AT_stmt_list = 0` as a **constant** (no relocation). When multiple
objects' `.debug_line` sections are concatenated, every CU's `stmt_list` stays `0`, so line-table
lookups for non-first CUs resolve to the first object's line table. Function-name, address, and
backtrace resolution via `.symtab` + relocated `.debug_info` (low/high pc) are **unaffected**; only
multi-file *line-level* granularity degrades. Fixing it needs a section-relative relocation in the
DWARF **generator** (out of M4 scope) — see §5.

### D8. Diagnostics

No new `LK` code. Reused: `LK009` (option gating in D2), `LK012` (malformed `.debug_*` section or
`.symtab`), `LK016` (unsupported relocation type in `.rela.debug_*`, via the existing
`reloc_kind`), `LK008` (relocation overflow, via `link_elf_relocs_apply`).

### D9. Data structures

- `LinkImage` gains `bool emit_debug;` (set by `link_main.c` before inputs load, like
  `section_first`) and a parallel `LinkDbgSym *dbg_syms; size_t n_dbg_syms, cap_dbg_syms;`
  (`LinkDbgSym { char *name; int sec; uint64_t off; int bind; int type; uint64_t size;
  bool common; uint64_t common_align; }`), freed in `link_image_free()`.
- `LinkOutSection` gains `bool debug;` so the writer can separate alloc vs non-alloc debug sections
  independent of name.
- Both fields are populated **only** by the ELF64 reader under `emit_debug`; ELF32/COFF/Mach-O/OMF
  readers and the merge layer are untouched.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Emit `.symtab` by default for static ELF64 | Breaks every byte-exact ELF64 golden and the "no change when unused" non-goal; opt-in `-g` preserves them. |
| Use `-g` on all formats (ELF32/PE/Mach-O/OMF) now | Spreads M4 across five readers/writers; the plan scopes M4 to ELF64 (kernel target). ELF32/PE/Mach-O already have their own debug paths (TC-136/138/139). |
| Re-emit `STT_SECTION` symbols too | Adds output-section-relative bookkeeping for no GDB benefit for function/backtrace resolution; deferred. |
| Parse DWARF in the linker to patch `stmt_list` | A DWARF parser in the linker is a subsystem; the generator should emit the relocation instead (review trigger). |
| Add a `--emit-symtab`-only vs `-g`-only split (symtab but no debug sections) | No consumer; a single opt-in flag turning on both keeps the surface minimal. |
| Route debug passthrough through the binary (`--oformat=binary`) path | A flat image has no sections/symbol table; debug belongs to the paired ELF image (ADR-0246 §4 negative). |
| New diagnostic code for malformed debug input | `LK012` already covers "section/symbol table corrupt"; reusing it keeps the code table stable. |

## 4. Consequences

**Positive**

- `gdb -ex "symbol-file kernel.elf"` resolves function names, addresses, and backtraces for a
  statically linked kernel, and `.debug_info`/`.debug_line`/`.debug_aranges` addresses are
  relocated to final VMAs.
- Opt-in: no `-g` → every existing ELF64/ELF32/PE/Mach-O/OMF/binary output is byte-identical.
- Reuses the existing relocation application and section-merge machinery; no new diagnostic code.

**Negative**

- `-g` is static-ELF64 only; dynamic-ELF64, ELF32, PE, and Mach-O debug passthrough remain gaps.
- Multi-file line-level debugging is limited by the constant `DW_AT_stmt_list` (D7).
- A parallel `dbg_syms` array duplicates some symbol metadata the merge layer already holds.

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- A consumer needs `.symtab` for dynamic ELF64 (`-g` + `-l`), or for ELF32/PE/Mach-O → extend D2.
- GDB requires `STT_SECTION` symbols or `DW_AT_stmt_list`-accurate multi-file line info → revisit
  D3/D7, the latter via a DWARF-generator section-relative relocation.
- A consumer needs `.debug_str`/`.debug_ranges`/`.debug_frame` (DWARF 4/5) → D4's `.debug_` prefix
  rule already admits them; confirm their `.rela.*` kinds are within `reloc_kind` or extend it.
- A consumer needs the `.symtab` in a non-ELF64 flat/`--oformat=binary` image → out of scope of a
  binary format; revisit.

## 6. Basis

- Upstream plan: `docs/plan/p28-os-kernel-toolchain.md` §3 M4; downstream `matum` roadmap
  T-20/T-21/T-22.
- ADR-0220 (ELF64 linking/relocation), ADR-0240 (bare-metal bases), ADR-0245 (boundary symbols),
  ADR-0246 (flat binary), TC-136/ADR-0101 (DWARF generation in the assembler).
- Code: `src/link/link_elf.c` (`link_elf_load_mem` ELF64 reader: alloc pass ~558–590, symbol pass
  ~601–720, relocation pass ~710–780), `src/link/link_elf_out.c` (`collect`, `set_section_offsets`,
  `link_elf_relocs_apply`, `link_elf_build`), `src/link/link_internal.h` (`LinkImage` 110–152,
  `LinkOutSection`, `LinkSym`), `src/link/link_main.c` (option table ~402–409, dispatch ~813–855),
  `src/dwarf.c` (`put_patch_addr`/`addr_reloc`/`commit_section`/`dwarf_emit_elf`).
- Diagnostics: `docs/diagnostics.md` (`LK008`/`LK009`/`LK012`/`LK016` rows).
