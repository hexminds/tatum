---
title: Reading 32-bit OMF and linking to PE32 (L2)
adr_id: ADR-0225
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-11
source_of_truth: true
---

# ADR-0225 Reading 32-bit OMF and linking to PE32 (L2)

- **Status**: Accepted (2026-12-11, the user chose PE32 output, suffix-based `-l`
  recognition and rejection of mixed 16/32-bit sections, and asked for development to continue).
- **Impact**: `tatum-link`'s OMF reading and output-format selection, `-l` semantics in OMF
  mode, the scope of `--subsystem`/`--image-base`; `tatum -f omf`
  and the 16-bit MZ/COM path are unchanged.
- **Prerequisites**: ADR-0223 (16-bit OMF/MZ/COM), ADR-0224 (32-bit OMF writer),
  ADR-0219 (linker introduction), ADR-0222 (32-bit linking).

## 1. Background

ADR-0224 lets `tatum -f omf` produce OMF-386, but `tatum-link` still reads
16-bit OMF only: `SEGDEF`'s P bit, the 32-bit record types and `LOC=9` are all rejected as
`LK025`. The writer could serve external toolchains, yet this repository could not consume its own
OMF-386 output, leaving the end-to-end chain broken. On 2026-12-11 the user chose PE32 as the link output
(reusing the existing PE32 writing and import-table path), had `-l` distinguish DLLs from static
libraries by suffix, and rejected mixed-width sections within a module.

## 2. Decision

### D1 Scope

- `tatum-link` accepts all-`use32` OMF-386 modules and writes PE32 after merging;
  16-bit OMF keeps going through MZ EXE / `.COM` with identical bytes and diagnostics.
- Not done: 4 GByte segments (SEGDEF's B bit), `LOC=11` 48-bit pointers,
  overlays, DOS-extender (LE/LX/PharLap) output, 32-bit OMF archive libraries.
- 32-bit OMF input has PE32 as its only output; `--dynamic-linker` still reports `LK009`.

### D2 Width determination

- The module width comes from `SEGDEF`'s P bit: any P=1 makes it a 32-bit module; one module holding both
  P=1 and P=0 segments reports `LK025` (the user chose to reject mixed widths).
- The link width is decided by the first input; a later input of another width reports `LK023`. Mixing OMF with another
  format still reports `LK013`.
- `link_main.c`'s OMF width probe now scans `SEGDEF` records instead of always
  returning 16.

### D3 Accepted records

- Accepts `0x98/0x99` (SEGDEF), `0x9A/0x9B` (GRPDEF), `0x90/0x91`
  (PUBDEF), `0xA0/0xA1` (LEDATA), `0xA2/0xA3` (LIDATA),
  `0x9C/0x9D` (FIXUPP), `0x8A/0x8B` (MODEND) and the existing
  THEADR/LNAMES/EXTDEF/COMDEF; `COMENT` keeps being skipped.
- Numeric field widths inside records follow the record type: `0x99`'s segment length, `0x91`'s symbol
  offset, `0xA1`'s chunk offset, `0xA3`'s chunk offset and Repeat Count, and `0x9D`'s
  target displacement are all 4 bytes; `0x98/0x90/0xA0/0xA2/0x9C` keep 2 bytes.
  A 32-bit module allows 16-bit narrow records (values zero-extended), matching NASM's choose-by-value.
- Unregistered types still report `LK025`, and truncation/out-of-range/checksum errors still report `LK024`.

### D4 Section mapping

- 32-bit OMF maps by segment class name onto the PE fixed sections, with the segment name only participating in
  same-section merging: `CODE → .text`, `CONST → .rdata`, `BSS/STACK → .bss`,
  `DATA → .data`; when the class is unknown, a segment name (with or without a leading dot) that hits one of the four
  fixed names is used, and anything else goes into `.data`. Class-name comparison is case-insensitive.
- Alignment comes from ACBP's A field (1/2/4/16/256/4096), with same-named segments merging at the maximum;
  segment lengths accumulate, and exceeding 32 bits reports `LK027`.
- `GRPDEF` is still fully validated (out-of-range/overlapping members report `LK027`), but PE32 is a flat
  address space, so groups take no part in layout and there is no group reordering. `PUBDEF`'s group field is only
  range-checked.

### D5 Relocation

- A 32-bit module accepts `LOC=9` only: `M=1` is a 32-bit absolute (VA) and `M=0` a
  32-bit self-relative (`S + A - (P + 4)`). `LOC=1/2/3` in a 32-bit module reports
  `LK025`; `THREAD` sub-records and absolute targets keep their existing rejection.
- `LOC=9`'s `M=1` (segment-relative) accepts `FRAME=TARGET` only (`0x54/0x56`);
  an explicit group/section frame is not equivalent in a flat PE and reports `LK026`. `M=0`
  (self-relative) is frame-independent, so the explicit section frame NASM emits is allowed and simply
  computed as `target - (position + 4)`.
- The field width is fixed at 4 bytes; with `P=1` there is no target displacement, and with `P=0` the target
  displacement is 4 bytes. Internal targets are registered as `target_sec + addend`, and external targets by
  `EXTDEF/COMDEF` name, marked `used` for import resolution.
- `link_pe.c`'s `ADDR32/REL32` application gains the `sym == NULL` and
  `target_sec >= 0` branch: `S = image_base + target section rva + addend`.

### D6 Common symbols

- `COMDEF` in a 32-bit module allows `size/align` above `0xFFFF`, up to
  `0xFFFFFFFF`; a pure 16-bit module keeps 64 KiB (ADR-0223 D11).
- Before layout, symbols still common are allocated into `.bss` in their own alignment, with the symbol
  value being the in-section offset; a total above 32 bits reports `LK027`. A real `PUBDEF` still wins.
- Far COMDEF (`0x62`) and invalid alignment keep the existing `LK025`/`LK024`.

### D7 `-l` semantics

- In OMF mode it recognises by suffix (the user's choice): `.dll` (case-insensitive) is imported through the PE
  export table, with no path it strips the suffix first, then searches the `-L` directories,
  `SystemRoot/System32` and the current directory (the same suffixless search as `resolve_dll`),
  reporting `LK006` when not found; every other name opens an OMF static library
  (`<name>.lib` → `<name>`, `-L` first and then the current directory), reporting `LK029` when not found.
- Static library members must match the link width: a 16-bit member in a 32-bit link reports
  `LK023`. On-demand pulling and fixpoint iteration follow ADR-0223 D14.
- Static library members are pulled first, then common symbols are allocated, and DLL imports resolved last, so
  library-defined symbols take precedence over imports.

### D8 CLI and output

- 32-bit OMF accepts `--subsystem` (console by default) and `--image-base`
  (`0x400000` by default, which must fall inside 32 bits); 16-bit OMF still reports
  `LK009` for all three.
- For 32-bit OMF, `-o` does not switch format by extension; a `.com` suffix reports `LK009`
  (PE32 cannot load into DOS's `PSP:0x100` model).
- The entry is still given by `-e` and must be defined; an undefined one reports `LK010`/`LK005`.

### D9 Diagnostics

- No new codes: `LK005/006/009/010/011/023/024/025/026/027/029/030`
  reuse their existing semantics. Widths and record types in the wording are generated from the actual values.

### D10 Verification

- Unit tests check 32-bit OMF's record-by-record width choice, `LOC=9`'s M/LOC/field
  width, large common symbols and mixed-width rejection; then `link_pe_build` verifies the PE32
  header, section table, IAT slots and the `FF 25` absolute stub.
- e2e: one `bits 32` fixture is assembled by `tatum -f omf` and by
  `nasm -f obj` (`section ... use32 class=CODE/DATA`) and linked to PE32 by
  `tatum-link`; a Windows host runs it and asserts the exit code.
  Negative cases cover 16/32-bit mixing `LK023`, mixed-width sections `LK025`, `LOC=1` `LK025`,
  an explicit frame `LK026`, `.com` and `--dynamic-linker` `LK009`, and
  static library/DLL suffix recognition.
- Full Debug/Release ctest and the five gates.

## 3. Rejected options

| Option | Why |
| --- | --- |
| Output ELF32 | Reusing the ELF32 path is feasible, but OMF-386 comes from Windows/DOS toolchains, and PE32 matches the source semantics, DLL imports and the existing PE32 contract; ELF would also need new `-l` shared-library search rules |
| Output Mach-O 32 | Modern macOS does not run i386, so only structural verification is possible, the lowest payoff |
| Treat every `-l` as a static library and add `--dll` for imports | Consistent with 16-bit but leaves 32-bit OMF unable to call system APIs; a new option widens the CLI contract, while suffix recognition is already unambiguous |
| Sniff `.lib` versus DLL by file content | Archives and PE both have clear magics, but the user-supplied name may not exist in the search path; the suffix rule is predictable and matches the existing `resolve_*` |
| Allow mixed 16/32-bit sections and zero-extend | Would silently place 16-bit code in PE32, which must fail at run time; rejecting with `LK025` is safer |
| Support the flat mapping of `LOC=1/2` | 16-bit offsets and segment bases have no equivalent in PE32, and forcing truncation would silently break; registered as unsupported |
| Also implement LE/LX/PharLap output | Needs a separate executable format and loader contract, beyond this batch |

## 4. Consequences and review

- **Positive**: `tatum -f omf`'s OMF-386 output has a consumer in this repository;
  32-bit OMF gains a full `tatum` → `tatum-link` → PE32 chain;
  the 16-bit path and the existing goldens are unchanged; the `-l` suffix rule reuses the existing parsers.
- **Negative**: no `LOC=1/2`, explicit frames, groups affecting layout, 4 GByte
  segments or DOS-extender output; mixing 32-bit OMF static-library members with DLLs relies on suffixes, so
  a misspelled library name yields `LK029` rather than `LK006`. PE32 still has no `.reloc`
  or ASLR.
- **Review triggers**: needing 32-bit OMF with `LOC=1/2`, explicit frames, groups affecting
  layout, 4 GByte segments, 48-bit pointers, LE/LX/PharLap output, or 32-bit OMF
  archive-library production.
