---
title: "Tatum Linker Design (tatum-link: PE32+/PE32, ELF64/ELF32, Mach-O 64/32, OMF/MZ)"
doc_id: DESIGN-LINK
version: 0.40
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
category: design
source_of_truth: true
---

# Tatum Linker Design (tatum-link: PE32+/PE32, ELF64/ELF32, Mach-O 64/32, OMF/MZ)

> This document records the implementation contract of [ADR-0219](adr/0219-linker-introduction.md) phase 1 (TC-308), [ADR-0220](adr/0220-elf64-linking.md) phase 2 (TC-309), [ADR-0221](adr/0221-macho64-linking.md) phase 3 (TC-310) and [ADR-0222](adr/0222-32bit-linking.md) phase 4 (TC-311): how `tatum-link` links COFF object files produced by `tatum -f win64/win32` into PE32+/PE32, ELF ET_REL produced by `tatum -f elf64/elf32` into Linux x86-64/x86 ET_EXEC, Mach-O MH_OBJECT produced by `tatum -f macho64/macho32` into macOS MH_EXECUTE, and 16-bit OMF produced by `tatum -f omf` into DOS MZ EXE or `.COM` ([ADR-0223](adr/0223-omf-dos-linking.md), TC-312). The 16-bit phase is appended to this file batch by batch, with no separate design document of the same name.

## 1. Scope

- Inputs: COFF AMD64 (`0x8664`) or I386 (`0x014C`), ELF64/ELF32 little-endian x86 ET_REL, Mach-O 64/32 little-endian x86 MH_OBJECT, or 16/32-bit OMF (32-bit in §17); these formats must not be mixed within one link (`LK013`), nor may 16/32/64-bit objects be mixed (`LK023`).
- Outputs: PE32+/PE32 console or GUI programs, fixed-base ELF64/ELF32 ET_EXEC, fixed-base Mach-O 64/32 MH_EXECUTE, or DOS MZ EXE / `.COM` (from 16-bit OMF input), PE32 (from 32-bit OMF input).
- PE dynamic linking: resolve undefined symbol names against the export table of the DLL named by `-l <dll>`, generate ILT/IAT and `FF 25` jump stubs; forwarded exports (`DLL.Function`) are resolved by the system loader — the linker only checks that the forward string exists. MSVC COFF import libraries (`.lib` short-format `IMPORT_OBJECT_HEADER` members) are read for by-name and by-ordinal imports (ADR-0270 Slice A).
- ELF dynamic linking: `-l <name>` names a shared library; undefined function symbols resolve to `.plt` stubs + `.got.plt` slots + `R_X86_64_JUMP_SLOT` in `.rela.plt`, bound eagerly; ELF64 data imports are accepted when every reference is `GOTPCREL` (a zeroed `.got` slot plus `R_X86_64_GLOB_DAT` in `.rela.dyn`, no `.plt` stub); direct data references, TLS imports and ELF32 data imports report `LK017` (ADR-0283 D1).
- ELF64 local-exec TLS: `.tdata`/`.tbss` inputs keep `SHF_TLS` and `STT_TLS`, the linker emits `PT_TLS` and resolves `R_X86_64_TPOFF32` (`wrt ..tpoff`) relative to the thread pointer; `-shared` rejects local-exec TLS with `LK035` and imported TLS reports `LK017` (ADR-0283 D4/D5).
- Mach-O dynamic linking: `-l system` (or `System`/`libSystem`) resolves to `/usr/lib/libSystem.B.dylib`, or to the SDK TAPI text stub `libSystem.B.tbd` when that dylib is not on disk (macOS 11+, ADR-0273); undefined functions get `FF 25 disp32` stubs in `__stubs` and slots in `__got`, back-patched at load time by eager-bind opcodes in `LC_DYLD_INFO_ONLY`; `OBJECT` exports get an 8-byte `__got` pointer slot with an eager `POINTER` bind and no `__stubs` entry; TLS imports report `LK017` (ADR-0283 D3).
- Both Mach-O forms write `LC_LOAD_DYLINKER`, `LC_MAIN`, `LC_BUILD_VERSION` and an ad-hoc code signature (`LC_CODE_SIGNATURE`).
- Not doing: debug-info passthrough beyond the `-g` paths of §21/§26/§28 (Mach-O `-g` emits native `LC_SYMTAB` only, ADR-0306; Mach-O DWARF passthrough deferred, ADR-0282 D8), PE CFI-to-UNWIND_INFO mapping, `.eh_frame_hdr`/personality/LSDA (ADR-0282 D5/D11), incremental linking, delay loading, Mach-O lazy binding/`chained fixups`/arm64, 16-bit far commons; 32-bit OMF does not do 4 GByte segments, `LOC=11` 48-bit pointers, `LOC=1/2` or DOS-extender output (§17). Archive-library **production** is handled by the separate tool `tatum-ar` (ADR-0226/0227, §18); the linker only reads. ASLR is opt-in (§25); PE exception/unwind tables come from the MASM `PROC FRAME` path.

## 2. Modules and data flow

| Module | Responsibility |
| --- | --- |
| `src/link/link_main.c` | CLI, DLL/shared/static library search, phase orchestration, exit codes |
| `src/link/link_coff.c` | COFF (AMD64/I386) header/section/symbol/relocation reading, merge by section |
| `src/link/link_merge.c` | Output sections, symbol table, relocation registration and lookup |
| `src/link/link_import.c` | PE export-table reading, import-table layout, IAT/stub patching |
| `src/link/link_pe.c` | Section layout, relocation application, PE32+/PE32 headers and file writing |
| `src/link/link_elf.c` | ELF64/ELF32 ET_REL section/symbol/RELA/REL reading, merge by flags |
| `src/link/link_elf_dyn.c` | ELF64/ELF32 ET_DYN export-table reading, PLT imports and dynamic-section sizing |
| `src/link/link_elf_out.c` | ELF64/ELF32 layout, relocations, program/section headers and file writing |
| `src/link/link_ehframe.c` | `.eh_frame` merge: CIE dedup and FDE CIE-pointer rewrite (ADR-0282 D4) |
| `src/link/link_macho.c` | Mach-O 64/32 MH_OBJECT section/symbol/relocation reading and merging |
| `src/link/link_macho_dyn.c` | Mach-O MH_DYLIB export reading, `__stubs`/`__got` imports |
| `src/link/link_macho_out.c` | MH_EXECUTE layout, bind opcodes, ad-hoc signature and writing |
| `src/link/link_lib.c` | Microsoft Library archive reading and on-demand pulling of 16/32-bit OMF members |
| `src/link/link_sha256.c` | C11 SHA-256 for CodeDirectory page hashes |
| `src/link/link_internal.h` | Internal data model and cross-module prototypes |

Pipeline:

```
read COFF (possibly multiple)
  → merge .text/.rdata/.data/.bss and global/local symbols
  → resolve undefined symbols: objects first, then DLL exports; generate .text stubs
  → layout: fixed section order, RVA, file offsets, entry RVA
  → build .idata: import descriptors, ILT/IAT, hint/name, DLL names
  → apply relocations (ADDR64/ADDR32/ADDR32NB/REL32/SECTION/SECREL)
  → write PE32+ (headers, section table, section data, import directory)
```

ELF64 path (dispatched by the input's first 4 bytes):

```
read ET_REL (possibly multiple; merge .text/.rodata/.data/.bss by sh_flags)
  → resolve undefined symbols: look up -l shared-library exports, build .plt stubs and .got.plt slots
  → layout: fixed section order, vaddr = image_base + file_off, entry address
  → build .interp/.dynsym/.dynstr/.rela.plt/.dynamic
  → apply relocations (64/PC32/PLT32/32/32S/16/8)
  → write ET_EXEC (ELF header, program headers, section data, .shstrtab, section header table)
```

Mach-O 64 path (dispatched by the input's first 4 bytes):

```
read MH_OBJECT (possibly multiple; merge four section kinds by segname/sectname and attributes)
  → resolve undefined symbols: look up -l dylib nlist exports, build __stubs stubs and __got slots
  → layout: __PAGEZERO → __TEXT → __DATA → __LINKEDIT, entry file offset
  → generate LC_LOAD_DYLIB/LC_DYLD_INFO_ONLY eager-bind opcodes
  → apply relocations (UNSIGNED/SIGNED/BRANCH)
  → generate ad-hoc CodeDirectory, write MH_EXECUTE and LC_CODE_SIGNATURE
```

## 3. COFF reading and merging

- Names: all three forms accepted — short names (≤8 bytes), `<4 zeros><offset>` and `/offset`;
  the latter is the form used by this repo's COFF writer and NASM.
- Section classification: `CNT_CODE` or a name starting with `.text`/`.code` → `.text`;
  uninitialized → `.bss`; `.rdata`/`.rodata`/`.const` → `.rdata`;
  `.data` → `.data`; other initialized sections merge into `.data`.
- Discarded: `LNK_REMOVE`, `MEM_DISCARDABLE`, `.debug*`, `.llvm*`,
  `.drectve` do not participate in output; their symbols and relocations are skipped.
- Alignment: from the high 4 bits of section characteristics (1…8192), taking the maximum when merging; `COMMON`
  symbols are allocated to `.bss` and aligned to 16.
- Symbols: global/weak/local; local symbols get a unique internal name of `@<object index>.<symbol index>`
  to avoid cross-object conflicts; duplicate strong definitions report `LK004`.
- Relocations: `ADDR64`, `ADDR32`, `ADDR32NB`, `REL32`, `SECTION`,
  `SECREL`; other types report `LK008`. Addends are read back from the field, per COFF semantics.
- COMDAT: deduplicated by symbol name (`link_coff.c`); the `IMAGE_COMDAT_SELECT_*` selection rules are honored (ADR-0270 Slice C): `NODUPLICATES` (a duplicate strong definition reports `LK004`), `ANY`, `SAME_SIZE`, `EXACT_MATCH`, `ASSOCIATIVE` and `LARGEST` (the larger section wins). Section merges are deferred until all direct inputs are parsed (`link_coff_load_mem()` queues, `link_coff_flush()` selects across the queue and then merges), so a `LARGEST` loser is dropped before layout and only the larger copy is emitted (TC-468); archive (`.lib`) members are still flushed one member at a time because the resolution loop needs each member's symbols immediately, so a `LARGEST` key spread across archive members keeps the earlier redirect-only behaviour (`BUG-073` boundary).

## 4. PE32+ layout

- Section order fixed as `.text → .rdata → .data → .bss → .idata`; empty sections are not written
  to the file (except `.text`); custom sections are appended at the end.
- Default ImageBase `0x140000000`, SectionAlignment `0x1000`,
  FileAlignment `0x200`; the header area is computed from the actual section count and aligned to `FileAlignment`.
- Each section's file offset is aligned to `FileAlignment`; `.bss` occupies no file bytes.
- `SizeOfImage` is the end address of the last section rounded up to `SectionAlignment`.
- Entry: `-e <symbol>` must point to a defined symbol, RVA = section RVA + offset within section.
- Headers: PE32+ magic `0x20B`, optional header `0xF0`, 16 data directories;
  import directory index 1, IAT index 12; timestamp and checksum written as 0 for reproducibility.
- Characteristics: `EXECUTABLE_IMAGE | LARGE_ADDRESS_AWARE | RELOCS_STRIPPED`
  (`0x0023`); Subsystem defaults to console (3), can be changed to windows (2),
  efi_application (10), efi_boot_service_driver (11) or efi_runtime_driver (12) (ADR-0299).

## 5. Imports and jump stubs

- DLL search: first `-L` directories, then `%SystemRoot%/System32`, finally the current directory;
  names may include or omit `.dll`.
- Export table: parse the PE32/PE32+ export directory, name table, ordinal table and function table;
  forwarded exports (function RVA within the export directory range) only have their string validated as readable.
- Each undefined symbol gets a 6-byte stub at the end of `.text`
  `FF 25 <RIP-relative displacement>` pointing to an IAT slot in `.idata`; the call site's
  `REL32` relocation points to the stub.
- `.idata` order: import descriptor → ILT per group → IAT per group → hint/name →
  DLL name. ILT/IAT slots store the **RVA** of hint/name; descriptor fields also store RVAs.
- Import directory size = `(number of DLL groups + 1) * 20`; the IAT directory covers all IAT arrays.
- Data imports (`__imp_<name>`, ADR-0283 D1): the symbol resolves to the IAT slot VA in `.idata`; no `.text` jump stub is generated, the import name recorded is `<name>` (the `__imp_` prefix is stripped), and ILT/IAT hint/name entries are still written. Unresolved names still report `LK005`.

## 6. Relocations

- `ADDR64`: write 64-bit VA; `ADDR32`: write 32-bit VA with overflow check;
  `ADDR32NB`: write RVA; `REL32`: `S + A - (P + 4)`, checked as int32;
  `SECTION`: write the 1-based section number; `SECREL`: write the offset within the target section.
- Absolute symbols (COFF section number -1) are treated as constants; undefined and not importable reports `LK005`.
- Out-of-bounds writes or displacement overflow report `LK008`, never silently truncated.

## 7. Diagnostics and exit codes

| Code | Meaning |
| --- | --- |
| LK001 | No input object files |
| LK002 | Object file unreadable or not valid COFF |
| LK003 | Machine type neither AMD64 nor I386 |
| LK004 | Duplicate symbol definition |
| LK005 | Undefined symbol (not provided by objects, import DLLs or static libraries) |
| LK006 | Import DLL cannot be opened or is not PE |
| LK007 | DLL export table corrupt or forward cannot be resolved |
| LK008 | Unsupported relocation/section characteristic or address out of range |
| LK009 | Invalid command-line option |
| LK010 | Entry symbol not found or undefined |
| LK011 | Output file cannot be opened or write failed |
| LK012 | Object file is not valid ELF64/ELF32 x86 ET_REL |
| LK013 | COFF, ELF and Mach-O object files mixed in input |
| LK014 | ELF shared library cannot be opened or is not valid ELF64 x86-64 ET_DYN |
| LK015 | Required export symbol not found in loaded ELF shared library |
| LK016 | Unsupported ELF relocation type (GOT family, etc.) |
| LK017 | Importing data or TLS symbols is unsupported |
| LK018 | Object file is not valid Mach-O 64/32 x86 MH_OBJECT |
| LK019 | Mach-O shared library cannot be opened or is not valid Mach-O 64/32 x86 dylib |
| LK020 | Required export symbol not found in loaded Mach-O shared library |
| LK021 | Unsupported Mach-O relocation type or invalid relocation field |
| LK022 | Mach-O layout, dyld bind info or ad-hoc signature construction failed |
| LK023 | 32-bit and 64-bit object files mixed in one link |
| LK024 | OMF record corrupt (length, checksum or index out of range) |
| LK025 | Unsupported OMF record or attribute |
| LK026 | Unsupported FIXUPP form or cross-segment near reference |
| LK027 | MZ/COM/OMF layout failed (segment, entry, stack out of range or invalid group structure) |
| LK028 | `.COM` constraints not met (multiple segments or entry beyond 64 KiB) |
| LK029 | Static library cannot be opened or is not a valid Microsoft Library |
| LK030 | Static-library member is not an OMF object file |

Exit codes: `0` success, `1` link error, `2` usage error; diagnostics always go to stderr,
format follows `file:line:col: error|warning|note:`, with `tatum-link` as the pseudo-filename for tool-level errors.

## 8. Known limitations

- Fixed base address with no `.reloc` generated; ASLR not enabled. ELF output has one VMA base
  and at most one linear LMA base (`--lma-base`, ADR-0240); there is no linker script, no custom
  section order and no per-segment LMA.
- No CRT linking; entry is user-specified and global constructors are not called; to use system APIs such as
  `ExitProcess`, pass `-l kernel32` explicitly.
- PE import libraries (MSVC `.lib` COFF short-format `IMPORT_OBJECT_HEADER` members) are parsed for
  by-name and by-ordinal imports (ADR-0270 Slice A); the PE path otherwise still reads DLL export
  tables directly. The 32-bit OMF `.lib` is a Microsoft Library static library
  (§17), not a COFF import library.
- COFF static `.lib` archives (§18, ADR-0238), ELF64 static `.a` archives (§22, ADR-0248) and ELF32
  static `.a` archives (ADR-0270 Slice B) are supported; `-g` debug passthrough works for static
  ELF64/ELF32 (DWARF, §21/§26) and static PE32+/PE32 (CodeView `.debug$S`/`.debug$T`, §26, ADR-0282
  D6/D7), and ELF `.eh_frame` from `.cfi_*` is merged (§26, ADR-0282 D4). Still unsupported: Mach-O
  `-g` passthrough (ADR-0282 D8) and PE CFI-to-UNWIND_INFO mapping (ADR-0282 D5; PE unwind stays on
  the MASM `PROC FRAME` path); 16-bit OMF Microsoft Library reading is in §16 (D14), 32-bit in §17.
- Empty sections are not written to PE; `SECTION` relocations referencing an empty section have no practical meaning.
- Supports x86-64, i386, 16-bit OMF (output MZ EXE or `.COM`) and 32-bit
  OMF (output PE32); see §16 for the 16-bit batch scope, §17 for 32-bit.
- 32-bit does not generate `.reloc`/PIE; PE32 has a fixed base; ELF32 and Mach-O 32 also use
  eager binding only, with no GOT data imports.
- Mach-O imports only functions with eager binding; no lazy bind, weak bind,
  export trie or `chained fixups`; arm64 and PIE unsupported.
- Mach-O ad-hoc signatures are only for local running; no certificates, no timestamps.

## 9. Verification

- `test_link_coff`: COFF reading, relocations, undefined symbols and machine-type errors.
- `test_link_merge`: section alignment merging, global/local symbols, duplicate definitions and undefineds.
- `test_link_pe`: PE32+ header/section table, reproducibility, fake-DLL imports and stubs.
- `link_pe64_e2e` (Windows only): assemble → link → run, asserting exit code 42
  and `kernel32.dll`/`ExitProcess` import; skipped with 77 on non-Windows.
- `test_link_elf`: ELF64 ET_REL merging, unique local-symbol names, 64/PC32/32/32S/16/8
  relocations, ET_EXEC header fields and reproducibility; GOT family reports `LK016`, non-ET_REL reports
  `LK012`.
- `test_link_elf_dyn`: fake ET_DYN export lookup, PLT/GOT/`.rela.plt`/
  `.dynamic` contents, missing symbol `LK015`, data symbol `LK017`, invalid library `LK014`.
- `elf64_e2e` (structural and CLI checks on all hosts; running the produced binary and the glibc dynamic part on Linux only): assemble → static link → inspect ELF layout (exit code 42 run on Linux); then dynamically link glibc with
  `-l c`, asserting `PT_INTERP`/`PT_DYNAMIC`, dynamic sections and
  `DT_NEEDED`, and run (exit code 42); covers high-half `--image-base`, `--lma-base` `p_paddr`
  split, `LK008` base/LMA overflow, and `LK005/LK009/LK010/LK012/LK013/LK014`.
- `test_link_macho`: MH_OBJECT merging, symbol offsets, pcrel addend normalization,
  `BRANCH`/`UNSIGNED` relocations, MH_EXECUTE layout, `LC_MAIN`, signature structure and
  reproducibility; `LK018/LK021/LK010`.
- `test_link_macho_dyn`: fake MH_DYLIB exports, TAPI v3/v4 `.tbd` text stubs
  (`install-name`, function/data symbols, `$ld$` skip, malformed stub), `__stubs`/`__got`, eager-bind
  opcodes, `LC_LOAD_DYLIB`/`LC_DYLD_INFO_ONLY`; `LK017/LK019/LK020`.
- `macho64_e2e`: structural checks on all hosts (segments, entry, signature, first-page hash,
  empty `LC_DYLD_INFO_ONLY`/`LC_DYSYMTAB`/`LC_SYMTAB` and `LC_LOAD_DYLIB` in static images),
  macOS adds `-l system` dynamic checks and static/dynamic runs (exit code 42);
  on non-macOS exits 77 as skipped.
- `test_link_coff`/`test_link_pe`/`test_link_elf`/`test_link_elf_dyn`/
  `test_link_macho` gain 32-bit cases; `link_pe32_e2e` (Windows run exit code
  42), `elf32_e2e` (structural check + Linux run), `macho32_e2e` (structural check).
- Full Debug/Release CTest and documentation gates per `AGENTS.md` §2.2.

## 10. ELF64 reading and merging

- Input detection: first 4 bytes `7F 45 4C 46` → ELF64; otherwise treated as COFF.
  Requires `ELFCLASS64`, `ELFDATA2LSB`, `ET_REL`, `EM_X86_64`, else `LK012`.
- Section classification based only on `sh_flags`: `SHF_EXECINSTR` → `.text`; `SHF_WRITE` →
  `.data`; `SHT_NOBITS` → `.bss`; other allocatable sections → `.rodata`. Non-
  `SHF_ALLOC` sections (debug, comments) are discarded.
- Symbols: `STT_SECTION` is not registered as a standalone symbol; during relocation it is converted by
  "target output section base + input section base + addend"; undefined global/weak symbols keep their original names, local symbols are
  uniquified with `@<object index>.<symbol index>`; `SHN_ABS` is treated as a constant, `SHN_COMMON`
  is allocated to `.bss`.
- Relocations: read `SHT_RELA` (24 bytes, `r_info = sym << 32 | type`); map
  `R_X86_64_64/PC32/PLT32/32/32S/16/8`; GOT family and unknown types report `LK016`.
- RELA tables whose target section does not participate in the link are skipped entirely.

## 11. ELF64 layout and dynamic linking

- Default ImageBase `0x400000`, changeable with `--image-base` but must be 4 KiB aligned
  (else `LK009`); `vaddr = image_base + file_off`. Section order: `.interp → .text → .plt → .rodata → .data →
  .got.plt → .dynsym → .dynstr → .rela.plt → .dynamic → .bss`.
- Bare-metal / high-half images (ADR-0240): `--image-base` accepts any 64-bit 4 KiB-aligned
  address; when `image_base + image_end` would exceed the width limit (64-bit `2^64-1`, 32-bit
  `0xFFFFFFFF`) the link fails with `LK008` instead of silently wrapping a `PT_LOAD` address.
  `--lma-base <address>` (static ELF only; non-ELF or `-l` present reports `LK009`) writes
  `PT_LOAD` `p_paddr = lma_base + offset` while `p_vaddr` stays `image_base + offset`; without
  the option `p_paddr = p_vaddr`. Non-`PT_LOAD` program headers always keep `p_paddr = p_vaddr`.
  The same rules apply to ELF32.
- Two `PT_LOAD` segments: the R+X segment starts at file 0, covering headers, `.interp`, `.text`,
  `.plt`, `.rodata`; the R+W segment starts at the next 0x1000 boundary, covering `.data`,
  `.got.plt`, dynamic sections and `.bss`. `.bss` counts only toward `p_memsz`.
- Dynamic linking additionally adds `PT_INTERP`, `PT_DYNAMIC` and `PT_GNU_STACK`; the interpreter
  is specified by `--dynamic-linker`, default `/lib64/ld-linux-x86-64.so.2`.
- The first 3 slots of `.got.plt` are reserved; import slots start from the 4th; each imported `.plt`
  stub is `FF 25 <disp32>` pointing to the corresponding GOT slot.
- `.dynamic` writes `DT_NEEDED`, `DT_PLTGOT`, `DT_STRTAB`, `DT_SYMTAB`,
  `DT_STRSZ`, `DT_SYMENT`, `DT_PLTRELSZ`, `DT_PLTREL`, `DT_JMPREL`,
  `DT_BIND_NOW`, `DT_FLAGS(DF_BIND_NOW)` and `DT_NULL`; no `DT_RELA`
  family (no `.rela.dyn`).
- Shared-library search: first `-L` directories, then `/lib64`, `/usr/lib64`,
  `/lib/x86_64-linux-gnu`, `/usr/lib/x86_64-linux-gnu`, `/lib`, `/usr/lib`;
  candidate names are the original name, `lib<name>.so`, `lib<name>.so.6`, `lib<name>.so.1`,
  skipping non-ELF files (e.g. linker scripts). `SONAME` takes precedence for `DT_NEEDED`.
- Export lookup linearly scans `SHT_DYNSYM` by name; when there is no section header, `PT_DYNAMIC` +
  `DT_HASH`/`DT_GNU_HASH` determine the symbol count. `FUNC`/`NOTYPE`/`IFUNC` are imported as functions;
  ELF64 `OBJECT` exports are imported as data only when every reference to the symbol is `GOTPCREL`
  (at least one reference required), otherwise `LK017`. Data imports get a zeroed `.got` slot,
  `STT_OBJECT` dynsym entries, and `R_X86_64_GLOB_DAT` relocations (`r_offset` = slot VA,
  `r_info` = import dynsym index, `r_addend` = 0) appended to `.rela.dyn`; data-only links size
  `.dynamic` for `DT_NEEDED` plus `DT_NULL` and skip empty `.plt`/`.got.plt`/`.rela.plt` sections.
  Data imports are ELF64-only; ELF32 data and all TLS imports report `LK017`.
- Local-exec TLS (`ADR-0283 D4/D5`): the ELF64 reader maps `SHF_TLS` inputs to `.tdata`
  (PROGBITS) or `.tbss` (NOBITS), keeps `STT_TLS` symbols, and the writer orders `.tdata`/`.tbss`
  before `.bss` in the RW `PT_LOAD`. When any TLS section exists the writer emits `PT_TLS` with
  `p_vaddr` = block start VMA, `p_filesz` = `.tdata` size, `p_memsz` = block end − start,
  `p_align` = max alignment. `R_X86_64_TPOFF32` computes
  `(S + A) − (block_start_vma) − align_up(p_memsz, p_align)`; `-shared`/`-pie` output reports
  `LK035`, non-TLS relocation targets or overflow report `LK008`, and imported TLS symbols report
  `LK017`. Outputs without TLS sections remain byte-identical.

## 12. ELF64 relocations

- `R_X86_64_64`: `S + A`; `R_X86_64_PC32`/`PLT32`: `S + A - P`;
  `R_X86_64_32`: `S + A` and must fall in `[0, 2^32)`; `32S`: int32;
  `16`/`8`: truncated after unsigned/signed range checks.
- `PLT32` for imported functions points to the `.plt` stub after symbol resolution, so it uses
  the same formula as ordinary PC32; calls to exported functions do not go through the GOT.
- `R_X86_64_TPOFF32` (`wrt ..tpoff`, width 4): `(S + A) − (tls_block_start_vma) − align_up(p_memsz, p_align)`, checked as int32; only ELF64 non-shared output supports it (ADR-0283 D4/D5).
- Overflow and out-of-bounds writes report `LK008`; undefined symbols report `LK005` during import resolution.
- No `.symtab` is emitted by default; the section header table and `.shstrtab` are at the end of the
  file and not in any segment. Opt-in `-g`/`--emit-symtab` adds `.symtab`/`.strtab` and `.debug_*`
  passthrough (§21).

## 13. Mach-O 64 reading and merging

- Input detection: first 4 bytes little-endian `CF FA ED FE` (`0xFEEDFACF`) → Mach-O;
  requires `CPU_TYPE_X86_64`, `CPUSUBTYPE_X86_64_ALL`, `MH_OBJECT`, else
  `LK018`. 32-bit Mach-O is also dispatched to Mach-O and reported by the reader as `LK018`.
- Section merging: `__TEXT,__text` → `.text`; `__TEXT,__const` → `.rodata`;
  `__DATA,__data` → `.data`; `__DATA,__bss` (`S_ZEROFILL`) → `.bss`;
  other sections are assigned to the four kinds by `S_ATTR_PURE_INSTRUCTIONS`/`S_ATTR_SOME_INSTRUCTIONS` and
  `segname`; `__DWARF` and `S_ATTR_DEBUG` sections are discarded.
- Symbols: `N_SECT|N_EXT` is a global definition, `N_SECT` a local definition; `N_UNDF|N_EXT`
  is undefined, `N_ABS` absolute; `N_WEAK_DEF`/`N_WEAK_REF` map to weak definition/
  weak reference; `N_UNDF` common symbols with `n_value != 0` are placed in
  `.bss` aligned per `n_desc`; local symbols are uniquified with `@<object index>.<symbol index>`.
- Relocations: 8-byte entries in `LC_SEGMENT_64` sections. `X86_64_RELOC_UNSIGNED`
  (8 bytes, non-pcrel) → `S + A`; `SIGNED`/`BRANCH` (4 bytes, pcrel) →
  field value normalized to `A - 4` then `S + A - P`. With `r_extern=0`, the low 24 bits are a
  1-based section number and the target is "output section base + input section's base within output section + field value".
  GOT/TLV/SUBTRACTOR and other types report `LK021`.
- Relocation references to sections not participating in the link report `LK021`; relocation fields out of range or in a
  zerofill section likewise report `LK021`.

## 14. Mach-O 64 layout, binding and signing

- Default fixed base `0x100000000`, changeable with `--image-base` and must be 4 KiB aligned
  (else `LK009`); page size `0x1000`. Segment order fixed as
  `__PAGEZERO` (vmaddr 0, vmsize = image_base, no file bytes) → `__TEXT`
  (headers/load commands, `__text`, `__const`, `__stubs`) → `__DATA`
  (`__data`, `__bss`, `__got`) → `__LINKEDIT` (bind opcodes, signature).
- Both forms emit `LC_LOAD_DYLINKER(/usr/lib/dyld)`, `LC_MAIN`,
  `LC_BUILD_VERSION(platform macOS, minos 11.0)`, `MH_NOUNDEFS` and
  `LC_CODE_SIGNATURE`, plus an all-zero `LC_DYLD_INFO_ONLY`, `LC_DYSYMTAB` and
  `LC_SYMTAB` (ADR-0272; macOS dyld rejects images without them); a static image
  (`n_imports == 0`) additionally emits `LC_LOAD_DYLIB /usr/lib/libSystem.B.dylib`
  because dyld refuses `LC_MAIN` without libdyld. The dynamic form emits a
  populated `LC_DYLD_INFO_ONLY` bind stream and sets `MH_DYLDLINK|MH_TWOLEVEL`.
- Shared-library search: `-l system`/`System`/`libSystem` special-cased to
  `/usr/lib/libSystem.B.dylib`; when that file is absent (macOS 11+) it falls back to
  `libSystem.B.tbd` in `$SDKROOT/usr/lib`, the CommandLineTools/Xcode SDKs, then each `-L`
  directory (ADR-0273); other names first `-L`, then `/usr/lib`,
  `/usr/local/lib`, `/System/Library/Frameworks`, with candidate names of the original,
  `<name>.dylib`, `lib<name>.dylib`, `lib<name>.B.dylib`.
- Export lookup linearly scans `LC_SYMTAB`'s `nlist_64` by name: `N_SECT` classified as function/data by its
  section; `N_INDR` (reexport stubs such as libSystem) treated as function;
  `N_ABS` as data. A TAPI text stub (`--- !tapi-tbd`) instead fills the same export
  table: `install-name:` is the recorded name, `symbols:`/`weak-symbols:` are functions,
  `data:`/`thread-local:` are data (ADR-0273); a stub yielding no symbols reports `LK019`.
  Functions are imported through `__stubs`; `OBJECT` data exports get an 8-byte `__got` pointer slot
  with an eager `POINTER` bind and no `__stubs` entry, and the symbol address is the slot VA; TLS
  imports report `LK017` (ADR-0283 D3). TAPI `thread-local:` symbols are classified as TLS (not data).
- Each function import gets a 6-byte `FF 25 <disp32>` stub in `__TEXT,__stubs`, pointing to an 8-byte slot in
  `__DATA,__got`; data imports use only the slot. Eager-bind opcodes in order are
  `SET_DYLIB_ORDINAL_IMM`, `SET_SYMBOL_TRAILING_FLAGS_IMM`,
  `SET_TYPE_IMM(POINTER)`, `SET_SEGMENT_AND_OFFSET_ULEB`, `DO_BIND`,
  `DONE`; no lazy/weak bind or export trie.
- Ad-hoc signature: `LC_CODE_SIGNATURE` points to a SuperBlob at the end of `__LINKEDIT`,
  containing a CodeDirectory (SHA-256, `hashType=2`, 4 KiB page size,
  `codeLimit` = signature start, identifier `tatum-link`, 5 special slots),
  empty Requirements and empty Entitlements; signature data itself is excluded from page hashes.
- Zerofill layout: whenever `__bss` is present, `__DATA`'s `vmsize` exceeds its `filesize`.
  `__LINKEDIT` advances in two separate coordinates — virtual address by
  `data_off + data_vmsize` (past all zerofill bytes), file offset by
  `data_off + data_filesize` (immediately after the last file-backed byte) — so
  `__LINKEDIT.vmaddr >= __DATA.vmaddr + __DATA.vmsize` and `__LINKEDIT.fileoff ==
  __DATA.fileoff + __DATA.filesize` (TC-469). Without `__DATA` both coordinates equal
  `__TEXT`'s `vmsize`.
- Layout or signature construction failure reports `LK022`, never producing a file that "looks successful but cannot run".

## 15. The three 32-bit formats (TC-311)

- Width model: `LinkImage.bits` is determined by the first input (COFF machine, ELF class,
  Mach-O magic); inconsistent later inputs report `LK023`. One link command produces only one
  width, with no zero-extension or reassembly.
- Default bases: PE32 `0x400000`, ELF32 `0x08048000`, Mach-O 32 `0x1000`;
  when `--image-base` is given explicitly it is still validated per format (PE32 must fit in 32 bits,
  ELF/Mach-O still require 4 KiB alignment).
- COFF I386: accepts `DIR32(0x0006)`, `DIR32NB(0x0007)`, `REL32(0x0014)`,
  `SECTION`, `SECREL`; `REL32` still uses `S + A - (P + 4)`.
- PE32: optional header magic `0x10B`, size `0xE0`, `BaseOfData`, 32-bit
  `ImageBase`, data directories start at `+96`; machine `0x014C`, characteristics
  `EXECUTABLE|32BIT_MACHINE|RELOCS_STRIPPED`. ILT/IAT slots and terminators are
  4 bytes, stubs are `FF 25 <IAT absolute VA>`.
- ELF32 reading: `ELFCLASS32`, `ELFDATA2LSB`, `ET_REL`, `EM_386`; section headers
  40 bytes, symbols 16 bytes; accepts `SHT_REL` (implicit addend read from the field) and
  `SHT_RELA`; `R_386_32/PC32/PLT32/16/8`, GOT family reports `LK016`.
- ELF32 output: 52-byte header, 32-byte program headers, 40-byte section headers; default interpreter
  `/lib/ld-linux.so.2`; dynamic sections are `.rel.plt` (`SHT_REL`, 8-byte entries),
  16-byte `.dynsym`, 8-byte `.dynamic` and 4-byte GOT slots (first 3 reserved),
  `DT_PLTREL = DT_REL(17)`, `R_386_JMP_SLOT(7)`, stubs are
  `FF 25 <GOT slot absolute VA>`. Library search adds `i386-linux-gnu`, `lib32`, etc.
  directories and filters by ELF class.
- Mach-O 32: `MH_MAGIC(0xFEEDFACE)`, `CPU_TYPE_I386(7)`,
  `LC_SEGMENT` (56-byte command, 68-byte section header), 12-byte `nlist`; generic
  `VANILLA(0)` relocations map by `pcrel`/`length` to absolute 32/16/8 and PC32,
  pcrel addends still normalized to `A - 4`. Outputs `__TEXT`/`__DATA`/`__LINKEDIT`
  32-bit layout, `__got` slots 4 bytes, `__stubs` are `FF 25 <absolute VA>`;
  `LC_BUILD_VERSION` minos is 10.13. Modern macOS does not run i386,
  so only structural verification is done.
- The 32-bit and 64-bit branches share section merging, symbol tables, relocation application and diagnostics; differences are only in
  header/command formats, slot widths and stub addressing.

## 16. 16-bit OMF, MZ and `.COM` (TC-312, TC-313, TC-317, TC-318)

- Input detection: first byte `0x80` (`THEADR`) → OMF; this section covers only the 16-bit path,
  32-bit is in §17. A 32-bit segment (P=1) or 32-bit length in a 16-bit module reports `LK025`.
  Mixing OMF with 32/64-bit formats reports `LK013`; under 16-bit OMF, `--subsystem`,
  `--dynamic-linker` and `--image-base` report `LK009`, and `-l` is for static libraries (D14).
- Record reading: `type(1) + length(2 little-endian, including checksum) + data + checksum(1)`;
  length not matching EOF, or the byte sum of the whole record mod 256 being nonzero (checksum of 0 means
  unchecked) reports `LK024`. The first record must be `THEADR`, missing `MODEND` reports `LK024`.
  Recognizes `THEADR(0x80)`, `LNAMES(0x96)`, `SEGDEF(0x98)`, `GRPDEF(0x9A)`,
  `EXTDEF(0x8C)`, `COMDEF(0xB0)`, `PUBDEF(0x90)`, `LEDATA(0xA0)`,
  `LIDATA(0xA2)`, `FIXUPP(0x9C)`, `MODEND(0x8A)`; `COMENT(0x88/0x89)` is
  skipped, other record types report `LK025`.
- Groups: `GRPDEF`'s group name + `0xFF <SEGDEF index>` members map to output sections, merged by
  group name; a section may belong to only one group. Before layout, D10 auto-reorders: each group is a
  block (members in ascending original-index order), non-group sections are single-section blocks, blocks are sorted by
  the smallest original index within each block, so group members are necessarily contiguous in the final section order; symbols, relocations and member indices are updated after reordering. Invalid group structure
  (member out of range/overlap) reports `LK027`.
- Variable-length index fields: `< 0x80` is one byte, otherwise `0x80|high 7 bits` + low 8 bits. Applies to
  SEGDEF's name/class/overlay, PUBDEF's group/segment, EXTDEF/PUBDEF's
  type and FIXUPP's frame/target datum. An index out of range reports `LK024`.
- Repeated data (ADR-0223 D13): the body of `LIDATA(0xA2)` is a segment index + 16-bit offset +
  one or more iterated data blocks. A block is `Repeat Count(2) + Block
  Count(2)`; when `Block Count == 0`, it is followed by `count(1) + count` bytes of literal data,
  and the whole is repeated `Repeat Count` times; when non-zero, it is followed by that many nested blocks, and the whole is repeated again.
  The expansion length cap is `0xFFFF` (16-bit segment length); `Repeat Count == 0`, literal
  `count == 0`, truncation, nesting deeper than 32 levels, expansion out of range or a BSS target report `LK024`. The most recent data record
  (`last`) is registered with the expanded start and length, and the immediately following `FIXUPP` locates by expanded offset.
  The 32-bit `A3` reports `LK025`.
- Segment merging: same-named segments merge by SEGDEF name, base `align_up(previous output section end, segment alignment)`
  (16-bit by paragraph, i.e. 16 bytes); `A/C/B/P` combination types are all accepted, lengths accumulate.
  The output section also records a 16-bit length; beyond 64 KiB reports `LK027`.
- Symbols: `EXTDEF` registers external names (duplicate definitions reported by the common symbol table as `LK004`);
  `PUBDEF` must give a segment, the group field may be non-zero (group index) but is only validated, and absolute
  PUBDEF reports `LK025`. Local symbols are not published, so FIXUPP points directly to their SEGDEF,
  with the target offset left in the field.
- Common symbols (ADR-0223 D11): `COMDEF(0xB0)` is read as `name + type index +
  data type 0x61(near) + communal length + alignment`, registered as
  "undefined + common + size/align" (`size = length × alignment`). The external
  index space is `EXTDEF` first then `COMDEF`; FIXUPP external targets look up names by combined index.
  Multiple common declarations with the same name take the maximum `size` and strictest `align`; a real `PUBDEF` takes precedence and
  clears the common flag. Before layout, still-common symbols are allocated into a dedicated BSS
  output section `.common` per their alignment (paragraph-aligned, appended after input sections), with the symbol value being the
  offset within the section; if the image has only one group, `.common` is appended as that group's last member (D12), with the 16-bit
  offset and `SEG` using the group base as frame; with no group or multiple groups it remains a separate section. Beyond 64 KiB reports
  `LK027`. Far COMDEF (data type `0x62`) and invalid alignment report
  `LK025`/`LK024`. `.COM` reports `LK028` due to the extra `.common` section.
- FIXUPP: accepts `LOC=1` (16-bit offset), `LOC=2` (segment base, ADR-0223 D7)
  and `LOC=3` (16:16 far pointer, ADR-0229); `THREAD` subrecords and `LOC=0`
  (8-bit) / `LOC=9/11/13` report `LK025`. `FRAME`
  accepts `TARGET`, `GRPDEF` (D9) and `SEGDEF`; external frames and absolute frames
  (FRAME=2/3) report `LK026`. A `TARGET` of a segment is converted to internal `LINK_R_ABS16`
  (`M=1`) or `LINK_R_PC16` (`M=0`, for near call/jmp), with `sym=NULL`,
  `target_sec` and `addend` recording the target offset; a `TARGET` of an external symbol builds
  `LINK_R_ABS16`/`LINK_R_PC16` from the EXTDEF name; a `TARGET` of a group (`0x55`)
  only allows `LOC=2`, registering a frame=group `LINK_R_SEG16`. `LOC=2` requires `M=1`
  and no target displacement (P=1, else `LK026`), registering `LINK_R_SEG16` (segment target records
  `target_sec`, external symbols by name, group target records `frame_grp`) with addend 0.
  `LOC=3` requires `M=1`, with a 2-byte offset + 2-byte selector field, registering
  `LINK_R_FAR16`; the frame follows the three models of `LOC=1` (group/section/target).
- Layout: MZ output segments are paragraph-aligned, `size_of_image` is the end of the last section rounded up to
  16; the entry must be a defined symbol (`LK010`), undefined reports `LK005`.
  `.COM` output requires exactly one output section (else `LK028`), and the file is the section data (DOS
  loads it at `PSP:0x100`, no prefix added to the file), with entry IP = `0x100 + entry offset`.
- Relocation back-patching: frame=target takes the base of the group containing the target (when the target is in a group) or the target
  section base; frame=group/section takes the group/section base. `LINK_R_ABS16` writes
  `S + A - frame`, with an extra `0x100` for `.COM`; `LINK_R_PC16` writes
  `S + A - (P + 2)`, reporting `LK026` if the target and field are in different segments; `LINK_R_SEG16`
  writes `frame / 16 + A`, reporting `LK028` for `.COM`; `LINK_R_FAR16` writes
  `S + A - frame` in the offset field and `frame / 16` in the selector field, reporting `LK028` for `.COM`.
  A 16-bit out-of-range value reports `LK027`.
- MZ relocation table entries come from the selector half of `LINK_R_SEG16` and `LINK_R_FAR16`
  (field position `offset + 2`); a group frame does not change the entry position.
- MZ header (at least 512 bytes, `e_cparhdr=0x20`; when the relocation table exceeds `0x200` bytes it is
  extended by paragraphs and the image shifts after the header): `e_cblp`/`e_cp` are computed from the file length,
  `e_crlc` is the number of segment-base entries, the table is at `0x1C`, each entry `{offset within segment, section number containing it}`
  (`e_lfarlc=0x1C`); `e_minalloc=0x100`, `e_maxalloc=0xFFFF`,
  `SS=(last image segment+1)`, `SP=0x1000`, `CS:IP` is the entry, `e_ovno=0`. The image starts
  after the header, with the tail padded to a paragraph boundary. Write failure reports `LK011`.
- Static libraries (ADR-0223 D14): `-l <name>` reads a Microsoft Library
  (`!<arch>` archive); if the argument contains a path separator or ends with `.lib`, it is opened as a path; otherwise
  `<name>.lib` and `<name>` are tried in order (`-L` directories first, then the current directory). After the archive header comes a 60-byte member header (name/date/uid/gid/mode/decimal size, terminated by backtick + LF), with data
  padded to even length; a name of `/` is the linker member (first big-endian, second little-endian), `//` is the
  long-name table, and `/<offset>` references a long name. The dictionary prefers the second linker member, falling back to the first by structure probing when absent;
  if neither exists, `LK029` is reported. Member offsets point to the start of the member header. After reading command-line `.obj` files, `-l` entries are scanned repeatedly in order, pulling only members containing "undefined and non-common"
  symbols, each pulled once, until a pass pulls nothing new; a member whose first byte is not `THEADR`
  reports `LK030`, duplicate definitions still use `LK004`. The linker does not produce `.LIB`; archiving is handled by
  `tatum-ar` (ADR-0226/0227, §18), with no COFF members, `u`/`q`/`s`
  or whole-archive pulling.
- Batches 2/3/5/6/7 completed `SEG`, MZ relocation tables, `GRPDEF`/`DGROUP`,
  `COMDEF` and common-symbol merging into the group for a unique group (D12), `LIDATA` reading/writing (D13);
  batch 8 completed on-demand Microsoft Library pulling (D14). 32-bit OMF is in §17.

## 17. 32-bit OMF → PE32 (TC-320)

- Bit-width detection: pre-scan the P bits of `SEGDEF`; any P=1 means a 32-bit module; a module containing
  both P=1 and P=0 segments reports `LK025`. The link width is determined by the first input; mixing 16/32-bit
  OMF reports `LK023`, and mixing with other formats still reports `LK013`.
- Accepted record surface: `SEGDEF(0x98/0x99)`, `GRPDEF(0x9A/0x9B)`,
  `PUBDEF(0x90/0x91)`, `LEDATA(0xA0/0xA1)`, `LIDATA(0xA2/0xA3)`,
  `FIXUPP(0x9C/0x9D)`, `MODEND(0x8A/0x8B)`. Numeric field widths are determined by the record type
  (`0x99` segment length, `0x91` symbol offset, `0xA1/0xA3` block offset and Repeat
  Count, `0x9D` target displacement are 4 bytes); 32-bit modules allow narrow records to be zero-extended.
  The `B` bit (big segment) reports `LK025`.
- Section mapping: by segment class name `CODE→.text`, `CONST→.rdata`, `BSS/STACK→.bss`,
  `DATA→.data`, with a fallback to the segment name (with/without leading dot) for unknown classes, otherwise
  `.data`; same-named segments merge, alignment from the A field of ACBP. `GRPDEF` is validation-only;
  flat PE does not reorder groups.
- Common symbols: `COMDEF` in 32-bit modules caps at `0xFFFFFFFF`; before layout, still-common
  symbols are allocated into `.bss` by their alignment, with the symbol value being the offset within the section; real
  `PUBDEF` takes precedence, far COMDEF still reports `LK025`.
- FIXUPP: 32-bit modules accept `LOC=9` (32-bit offset), `LOC=11` (48-bit far
  pointer, ADR-0229), `LOC=2` (selector half, ADR-0229) and `LOC=13`
  (32-bit segment base, ADR-0230); `M=1` maps to `LINK_R_ADDR32` (VA)/
  `LINK_R_FAR32`/`LINK_R_BASE32`, `M=0` maps to `LINK_R_REL32`
  (`S + A - (P + 4)`). For `M=1`, in-segment targets accept only `FRAME=TARGET`
  (explicit group/section frames report `LK026`); explicit frames for external targets are allowed and ignored
  (NASM's far-call offset half), and the selector half of `LOC=2` and `LOC=13` likewise do not constrain external-target frames. `M=0` is frame-independent, allowing NASM-emitted
  explicit section frames. Field width is 4 bytes, with `P=1` no target displacement and `P=0` a 4-byte target
  displacement. `LOC=11` occupies 6 bytes (4 offset + 2 selector), `LOC=2` occupies
  2 bytes, `LOC=13` occupies 4 bytes. `LOC=13` with `M=0`, `P=0` or a group target
  reports `LK026`. Other LOCs report `LK025`.
- Internal targets are registered as `target_sec + addend`, external targets by `EXTDEF/COMDEF`
  name and marked `used`; `link_relocs_apply()` for `sym == NULL` and
  `target_sec >= 0` in `ADDR32/REL32/FAR32` takes the target section RVA.
  `FAR32` writes the 4-byte `S + A` offset and 0 in the selector field; `SEG32` only validates
  the target and writes 0 in the 2-byte selector (flat PE has no selector semantics); `BASE32`
  (`LOC=13`) likewise only validates the target and writes 0 in the 4-byte base field.
- Phases: read objects → pull static libraries on demand → allocate commons → `link_imports_resolve`
  (build `.idata` and `FF 25` stubs) → `link_layout` → `link_import_fixup`
  → back-patch relocations → `link_pe_write_file`.
- `-l`: a name ending in `.dll` (case-insensitive) goes through PE export-table import; with no path, strip the suffix and search `-L` → `SystemRoot/System32` → current directory, not found reports
  `LK006`; other names are pulled on demand as OMF static libraries (`<name>.lib` → `<name>`, first `-L` then
  current directory), not found reports `LK029`, inconsistent member width reports `LK023`.
- CLI: default image base `0x400000`, accepts `--subsystem` and `--image-base`
  (must fit in 32 bits); `--dynamic-linker` and `.com` output report `LK009`.
- Not doing: 4 GByte segments, `LOC=13` in 16-bit modules, `LOC=5/6` loader resolution,
  flat mapping of `LOC=1` in 32-bit modules, overlays, LE/LX/PharLap output,
  PE `.reloc` and ASLR.

## 18. Archive tool tatum-ar (TC-321 / TC-322)

- Separate executable target, producing only Microsoft Libraries (`!<arch>` archives), whose members
  must be 16- or 32-bit OMF; a single archive may mix them (width is determined by the linker when pulling).
- CLI: `tatum-ar r <archive> <object>...` (create if absent, merge if present),
  `tatum-ar d <archive> <member>...` (delete named members),
  `tatum-ar t <archive>` (one member name per line),
  `tatum-ar x <archive> [member...]` (extract to the current directory); exit codes
  0/1/2, diagnostic prefix `AR001`–`AR008`.
- Layout: after the global header come the first linker member (big-endian: symbol count, member offsets, NUL-
  terminated symbol names), the second linker member (little-endian: member count, member offsets, symbol count, 1-based
  member indices, symbol names), an optional `//` long-name table and regular members. Member headers are 60 bytes,
  with data padded to even length using `\n`; time/uid/gid/mode are fixed at `0`, and member offsets point to the start of the member
  header, ensuring byte-for-byte reproducibility.
- Merge (`r`): preserves existing members' original order; same-named members are **replaced in place** (data and
  symbols taken from the new file), new members are appended in command-line order; the dictionary is fully rebuilt; duplicate
  basenames within one command line report `AR005`. If the archive does not exist it is created from scratch, byte-identical
  to ADR-0226.
- Delete (`d`): exact name matching, remaining members keep their original order with the dictionary rebuilt; any member
  not found reports `AR008` and no file is written; deleting to empty is allowed (only the two linker members, 140 bytes).
- Archive writes go to `<archive>.tmp` in the same directory followed by an atomic replace; a validation failure does not damage the existing
  archive (`AR003` reports write failure).
- Member names come from the input basename; names ≤ 15 bytes are written directly, longer names go into the `//` long-name table and are
  referenced as `/<offset>`; duplicate member names report `AR005`.
- The symbol index includes only **definitions**: `PUBDEF(0x90/0x91)` and near `COMDEF(0xB0)`;
  `EXTDEF` is a reference and is excluded; deduplicated within a member, the same name across members reports `AR006`.
- Input validation: record framing (type high bit, length, checksum), first `THEADR`, last
  `MODEND`; other records only receive framing validation before being skipped; the accepted-record set is still determined by the linker when
  pulling members. Existing members also go through this validation during merge and delete.
- `x` writes only the basename, rejecting empty names, `.`/`..` and member names containing path separators
  (`AR007`); a named member not found reports `AR008`.
- Darwin/BSD Mach-O archives (ADR-0283 D6/D7): `tatum-ar` accepts Mach-O 64/32 `MH_OBJECT` x86
  members and writes BSD layout — `!<arch>\n`, 60-byte member headers with time/uid/gid/mode `0`,
  short names (≤ 16 bytes) inline or long names as `#1/<len>` with the name bytes prepended to the
  member data, members 8-byte aligned with `\n` padding, and a leading `__.SYMDEF SORTED` index
  member (hidden from `t`/`x`) holding sorted ranlib entries `(strx u32, member_header_off u32)`,
  a string-table length and NUL-terminated names. An empty Darwin archive keeps the index member;
  `r`/`q`/`s`/`d`/`t`/`x` preserve or rebuild the flavor, and the parser also reads external BSD
  archives. Mixing Mach-O with other flavors reports `AR008`; malformed Mach-O reports `AR002`.
  `tatum-link` does not pull Mach-O archive members (out of scope).
- Not doing: `u` (archive time fields are fixed at `0`, so there is no mtime to compare),
  cross-member duplicate common symbols (ELF64/ELF32 members are covered in §22).

## 19. Linker-synthesized boundary symbols (TC-391 / ADR-0245)

Static ELF64/ELF32 and PE32+/PE32 output recognizes nine reserved names and resolves them after
section layout, before relocations are applied. A name is synthesized only when an input object
references it and no input object defines it (`PROVIDE` semantics); a user definition wins silently
(no `LK004`), and there is no CLI option.

| Name | Value |
| --- | --- |
| `__image_start` | `--image-base` |
| `__text_start` / `__text_end` | `.text` VMA range |
| `__rodata_start` / `__rodata_end` | `.rodata` (ELF) / `.rdata` (PE) VMA range |
| `__data_start` / `__data_end` | `.data` VMA range |
| `__bss_start` / `__bss_end` | `.bss` VMA range |
| `_end`, `__kernel_end` | end of the in-memory image (`.bss` end when present) |

- Values are absolute VMAs (`image_base + RVA`); the resolver stores them as absolute symbols
  (`sec = -2`, `off = value`), so the existing ELF/COFF relocation math is reused unchanged.
- A section that is absent or zero-sized yields `start == end` at the end of the preceding present
  section in the canonical order (`.text → .rodata/.rdata → .data → .bss`), keeping kernel loops
  and `rep stosb` safe no-ops.
- `LinkSym.synth` marks a candidate; a real definition arriving later clears it. Dynamic ELF,
  Mach-O, and OMF do not call the resolver, so boundary references there still report `LK005`.
- Output without boundary references is byte-identical: no symbol table is emitted by these paths,
  and no section sizes change.

## 20. Flat binary output and section ordering (TC-392 / ADR-0246)

`--oformat=binary` (value `binary` only) emits a raw flat image for static ELF64/ELF32 and
COFF64/COFF32 inputs. There are no headers, section tables, or symbol tables: `image_base`
(default `0`) is the in-memory address of file offset `0`, so every non-`.bss` section has
`file_off == rva`, and a relocation's absolute address is `image_base + sec->rva + off`.

- **Section order (ADR-0246 D3)**: sections named by repeatable `--section-first <name>` come
  first in command-line order; then the fixed fold `.text → .rodata`/`.rdata` → `.data` → `.bss`;
  any other non-empty section is appended in first-seen order. A `--section-first` name that does
  not match any input section fails with `LK009` (exit 1, a post-load semantic error).
- **Layout**: each section's `rva` is `align_up(cursor, sec->align)`; `.bss` advances the cursor
  (into `size_of_image`) but contributes no file bytes, so the image is truncated at the last
  non-`.bss` byte.
- **Relocations and boundary symbols**: the binary branch reuses `link_elf_relocs_apply()` /
  `link_relocs_apply()` and `link_synth_resolve()` (§19), so ADR-0245 boundary symbols resolve to
  the same absolute VMAs.
- **Gating**: `--oformat=binary` accepts only `FMT_ELF`/`FMT_COFF` and rejects `-l`/
  `--dynamic-linker`, `--subsystem`, `--lma-base`, Mach-O, and OMF with `LK009` (exit 2). `-e` is
  optional (a given but undefined entry still reports `LK010`); 32-bit overflow still reports
  `LK008`. `--section-first` is binary-only: without `--oformat=binary` it reports `LK009`
  (exit 2), so ELF/PE/Mach-O/OMF outputs stay byte-identical.

## 21. ELF64 `.symtab`/`.strtab` and DWARF `.debug_*` passthrough (TC-393 / ADR-0247)

`-g` / `--emit-symtab` (synonyms, no value) is opt-in on `tatum-link`. This section records the
original ELF64-only contract (ADR-0247); ADR-0282 (§26) widens the same flag to static ELF32 and
static PE32+/PE32 and keeps the rules below for ELF64. Default is off, so every existing output is
byte-identical without the flag.

- **Input side (ELF64 reader, under `emit_debug`)**: a second pass after the alloc-section pass maps
  each input section whose real name starts with `.debug_` (`SHT_PROGBITS`, non-`SHF_ALLOC`) as a
  new non-alloc output section with `flags = 0`, `align = 1` and `debug = true`; malformed
  out-of-range debug sections report `LK012`. The symbol pass additionally records every
  non-`STT_SECTION` symbol (name, bind, type, resolved `sec`/`off`, size) into `img->dbg_syms`.
- **Relocations**: the existing `.rela.debug_*` tables are processed by the unchanged relocation pass
  once their targets are mapped; tatum DWARF only uses `R_X86_64_64`/`R_X86_64_32` against the
  `.text` section symbol, so `DW_AT_low_pc`/`DW_AT_high_pc`/`DW_LNE_set_address`/aranges `low_pc`
  fields resolve to final VMAs. Debug sections are never relocation targets, so `rva = 0` is safe.
- **Output side (ELF64 writer, under `emit_debug`)**: a separate code path emits, after the alloc
  sections and before `.shstrtab`, the `.debug_*` sections (non-alloc, `sh_addr = 0`,
  `SHT_PROGBITS`, `sh_addralign = 1`), then `.symtab` (`SHT_SYMTAB`, `sh_link` → `.strtab`,
  `sh_info` = first non-local index, `sh_entsize = 24`) and `.strtab` (`SHT_STRTAB`), and updates
  `e_shnum`/`e_shstrndx`. `.symtab` starts with a null entry, then local then global entries, each
  with `st_value = image_base + sec->rva + off` (defined) / `off` (abs) / `0` (undef) and
  `st_shndx` = the output section-header index (or `SHN_ABS`/`SHN_UNDEF`). The non-`emit_debug`
  code path is untouched.
- **Gating (ADR-0247 D2, widened by ADR-0282 D6/D7/D9, ADR-0306 D1, ADR-0307 D1 and ADR-0315 D1)**: `-g` with
  `--dynamic-linker`, OMF, `--target=kex`, `-T`/`--script` or `--oformat=binary` reports
  `LK009` (exit 2), so a debug request never silently degrades; `-l` is rejected with
  `LK009` for ELF output (`--emit-symtab is only valid for static ELF output`) and accepted
  for PE (ADR-0315) and Mach-O (ADR-0307) output. ELF32 and PE are accepted since
  ADR-0282 (§26); static Mach-O is accepted since ADR-0306 (§28) and dynamic Mach-O since
  ADR-0307 (§29) for native symbol-table emission only. The format gate message is
  `--emit-symtab is only valid for ELF, PE or Mach-O output`.

## 22. ELF64 `.a` static archives (TC-394 / ADR-0248)

`tatum-ar` accepts ELF64 `ET_REL` x86-64 and ELF32 `ET_REL` i386 (little-endian) members in
addition to OMF and COFF. One archive is one flavor: mixing ELF with OMF or COFF reports `AR008`,
and the mix message lists all three kinds.

- **Member validation and index (`ar_elf.c`)**: the ELF header, section-header table, and
  `SHT_SYMTAB` (with its `sh_link` `SHT_STRTAB`) are validated; a malformed object or an
  unsupported ELF class reports `AR002`. The symbol index collects defined (`st_shndx != SHN_UNDEF`)
  `STB_GLOBAL`/`STB_WEAK` symbols that are neither `STT_SECTION` nor `STT_FILE`; `SHN_ABS` and
  `SHN_COMMON` count as defined.
- **GNU/SVR4 writer (`ar_lib.c`, `kind = AR_KIND_ELF`)**: global header, a single `/` symbol-index
  member (big-endian count, big-endian member-header offsets, NUL-terminated names in member then
  symbol order), an optional `//` long-name table with `name/\n` entries when a name exceeds 15
  bytes, then members. A short member name is written as `name/`, a long one as `/offset`; odd
  bodies are padded with `\n`. Header fields stay deterministic (spaces for date/uid/gid/mode,
  decimal size). `AR_KIND_NONE`/OMF keeps the Microsoft two-linker-member layout byte-for-byte.
- **Reader and flavor**: `ar_lib_parse_mem` sets `ArArchive.gnu` when the container has exactly
  one `/` linker member and accepts both NUL-terminated and GNU `name/\n` long-name entries.
  `tatum-ar r`/`d` keep the flavor through an emptied archive, so an emptied ELF archive stays
  GNU layout.
- **`tatum-link -l` resolution (ELF64 and ELF32)**: shared-object search runs first unchanged; when no
  shared object is found, an explicit path or `.a` name is used directly, otherwise `lib<name>.a`
  is searched in the `-L` directories and then the current directory. Missing both reports `LK014`
  (message: cannot find shared object or static archive). ELF32 static archives are supported as well
  (ADR-0270 Slice B).
- **On-demand pulling (`link_lib_resolve_elf`)**: the existing Microsoft Library reader loads the
  GNU container; the resolver iterates archive symbols to a fixed point and pulls a member when
  its symbol is undefined (`sec == -1`), referenced by a relocation (`used`), and not common. A
  member must be an `ET_REL` object of the link width (ELF64 or ELF32) or the link fails with
  `LK030`; loaded members go through `link_elf_load_mem`. Order: input objects, archive pull,
  dynamic imports, layout/fixup/relocs/write.
- **Limitations**: no `/SYM64/`, no archives above 4 GiB, duplicate public
  symbols across members stay `AR006`, and `-g` with any `-l` stays `LK009`. Mach-O BSD archives
  (produced and read by `tatum-ar`, §18) are not pulled by `tatum-link`; archive flavor mixing
  across OMF/COFF/ELF/Mach-O reports `AR008`.

## 23. Static KEX output (ADR-0264 / TC-425)

`--target=kex` accepts AMD64 COFF objects and requires an explicit page-aligned
`--image-base` and `-e` entry. The linker groups sections into RX, R and RW
loads, places BSS in the RW memory tail, and applies REL32 relocations after
layout. W+X input sections, unresolved symbols, absolute relocations and dynamic
libraries are rejected. The output uses KEX v2 with the custom ABI, static and
NX stack flags, no PIE or relocation directories, and a CRC-32/IEEE header
checksum. The Atalanta KEX specification defines the disk fields.

## 24. Declarative linker script and `--keep-section` (ADR-0279 / TC-463)

`src/link/link_script.c` implements a self-contained script subset selected by
`-T <file>` / `--script <file>` plus the repeatable `--keep-section <name>`.
Without either option, every existing output is byte-identical.

### 24.1 Grammar and expression evaluation

```text
script      := ( "ENTRY" "(" name ")" | "SECTIONS" "{" stmt* "}" )*
stmt        := ( "." | name ) "=" expr ";" | name attr* ":" "{" item* "}"
attr        := expr | "AT" "(" expr ")" | "ALIGN" "(" expr ")"
item        := "*" "(" pattern+ ")" | assignment
pattern     := name | prefix "*" | "*"
expr        := uint64 arithmetic over literals, earlier script symbols, ".",
               "ALIGN" "(" expr ")", unary +/-, * / % + - << >> & ^ |
```

Lexical rules: ASCII whitespace, non-nested `/* ... */`, decimal or `0x` hex,
names `[A-Za-z_.][A-Za-z0-9_.]*`, case-sensitive keywords `ENTRY`/`SECTIONS`/
`AT`/`ALIGN`. Errors report the script path and 1-based line: `LK031` for
unreadable/syntax errors, `LK032` for semantic errors (missing/duplicate
`ENTRY`/`SECTIONS`, duplicate output section, undefined symbol, division by
zero, invalid `ALIGN`, unclaimed input, mixed PROGBITS/NOBITS, keep-section
routing or stem collision), `LK033` for layout conflicts (misaligned explicit
VMA, VMA/LMA overlap, backwards `. =` inside an output section). `LK008` guards
address-width overflow, `LK004` script vs strong symbol conflict, `LK009`
option gating, `LK010` undefined entry.

### 24.2 Input routing and address model

`-T` is parsed before inputs are loaded; `link_script_precreate` creates output
sections in script order. `link_script_route` applies the first matching
pattern in script order, else folds canonically into a same-named script output
section; every non-empty output section after loading must belong to the script
(`LK032`). `link_script_claim` merges flags/alignment and rejects mixed
PROGBITS/NOBITS inputs. Effective alignment `A` = max(claimed input alignments,
`ALIGN(N)`, 1); VMA is explicit or `align_up(cursor, A)`; LMA = `AT(expr)` or
VMA. `LinkOutSection` gains `uint64_t vma, lma`, and `link_sec_vma` /
`link_sec_lma` / `link_sym_vma` make `link_elf_relocs_apply`, `link_relocs_apply`
and `link_synth_resolve` address-model-aware while leaving non-script paths
unchanged.

### 24.3 Output contracts

- **Static ELF64/ELF32**: `link_elf_build_script` emits one `PT_LOAD` per
  non-empty output section in script order (`p_vaddr = VMA`, `p_paddr = LMA`,
  `p_align = 0x1000`, NOBITS `p_filesz = 0`), followed by `PT_GNU_STACK`.
  File offsets are page-congruent with VMA (`align_up(cursor, max(A, 0x1000))`
  when `A > 0x1000`, else `align_up(cursor, 0x1000) + (VMA & 0xFFF)`).
  Section headers follow script order plus `.shstrtab`; `e_entry = entry VMA`.
- **Flat binary**: `link_script_bin_build` writes non-NOBITS sections by
  ascending LMA at `LMA - min_lma`, zero-filling gaps; NOBITS contributes no
  bytes. Relocations and symbols use VMA.
- **`--keep-section` without `-T`**: readers preserve the real name via
  `link_sec_keep_name`; binary places kept sections after canonical `.bss` in
  CLI order, static ELF places non-writable kept sections after `.rodata` and
  writable after `.data` inside the existing `PT_LOAD` groups. Boundary symbols
  `__start_<stem>` / `__stop_<stem>` use PROVIDE semantics with stem = name
  minus leading `.` and non-`[A-Za-z0-9_]` mapped to `_`; collision → `LK032`.

Gating: `-T` requires static ELF64/ELF32 or `--oformat=binary` with ELF/COFF
inputs, and rejects `-l`, `--dynamic-linker`, `-g`, `--lma-base`,
`--section-first`, PE/Mach-O/OMF/KEX; ELF output requires `-e` or `ENTRY`
(`LK009`). `-e` overrides `ENTRY`. Unit `test_link_script` and E2E
`link_script_e2e` cover parser, layout, ELF/binary bytes and negative paths.

## 25. PE ASLR / DLL exports and ELF64 PIE / `-shared` (ADR-0280 / TC-464)

`tatum-link` gains the P30 Batch 3B contract (normative decisions in
[ADR-0280](adr/0280-pie-aslr-and-shared-libraries.md) D1–D5):

- **Options** (single-dash `-shared`/`-pie` are accepted as GNU ld style):
  `-shared` (PE32/PE32+: DLL with `.edata`, implies `--reloc`; ELF64: `ET_DYN`
  shared object with exported `.dynsym`), `-pie` (ELF64 only, `ET_DYN`
  non-preemptible executable; `-e` required), `--reloc` (PE only: `.reloc`
  table), `--export <name>` (repeatable, order-preserving; PE DLL or ELF64
  `-shared` export filter), `--def <file>` (PE DLL only, MSVC `.def` subset),
  `--soname <name>` (ELF64 `-shared`/`-pie` only; `DT_SONAME`).
- **Gating (`LK009`, exit 2)**: the new options are rejected for Mach-O, OMF,
  KEX, `--oformat=binary`, `-T`/`--script` and `--keep-section`; `--reloc`/
  `--def` for ELF; `-pie`/`--soname` for PE; `--def` without PE `-shared`;
  `--export` without PE or ELF64 `-shared`; `-shared` for ELF32; `--lma-base`
  and `--section-first` with `-shared`/`-pie`/`--reloc`; `--soname` without
  `-shared`/`-pie` on ELF output. Without the new options every PE/ELF output stays
  byte-identical.
- **PE `.reloc`**: appended after `.idata` (readable initialized data,
  alignment 4; data directory 5). Blocks hold `IMAGE_REL_BASED_DIR64` (10) for
  `LINK_R_ADDR64` on PE32+ and `IMAGE_REL_BASED_HIGHLOW` (3) for
  `LINK_R_ADDR32` on PE32, sorted by ascending page RVA then offset, 8-byte
  block header (`Page RVA`, `Block Size = 8 + 2*n` with zero padding for an
  odd count). `IMAGE_FILE_RELOCS_STRIPPED` (0x0001) is cleared when `.reloc`
  is emitted; `IMAGE_FILE_DLL` (0x2000) is added for `-shared`. Without
  `--reloc`/`-shared` (or with no absolute-VA relocation entries) the
  characteristics stay as before (`0x0023` / `0x0103`).
- **PE `.edata`**: appended after `.idata` before `.reloc` (readable
  initialized data, alignment 4; data directory 0). `IMAGE_EXPORT_DIRECTORY`
  (40 bytes) followed by EAT (32-bit RVA per ordinal slot, gap slots 0), ENPT
  (names sorted ascending), EORDT (16-bit indices into the EAT) and the DLL
  name (`output base + .dll`) + export name strings. `Base` is the lowest
  ordinal; unassigned exports take the lowest unused ordinal starting at 1.
  The `.def` subset accepts `LIBRARY`, `EXPORTS`, `;` comments and
  `name[=internal][ @ordinal][ DATA]`; forwarded exports (internal name with
  `.`) are rejected with `LK034`. Exported symbols are resolved against input
  symbols during `link_export_finalize` (undefined → `LK010`).
- **ELF64 `ET_DYN`**: `e_type = ET_DYN` for `-shared` and `-pie`; default
  `image_base` 0 (load-address-relative). `elf_dynamic()` is true when
  `n_imports > 0 || elf_shared || elf_pie`. `-shared` emits `.dynsym` entries
  for all `STB_GLOBAL`/`STB_WEAK` defined input symbols (or the `--export`
  subset) with base-relative `st_value` and `st_shndx` mapped to the output
  section; `-pie` keeps only imported symbols in `.dynsym`. `.rela.dyn`
  (24-byte `Elf64_Rela`) is inserted before `.dynamic`; `R_X86_64_RELATIVE`
  entries come first (`DT_RELACOUNT`), then `R_X86_64_64` (exported/imported
  symbols) and `R_X86_64_GLOB_DAT` for exported GOT slots in `-shared`.
  `DT_SONAME` (`-shared` defaults to the output basename; `-pie` only with
  `--soname`), `DT_FLAGS_1`/`DF_1_PIE` for `-pie`, `DT_RELA`/`DT_RELASZ`/
  `DT_RELAENT`/`DT_RELACOUNT` when `.rela.dyn` is non-empty. `PT_INTERP` is
  present only when `n_imports > 0`. `-pie` entry comes from `-e`; `-shared`
  entry is 0 unless `-e` is given. `-shared` raises `LK035` for a relocation
  kind that cannot be expressed dynamically (`R_X86_64_32S` and 16/8-bit
  absolute kinds); `-pie` turns `R_X86_64_64/32/32S` against defined symbols
  into `R_X86_64_RELATIVE`.
- **Diagnostics**: `LK034` (malformed `.def`, invalid/duplicate export name or
  ordinal, forwarded export, conflicting `--export`/`--def` target, invalid
  `--soname`), `LK035` (unsupported relocation in `-shared`/`-pie`). Reused:
  `LK009` (gating), `LK010` (undefined entry/export).
- **Verification**: unit `test_link_export` (`.def` parsing, ordinal
  assignment, `.edata`/`.reloc` bytes and negative paths) and E2E
  `reloc_export_e2e` (structural checks on every host; Windows DLL load, Linux
  static PIE execution). `docs/diagnostics.md` and `docs/test-cases.md` are
  regenerated.

## 26. CFI `.eh_frame` and multi-format `-g` (ADR-0282 / TC-465)

Two independent slices; without `.cfi_*` directives and without `-g` every output stays
byte-identical (ADR-0282 D10).

### 26.1 Assembler side: `.cfi_*` in the NASM dialect

- **Accepted subset (ADR-0282 D2)**: `.cfi_startproc`, `.cfi_endproc`, `.cfi_def_cfa <reg>, <off>`,
  `.cfi_def_cfa_register <reg>`, `.cfi_def_cfa_offset <off>`, `.cfi_offset <reg>, <off>`,
  `.cfi_register <reg>, <reg>`, `.cfi_restore <reg>`, `.cfi_remember_state` and
  `.cfi_restore_state`. Only `--syntax=nasm` with an ELF object format (`-f elf32`/`-f elf64`)
  accepts them; other dialects keep their existing diagnostics, and other object formats,
  directives outside a frame, a frame left open at end of input, a nested `.cfi_startproc`, an
  unsupported `.cfi_*` name (for example `.cfi_lsda`) or a malformed operand report `AS301`.
  NASM lexes the dot as its own token, so the handler is entered on `.` + `cfi_*` before label
  parsing and never creates a local label.
- **Object encoding (ADR-0282 D3, `src/lang_asm_cfi.c`)**: the first `.cfi_startproc` creates an
  alloc read-only PROGBITS section `.eh_frame` (8-byte alignment, padded to 8 at finalization with
  the last FDE's length updated). Each ABI emits one CIE (version 1, augmentation `zR`, code
  alignment 1, data alignment -8 for x86-64 / -4 for i386, return-address register 16/8,
  augmentation data `R` = `0x1b` (`DW_EH_PE_pcrel | DW_EH_PE_sdata4`), initial instructions
  `DW_CFA_def_cfa rsp,8` / `esp,4` and `DW_CFA_offset ra,1`), reused by later frames of the same
  ABI. Each `.cfi_endproc` appends one FDE: 4-byte length, 4-byte CIE pointer (positive backward
  distance to the CIE, no relocation), `initial_location` as a 4-byte pcrel sdata4 field with an
  `R_X86_64_PC32`/`R_386_PC32` relocation against the function's section and offset,
  `address_range` = code bytes since `.cfi_startproc`, augmentation length 0 and the accumulated
  instruction bytes, padded with `DW_CFA_nop` to a 4-byte boundary. `.cfi_offset` offsets are
  divided by the data alignment factor; a non-multiple reports `AS301`. `.debug_frame`,
  `.eh_frame_hdr`, personality and LSDA are not emitted.

### 26.2 Linker side: merging `.eh_frame` (ADR-0282 D4)

- **Reader**: `link_sec_keep_name` keeps `.eh_frame` as its own output section (it is no longer
  folded into `.rodata`); the ELF32 reader resolves section names unconditionally so the same rule
  applies to both word sizes.
- **Merge (`src/link/link_ehframe.c`, called from `link_elf_layout` before offsets are assigned)**:
  parse 4-byte length records (length 0 terminates; `0xffffffff` extended lengths, truncated or
  out-of-range records leave the section untouched), dedupe byte-identical CIEs keeping the first
  occurrence, rewrite each FDE's CIE pointer to the surviving CIE, shift relocation offsets by the
  removed bytes and preserve trailing bytes. Unknown layouts or unresolvable CIE pointers keep the
  section as-is without failing the link.
- **Output**: `.eh_frame` gets a slot in `k_order[]` after `.rodata` in the RX group (`RW_FIRST`
  moves to `.data`), so it is `SHF_ALLOC`, read-only, 8-byte aligned and covered by the first
  `PT_LOAD`; `link_elf_layout` fills the final addresses through the normal relocation pass.

### 26.3 `-g` widening: ELF32 and PE (ADR-0282 D6/D7/D9)

- **ELF32 static (D6)**: the ELF32 reader now maps non-alloc `.debug_*` PROGBITS inputs and records
  debug symbols exactly like ELF64; `link_elf_build_debug` emits ELF32 headers, 40-byte section
  headers, 16-byte `Elf32_Sym` entries (`.symtab` `sh_entsize = 16`), 32-byte program headers and
  ELF32 `R_386_*`-relocated `.debug_*` payloads. The ELF64 path is unchanged byte-for-byte.
- **PE static (D7)**: under `-g`, `coff_dropped` keeps `.debug$S` and `.debug$T` (other `.debug*`
  names stay dropped); they are merged by name in input order, their `SECREL`/`SECTION`
  relocations are applied by the existing COFF relocation machinery against the final section
  offsets/numbers, and the PE writer emits them in the fixed order after `.idata` (before
  `.edata`/`.reloc`) with characteristics `0x40000240`
  (`CNT_INITIALIZED_DATA | MEM_READ | LNK_INFO`). PE32+ and PE32 are both covered; no PDB is
  produced. When several `-g` COFF objects are linked, `link_codeview.c` (TC-525 / BUG-091)
  rebuilds each kept section into one conforming CodeView 8 stream before layout: a single
  signature, one subsection of each kind in canonical `f3`/`f4`/`f2`/`f1` order, a unioned
  STRTAB with remapped FILECHKMS `NameIndex` values, one LINES header plus one line block per
  input whose pair offsets are rebased by the input's merged `.text` base, concatenated
  SYMBOLS/type records with exact duplicates dropped, and every kept relocation remapped
  through a byte-origin map (the LINES header relocations of every input after the first are
  dropped); malformed input leaves the section untouched (fail-soft).
- **Gating (D9, partially superseded by ADR-0306 D1)**: `-g` reports `LK009` for OMF,
  `--target=kex`, `-T`/`--script`, dynamic `-l` links and `--oformat=binary`. The format gate
  message is now `--emit-symtab is only valid for ELF, PE or static Mach-O output`; the
  dynamic-link message is unchanged. Static Mach-O `-g` is accepted by ADR-0306 (§28) for native
  `LC_SYMTAB` emission only; Mach-O DWARF passthrough stays deferred (D8: the Mach-O DWARF writer
  emits no relocations).
- **Verification**: unit `test_lang_asm_cfi` (CIE/FDE bytes, rules, `AS301` paths) and E2E
  `eh_frame_e2e` (CIE dedup, FDE pointers/addresses/ranges, malformed input), plus
  `debug_passthrough_e2e` (ELF32 `.symtab`/`.debug_*`, PE `.debug$S`/`.debug$T` incl. the
  multi-object CodeView merge of TC-525 / BUG-091, and negative `LK009` paths). `docs/diagnostics.md` and `docs/test-cases.md` are regenerated.

## 27. P30 Batch 3D: data/TLS imports and Mach-O/OMF tools (ADR-0283 / TC-466)

This batch adds data imports, ELF64 local-exec TLS, Darwin archives and Mach-O/OMF symbol
listing. It introduces no new diagnostic codes; `LK017`, `LK035`, `AR002`, `AR008`, `NM003` and
`NM004` descriptions/messages are widened in place.

- **Data imports (D1/D2/D3)**: PE `__imp_<name>` resolves to the IAT slot VA without a `.text`
  thunk; ELF64 `OBJECT` imports require all references to be `GOTPCREL` and use a zeroed `.got`
  slot plus `R_X86_64_GLOB_DAT` in `.rela.dyn`; Mach-O `OBJECT` imports use an 8-byte `__got`
  pointer slot with an eager `POINTER` bind and no `__stubs` entry. TLS imports report `LK017`
  everywhere, and ELF32 data imports report `LK017`.
- **ELF64 local-exec TLS (D4/D5)**: `.tdata`/`.tbss` are `SHF_TLS` sections with `STT_TLS`
  symbols; `wrt ..tpoff` emits `R_X86_64_TPOFF32` (width 4, non-PC, ELF64-only; width/PC errors
  are `AS256`, other formats including ELF32 are `AS020`). The linker keeps `.tdata`/`.tbss`
  before `.bss` in the RW `PT_LOAD`, emits `PT_TLS`, and computes
  `(S + A) − block_start_vma − align_up(p_memsz, p_align)`; `-shared` reports `LK035`, non-TLS
  targets or overflow report `LK008`.
- **Mach-O archives (D6/D7)**: `tatum-ar` writes and reads BSD/Darwin archives with
  `__.SYMDEF SORTED`, `#1/<len>` long names, 8-byte alignment and deterministic headers; see
  §18 for the byte layout.
- **`tatum-nm` (D8)**: Mach-O 64/32 and OMF 16/32 readers, ELF `.tdata`/`.tbss` letters
  (`D`/`B`), and content-magic dispatch for standalone files and archive members (ELF, COFF,
  Mach-O, OMF) with `member:`/`path:member:` headers; malformed or unsupported inputs report
  `NM003`/`NM004`.
- **Verification**: `data_import_e2e`, `tls_local_exec_e2e`, extended `ar_e2e` and `nm_e2e`,
  plus unit tests   `test_link_pe`, `test_link_elf_dyn`, `test_link_macho_dyn`. Existing outputs
  without data imports, TLS or Mach-O/OMF inputs remain byte-identical.

## 28. Static Mach-O `-g` native symbol table (ADR-0306 / TC-521)

Extends `-g` / `--emit-symtab` to static Mach-O `MH_EXECUTE` images; without `-g`, every Mach-O
byte (including the all-zero `LC_SYMTAB`/`LC_DYSYMTAB` from ADR-0272) stays unchanged.

- **Input symbols (D2)**: `link_macho.c` (32-bit and 64-bit readers) calls `link_dbg_sym_add()`
  under `img->emit_debug` for resolved `N_SECT` and common symbols, recording the **real** string
  from the input string table rather than the synthesized `@obj.idx` local key. STAB, `N_INDR`,
  undefined/absolute, empty, overlong and non-printable names are skipped.
- **Output layout (D3/D4)**: `link_macho_out.c` maps emitted sections to 1-based Mach-O section
  numbers (`__text`, `__const`, `__stubs`, `__data`, `__bss`, `__got`), writes `nlist`/`nlist_64`
  entries (`N_SECT | N_EXT`, `n_desc = 0`, `n_value = image_base + sec->rva + off`) with locals
  before external/weak symbols and a deduplicated string table. `__LINKEDIT` order is bind data →
  nlist array → string table → 16-byte pad → ad-hoc signature, so `build_signature()` hashes the
  updated bytes. `LC_SYMTAB` and `LC_DYSYMTAB` (`ilocalsym`, `nlocalsym`, `iextdefsym`,
  `nextdefsym`) are populated; no new load commands or diagnostic codes appear.
- **Gating (D1)**: static Mach-O is accepted (dynamic Mach-O is accepted since ADR-0307, §29);
  OMF, `--target=kex`, `-T`/`--script`, `--oformat=binary` and dynamic ELF/PE links remain
  `LK009` (exit 2). Mach-O DWARF passthrough remains deferred (ADR-0282 D8).
- **Verification**: `macho_symtab_e2e` (`tests/link/macho_symtab_e2e.py`) checks `LC_SYMTAB`,
  string table, `LC_DYSYMTAB`, `__LINKEDIT` bounds, code-directory page hashes, symbol addresses
  and `LK009` negative paths on all hosts; on macOS it also runs the image (exit 42), checks
  `otool -l`, and compares   `otool -tV` labels with `tatum --disasm --disasm-symbols`. `docs/diagnostics.md`
  is regenerated for two reused `LK022` call sites (625 codes / 1900 call sites, no new codes);
  `docs/test-cases.md` is regenerated.

## 29. Dynamic Mach-O `-g` native symbol table (ADR-0307 / TC-522)

Extends the §28 native symbol table to dynamic Mach-O `MH_EXECUTE` (`-l <dylib>`, e.g.
`-l system`); without `-g`, every dynamic Mach-O byte (including the all-zero
`LC_SYMTAB`/`LC_DYSYMTAB` from ADR-0272) stays unchanged.

- **Gating (D1)**: `-g` + `-l` is accepted for Mach-O output; `-l` with ELF/PE output still
  reports `LK009` (`--emit-symtab is only valid for static ELF or PE output`); the format gate
  message is `--emit-symtab is only valid for ELF, PE or Mach-O output`; OMF, `--target=kex`,
  `-T`/`--script` and `--oformat=binary` remain `LK009`.
- **nlist content (D2)**: defined symbols are unchanged from §28. After the external defined
  group, one `N_UNDF|N_EXT` (`0x01`) entry is appended per `img->imports[i]` with `n_sect = 0`
  (`NO_SECT`), `n_desc = (ordinal & 0xFF) << 8` from `needed_ordinal()` (1-based
  `LC_LOAD_DYLIB` order, the library ordinal `make_bind()` binds), `n_value = 0`, and `n_strx`
  into the same deduplicated string table. Names use the same printable-ASCII/≤255 filter;
  duplicate import names keep the first; an import with no dylib ordinal is skipped without a
  new diagnostic (`make_bind()` already reports `LK022`).
- **LC_DYSYMTAB (D3)**: `iundefsym = nlocalsym + nextdefsym` and `nundefsym` are filled when
  undefined entries exist; `iundefsym` stays 0 when `nundefsym == 0` so static `-g` output is
  byte-identical to §28. The indirect symbol table (`indirectsymoff`/`nindirectsyms`) stays
  zero because dynamic images bind eagerly through `LC_DYLD_INFO_ONLY`; the remaining 12
  `LC_DYSYMTAB` fields stay zero.
- **Layout/signature (D4)**: `__LINKEDIT` order is unchanged (bind data → nlist array →
  string table → 16-byte pad → ad-hoc signature) and `build_signature()` hashes the updated
  bytes, so CodeDirectory page hashes cover bind opcodes, symbols and strings.
- **Verification**: `macho_symtab_e2e` dynamic fixture (`_start`/`helper`/`gval` + `extern
  _exit`) checks the bind opcodes, nlist entries, `LC_DYSYMTAB` ranges, `__LINKEDIT` bounds,
  page hashes and the all-zero default; on macOS it runs the image (exit 42), `otool -l`,
  `otool -tV` vs `--disasm-symbols` labels and `nm -u` (`_exit`). `debug_passthrough_e2e`
  drops the dynamic Mach-O negative and keeps ELF dynamic / OMF / binary / kex negatives.
