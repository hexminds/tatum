---
title: "tatum-link flat binary output and light section ordering (L2)"
adr_id: ADR-0246
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-17
category: decision
source_of_truth: true
---

# ADR-0246 tatum-link flat binary output and light section ordering (L2)

- **Status**: Accepted (2026-12-17; implementation tracked by `TC-392`)
- **Date**: 2026-12-17
- **Scope**: `tatum-link` flat binary output (`--oformat=binary`) and `--section-first`
  light section ordering. Inputs are static ELF64/ELF32 and COFF64/COFF32 objects. PE, ELF,
  Mach-O, and OMF output paths are unchanged. `--keep-section` is deferred (see D5).
- **Related**: PLAN-P28 §3 M3; ADR-0240 (bare-metal bases, §5 gap), ADR-0245 (boundary symbols),
  ADR-0220 (fixed section fold), ADR-0222 (32-bit parity); `matum` roadmap T-20.

## 1. Background and problem

`matum` T-20 builds a real 16→32→64 bootloader chain (e.g.
`matum/tests/x64_os/boot/loader.asm`). Such bootloaders need a **flat raw binary** linked from
several `.o`/`.obj` files at a fixed physical `--image-base`, with a Multiboot2 header
(`0xE85250D6`) at file offset `0`. `tatum-link` cannot produce this today:

1. Output format is implied by input format only (COFF→PE, ELF→ELF, Mach-O→Mach-O, OMF→MZ/COM);
   there is no flat binary emitter.
2. `link_elf.c`/`link_coff.c` fold every alloc section into the fixed four-section model
   (`.text`/`.rodata`/`.data`/`.bss`, ADR-0220), discarding input section names. A kernel cannot
   place `.multiboot`/`.boot` at offset `0`, and cannot preserve custom table sections.
3. ADR-0240 §5 explicitly left section ordering/retention open ("no linker script"); this gap
   blocks T-20.

GNU `ld` solves this with `--oformat binary` plus linker scripts. This ADR pins the minimal flat
binary emitter plus one light ordering option, explicitly without a linker-script parser.

## 2. Decision

### D1. Output format option `--oformat=binary`

Add a new long option `--oformat=<fmt>`. This ADR accepts exactly one value, `binary`; any other
value reports `LK009`. There is **no short option** on `tatum-link`: `-f` is `tatum`'s object-format
flag, and `tatum-link` exposes format selection through long options (`--oformat` matches GNU `ld`).

When set, the output is a **flat binary**: no ELF/PE header, no section headers, no symbol table, and
no padding beyond per-section alignment. The file is exactly the in-memory image bytes (minus `.bss`).

### D2. Input gating

`--oformat=binary` accepts only **static ELF64/ELF32** and **COFF64/COFF32** objects. The following
combinations report `LK009`:

- `-l` / `--dynamic-linker` dynamic imports (a flat image has no loader and no GOT/PLT runtime);
- Mach-O and OMF inputs (binary emission for them is out of scope for M3);
- `--subsystem` (PE-only) and `--lma-base` (VMA/LMA split needs a load-address header a flat image
  does not have; a flat binary's `--image-base` *is* the load address).

The existing mixing guards (`LK013` format mix, `LK023` bit-width mix) are unchanged.

### D3. Base address and layout

- Default `--image-base` for binary output is `0` (not ELF's `0x400000`/PE's `0x140000000`).
- There is **no page-alignment requirement** on `image_base` for binary output (the ELF `4 KiB`
  check and the Mach-O nonzero check do not apply). 32-bit targets still enforce the 32-bit address
  fit through the existing `LK008` range guard.
- Layout order is canonical RX → RO → RW → `.bss`:
  1. any `--section-first` sections, in CLI order (all placed before `.text`),
  2. `.text`,
  3. `.rodata` (ELF) / `.rdata` (COFF),
  4. `.data`,
  5. `.bss` (in-memory only).
- Each section's RVA is the previous section's end rounded up to the section's own alignment; its
  file offset equals its RVA (the file starts at the image base). The file is zero-padded up to each
  section's alignment boundary. `.bss` occupies RVA space but writes **no** file bytes;
  `__bss_start`/`__bss_end`/`_end`/`__kernel_end` still reflect its in-memory VMA (ADR-0245).

### D4. Section-name preservation and `--section-first`

- `LinkImage` gains an ordered `char **section_first` / `size_t n_section_first` list, owned by the
  image and freed in `link_image_free()`.
- The ELF readers (ELF64 and ELF32) and the COFF reader compare each alloc input section's **real
  name** (ELF: `e_shstrndx` + `sh_name`; COFF: the existing `coff_name`) against the list. On a
  match, the section is kept under its real name as a distinct `LinkOutSection` instead of being
  folded by flags (`elf_canon`/`coff_canon`). When the list is empty (the default) the readers fold
  exactly as today, so all existing outputs stay byte-identical.
- `--section-first <name>` is repeatable and order-preserving. Multiple input sections sharing a
  name merge into one output section in input order, consistent with existing section merging.
- If a `--section-first` name matches **no** input section, the link fails with `LK009`: a bootloader
  that depends on a header at offset `0` must fail loudly on a typo, not silently produce a broken
  image.

### D5. `--keep-section` deferred

`--keep-section <name>` and its `__start_<name>`/`__stop_<name>` boundary symbols are **not** in this
ADR. The plan marks it "optionally allow"; it additionally requires generalizing ADR-0245's
fixed-nine-name resolver to arbitrary names. D4's name-preservation plumbing is its prerequisite and
will be reused by a follow-up ADR when a consumer (`.init_array`, `.drivers`) appears.

### D6. Entry point (`-e`) optional for binary output

A flat binary has no header field for an entry address, so `-e` is **optional** with
`--oformat=binary`. When given, the symbol must resolve (`LK010`) but its value is unused in the
output. For all other output formats, `-e` remains required (unchanged).

### D7. Relocation application and boundary symbols

- After layout assigns RVAs, the new binary path calls the existing `link_synth_resolve()`
  (ADR-0245), so M2 boundary symbols resolve in binary output as well.
- Relocations are then applied by the existing per-format routines (`link_elf_relocs_apply` for ELF
  inputs, `link_relocs_apply` for COFF inputs); their math (`image_base + sec->rva + off`) needs no
  change.
- GOT/PLT/dynamic relocation kinds remain unsupported (`LK016`/`LK008`); since `-l` is rejected in
  D2, none can arise from dynamic imports.

### D8. New module and write

New `src/link/link_bin.c` provides `link_bin_layout()` (assign RVAs/file offsets, call
`link_synth_resolve()`, validate the entry and `LK008` range) and `link_bin_write_file()` (emit each
non-`.bss` section's raw bytes followed by zero padding to its next alignment; `.bss` contributes no
bytes). Declarations live in `link_internal.h`.

### D9. Diagnostics

No new `LK` code. Reused: `LK009` (option misuse / missing `--section-first` section), `LK008`
(address overflow), `LK010` (entry), `LK011` (output write), `LK016` (unsupported relocation).

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Full linker script (`-T`) parser with `SECTIONS`/`AT` | A subsystem (ADR-0240 §5); M3 is explicitly "light ordering, no parser". |
| `-f bin` short option on `tatum-link` | `-f` is `tatum`'s object-format flag; `tatum-link` uses long options and `--oformat` matches GNU `ld`. |
| Include `--keep-section` in this ADR | Deferred: it needs arbitrary-name boundary synthesis beyond ADR-0245's fixed set; the plan marks it optional. |
| Preserve custom section names for ELF/PE output too | Changes existing ELF/PE section headers and would break byte-exact goldens; ordering is only needed for flat binary today. |
| Silent no-op on a missing `--section-first` section | Dangerous: the bootloader would boot with its header missing from offset `0`. Fail loudly with `LK009`. |
| Emit `.bss` as file zeros | Wasteful for a kernel image; the zero-fill range is conveyed by the ADR-0245 boundary symbols, not file bytes. |
| Require `-e` for binary output | There is no header field to write it to; forcing it adds friction with no consumer. |

## 4. Consequences

**Positive**

- Bootloaders/kernels can produce a flat raw image at a fixed base with a Multiboot2 header at
  offset `0`, linked from multiple ELF/COFF objects.
- Closes the P26-M2 / ADR-0240 §5 gap (section placement for the boot image).
- Opt-in: without `--oformat=binary`/`--section-first`, every existing output is byte-identical.
- Reuses ADR-0245 boundary symbols and the existing relocation math unchanged.

**Negative**

- A flat binary carries no metadata (no symbol table, no section headers) until P28-M4; source-level
  GDB debugging requires the paired ELF image.
- `--section-first` is binary-only in M3; ELF/PE output still cannot place custom sections.
- Two new CLI options expand the public surface.
- `--keep-section` remains pending, so `.init_array`/driver-table conventions are not yet available.

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- A consumer needs `--keep-section`/`__start_<name>`/`__stop_<name>` (`.init_array`, `.drivers`)
  → follow-up ADR reusing D4.
- A consumer needs custom section placement in ELF/PE output, not only flat binary → P28-M4.
- A consumer must tolerate absent `--section-first` sections (silent no-op) → revisit D4.
- A consumer needs LMA ≠ VMA for a flat image (a self-relocating bootloader) → revisit the
  `--lma-base` rejection in D2.
- A consumer needs `--oformat` values beyond `binary` (`ihex`, `srec`, `elf` on COFF input) →
  extend D1.

## 6. Basis

- Upstream plan: `docs/plan/p28-os-kernel-toolchain.md` §3 M3; downstream `matum` roadmap T-20.
- ADR-0240 (bare-metal bases, §5 open ordering gap), ADR-0245 (boundary symbols and
  `link_synth_resolve`), ADR-0220 (fixed four-section fold), ADR-0222 (32-bit parity).
- Code: `src/link/link_main.c` (option table ~399–404, image-base default ~559–567, dispatch
  663–890), `src/link/link_elf.c` (`elf_canon`, ELF64/ELF32 readers), `src/link/link_coff.c`
  (`coff_canon`, `coff_name`), `src/link/link_elf_out.c` (`link_elf_layout`,
  `link_elf_relocs_apply`), `src/link/link_pe.c` (`link_layout`, `link_relocs_apply`),
  `src/link/link_merge.c` (`link_synth_resolve`), `src/link/link_internal.h` (`LinkImage` 110–152).
- Diagnostics: `docs/diagnostics.md` (`LK008`/`LK009`/`LK010`/`LK011`/`LK016` rows).
