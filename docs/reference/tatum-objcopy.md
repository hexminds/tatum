---
title: tatum-objcopy Command Manual (Object Rewriter)
doc_id: REF-OBJCOPY
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
source_of_truth: false
---

# tatum-objcopy Command Manual (Object Rewriter)

> `tatum-objcopy` is the seventh toolchain component (`ADR-0314` / `TC-540`–`TC-544`): it loads
> an object file into the lossless `Tobj` model, applies optional section, symbol, address,
> stripping, or PE header edits, and emits the rewritten file. For objects emitted by `tatum`,
> a same-format copy with no edits is byte-identical (`ADR-0314` D5).

## 1. Usage and options

```text
tatum-objcopy [options] <infile> [<outfile>]
```

If `<outfile>` is omitted, the input file is rewritten in place (only after reading finishes).

### Format selection

| Option | Meaning |
| --- | --- |
| `-I`, `--input-target=<fmt>` | Input format (auto-detected by content magic when omitted) |
| `-O`, `--output-target=<fmt>` | Output format (defaults to input format) |
| `-F`, `--target=<fmt>` | Set both input and output format |
| `-B`, `--binary-architecture=<a>` | Machine for `-I binary` (`i386`, `x86-64`) |
| `-i`, `--info` | Print supported target formats and exit `0` |

### Section selection, attributes, and payloads

| Option | Meaning |
| --- | --- |
| `-j`, `--only-section=<name>` | Copy only the named section (repeatable) |
| `-R`, `--remove-section=<name>` | Remove the named section (repeatable) |
| `--rename-section <old>=<new>[,<flags>]` | Rename a section and optionally set flags |
| `--set-section-flags <name>=<flags>` | Set section flags (`alloc`,`load`,`readonly`,`code`,`data`,`debug`,`contents`,`noload`) |
| `--set-section-alignment <name>=<align>` | Set section alignment (power of 2) |
| `--add-section <name>=<file>` | Add a section from `<file>` |
| `--update-section <name>=<file>` | Replace an existing section's payload from `<file>` |
| `--dump-section <name>=<file>` | Write a section's payload to `<file>` |

### Stripping and symbol operations

| Option | Meaning |
| --- | --- |
| `-S`, `--strip-all` | Remove all symbol and debug information |
| `-g`, `--strip-debug` | Remove debugging sections |
| `--strip-unneeded` | Remove symbols not needed for relocations |
| `-N`, `--strip-symbol=<sym>` | Strip symbol (repeatable, or `@file`) |
| `-K`, `--keep-symbol=<sym>` | Keep symbol (repeatable, or `@file`) |
| `-G`, `--keep-global-symbol=<sym>` | Keep only listed global symbols (or `@file`) |
| `-L`, `--localize-symbol=<sym>` | Localize symbol (repeatable, or `@file`) |
| `-W`, `--weaken-symbol=<sym>` | Weaken symbol (repeatable, or `@file`) |
| `--globalize-symbol=<sym>` | Globalize symbol (repeatable, or `@file`) |
| `--strip-unneeded-symbol=<sym>` | Strip unneeded symbol (repeatable, or `@file`) |
| `--redefine-sym <old>=<new>` | Rename a symbol |
| `--redefine-syms=<file>` | Rename symbols listed in `<file>` |
| `--prefix-symbols=<str>` | Add prefix to symbol names |
| `--prefix-sections=<str>` | Add prefix to section names |

Symbol-class edits (`-N`, `-K`, `-G`, `-L`, `-W`, `--globalize-symbol`, `--strip-unneeded-symbol`)
on non-ELF containers are rejected loudly with `OC010` rather than silently ignored.

### Address, padding, and PE image header options

| Option | Meaning |
| --- | --- |
| `--set-start=<addr>` | Set entry point address (RVA for PE) |
| `--change-addresses=<incr>` | Add signed increment to entry and section VMAs |
| `--change-section-address <sec><op><val>` | Adjust section VMA (`op`: `=`, `+`, `-`) |
| `--pad-to=<addr>` | Pad `binary`/`srec`/`ihex` output up to `<addr>` |
| `--gap-fill=<byte>` | Fill byte for gaps and `--pad-to` (default `0`) |
| `--subsystem=<name>[:maj[.min]]` | Set PE subsystem and optional version |
| `--image-base=<addr>` | Set PE `ImageBase` |
| `--file-alignment=<val>` | Set PE `FileAlignment` (power of 2) |
| `--section-alignment=<val>` | Set PE `SectionAlignment` (power of 2) |
| `--major-os-version=<n>` / `--minor-os-version=<n>` | Set PE OS version fields |
| `--major-image-version=<n>` / `--minor-image-version=<n>` | Set PE image version fields |
| `--major-subsystem-version=<n>` / `--minor-subsystem-version=<n>` | Set PE subsystem version fields |
| `--dll-characteristics=<v>` | Set PE `DllCharacteristics` |

### General options

| Option | Meaning |
| --- | --- |
| `-p`, `--preserve-dates` | Accepted no-op (timestamps untouched) |
| `--help` | Print version identity and usage text, then exit `0` |
| `--version` | Print version identity (`tatum-objcopy <X.Y.Z>[+g<rev12>][.dirty]`), then exit `0` |

## 2. Supported formats

| Target | Read | Write | Notes |
| --- | --- | --- | --- |
| `binary` | Yes | Yes | Flat binary; requires `-B` on input |
| `elf32` (`elf32-i386`) | Yes | Yes | Byte-identical round trips; preserves program headers, notes, debug, `eh_frame` |
| `elf64` (`elf64-x86-64`) | Yes | Yes | Byte-identical round trips; preserves `sh_info` local-before-global ordering |
| `win32` | Yes | Yes | PE/COFF i386 objects and PE32 images |
| `win64` | Yes | Yes | PE/COFF x86-64 objects and PE32+ images |
| `macho32` | Yes | Yes | Thin Mach-O 32 objects and images |
| `macho64` | Yes | Yes | Thin Mach-O 64 objects and images |
| `omf` | Yes | Yes | OMF 16/32 modules (verbatim record preservation) |
| `srec` | No | Yes | Motorola S-Record (`S0`, `S1`/`S2`/`S3`, `S9`/`S8`/`S7`, LF endings, max 32-bit addr) |
| `ihex` | No | Yes | Intel HEX (`04`, `00`, optional `05`, `01`, LF endings, max 32-bit addr) |

Cross-format object conversion (for example `elf64` → `win64`) is explicitly rejected with
`OC010`; only same-format rewriting and conversion to/from `binary` (plus `srec`/`ihex` output)
are supported (`ADR-0314` D6). Archives (`.a`/`.lib`) and fat/universal Mach-O files are rejected
with `OC011`.

## 3. Diagnostics and exit codes

All diagnostics are emitted to stderr with the `OC` prefix (`INV-06`). Exit codes follow the
toolchain contract (`INV-07`):

- `0`: success (including `--help`, `--version`, and `-i`/`--info`).
- `1`: runtime failure (`OC004` cannot open input/aux file, `OC005` cannot open/write output file, `OC006` empty/unreadable input, `OC007` unrecognized format, `OC008` malformed header/section table, `OC009` section op failed, `OC010` unsupported target or cross-format conversion, `OC011` archive or unsupported container feature, `OC012` symbol/relocation consistency error).
- `2`: usage error (`OC001` invalid option or argument value, `OC002` missing input file, `OC003` conflicting options).

## 4. Known limits

- No cross-format relocation translation (`OC010`).
- No archive rewriting (`tatum-ar` owns archives; rejected with `OC011`).
- No fat/universal Mach-O handling (`OC011`).
- No semantic DWARF rewriting (`-g` strips debug sections by name only; otherwise debug payloads are opaque).
- No `--only-keep-debug` or `--add-gnu-debuglink` (`ADR-0314` D6).
- `srec` and `ihex` are write-only and reject addresses above 32 bits (`OC010`).
