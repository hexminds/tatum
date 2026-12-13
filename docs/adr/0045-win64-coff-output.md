---
title: Adopt a win64 (COFF AMD64) object file output
adr_id: ADR-0045
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0045 `-f win64`: COFF AMD64 object file output

- **Status**: Accepted (the user chose "go with full implementation" on 2026-11-19, landing D1–D6 of §2 per this ADR; see card TC-053, and the measured `VirtualSize`/padding correction in D6)
- **Date**: 2026-11-19
- **Scope**: `src/lang_obj.{c,h}` (new writer), `src/cli.c` (`-f` value), `src/lang_asm.c` (the "object mode" predicate, the 8/16-bit relocation diagnostics), `docs/design-object-files.md`, `docs/syntax-v0.1.md`; language-visible behavior: a new `-f` value, and `bits 16/32` and 8/16-bit symbol relocations error under this format
- **Related**: `roadmap` §12 P9 (ELF64 already done, COFF/Mach-O deferred)

## 1. Background and problem

`lang_obj`'s IR is already format-agnostic (section buffers + symbol table + relocation table), the `bin` and `elf64` writers both consume the same IR, and `lang_obj.h`'s comment literally says "later formats (COFF/Mach-O) only add a writer". But actually adding COFF surfaces four problems that are not just "add a writer":

1. **The 20 `format == LANG_FMT_ELF64` sites in `lang_asm.c`** express "this is object mode, undefined symbols are allowed, relocations must be emitted". With one more format these checks must either be rewritten one by one to "not bin", or converge into one predicate — otherwise "symbols under win64 get treated as constants and silently mis-assembled".
2. **COFF has no explicit addend**. ELF stores `r_addend` in `.rela.*`; a COFF relocation entry only has "offset + symbol index + type", with the addend implicit in the relocated field. Fortunately the field value at the existing emission points is naturally the addend (see the §2 D3 table).
3. **COFF AMD64 has no 8/16-bit relocations**. `reloc_type_for_width()` produces `R_X86_64_8/16` for 8/16-bit symbol fields, and these two have no COFF counterpart, so it must error rather than guess one.
4. **NASM's `-f win64` cannot be compared file-for-file**. A measured three-line source (`call g` / `mov eax,[g]` / `ret`) produces 223 bytes containing `TimeDateStamp = 0x6AFEE116` and a `.file` symbol recording an absolute path — the same source produces different bytes at different times and in different directories. Byte-for-byte comparison as a criterion is **unusable** here.

Measured baseline (`nasm -f win64`, same three lines):

| Item | Value |
| --- | --- |
| File header | Machine `0x8664`, 1 section, `SizeOfOptionalHeader = 0` |
| `.text` | `VirtualSize 0`, `SizeOfRawData 13`, `PointerToRawData 60`, `Flags 0x60500020` |
| Relocations | `off=0x01 type=0x04` (REL32, `call g`), `off=0x08 type=0x02` (ADDR32, `mov eax,[g]`) |
| Symbols | `.file` (with aux), `.text` (STATIC + aux), `.absolut`, `g` (EXTERNAL, sec 0), `f` (EXTERNAL, sec 1) |

## 2. Decision

### D1 The format name is `win64`, not `coff`

In NASM `-f coff` is **32-bit i386 COFF**, and `-f win64` is 64-bit COFF. Since `bin`/`elf64` already follow NASM's names, keep following them here: `-f win64` means COFF AMD64; `coff` (i386) is **not taken**, reserved for the future 32-bit output (P10).

`LangAsmFormat` adds `LANG_FMT_WIN64`, and `cli.c`'s `-f` parsing and error text (`expected 'bin' or 'elf64'`) add one item in sync.

### D2 Only `bits 64` is supported, other modes error directly

COFF AMD64 has only one interpretation, 64-bit. `-f win64` reports `format 'win64' requires bits 64` when it sees `bits 16` / `bits 32`, and does **not** guess "treat as 64-bit" — the project's existing stance is that a mode mismatch must error (consistent since ADR-0041).

### D3 The addend is not rewritten; the writer only maps types

The value written into the field at the existing emission points is already the addend, and the COFF linker treats the field as the addend:

| Internal type (ELF constant) | Emitted field | Existing ELF addend | COFF type | Value folded into the field |
| --- | --- | --- | --- | --- |
| `R_X86_64_64` | `field` (user addend) | `field` | `ADDR64` (`0x01`) | unchanged |
| `R_X86_64_32` / `32S` | `field` / `disp` | same field | `ADDR32` (`0x02`) | unchanged |
| `R_X86_64_PC32` | `field` | `field − 4` | `REL32` (`0x04`) | unchanged |
| `R_X86_64_PLT32` | `field` | `field − 4` | `REL32` (`0x04`) | unchanged |

The key point is the two PC-relative rows: ELF's `A = field − 4` is because the formula is `S + A − P`; COFF's `REL32` formula is `S + A − (P + 4)`, and the `field` in the field is directly A. Both paths compute the same final displacement (`S + field − (P + 4)`), so the field does **not** need rewriting — just change the type to `REL32` and drop the `−4`.

For the external-type `sym` field (other than `section_sym`), map uniformly to the `LangObjSym` symbol index; the relocation entry's `sym` field in COFF is the symbol table index (1-based, 0 is the null symbol), which matches the IR's index semantics, so no further conversion is needed.

### D4 8/16-bit relocations error at the **match/emit stage**, not deferred to the writer

`R_X86_64_8` / `R_X86_64_16` have no COFF AMD64 counterpart. The error point is the caller of `reloc_type_for_width()` (`-f win64` and width < 32 and with a symbol), and the diagnostic carries the source location:

```text
tatum: a.asm:7:5: error: COFF (win64) has no 16-bit relocation; widen the field or use -f elf64
```

The reason to place it at the emit stage rather than the write stage: the write stage has already lost line/column, so the user cannot get "which line". This is the same root as BUG-021's lesson, "silent zero bytes when the only form is gated out".

### D5 Symbol table: do not copy NASM's `.file` and timestamp

- **Do not write** `TimeDateStamp` (write 0), **do not write** the `.file` symbol and aux: these two make the output non-reproducible, and every output of this project must be diffable. NASM writing `0x6AFEE116` and the source absolute path is its reproducibility gap, not a behavior we align with.
- **One STATIC section symbol per section + 1 aux section definition** (Length, relocation count, line-number count 0, Checksum 0, Number 0, Selection 0): this is the information the linker reads for `SECTION`/`SECREL` relocations and `/Gy` folding, and NASM writes it too.
- Symbol classification: `section < 0` → `IMAGE_SYM_CLASS_EXTERNAL`(2) + section number 0; `global` → EXTERNAL + section number; other local symbols → `IMAGE_SYM_CLASS_STATIC`(3)
  + section number. `syms[0]` is the null symbol (18 bytes of 0).
- Names ≤ 8 bytes are inlined directly; longer names are written as `/offset` with the name put into the string table (the trailing length field includes its own 4 bytes).

### D6 Section mapping and verification criterion

| IR section | COFF characteristics |
| --- | --- |
| `PROGBITS` whose name starts with `.text` | `CNT_CODE \| MEM_EXECUTE \| MEM_READ`, with the 6-byte alignment characteristic derived from `align` |
| Other `PROGBITS` | `CNT_INITIALIZED_DATA \| MEM_READ \| MEM_WRITE` |
| `NOBITS` | `CNT_UNINITIALIZED_DATA \| MEM_READ \| MEM_WRITE`, `PointerToRawData = 0` |

`VirtualSize` is always 0 (object file, same as NASM); `SizeOfRawData` writes the actual byte count for `PROGBITS` and the section size for `NOBITS` with `PointerToRawData = 0`. **Do no padding**: measured NASM lays section data back-to-back (the 13-byte `.text` is immediately followed by the relocation table, and `PointerToRawData` is not 4-aligned), and this implementation follows suit, avoiding introducing bytes that diverge from the baseline "for tidiness".

**Verification does not do file-level byte-for-byte comparison** (the reason is given in D5); instead it does a three-part structural comparison: section bytes, relocation triples `(offset, type, target symbol name)`, and global symbols `(name, section number, value)` all equal to `nasm -f win64`; parse the two `.obj` files with Python and compare (the script goes into `tests/`, not into CTest's byte-for-byte family, as a separate CTest entry).

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Name the format `coff` to mean 64-bit | Opposite of NASM (NASM's `coff` is i386), leaving no name for the future 32-bit output |
| Write the addend into an extra structure outside `.reloc` | COFF has no such field, and the linker does not accept it |
| Copy NASM's `.file` and timestamp for byte-for-byte parity | Output is non-reproducible; and `TimeDateStamp` differs each time, so byte-for-byte comparison does not hold in the first place |
| Defer the 8/16-bit relocation error to the writer | Loses the source location, diagnostic quality below `09-operations`'s requirement |
| Introduce a `LangRelocKind` abstraction layer, each writer maps its own | All 20 emission points must change, and the gain is only a more neutral naming; this version uses ELF constants as the internal norm, at the cost of noting in `lang_obj.h` that "type values are an internal norm, not a disk format" |

## 4. Consequences

- **`lang_asm.c`'s predicate converges**: add `static bool lang_fmt_is_obj(LangAsmFormat)` (`!= LANG_FMT_BIN`), and change the 20 `== LANG_FMT_ELF64` sites to it. This is the only place this ADR touches the encoder, and it is a pure predicate swap, changing no bytes.
- **New diagnostics**: `format 'win64' requires bits 64`, `COFF (win64) has no
  8/16-bit relocation`.
- **Docs**: `design-object-files.md` gains a COFF section; `syntax-v0.1.md`'s `-f` value adds `win64`; `development-status.md`'s format matrix gains a column.
- **Not done**: no 32-bit i386 COFF, no MSVC directives such as `.drectve` / `.seh`, no `/Gy` function-level folding, no line-number table (`NumberOfLinenumbers` always 0).

## 5. Review triggers

1. When 32-bit COFF (`-f coff`) or Mach-O output is needed — only then is it worth introducing the `LangRelocKind` abstraction layer.
2. When a line-number table or `.seh` unwind info is needed (a linking requirement for exception handling).
3. When NASM's COFF output format changes incompatibly (the baseline version recorded in `reference/sources.md` changed).
