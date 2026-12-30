---
title: tatum-link Command Manual (PE32+/PE32, ELF64/ELF32, Mach-O, OMF/MZ Linker)
doc_id: REF-LINK
version: 0.7
status: Draft
owner: funnyddq
last_reviewed: 2026-12-30
source_of_truth: false
---

# tatum-link Command Manual (PE32+/PE32, ELF64/ELF32, Mach-O, OMF/MZ Linker)

> `tatum-link` is the cross-linker: on any host it reads relocatable objects produced by `tatum -f` and emits executables or flat images. COFF `win64`/`win32` → PE32+/PE32; ELF `elf64`/`elf32` → Linux x86-64/x86 `ET_EXEC`; Mach-O `macho64`/`macho32` → macOS `MH_EXECUTE`; 16-bit OMF → DOS MZ EXE or `.COM`, 32-bit OMF → PE32. The authoritative design is [design-linker.md](../design-linker.md).

## 1. Usage and options

```text
tatum-link [options] object...
```

| Option | Meaning |
| --- | --- |
| `--target=kex` | Emit a static KEX v2 executable from AMD64 COFF objects. Requires `--image-base` and `-e`. |
| `-o <file>` | Output executable (required) |
| `-e <symbol>` | Entry symbol (required unless `--oformat=binary`) |
| `-l <name>` | Library: DLL / shared object / static `.lib` (repeatable) |
| `-L <dir>` | Library search directory (repeatable) |
| `--subsystem <name>` | `console` (default), `windows`, `efi_application`, `efi_boot_service_driver`, `efi_runtime_driver` — PE output only |
| `--image-base <address>` | Base address (per-format defaults below) |
| `--lma-base <address>` | ELF static only: physical load address (`PT_LOAD p_paddr`); defaults to `--image-base` |
| `--dynamic-linker <path>` | ELF interpreter path |
| `--oformat <fmt>` | Output format; only `binary` (flat raw image) |
| `--section-first <name>` | Place a section first, keeping its name (repeatable, binary output only) |
| `-T`, `--script <file>` | Declarative linker script (static ELF64/ELF32 or `--oformat=binary` with ELF/COFF inputs; at most one) |
| `--keep-section <name>` | Retain a named input section under its real name and synthesize `__start_<stem>`/`__stop_<stem>` boundaries (repeatable) |
| `-g`, `--emit-symtab` | Emit debug info: `.symtab`/`.strtab` and `.debug_*` passthrough for static ELF64/ELF32, or `.debug$S`/`.debug$T` passthrough for static PE32+/PE32 (rejected for dynamic, Mach-O, OMF, KEX and binary output) |
| `-h`, `--help` | Print usage and exit 0 |
| `--version` | Print version and exit 0 |
| `-shared` | PE32/PE32+: emit a DLL (`IMAGE_FILE_DLL`, `.edata` exports, implies `--reloc`); ELF64: emit an `ET_DYN` shared object with exported `.dynsym` |
| `-pie` | ELF64 only: `ET_DYN` position-independent executable (`-e` required) |
| `--reloc` | PE only: emit a `.reloc` base relocation table (ASLR) |
| `--export <name>` | Export a symbol (repeatable, order-preserving; PE DLL or ELF64 `-shared`) |
| `--def <file>` | PE DLL exports from an MSVC `.def` subset (with `-shared`) |
| `--soname <name>` | ELF64 `-shared`/`-pie` only: `DT_SONAME` string |

`-l`, `-L` and `--section-first` are repeatable. The input format and bit width are **sniffed from the first object's magic bytes** — there is no `-f`/`--format` option; the object files determine the target.

## 2. Input → output matrix

| Input objects (`tatum -f`) | Output | Default image base |
| --- | --- | --- |
| `win64` (COFF AMD64) | PE32+ | `0x140000000` |
| `win32` (COFF I386) | PE32 | `0x400000` |
| `elf64` | ELF64 x86-64 `ET_EXEC` | `0x400000` |
| `elf32` | ELF32 x86 `ET_EXEC` | `0x08048000` |
| `macho64` | Mach-O 64 `MH_EXECUTE` | `0x100000000` |
| `macho32` | Mach-O 32 `MH_EXECUTE` | `0x1000` |
| `omf` (16-bit) | DOS MZ EXE, or `.COM` if `-o` ends in `.com` | `0x400000` |
| `omf` (32-bit) | PE32 | `0x400000` |

Formats must not be mixed within one link (`LK013`), nor 16/32/64-bit objects mixed (`LK023`). `--oformat=binary` accepts only ELF and COFF objects and sets the image base to `0`.

Dynamic data and TLS imports (ADR-0283 D1–D3): PE resolves `__imp_<name>` to the IAT slot VA without a `.text` jump stub; ELF64 imports an `OBJECT` symbol when every reference is `GOTPCREL` (zeroed `.got` slot + `R_X86_64_GLOB_DAT` in `.rela.dyn`, no `.plt` stub); Mach-O imports `OBJECT` exports through an 8-byte `__got` pointer slot with an eager `POINTER` bind and no `__stubs` entry. TLS imports and direct ELF data references report `LK017`.

ELF64 local-exec TLS (ADR-0283 D4/D5): `.tdata`/`.tbss` inputs keep `SHF_TLS`/`STT_TLS`, the linker emits `PT_TLS` and resolves `R_X86_64_TPOFF32` (`wrt ..tpoff`); `-shared`/`-pie` rejects local-exec TLS with `LK035`.

## 3. Options in detail

### 3.1 Entry and output

- `-o` is mandatory (`LK009` otherwise). `-e` is mandatory except for `--oformat=binary`, where the entry is optional (a flat image needs no entry point); `-e <symbol>` must name a defined symbol (`LK010` if missing or undefined).
- For PE, the entry is written as the RVA; for ELF/Mach-O, `vaddr = image_base + file_off`.

### 3.2 `-l` — libraries

The meaning of `-l <name>` depends on the target format:

- **PE (COFF/32-bit OMF)**: a DLL import. `-l kernel32` searches `-L` directories, then `%SystemRoot%\System32`, then the current directory, accepting `kernel32` or `kernel32.dll`; undefined symbols resolve against the export table, generating ILT/IAT and `FF 25` jump stubs. Forwarded exports are only string-validated.
- **ELF**: a shared object, falling back to a static archive. A name resolves to `name`, `lib<name>.so`, `lib<name>.so.6`, `lib<name>.so.1` in the `-L` directories and the standard `/lib64`/`/usr/lib`… set; a static archive tries `lib<name>.a`/`<name>.a`. Only function symbols are imported via `.plt`/`.got.plt` (data and TLS imports report `LK017`).
- **Mach-O**: a dylib. `-l system` (also `System`/`libSystem`) resolves to `/usr/lib/libSystem.B.dylib`; other names try `<name>.dylib`, `lib<name>.dylib`, `lib<name>.B.dylib` in `/usr/lib` etc.
- **16-bit OMF**: a static Microsoft Library (`.lib`), whose OMF members are pulled on demand. 32-bit OMF accepts a `.lib` (static) when the name has no `.dll` suffix, or a DLL import when it does.

`-L <dir>` prepends a search directory (repeatable, searched in order).

### 3.3 `--subsystem`, `--image-base`, `--lma-base`, `--dynamic-linker`

- `--subsystem <name>` sets the PE subsystem: `console` (`3`, default), `windows` (`2`),
  `efi_application` (`10`), `efi_boot_service_driver` (`11`), `efi_runtime_driver` (`12`);
  any other name reports `LK009` (exit 2). Valid only for PE32+/PE32 output (`LK009` for
  ELF/Mach-O, 16-bit OMF, `-T`, `--oformat=binary` and KEX). The three `efi_*` values write the PE
  Format `IMAGE_SUBSYSTEM_EFI_*` codes used by UEFI images (UEFI Specification §4.1). A PE
  link without `-l` already produces a zero-import image (no `.idata`, import/IAT data
  directories zero); `--reloc` emits a `.reloc` `DIR64` table and clears
  `IMAGE_FILE_RELOCS_STRIPPED`, whereas a link without `--reloc` keeps that flag set.
  `--reloc` is not enabled implicitly for the `efi_*` values: pass it when firmware may
  load the image away from its preferred base.
- `--image-base <address>` overrides the default base (table above). PE32 bases must fit in 32 bits; ELF and Mach-O bases must be 4 KiB-aligned (Mach-O also nonzero) — otherwise `LK009`.
- `--lma-base <address>` sets the ELF `PT_LOAD p_paddr` for static output; defaults to `--image-base`. Valid only for static ELF (`LK009` if dynamic or non-ELF).
- `--dynamic-linker <path>` sets the ELF interpreter; defaults to `/lib64/ld-linux-x86-64.so.2` (64-bit) or `/lib/ld-linux.so.2` (32-bit). ELF output only.

### 3.4 `--oformat=binary` and `--section-first`

- `--oformat binary` emits a flat raw image (no headers), from ELF or COFF objects only, image base `0`.
- `--section-first <name>` (repeatable) places the named section first and keeps its name; binary output only. Invalid elsewhere (`LK009`).
- `binary` output does not accept `-l`, `--subsystem`, `--lma-base`, `--dynamic-linker` or `--emit-symtab` (`LK009`).

### 3.5 `-T` / `--script` and `--keep-section`

`-T <file>` selects a declarative layout subset (ADR-0279, [design-linker.md](../design-linker.md) §24):

```text
ENTRY(_start)
SECTIONS {
  . = 0x400000;
  .text 0xFFFFFFFF80001000 : { *(.text) }
  stack_top = . + 0x2000;
  .rodata : { *(.rodata) }
  .data AT(0x100000) : { *(.data) }
  .bss : { *(.bss) }
}
```

Supported: `ENTRY(sym)`, `SECTIONS` with per-output VMA, `AT(LMA)`, `ALIGN(N)`,
first-match input patterns (`*(.text .text.* *)`), `.`/symbol assignments and
64-bit unsigned expressions (`ALIGN`, unary `+/-`, `* / % + - << >> & ^ |`).
Explicit VMAs must satisfy the effective alignment (`LK033`); VMA/LMA ranges
must not overlap (`LK033`); unclaimed input sections fail with `LK032`.
Script symbols are absolute (`SHN_ABS`), conflict with strong input definitions
via `LK004`, and `-e` overrides `ENTRY`. Static ELF emits one `PT_LOAD` per
non-empty output section with page-congruent file offsets; flat binary writes
non-NOBITS sections by ascending LMA using VMA for relocations and symbols.

Gating: `-T` requires static ELF64/ELF32 or `--oformat=binary` with ELF/COFF
inputs, and rejects `-l`, `--dynamic-linker`, `-g`, `--lma-base`,
`--section-first`, PE/Mach-O/OMF/KEX (`LK009`, exit 2). ELF output requires `-e`
or `ENTRY` (`LK009`); binary entry stays optional.

`--keep-section <name>` (repeatable, order-preserving) keeps an input section
under its real name in flat binary or static ELF output and synthesizes
`__start_<stem>` / `__stop_<stem>` boundary symbols on demand (PROVIDE
semantics; stem drops a leading `.` and maps other non-`[A-Za-z0-9_]` to `_`,
e.g. `.drivers` → `__start_drivers`/`__stop_drivers`). Two names sharing a stem
report `LK032`. With `-T`, the script must route `*(<name>)` to an output
section named `<name>` (`LK032`). `--keep-section` is rejected for PE/Mach-O/
OMF/KEX and dynamic ELF (`LK009`).

### 3.6 `-g` / `--emit-symtab`

- **Static ELF64/ELF32**: emits `.debug_*` sections (non-alloc, `sh_addr = 0`, relocated to the final VMAs) plus `.symtab`/`.strtab` (24-byte `Elf64_Sym` for ELF64, 16-byte `Elf32_Sym` for ELF32).
- **Static PE32+/PE32**: keeps `.debug$S`/`.debug$T` as read-only info sections (characteristics `0x40000240`, placed after `.idata`) with `SECREL`/`SECTION` relocations applied against the final section addresses; no PDB is written.
- Rejected (`LK009`, exit 2) for dynamic links (`-l`), Mach-O, OMF, `--target=kex`, `-T`/`--script` and `--oformat=binary`. The format gate message is `--emit-symtab is only valid for ELF or PE output`. Without `-g` the outputs are byte-identical and debug inputs are dropped.

### 3.7 `-shared`, `-pie`, `--reloc`, `--export`, `--def`, `--soname` (ADR-0280)

- **`-shared`** — PE32/PE32+: emit a DLL with `IMAGE_FILE_DLL` and an `.edata`
  export directory; implies `--reloc`. ELF64: emit an `ET_DYN` shared object.
  Without `--export`/`--def` the PE DLL has an empty export directory; for
  ELF64 `-shared` the exported `.dynsym` contains all `STB_GLOBAL`/`STB_WEAK`
  defined symbols unless `--export` restricts the set.
- **`-pie`** — ELF64 only: `ET_DYN` non-preemptible executable; `-e` is
  required. `-shared` and `-pie` are mutually exclusive (`LK009`).
- **`--reloc`** — PE32/PE32+: append a `.reloc` table (data directory 5) with
  `DIR64` (PE32+) or `HIGHLOW` (PE32) entries for absolute-VA relocations and
  clear `IMAGE_FILE_RELOCS_STRIPPED`. Without absolute relocations or
  `--reloc` the PE stays byte-identical.
- **`--export <name>`** — repeatable, order-preserving. PE DLL: export the
  defined symbol under the same name; ELF64 `-shared`: restrict the exported
  dynamic symbol set. `--export` needs PE or ELF64 `-shared` (`LK009`).
- **`--def <file>`** — PE DLL only (with `-shared`): MSVC `.def` subset with
  `LIBRARY`, `EXPORTS`, `;` comments and `name[=internal][ @ordinal][ DATA]`;
  unassigned ordinals take the lowest unused number from 1; forwarded exports
  (`file.func`) are rejected (`LK034`).
- **`--soname <name>`** — ELF64 `-shared`/`-pie` only: `DT_SONAME` (for
  `-shared` it defaults to the output basename; `-pie` omits it unless given).
- Gating (`LK009`, exit 2): the options are rejected for Mach-O, OMF, KEX,
  `--oformat=binary`, `-T`/`--script`, `--keep-section`; `--reloc`/`--def` for
  ELF; `-pie`/`--soname` for PE; `--def` without PE `-shared`; `--export`
  without PE/ELF64 `-shared`; `-shared` on ELF32; `--lma-base`/`--section-first`
  with `-shared`/`-pie`/`--reloc`; `--soname` without `-shared`/`-pie`.
- Unsupported relocations in `-shared`/`-pie` report `LK035` (including local-exec
  TLS `R_X86_64_TPOFF32`); undefined entries/exports report `LK010`.

## 4. Examples

ELF64 static executable:

```asm
; prog.asm
bits 64
global _start
section .text
_start:
  mov eax, 60
  mov edi, 42
  syscall
```

```sh
tatum -f elf64 -o prog.o prog.asm
tatum-link -o prog -e _start prog.o
```

ELF64 linked against libc, with an explicit interpreter:

```sh
tatum-link -o prog -e main -l c -dynamic-linker /lib64/ld-linux-x86-64.so.2 main.o
```

ELF static with a separate physical load address and a symbol table:

```sh
tatum-link -o prog -e _start --lma-base 0x100000 -g prog.o
```

PE64 console program importing a system API:

```sh
tatum -f win64 -o main.obj main.asm
tatum-link -o app.exe -e main -l kernel32 --subsystem console main.obj
```

PE32 GUI program:

```sh
tatum-link -o app.exe -e main --subsystem windows main.obj
```

PE32+ UEFI application (no host imports, relocatable):

```sh
tatum-link -o app.efi -e EfiMain --subsystem efi_application --reloc main.obj
```

Mach-O executable:

```sh
tatum -f macho64 -o main.o main.asm
tatum-link -o main -e _main -l system main.o
```

16-bit OMF → `.COM` and MZ EXE:

```sh
tatum -f omf -o main.o main.asm
tatum-link -o prog.com -e start main.o      # .com suffix → COM image
tatum-link -o prog.exe -e start main.o      # otherwise MZ EXE
```

Flat binary image with a controlled section order:

```sh
tatum-link -o image.bin --oformat=binary --section-first .text obj1.o obj2.o
```

## 5. Exit codes and diagnostics

| Exit code | Meaning |
| --- | --- |
| `0` | Success |
| `1` | Runtime failure (unreadable object, undefined symbol, unsupported relocation, write failure, …) |
| `2` | Usage error (invalid option, invalid option combination, missing `-o`/`-e`/inputs) |

Diagnostics go to stderr with the `LK` prefix (`docs/diagnostics.md`):

| Code | Meaning |
| --- | --- |
| `LK001` | No input object files |
| `LK002` | Object cannot be read or is not valid COFF |
| `LK003` | COFF machine is neither AMD64 nor I386 |
| `LK004` | Duplicate symbol definition |
| `LK005` | Undefined symbol (not in objects, import DLL or static library) |
| `LK006` | Import DLL cannot be opened or is not PE |
| `LK007` | DLL export table corrupt, or a forward target cannot be resolved |
| `LK008` | Unsupported relocation/section characteristic, or address out of range |
| `LK009` | Invalid command-line option or combination |
| `LK010` | Entry symbol not found or undefined |
| `LK011` | Output cannot be opened or written |
| `LK012` | Object is not a valid ELF64/ELF32 x86 `ET_REL` |
| `LK013` | COFF and ELF objects mixed in one link |
| `LK014` | ELF `-l` library not found (neither a shared object nor a static archive) or not a valid ELF shared object |
| `LK015` | Required export not found in a loaded ELF shared library |
| `LK016` | Unsupported ELF relocation type (GOT family etc.) |
| `LK017` | Data/TLS symbol import (dynamic linking imports functions only) |
| `LK018` | Object is not a valid Mach-O 64/32 x86 `MH_OBJECT` |
| `LK019` | Mach-O dylib cannot be opened or is not a valid Mach-O 64 x86-64 dylib |
| `LK020` | Required export not found in a loaded Mach-O dylib |
| `LK021` | Unsupported Mach-O relocation type or invalid relocation field |
| `LK022` | Mach-O layout, dyld bind info or ad-hoc signature construction failed |
| `LK023` | 16/32-bit or 32/64-bit objects mixed in one link |
| `LK024` | OMF record corrupt (length, checksum or index out of range) |
| `LK025` | Unsupported OMF record or attribute |
| `LK026` | Unsupported FIXUPP form, or a cross-segment near reference |
| `LK027` | MZ/COM/OMF layout failure (segment, entry or stack out of range) |
| `LK028` | `.COM` constraint violated (multiple segments, or entry past 64 KiB) |
| `LK029` | Static library cannot be opened or is not a valid archive |
| `LK030` | Static library member does not match the target format |
| `LK031` | Linker script cannot be opened or has a syntax error (path and line reported) |
| `LK032` | Linker script semantic error (missing/duplicate commands, duplicate output section, bad expression/`ALIGN`, unclaimed input, mixed PROGBITS/NOBITS, keep-section routing or stem collision) |
| `LK033` | Linker script layout conflict (misaligned explicit VMA, VMA/LMA overlap, backwards `. =`) |
| `LK034` | Invalid export definition (`.def` syntax, invalid/duplicate export name or ordinal, forwarded export, conflicting `--export`/`--def` target, invalid `--soname`) |
| `LK035` | Relocation type cannot be expressed as a dynamic relocation in `-shared`/`-pie` output (including local-exec TLS) |

## 6. Known limitations

- No archive-library **production** (that is `tatum-ar`); the linker only reads.
- No debug info beyond `-g` (`.symtab`/`.strtab` + `.debug_*` on static ELF64/ELF32, `.debug$S`/`.debug$T` on static PE32+/PE32; Mach-O `-g` is deferred), no `.eh_frame_hdr`/personality/LSDA and no PE unwind generated from `.cfi_*` (PE unwind stays on the MASM `PROC FRAME` path), no incremental linking. ELF `.eh_frame` inputs from `.cfi_*` are merged (duplicate CIEs deduplicated, FDE pointers rewritten) and land in the RX load. ASLR is opt-in (`--reloc` / PE `-shared`); ELF64 `-shared`/`-pie` emit no `DT_HASH`/`DT_GNU_HASH`, no version scripts or visibility attributes, and no forwarded PE exports (`LK034`).
- PE: no ordinal imports, no delay loading; Mach-O: no lazy binding, no chained fixups, no arm64.
- 16-bit OMF: no far commons, no 4 GByte segments, no DOS-extender output; 32-bit OMF: no `LOC=11` 48-bit pointers, no 16-bit sections in 32-bit modules.
- ELF/Mach-O dynamic linking imports functions, plus data imports under the rules above (`__imp_` on PE, GOT-only on ELF64, `__got` on Mach-O); TLS symbol imports always report `LK017`, and ELF32 data imports report `LK017`. ELF64 TLS is local-exec static only; dynamic/initial-exec/TLV TLS is out of scope, and `tatum-link` does not pull Mach-O archive members.
- `-T` supports only the ADR-0279 subset: no `MEMORY`, `PROVIDE`, `KEEP()`, `SORT`, `ASSERT`, `ADDR`/`SIZEOF`, input-symbol expressions, GOT/PLT relocations or dynamic output.
- The `--subsystem windows` GUI setting and the `efi_*` UEFI values change the header only:
  `windows` provides no WinMain entry or CRT startup, and the EFI values add no UEFI Boot
  Services imports or `.efi`-specific output mode (link with `--reloc` for a relocatable image).

## 7. References

For static KEX, use `tatum-link --target=kex --image-base=0x400000 -e _start -o app.kex start.obj app.obj`.
The base must be 4 KiB aligned and in the user address range. The target rejects
libraries, absolute relocations and incompatible output options. Symbols must
resolve within the inputs. Each load has RX, R or RW permissions and the header
contains a CRC-32/IEEE checksum. The output has no loader relocation directory.

- [design-linker.md — Tatum Linker Design](../design-linker.md)
- [ADR-0219 — linker introduction](../adr/0219-linker-introduction.md)
- [ADR-0220 — ELF64 linking](../adr/0220-elf64-linking.md)
- [ADR-0221 — Mach-O 64 linking](../adr/0221-macho64-linking.md)
- [ADR-0222 — 32-bit linking](../adr/0222-32bit-linking.md)
- [ADR-0223 — OMF DOS linking](../adr/0223-omf-dos-linking.md)
- [diagnostics.md](../diagnostics.md)
