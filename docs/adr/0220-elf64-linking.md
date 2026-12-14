---
title: ELF64 executable linking (static and glibc dynamic)
adr_id: ADR-0220
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: true
---

# ADR-0220 ELF64 executable linking (static and glibc dynamic)

- **Status**: Accepted (2026-12-10, the user approved the work to start)
- **Date**: 2026-12-10
- **Impact**: the `tatum-link` ELF64 output contract and CLI (the new `--dynamic-linker`),
  the new `src/link/` modules, the `LK` diagnostic range, and the design / test / status docs
- **Related**: [ADR-0219](0219-linker-introduction.md) D5 stage 2;
  [`design-object-files.md`](../design-object-files.md) §5 (ELF64 ET_REL);
  [`design-linker.md`](../design-linker.md)

## 1. Background

ADR-0219 authorised `tatum-link` to land in five stages, and stage 1 (TC-308) completed COFF
AMD64 → PE32+. Stage 2 requires linking the ELF64 ET_REL that `tatum -f elf64` produces into
Linux x86-64 executables, and wiring in system libraries and dynamic linking per D4.

Questions this stage must answer:

1. Whether the output is a fixed-base `ET_EXEC` or an `ET_DYN` (PIE); how the entry and the segment layout are determined.
2. How the glibc dependency is expressed: which file is read, how `.dynsym`/`.dynstr`/
   `.rela.plt`/`.dynamic` are built, and whether PLT/GOT uses lazy or immediate binding.
3. Whether undefined data symbols (copy relocation) and symbol versions (`printf@GLIBC_2.2.5`)
   are implemented in this batch.
4. Which options the CLI gains; the `-l` search rules in the ELF64 context.
5. Which diagnostic codes are added, and whether the existing `LK` semantics generalise.

## 2. Decision

### D1 Input and output

- Input: ELF64 `ET_REL` (`EI_CLASS = 64`, `e_machine = EM_X86_64`),
  including this repo's `tatum -f elf64` output and ABI-compatible objects of the same kind; reads
  sections such as `.text`/`.rodata`/`.data`/`.bss`, the `.symtab`/`.strtab`, and `.rela.*`.
- Output: ELF64 `ET_EXEC`, default base `0x400000`, page-aligned `0x1000`;
  the static and dynamic shapes are chosen by whether `-l` is given.
- Entry: `-e <symbol>` is required and is written to `e_entry` (base + offset within the section).

### D2 Static linking

- Same-named sections of several ET_RELs merge taking the maximum alignment, symbols resolve as
  global/weak/local, a duplicate strong definition reports `LK004`, and an undefined one reports `LK005`.
- Supported relocations: `R_X86_64_64` (`S + A`), `R_X86_64_PC32`
  (`S + A - P`), `R_X86_64_PLT32` (same as PC32 when defined),
  `R_X86_64_32`, `R_X86_64_32S`, `R_X86_64_16`, `R_X86_64_8`;
  a 32/16/8-bit result must fall in the matching unsigned or signed range, or `LK008` is reported.
- GOT-relative relocations such as `GOTPCREL`/`GOTPC32`/`GOT32`/`GOT64`/`GOTOFF64`
  report `LK016` in this batch and wait for a later one (fixed-base non-PIC code does not need them).

### D3 Dynamic linking (glibc)

- `-l <name>` in the ELF64 context names a shared library: searched in the `-L` directories, then the
  system directories (`/lib64`, `/usr/lib64`, `/lib/x86_64-linux-gnu`,
  `/usr/lib/x86_64-linux-gnu`, `/lib`, `/usr/lib`); the name is tried as-is first, then
  `lib<name>.so`, `lib<name>.so.6`, `lib<name>.so.1`; a linker script (a non-ELF magic) is
  skipped and the search goes on.
- Opening a shared library prefers the section header `SHT_DYNSYM`; when the section headers are
  missing it computes the symbol range from `PT_DYNAMIC`'s `DT_SYMTAB`/`DT_STRTAB`/`DT_STRSZ`
  and `DT_HASH`/`DT_GNU_HASH`, then scans linearly, without a full hash lookup.
- Undefined symbols are looked up in the library exports by name (`STB_GLOBAL`/`STB_WEAK` with
  `st_shndx != SHN_UNDEF`); functions and `STT_NOTYPE`/`STT_GNU_IFUNC`
  get a PLT import, while `STT_OBJECT`/TLS report `LK017` (no copy relocation).
- The dynamic artifact contains `.interp` (`--dynamic-linker`, default
  `/lib64/ld-linux-x86-64.so.2`), `.plt`, `.got.plt`, `.dynsym`,
  `.dynstr`, `.rela.plt` and `.dynamic`, plus the program headers `PT_INTERP` and
  `PT_DYNAMIC`.
- `.dynsym[0]` is the null symbol; each imported function gets one entry with `st_info = GLOBAL | FUNC`,
  `st_shndx = SHN_UNDEF`, and `st_value = st_size = 0`.
- Each `.rela.plt` entry is `R_X86_64_JUMP_SLOT`, with `r_offset` the GOT slot address,
  `r_info = sym << 32 | 7`, and `r_addend = 0`.
- The PLT stub is the 6-byte `FF 25 <disp32>`, with `disp32 = GOT slot address - (stub address + 6)`;
  the call site's `PLT32` relocation points at the stub.
- Binding is **immediate**: `.dynamic` writes `DT_FLAGS = DF_BIND_NOW` and
  `DT_BIND_NOW`, and lazy binding's `PLT0` and `GOT[1]/GOT[2]` protocol are not implemented;
  `.got.plt` still keeps the 3 reserved slots, with `DT_PLTGOT` pointing at its first address.
- `.dynamic` entries: `DT_NEEDED`, `DT_STRTAB`, `DT_SYMTAB`, `DT_STRSZ`,
  `DT_SYMENT`, `DT_JMPREL`, `DT_PLTRELSZ`, `DT_PLTREL = DT_RELA`,
  `DT_PLTGOT`, `DT_FLAGS`, `DT_BIND_NOW`, terminated by `DT_NULL`;
  when `.rela.dyn` is empty, `DT_RELA`/`DT_RELASZ` are not written.
- `DT_HASH`/`DT_GNU_HASH` are not generated: an executable exports no symbols for others to look
  up, and the loader handles `JUMP_SLOT` by symbol index, needing no hash table.
- `DT_NEEDED` uses the resolved library file name (e.g. `libc.so.6`), so that at run time the
  loader finds the same library again on the default paths.

### D4 Layout and program headers

- File order: ELF header → program header table → `.interp` (dynamic only) → `.text` →
  `.plt` (dynamic only) → `.rodata` → `.data` → `.got.plt` (dynamic only) →
  `.dynsym` → `.dynstr` → `.rela.plt` → `.dynamic` (dynamic only) →
  `.bss` (NOBITS, memory only) → `.shstrtab` → section header table.
  `.bss` sits last so that a middle position would not leave padding holes in the later file segments
  (implementation reordered it from the original order, see the "deviations" of card TC-309).
- Two `PT_LOAD`s: the read-only executable segment covers the ELF header, the program headers,
  `.interp`, `.text`, `.plt` and `.rodata`; the read-write one covers `.data`, `.got.plt`,
  the dynamic sections and `.bss`. Both satisfy `p_offset ≡ p_vaddr (mod 0x1000)`.
- `PT_GNU_STACK` marks a non-executable stack (`R|W`).
- The dynamic sections sit in the read-write segment with no `GNU_RELRO` (recorded as a limitation).
- `.bss` counts only toward `p_memsz` and takes no file bytes; empty sections stay out of the section table (`.text` excepted).

### D5 CLI

- The existing `-o`/`-e`/`-l`/`-L`/`--image-base`/`-h`/`--help`/`--version`
  keep their semantics; `--image-base` takes effect for ELF64 (default `0x400000`).
- New `--dynamic-linker <path>`: overrides the `PT_INTERP` interpreter path;
  valid only when linking dynamically.
- `--subsystem` belongs to PE only; using it with ELF64 input reports `LK009`.
- The input format is probed by file magic (`\x7fELF` vs COFF); mixing COFF and ELF64 reports
  `LK013`; the output format follows the input format, with no new `-f` option.

### D6 Diagnostics

- New `LK012` (the object file cannot be read or is not a valid ELF64 ET_REL),
  `LK013` (mixed input formats), `LK014` (the shared library cannot be opened or is not an ELF64 ET_DYN),
  `LK015` (no exported symbol found in the shared library), `LK016` (an unsupported ELF relocation type,
  such as the GOT family), `LK017` (data or TLS symbol imports not yet supported).
- The existing `LK005` (undefined symbol), `LK009` (invalid option), `LK010` (missing entry) and
  `LK011` (write failure) carry over, with their semantics generalised to both output formats.
- Exit codes are unchanged: `0` success, `1` link error, `2` usage error.

### D7 Explicitly out of scope

- PIE/`ET_DYN` executables, `GNU_RELRO`, and hardening options beyond `-z now`.
- Data symbol imports (copy relocation), TLS, symbol version sections, `DT_VERSYM`.
- Archive libraries (`.a`), static glibc (`libc.a` and `crt*.o`), debug info, LTO.
- Lazy binding, and the export hash tables that `dlopen`/`dlsym` need.

### D8 Verification

- Unit tests: `test_link_elf` (ET_REL reading, merging, static layout and relocation,
  GOT relocation errors), `test_link_elf_dyn` (dynsym/dynstr/rela.plt/PLT/GOT/
  `.dynamic` entries and `JUMP_SLOT`, with repeated links byte-identical).
- End-to-end `elf64_e2e` (Linux only; other platforms return 77, which does not count as a pass):
  the static fixture exits 42 via `syscall`; the dynamic one calls `puts` and `exit(42)` with `-l c`.
- Non-Linux hosts still run the structural golden: Python `struct` parses the ELF header, program
  headers, section table, `.dynamic`, `.dynsym` and `.rela.plt`, asserting the address relations and reproducibility.
- Run the full Debug/Release ctest and the doc gates per the "encoder/core code" row of
  `AGENTS.md` §2.2.

## 3. Rejected options

| Option | Why |
| --- | --- |
| Output PIE (`ET_DYN`) | Needs a full GOT/relocation model and `R_X86_64_RELATIVE` handling; a fixed-base ET_EXEC closes the loop with less risk |
| Lazy binding (`PLT0` + `GOT[1]/[2]`) | Would require replicating the loader and the `_dl_runtime_resolve` protocol exactly; immediate binding is deterministic, has shorter stubs and steadier tests |
| Implement copy relocation for data imports | Would need copy space reserved per data symbol plus `R_X86_64_COPY`, and drags in initialisation ordering; v1 promises function imports only |
| Parse `ld.so.cache` to locate libraries | Would need the binary cache format; a fixed directory list plus `-L` covers common distributions |
| Static-link glibc in v1 | Needs archive parsing and the system CRT objects, a long chain that conflicts with the "no CRT" principle |
| Implement symbol lookup with the full GNU hash | A linear symbol-table scan suffices at v1 scale and avoids implementing two hash formats |
| Reuse the PE layout code to emit ELF | The two formats' segment/section models differ widely, and forcing them to share makes the layout logic hard to verify |

## 4. Consequences

**Positive**

- `tatum-link` covers Linux x86-64, closing the loop from assembly to a runnable dynamically linked program.
- Static and dynamic share one symbol-merging and relocation core, which Mach-O 64 can reuse later.
- Immediate binding and no hash table make the artifact structure predictable, so the structural golden can assert precisely.

**Negative**

- Only function imports are supported; source that references glibc data symbols (such as `stdout`) cannot link.
- No PIE and no RELRO, so artifacts lack address randomisation and a read-only relocation table.
- Shared-library lookup relies on a fixed directory list, and unusual distributions need an explicit `-L`.
- One new public CLI option and 6 new diagnostic codes must be kept compatible long term.

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- A program that references glibc data symbols needs linking (the copy-relocation need arises more than twice).
- Hardening features such as PIE, ASLR or RELRO are needed.
- Archive libraries, static glibc or symbol versions are needed.
- The target distribution's interpreter path or library directories diverge from the default list for long.

## 6. Grounds

- ADR-0219 D4/D5 (dynamic linking and the stage split)
- [`design-object-files.md`](../design-object-files.md) §5 (how ELF64 ET_REL
  writes sections, symbols and relocations)
- [`design-linker.md`](../design-linker.md) (linker data flow and diagnostic conventions)
- System V ABI x86-64 (relocation arithmetic and program-header constraints), ELF gABI (dynamic segment tags)
- glibc dynamic-loader behaviour (`DT_BIND_NOW`, `JUMP_SLOT`, `DT_NEEDED` search)
