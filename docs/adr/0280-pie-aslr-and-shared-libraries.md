---
title: "P30 Batch 3B: PE base relocations / DLL exports and ELF64 PIE / -shared in tatum-link (L2)"
adr_id: ADR-0280
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-29
source_of_truth: false
---

# ADR-0280 P30 Batch 3B: PE ASLR / DLL Exports and ELF64 PIE / `-shared` (L2)

## 1. Context

`docs/plan/p30-toolchain-maturity-plan.md` §5 defines Batch 3B (`TC-464`, L2, new ADR) as two
slices:

1. **PE/Windows**: emit a `.reloc` base relocation table (enabling ASLR) and support `-shared`
   producing DLLs with an `.edata` export directory from a `.def` file or an explicit export
   list.
2. **ELF64/Linux**: support `-shared` (`ET_DYN` `.so`) and `-pie` position-independent
   executables, building on the `.got` synthesis landed in `ADR-0270` Slice D.

Baseline in the tree on 2026-12-28:

- PE32/PE32+ output (`src/link/link_pe.c`, `docs/design-linker.md` §4–§6): fixed section order
  `.text → .rdata → .data → .bss → .idata` plus custom sections; `Characteristics` is
  `0x0023` (`EXECUTABLE_IMAGE | LARGE_ADDRESS_AWARE | RELOCS_STRIPPED`); 16 data directories
  with only import (1), IAT (12) and exception (3, PE32+ `.pdata`) populated. No `.reloc`
  and no `.edata` are emitted. `link_pe.c` `link_relocs_apply` already applies `ADDR64` /
  `ADDR32` as absolute `image_base + rva` values, so the relocation sites are known.
- ELF64 dynamic output (`src/link/link_elf_out.c`, `docs/design-linker.md` §11–§12): activates
  when `img->n_imports > 0`, emits `ET_EXEC` with `PT_INTERP`, `PT_DYNAMIC`, `.plt`,
  `.got.plt`, `.dynsym`, `.dynstr`, `.rela.plt` and `DT_BIND_NOW` / `DF_BIND_NOW`. `ADR-0270`
  Slice D added `.got` and `GOTPCREL` / `GOTPC32` / `GOTOFF64` handling for static images, but
  `.dynamic` has no `DT_RELA` family and no `.rela.dyn`; there is no `ET_DYN` output.
- `ADR-0279` / `TC-463` added `-T` linker scripts and per-section 64-bit VMA/LMA, restricted to
  static ELF and flat binary; dynamic formats are explicitly out of scope for `-T`.
- Export resolution already exists on the **consumer** side (`link_pe.c` PE export directory
  parser; `link_elf.c` `SHT_DYNSYM` / `DT_HASH` / `DT_GNU_HASH` scanner), but no producer-side
  export table or dynamic symbol table exists.

This ADR decides the CLI contract, the PE `.reloc` / `.edata` layout, the ELF64 `ET_DYN`
layout and dynamic relocation policy, diagnostics, and compatibility boundaries.

This ADR was drafted as `Proposed` (`version: 0.1`) with `TC-464` (`Draft`) on 2026-12-28
with no implementation code, then promoted `Proposed` → `Accepted` (`version: 0.2`) and
`TC-464` confirmed (`Draft` → `Confirmed`) by owner instruction on 2026-12-29, before any
implementation code.

## 2. Decision

All parts are L2 (new public CLI options, new output-file contracts, two new diagnostic codes).
Each slice is independently implementable and testable; a reviewer may split the batch after
this ADR.

### D1 — CLI options and gating

- `-shared`: for PE32/PE32+ output, emit a DLL (`IMAGE_FILE_DLL = 0x2000`) with `.edata`; for
  ELF64 output, emit `ET_DYN` with a dynamic symbol table.
- `-pie`: ELF64 output only; emit `ET_DYN` position-independent executable with `-e <symbol>`
  required (undefined entry → `LK010`). Mutually exclusive with `-shared` (`LK009`).
- `--reloc`: PE32/PE32+ only; emit `.reloc` for an executable image (opt-in ASLR). `-shared`
  implies `--reloc` for PE.
- `--export <name>`: repeatable, order-preserving. For PE DLL, exports the defined symbol
  `<name>` under the same name; for ELF64 `-shared`, restricts the exported dynamic symbol set
  to the listed names (when absent, all global/weak defined input symbols are exported).
- `--def <file>`: PE DLL only; MSVC `.def` subset (see D3). May be combined with `--export`;
  duplicate export names or ordinals report `LK034`.
- `--soname <name>`: ELF64 `-shared` / `-pie` only; `DT_SONAME` string (for `-shared`, defaults
  to the output filename's base name; for `-pie`, omitted unless explicitly given).
- Gating (`LK009`, exit 2): `-shared`, `-pie`, `--reloc`, `--export`, `--def`, `--soname` are
  rejected for Mach-O, OMF, KEX, `--oformat=binary`, `-T`/`--script`; `--reloc`/`--def` are
  rejected for ELF; `-pie` is rejected for PE; `--soname` is rejected for PE; `--def` without
  PE `-shared` and `--export` without PE `-shared` or ELF `-shared` are rejected.
  `--lma-base` and `--section-first` are rejected with `-shared`/`-pie`/`--reloc`.
- `-e <symbol>` remains the entry override. For PE DLL, `-e` is optional (`AddressOfEntryPoint
  = 0` when absent); for `-pie`, `-e` is required; for ELF `-shared`, `e_entry` is 0 unless `-e`
  is given.

### D2 — PE base relocation table (`.reloc`)

- `Characteristics`: clear `IMAGE_FILE_RELOCS_STRIPPED` (0x0001) when `.reloc` is emitted;
  retain `EXECUTABLE_IMAGE | LARGE_ADDRESS_AWARE` (0x0022) and add `IMAGE_FILE_DLL` (0x2000)
  for `-shared`. Without `--reloc`/`-shared`, PE output stays byte-identical to today.
- Data directory 5 (`IMAGE_DIRECTORY_ENTRY_BASERELOC`) holds `.reloc` RVA and size. `.reloc`
  is appended after `.idata` with `IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ`,
  alignment 4, and contains only absolute-VA relocations: `LINK_R_ADDR64` →
  `IMAGE_REL_BASED_DIR64` (10) for PE32+, `LINK_R_ADDR32` → `IMAGE_REL_BASED_HIGHLOW` (3)
  for PE32. `REL32`, `ADDR32NB`, `SECTION`, `SECREL` and GOT-family relocations produce no
  base-relocation entry.
- Each block is an 8-byte header (`Page RVA = (section_rva + reloc_offset) & ~0xFFF`,
  `Block Size = 8 + 2 * n_entries`, including padding) followed by 16-bit entries
  `(type << 12) | ((section_rva + reloc_offset) & 0xFFF)`. Blocks are ordered by ascending
  page RVA and then ascending offset; an odd entry count is padded with a zero entry.
- Relocation sites written in section data remain `image_base + rva` (the preferred-base VA);
  the Windows loader applies `actual_base - preferred_base` to every `.reloc` entry.

### D3 — PE DLL export directory (`.edata`)

- `.edata` is appended after `.idata` (before `.reloc`), readable initialized data, and data
  directory 0 (`IMAGE_DIRECTORY_ENTRY_EXPORT`) holds its RVA and size.
- `IMAGE_EXPORT_DIRECTORY` (40 bytes, all fields little-endian): `Characteristics = 0`,
  `TimeDateStamp = 0`, `MajorVersion = 0`, `MinorVersion = 0`, `Name` = RVA of the DLL name
  (`--soname` is PE-rejected, so use the output base name + `.dll`), `Base` = lowest ordinal
  (default 1), `NumberOfFunctions`, `NumberOfNames`, `AddressOfFunctions` (EAT),
  `AddressOfNames` (ENPT), `AddressOfNameOrdinals` (EORDT). The EAT has one 32-bit RVA per
  ordinal slot (0 for unused gaps); name pointer tables are sorted ascending by exported name
  for binary search by the loader.
- `.def` subset: `LIBRARY <name>` (optional; accepted and ignored for the DLL name), `EXPORTS`
  header, `;` comments, and lines `name[=internal][ @ordinal][ DATA]`; whitespace-separated
  tokens. `name` is the exported symbol name; `internal` defaults to `name`; `@ordinal`
  must be in `[1, 65535]`; unassigned exports receive the lowest unused ordinal starting at 1.
  `DATA` is accepted and ignored (all exports are data-or-code RVAs). Forwarded exports
  (`other.dll.func`) are rejected with `LK034`.
- Every export's internal symbol must be defined in an input section or as an absolute symbol;
  undefined reports `LK010`. Duplicate export names or duplicate ordinals report `LK034`.
  A `.def` line cannot override a symbol name that is also given by `--export` with a
  different internal target (`LK034`).

### D4 — ELF64 `-shared` and `-pie`

- `e_type = ET_DYN` (3) for both. `elf_dynamic()` (`src/link/link_elf_out.c`) becomes
  `img->n_imports > 0 || img->elf_shared || img->elf_pie`. Default `image_base` is 0 for
  `-shared`/`-pie` (unless `--image-base` is explicitly given), so `p_vaddr` values are
  load-address-relative; the loader applies the runtime load bias uniformly.
- Dynamic section additions: `DT_SONAME` (14) for `-shared` (from `--soname` or output base
  name), `DT_FLAGS_1` (0x6FFFFFFB) with `DF_1_PIE` (`0x08000000`) for `-pie`, and the
  `DT_RELA` (7), `DT_RELASZ` (8), `DT_RELAENT` (9), `DT_RELACOUNT` (0x6FFFFFF9) family when
  `.rela.dyn` is non-empty. `DT_BIND_NOW`/`DF_BIND_NOW` stay as today.
- `.dynsym` / `.dynstr`: for `-shared`, all `STB_GLOBAL`/`STB_WEAK` symbols defined by inputs
  (or the `--export` subset), with `st_value` = resolved base-relative VMA and `st_shndx`
  mapped to the output section; for `-pie`, `.dynsym` contains only imported symbols (the
  executable is non-preemptible). `DT_HASH`/`DT_GNU_HASH` are not emitted (linear lookup,
  consistent with the existing dynamic reader).
- `.rela.dyn` entries (16 bytes each: `r_offset`, `r_info`, `r_addend`):
  - In `-pie`, `R_X86_64_64` / `R_X86_64_32` / `R_X86_64_32S` against a defined symbol emit
    `R_X86_64_RELATIVE` (8) with `r_offset` = field VA, `r_addend` = resolved base-relative
    `S + A`; the field is written with `S + A`. PC-relative `PC32`/`PLT32` and GOT-family
    relocations are resolved statically to base-relative offsets.
  - In `-shared`, `R_X86_64_64` / `R_X86_64_32` against a **local** (non-exported, or `STB_LOCAL`)
    defined symbol emit `R_X86_64_RELATIVE`; against an **exported global** symbol emit
    `R_X86_64_64` (1) with `r_addend = A` and symbol index in `.dynsym`, so interposition works.
    `R_X86_64_32S` in `-shared` reports `LK035` (no 32-bit dynamic relocation form).
  - `LINK_R_GOTPCREL` / `GOTPCRELX` / `REX_GOTPCRELX` (ADR-0270 Slice D): in `-pie`, the GOT
    slot is written with the resolved base-relative symbol VMA; in `-shared`, a GOT slot for
    an exported global symbol gets a `R_X86_64_GLOB_DAT` (6) entry in `.rela.dyn` (with its
    `.dynsym` index) while local/imported slots follow the static/PLT rules.
  - Any relocation kind that cannot be expressed as a dynamic relocation in `-shared`/`-pie`
    reports `LK035` instead of writing a wrong value.
- Input section order and program headers follow `docs/design-linker.md` §11 with `.rela.dyn`
  inserted before `.dynamic`; `PT_INTERP` is present when `n_imports > 0` (dynamic linker from
  `--dynamic-linker`, default `/lib64/ld-linux-x86-64.so.2`), otherwise omitted for a static
  PIE / `-shared` with no imports.

### D5 — Diagnostics and module boundaries

- New codes in `src/diag_codes.def` (regenerated by `tests/gen_diag_codes.py`):
  - `LK034` — malformed `.def` file, invalid/duplicate export name or ordinal, forwarded
    export, conflicting `--export`/`--def` target, invalid `--soname`.
  - `LK035` — unsupported/non-PIC relocation in `-shared`/`-pie` output.
- Reused: `LK004` (duplicate strong symbol), `LK005` (undefined symbol), `LK008` (overflow,
  layout error, `.edata`/`.reloc`/`.rela.dyn` construction failure), `LK009` (option gating),
  `LK010` (undefined entry), `LK011` (output write), `LK016` (unsupported relocation kind).
- New module `src/link/link_export.c` holds `.def` parsing, export-list normalization and the
  PE `.edata` builder; `src/link/link_elf_out.c` gains `.dynsym`/`.rela.dyn` and `ET_DYN`
  support; `src/link/link_pe.c` gains `.reloc` emission and `Characteristics`/data-directory
  updates; `src/link/link_main.c` gains CLI options and gating; `src/link/link_internal.h`
  carries the export/image flags. No assembler, instruction-table, object-writer or public C
  header (`include/tatum/`) change.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Always emit `.reloc` and clear `RELOCS_STRIPPED` for all PE executables | Changes every existing PE output byte and the `0x0023` characteristics contract; opt-in `--reloc` (automatic with `-shared`) preserves byte-identical defaults. |
| Full GNU ld `-shared` semantics (version scripts, visibility, copy relocations, symbol interposition rules, TLS, linker-generated PLT for exported functions) | A large subsystem with many ABI corner cases; Batch 3B targets a self-contained `.dynsym` + `.rela.dyn` subset. Each missing construct has a review trigger below. |
| Require the assembler to emit PIC-only code for `-shared`/`-pie` (reject all absolute relocations) | Would force changes across `tatum` encodings and break existing object compatibility; emitting `R_X86_64_RELATIVE` / `R_X86_64_64` in `.rela.dyn` lets existing objects link. |
| Use `.def` as the only export mechanism | Windows-only; ELF `-shared` needs no `.def`, and `--export` covers both slices with one repeatable option. |
| Emit `ET_DYN` with only `.got.plt` and `DT_JMPREL` (no `.rela.dyn`) | Absolute and GOT-slot relocations against defined symbols would never be relocated by the loader, silently producing wrong runtime addresses. |
| Emit PE exports via `.edata` inside `.rdata` | Overlaps the existing canonical section layout and complicates section ordering; a dedicated `.edata` section matches the Windows producer convention and keeps `.rdata` unchanged. |

## 4. Consequences

**Positive**

- `tatum-link` can produce ASLR-capable PE executables, DLLs with name/ordinal exports, ELF64
  `.so` shared objects, and PIE executables, all cross-checked against the host loader in CI.
- Existing PE and ELF outputs are byte-identical unless the new options are used; `-T` stays
  strictly static.

**Negative**

- Six new CLI options (`-shared`, `-pie`, `--reloc`, `--export`, `--def`, `--soname`) and two
  new `LK` diagnostic codes expand the public contract and require documentation and
  positive/negative tests.
- `-shared` exports are non-preemptible for local/absolute relocations only; exported global
  symbol interposition requires `R_X86_64_64` / `GLOB_DAT` dynamic relocations and a `.dynsym`
  entry, increasing file size.
- `.def` supports only a small subset (no forwarded exports, no `/EXPORT:` MSVC link flags,
  no C++ decorated-name handling), and `DT_HASH`/`DT_GNU_HASH` are omitted.
- Relocation kinds with no dynamic equivalent fail loudly with `LK035`; some hand-written
  absolute-address assembly will need GOT-relative or RIP-relative addressing.

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- A consumer needs GNU version scripts, symbol visibility attributes, copy relocations,
  weak symbol interposition semantics, `IFUNC`, or TLS relocations in `-shared` output.
- A consumer needs forwarded PE exports, `/EXPORT:` MSVC linker flags, delay-loaded imports,
  or bound imports.
- A consumer needs `-shared`/`-pie` with `-T` linker scripts, ELF32, Mach-O dylibs, or PE32
  `.reloc` entries beyond `HIGHLOW`/`DIR64`.
- A loader rejects `.dynsym` without `DT_HASH`/`DT_GNU_HASH`, or requires `.gnu.version`.
- A consumer needs deterministic DLL export ordinals assigned by a rule other than lowest
  unused ordinal starting at 1.

## 6. Basis

- `docs/plan/p30-toolchain-maturity-plan.md` §5 Batch 3B (`TC-464`, L2);
  `docs/adr/0270-linker-wave2-import-lib-got-elf32-comdat.md` Slice D (ELF GOT synthesis);
  `docs/adr/0279-linker-script-and-keep-section.md` D1 (static-only `-T` gating);
  `docs/design-linker.md` §4–§6 (PE32+ layout, imports, relocations) and §11–§12 (ELF64
  layout, dynamic linking and relocations).
- Source: `src/link/link_pe.c` (`link_relocs_apply`, `link_pe_build`), `src/link/link_elf_out.c`
  (`elf_dynamic`, `elf_got_prepare`, `elf_dynsym_prepare`, `link_elf_relocs_apply`,
  `link_elf_build`), `src/link/link_main.c` (option table, `link_cli_validate`),
  `src/link/link_internal.h` (`LinkImage`, `LinkRelocKind`).
- PE/COFF specification (base relocation block format, export directory layout) and System V
  AMD64 ABI (`ET_DYN`, `DT_RELA`, `R_X86_64_RELATIVE`, `R_X86_64_64`, `R_X86_64_GLOB_DAT`).
- Task card: `TC-464` (Confirmed).
