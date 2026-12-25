---
title: tatum-nm Command Manual (Object Symbol Inspector)
doc_id: REF-NM
version: 0.3
status: Draft
owner: funnyddq
last_reviewed: 2026-12-25
source_of_truth: false
---

# tatum-nm Command Manual (Object Symbol Inspector)

> `tatum-nm` is the fifth, read-only toolchain component: it prints the symbol table of an already-produced ELF64/ELF32 relocatable object file (`.o`) to stdout and never modifies its input. It fills the binutils `nm` gap — until now the only symbol output was the assembler's `-l` listing appendix (ADR-0028), which is generated at assembly time and cannot read an existing artifact. The decision and scope are in [ADR-0262](../adr/0262-tatum-nm-symbol-inspector.md); the type-letter mapping and output layout are specified in [design-object-files.md](../design-object-files.md) §13.

## 1. Usage and options

```text
tatum-nm [options] <file>...
```

| Option | Meaning |
| --- | --- |
| `-S`, `--print-size` | Add a size column after the address |
| `-g`, `--extern-only` | Global/external symbols only |
| `-u`, `--undefined-only` | Undefined symbols only |
| `-n`, `--numeric-sort` | Sort by ascending address instead of name |
| `-h`, `--help` | Print usage and exit 0 |
| `--version` | Print version and exit 0 |

- `<file>...` accepts one or more ELF64/ELF32 relocatable object files; each is listed in turn.
- ELF32/ELF64 relocatable objects, GNU/SVR4 ELF archives and standalone i386/AMD64 COFF objects are supported (ADR-0262, ADR-0263, ADR-0265). COFF libraries, import objects, bigobj, Mach-O and OMF remain outside this scope.
- Archives print members in archive order, each headed by `member-name:`. With multiple input files the header is `archive-path:member-name:`. Filters and sorting apply to each member independently, and a header is printed even when no symbols match. Malformed archives or unsupported members produce diagnostics on stderr and exit 1. Other inputs are still processed.
- Options may appear in any order and may be combined (`-gn`, `-Sun`). The file list is whatever remains after option parsing.

## 2. Output format

One symbol per line, in the shape `<address> [<size>] <type> <name>`:

- Address and size are zero-padded hexadecimal — 16 digits for ELF64, 8 for ELF32.
- COFF uses the same widths for AMD64 and i386. Values are section-relative. COFF symbols without size information print zero under `-S`.
- The size column appears only with `-S`; it prints `st_size` (which is zero for objects tatum emits).
- Undefined symbols print a space-aligned blank address and, under `-S`, omit the size column (their line is identical to the non-`-S` form).
- The listing goes to stdout, opened in binary mode on Windows so `\n` is never rewritten to `\r\n`; diagnostics go to stderr.

## 3. Type letters

The binding × section-class mapping derives GNU `nm`-compatible letters:

| Letter | Meaning |
| --- | --- |
| `T` / `t` | Defined in `.text` (code) — uppercase global, lowercase local |
| `D` / `d` | Defined in `.data` |
| `B` / `b` | Defined in `.bss` |
| `R` / `r` | Defined in `.rodata` (read-only data) |
| `A` / `a` | Absolute symbol |
| `U` | Undefined (external reference) |
| `W` | Weak function (weak `.text`) |
| `V` | Weak object (weak `.data`/`.bss`/`.rodata`) |
| `?` | Anything unsupported |
| `C` | COFF common symbol, with its declared value |
| `w` | Undefined COFF weak external |

Local binding lowers the letter (`T`→`t`), global keeps it uppercase, weak selects `W`/`V` by section class. Undefined (`sec == -1`) is always `U`; absolute (`sec == -2`) is `A`/`a`.

## 4. Sorting

Default ordering is by name (byte-wise `strcmp`). `-n` orders by ascending address with undefined symbols last; ties are broken by name.

## 5. Examples

Given this source, assembled with `tatum -f elf64`:

```asm
; nm_basic.asm
bits 64

global exported_func
global exported_data
global exported_bss
global exported_ro
extern unresolved

section .text
exported_func:
    ret
hidden_helper:
    ret

section .data
exported_data:
    dq 0x1234
local_data:
    dq 0

section .rodata
exported_ro:
    db "R", 0
ro_const:
    db "k", 0

section .bss
exported_bss:
    resb 8
bss_buf:
    resb 16
```

```sh
tatum -f elf64 -o nm_basic.o nm_basic.asm
tatum-nm nm_basic.o
```

Default (alphabetical by name):

```text
0000000000000008 b bss_buf
0000000000000000 B exported_bss
0000000000000000 D exported_data
0000000000000000 T exported_func
0000000000000000 R exported_ro
0000000000000001 t hidden_helper
0000000000000008 d local_data
0000000000000002 r ro_const
                 U unresolved
```

`tatum-nm -n nm_basic.o` (ascending address, undefined last):

```text
0000000000000000 B exported_bss
0000000000000000 D exported_data
0000000000000000 T exported_func
0000000000000000 R exported_ro
0000000000000001 t hidden_helper
0000000000000002 r ro_const
0000000000000008 b bss_buf
0000000000000008 d local_data
                 U unresolved
```

`tatum-nm -g nm_basic.o` (global/external only — locals `hidden_helper`, `local_data`, `ro_const`, `bss_buf` drop out):

```text
0000000000000000 B exported_bss
0000000000000000 D exported_data
0000000000000000 T exported_func
0000000000000000 R exported_ro
                 U unresolved
```

`tatum-nm -u nm_basic.o` (undefined only):

```text
                 U unresolved
```

`tatum-nm -S nm_basic.o` (size column; tatum-emitted objects carry `st_size = 0`, and the undefined symbol omits the size):

```text
0000000000000008 0000000000000000 b bss_buf
0000000000000000 0000000000000000 B exported_bss
0000000000000000 0000000000000000 D exported_data
0000000000000000 0000000000000000 T exported_func
0000000000000000 0000000000000000 R exported_ro
0000000000000001 0000000000000000 t hidden_helper
0000000000000008 0000000000000000 d local_data
0000000000000002 0000000000000000 r ro_const
                 U unresolved
```

Multiple files are listed in the order given; there is no per-file header (unlike GNU `nm` on archives).

## 6. Exit codes and diagnostics

| Exit code | Meaning |
| --- | --- |
| `0` | Success (all inputs listed) |
| `1` | Runtime error — an input could not be opened or was not a supported ELF object |
| `2` | Usage error — an invalid option or no input file |

Diagnostics go to stderr with the `NM` prefix (`docs/diagnostics.md`):

| Code | Meaning | Exit |
| --- | --- | --- |
| `NM001` | Invalid command-line option, or no input file | 2 |
| `NM002` | Cannot open an input file | 1 |
| `NM003` | Input is not a supported object file or is malformed | 1 |
| `NM004` | Unsupported ELF class (not ELF32/ELF64, or not x86 relocatable) | 1 |

When several files are given, a failure in one file sets the exit code to `1` but listing continues for the remaining files.

## 7. Known limitations

- ELF archives are read in memory without extracting members. COFF libraries and Mach-O/OMF inputs are not supported.
- Executables and shared objects are out of scope — the tool stays on the object-file side of the loader boundary.
- No DWARF/debug-info parsing, no demangling, no symbolication.
- Read-only: it never modifies inputs (archive indexing is the separate `tatum-ar s` operation).
- The size column reflects `st_size`, which is zero for objects tatum emits; other producers may populate it.

## 8. References

- [ADR-0263 — Extend tatum-nm to ELF archives](../adr/0263-tatum-nm-elf-archives.md)
- [ADR-0265 — Extend tatum-nm to COFF objects](../adr/0265-tatum-nm-coff-objects.md)

- [ADR-0262 — Add a standalone `tatum-nm` symbol inspector tool](../adr/0262-tatum-nm-symbol-inspector.md)
- [design-object-files.md §13 — Symbol inspection](../design-object-files.md)
- [diagnostics.md](../diagnostics.md)
- [ADR-0028 — listing symbol table and cross-reference appendix](../adr/0028-listing-symbols-xref.md)
