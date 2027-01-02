---
title: tatum-objdump Command Manual (Object Inspector)
doc_id: REF-OBJDUMP
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
source_of_truth: false
---

# tatum-objdump Command Manual (Object Inspector)

> `tatum-objdump` is the sixth, read-only toolchain component (`ADR-0314` / `TC-537`): it reads ELF32/ELF64, PE/COFF objects and images, Mach-O 32/64 thin objects/images, OMF 16/32 modules, flat binaries, and archives, and prints headers, section tables, symbol tables, relocations, section hex dumps, and disassembly to stdout. It never writes or modifies files.

## 1. Usage and options

```text
tatum-objdump [options] <file>...
```

| Option | Meaning |
| --- | --- |
| `-d`, `--disassemble` | Disassemble executable sections (default when no action option is given) |
| `-D`, `--disassemble-all` | Disassemble every section that has file contents |
| `-h`, `--section-headers` | Print the section header table |
| `-x`, `--all-headers` | Print file header, private headers, section table, symbols, and relocations |
| `-f`, `--file-headers` | Print the file header summary (format, architecture, flags, entry point) |
| `-p`, `--private-headers` | Print format-specific headers (ELF program headers, PE optional header / data directories, Mach-O load commands / segments, OMF record list) |
| `-t`, `--syms` | Print the static symbol table |
| `-T`, `--dynamic-syms` | Print the dynamic symbol table |
| `-r`, `--reloc` | Print static relocations |
| `-R`, `--dynamic-reloc` | Print dynamic relocations |
| `-s`, `--full-contents` | Print hex dumps of section contents |
| `-j`, `--section=<name>` | Restrict output to the named section (repeatable) |
| `--disassemble-section=<name>` | Disassemble only the named section (mutually exclusive with `-D`) |
| `--bits=16\|32\|64` | Decoding width for flat input |
| `--base=<addr>` | Base address for flat input (decimal or `0x`-prefixed hex) |
| `--color=auto\|always\|never` | Control ANSI coloring (`auto` checks `stdout` tty state) |
| `--help` | Print version identity and usage text, then exit `0` |
| `--version` | Print version identity (`tatum-objdump <X.Y.Z>[+g<rev12>][.dirty]`), then exit `0` |

## 2. Supported formats

Detection is by content magic in `src/objtools/tobj.c` (`tobj_detect`), independent of filename:

- Archives (`!<arch>\n`): members are walked in archive order, each preceded by `Member <name>:`.
- ELF32 / ELF64 (little- and big-endian).
- PE/COFF relocatable objects (`i386`, `x86-64`, `ARM`, `ARM64`) and PE32/PE32+ images (`MZ` + `PE\0\0`).
- Mach-O 32 / 64 thin objects and images (little- and big-endian). Fat/universal Mach-O images are rejected with `OD012`.
- OMF 16 / 32 modules (`0x80` record header with valid length).
- Flat binary fallback: emits note `OD005` unless `--bits` or `--base` is given explicitly.

## 3. Output layout and disassembly

- Output is line-oriented, deterministic across runs and platforms (`INV-08`), and written to stdout only.
- Inside tables, addresses are zero-padded lowercase hex without `0x` prefix (4/8/16 digits by class).
- Empty tables print their header followed by `(none)` so empty tables stay distinguishable from omitted ones.
- Disassembly reuses `tatum_asm`'s shared `insns.dat` decoder (`lang_disasm_one` + `lang_disasm_print_row`), matching `tatum --disasm` row-for-row modulo section banners.

## 4. Diagnostics and exit codes

All diagnostics are emitted to stderr with the `OD` prefix and source file context (`INV-06`). Exit codes follow the toolchain contract (`INV-07`):

- `0`: success (including `--help`, `--version`, and `OD005` flat-binary fallback note).
- `1`: runtime failure (`OD004` cannot open, `OD006` empty/unreadable, `OD007` unrecognized format, `OD008`/`OD009` truncated or out-of-bounds header/table, `OD010` malformed OMF record, `OD011` malformed archive, `OD012` unsupported feature such as fat Mach-O).
- `2`: usage error (`OD001` bad option or argument value, `OD002` no input file, `OD003` mutually exclusive options).

## 5. Known limits (M1)

- Read-only inspector; rewriting belongs to `tatum-objcopy` (`ADR-0314` M2).
- No demangling, operand symbol substitution, source interleaving, or control-flow graphs (`ADR-0314` D6).
- Fat/universal Mach-O files are explicitly rejected (`OD012`).
