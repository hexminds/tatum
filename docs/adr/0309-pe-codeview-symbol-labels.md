---
title: "PE CodeView S_LABEL32 symbol labels in tatum --disasm --disasm-symbols (L2)"
adr_id: ADR-0309
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
category: decision
source_of_truth: true
---

# ADR-0309 PE CodeView `S_LABEL32` Symbol Labels in `tatum --disasm` (L2)

- **Status**: Accepted (2027-01-02; design approved by owner, implemented by `TC-524`)
- **Date**: 2027-01-02
- **Scope**: `src/disasm_symbols.c`, `tests/disasm/symbol_labels.py`, `tests/test-cases.cmake`, `docs/test-cases.md` (generated), `docs/design-disassembler.md`, `docs/operations.md`, `docs/high-level-design.md`, `docs/technology-selection.md`, `docs/adr/README.md` (+ `docs/zh-Hans/` mirrors)
- **Related**: `ADR-0305` (opt-in `--disasm-symbols`), `ADR-0308` (§3/§7 defer and register CodeView `.debug$S` `S_LABEL32` labels), `ADR-0101`/`ADR-0102` (CodeView 8 writer), `ADR-0282` D7 (`tatum-link -g` keeps `.debug$S`/`.debug$T`), `TC-520`, `TC-523`
- **Technical selection sync**: [`docs/technology-selection.md`](../technology-selection.md) §7.8

## 1. Background and problem

1. `ADR-0305` / `TC-520` added opt-in `--disasm-symbols` label rows reading Mach-O
   `LC_SYMTAB`, ELF `SHT_SYMTAB`/`SHT_DYNSYM`, and the PE/COFF 18-byte symbol table.
   `ADR-0308` / `TC-523` added the PE export directory (`.edata`) as an additional source for
   PE32/PE32+ images.
2. `ADR-0308` §3 rejected reading CodeView `.debug$S` `S_LABEL32` records in that slice and
   §7 registers it as a review trigger: the debug-build metadata is a different symbol model
   with its own scope.
3. `tatum -f win64 -g` emits `.debug$S` / `.debug$T` (`src/codeview.c`, `ADR-0101`/`ADR-0102`):
   the `.debug$S` section carries the 4-byte signature `4` followed by CodeView 8 subsections
   `{kind:u32, size:u32, payload}` (`0xf3` STRTAB, `0xf4` FILECHKMS, `0xf2` LINES, `0xf1`
   SYMBOLS); SYMBOLS holds records `{len:u16, kind:u16, payload}` (`len` excludes itself)
   including `S_LABEL32` (`0x1105`: `offset:u32` SECREL, `segment:u16` SECTION,
   `flags:u8`, NUL-terminated name at record offset 11 — the canonical NASM/LLVM field
   order; `BUG-092` fixed the writer's former flags-first `u32` order). `tatum-link -g`
   keeps `.debug$S`/`.debug$T` as read-only discardable
   sections (`ADR-0282` D7) and applies the SECREL/SECTION relocations.
4. Verified 2027-01-02 on `tatum -f win64 -g` + `tatum-link -g -e _start`: the PE32+ image
   `.text` is RVA `0x1000` (section 1) and `.debug$S` is RVA `0x2000` size `0xdc`; its SYMBOLS
   subsection contains `S_LABEL32` for `_start` (`offset 0`, `segment 1`) and `helper`
   (`offset 0xb`, `segment 1`). The image has `PointerToSymbolTable = 0`,
   `NumberOfSymbols = 0`, and no export directory. `tatum --disasm --disasm-symbols` prints
   no label rows.
5. A `tatum-link -g` PE image is therefore the only self-linked PE artifact that carries
   function names but currently shows none: COFF symbols are absent and no export is emitted.

## 2. Decision

### D1. Source selection and record decoding

- Applies to **PE32 / PE32+ images only** (`DISASM_CONTAINER_PE`); COFF relocatable
  objects, Mach-O and ELF containers are unchanged.
- Walk the PE section table and consider sections whose 8-byte name is exactly `.debug$S`.
  Read the section's raw data, clamped to `min(VirtualSize, SizeOfRawData)` when `VirtualSize`
  is non-zero, and require the 4-byte signature to be `4` (`CV_SIGNATURE`).
- Walk CodeView 8 subsections `{kind:u32, size:u32, payload[size]}` with the next subsection
  starting at `align4(pos + 8 + size)`. Only `0xf1` (SYMBOLS) is decoded.
- Walk records `{len:u16, kind:u16, payload}` with total size `len + 2`; only `S_LABEL32`
  (`0x1105`) is read. Its payload is `flags:u32`, `offset:u32` (SECREL, offset within the
  target section), `segment:u16` (SECTION, 1-based PE/COFF section number), then a
  NUL-terminated name at record offset 14.
- Require `1 <= segment <= nsec`; the label VA is
  `image_base + section[segment - 1].VirtualAddress + offset` where `image_base` follows the
  optional-header magic (`0x10b`: `opt+28` 32-bit; `0x20b`: `opt+24` 64-bit), the same rule
  as `ADR-0308`. The record name must be non-empty, printable ASCII (0x21–0x7E), ≤ 255 bytes,
  and NUL-terminated within the record (`name_ok`). Only labels whose VA passes `va_in_code`
  are kept, so data-section `S_LABEL32` records from other producers are ignored.

### D2. Union with existing label sources

- `collect_coff()` (when a COFF symbol table exists) runs first, then `collect_pe_exports()`
  (`ADR-0308`), then `collect_pe_codeview()`. The existing global sort and `(va, name)` dedup
  in `disasm_symbols_collect()` merges all sources; a `-g` image that also has exports or a
  COFF symbol table does not print duplicates. Same `DISASM_SYM_MAX_COUNT` cap.

### D3. Bounds checking and fail-soft behaviour

- Every section-table, subsection, record, and string access is bounds-checked against the
  `.debug$S` raw extent and the file size; `len` arithmetic is guarded against overflow and a
  zero-advance loop. A wrong signature, out-of-range subsection size, truncated record,
  invalid section number, or malformed name terminates the CodeView scan silently.
- Malformed `.debug$S` data adds **no** CodeView labels and never suppresses labels from the
  COFF symbol table or export directory; no new diagnostic code, non-zero exit, or behaviour
  change for code sections (consistent with `ADR-0305` D4 and `ADR-0308` D3).

### D4. Output contract

- No new CLI option, no new diagnostics, no new `DS` codes. Labels use the existing
  `ADDR  NAME:` format, sorted by `(va, name)`, deduplicated, emitted immediately before the
  instruction at that address. Default `--disasm` output (without `--disasm-symbols`) stays
  byte-for-byte identical; flat mode still emits no labels; instruction operands stay numeric.
- Read-only presentation: the linker, assembler, CodeView writer (`src/codeview.c`) and every
  generated artifact are unchanged.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Continue deferring CodeView labels (keep `ADR-0308` §7 open) | `tatum-link -g` PE images are the only self-linked PE artifact with function names that show no labels; `--disasm-symbols` already reads every other native name source. |
| Decode `.debug$S` in the linker and fabricate a COFF symbol table | The linker must not invent symbols in a stripped-by-default image; would change PE bytes/Goldens and contradict `ADR-0282` D7 (debug sections stay read-only). |
| Also decode COFF object `.debug$S` | COFF objects already carry the 18-byte symbol table, so the same labels would be duplicated work with no new output. |
| Decode `S_GDATA32`/`S_LDATA32` (data labels) | `va_in_code` filters non-code addresses anyway; no visible label rows. |
| Reuse `src/codeview.c` for decoding | Its helpers are a writer only; a decoder in `disasm_symbols.c` keeps the module self-contained C11 with no assembler dependency (`ADR-0305` D2). |
| Shell out to `llvm-pdbutil`/`dumpbin`/`objdump` | Breaks INV-05/INV-08; host-specific tools, unavailable everywhere. |
| Warn via a new `DS` code on malformed `.debug$S` | Debug metadata is optional; malformed inputs must stay fail-soft without `docs/diagnostics.md` churn. |
| Read `.debug$T` type records / PDB paths | Type records carry no code addresses; out of scope. |

## 4. Complete examples (positive and negative)

**Positive — a `-g` PE executable shows its CodeView labels:**

```sh
tatum -f win64 -g -o g.obj g.asm
tatum-link -g -e _start -o g.exe g.obj
tatum --disasm --disasm-symbols --color=never g.exe
```

```text
0000000140001000  _start:
0000000140001000  B8 01 00 00 00           mov eax, 0x1
0000000140001005  E8 01 00 00 00           call 0x14000100b
000000014000100a  C3                       ret
000000014000100b  helper:
000000014000100b  B8 02 00 00 00           mov eax, 0x2
0000000140001010  C3                       ret
```

**Negative — forbidden behaviour and inputs that must stay label-free:**

```text
tatum-link -e _start -o plain.exe plain.obj                 # no -g -> no .debug$S -> no labels
tatum --disasm --disasm-symbols --color=never g.exe         # labels only with --disasm-symbols
```

```text
"a -g PE image needs a COFF symbol table to show labels"     # WRONG: S_LABEL32 is the source
"S_LABEL32 offset is a file offset"                          # WRONG: SECREL is relative to the section
"segment is a 0-based section index"                         # WRONG: SECTION is 1-based
"malformed .debug$S adds a DS diagnostic"                    # WRONG: fail-soft, no new code
```

```c
/* Forbidden: dereferencing a record without bounds checks or trusting len */
const unsigned char *name = payload + len;  /* WRONG: len is attacker-controlled */
```

## 5. Compatibility and impact

- **Output compatibility**: only adds label rows when `--disasm-symbols` is given and the
  input is a PE image carrying a valid `.debug$S` `S_LABEL32` record; default `--disasm`,
  Mach-O/ELF/COFF paths, export-only DLLs and every existing Golden stay byte-identical.
  `tatum-link` images built without `-g` keep their current output (no labels).
- **CLI/diagnostics**: unchanged (no new options, codes, or call sites); `docs/diagnostics.md`
  expected unchanged.
- **Tests**: `tests/disasm/symbol_labels.py` gains a `-g` PE executable case built with
  `tatum -f win64 -g` + `tatum-link -g` (checks COFF symbol table and export directory are
  both absent, so only CodeView can supply the labels), a `-g`-off control (no labels), and a
  corrupt `.debug$S` fail-soft case (bad signature / truncated record -> no labels, exit 0,
  instruction rows unchanged). `tests/test-cases.cmake` `PURPOSE`/`RESULTS` for
  `disasm_symbols_e2e` are updated and `docs/test-cases.md` regenerated (no new CTest name;
  CTest count unchanged).
- **Cross-platform**: structural assertions run on every host; nothing depends on a Windows
  runtime or external tools.

## 6. Consequences

**Positive**

- `tatum --disasm --disasm-symbols` labels `tatum-link -g` PE executables and DLLs without
  exports or a COFF symbol table, closing the `ADR-0308` §7 CodeView review trigger.
- The module stays self-contained C11 in `src/disasm_symbols.c`; no new options or diagnostics;
  Linux/macOS hosts verify everything structurally.

**Negative**

- Re-parses a small portion of the PE headers (section table, optional-header magic) already
  read by `disasm_container.c` and `collect_pe_exports()`; a small shared helper may be
  factored inside the module.
- Only `S_LABEL32` in `.debug$S` is decoded; `S_GPROC32`, `S_GDATA32`/`S_LDATA32`, line
  numbers, PDB references, and `.debug$T` types remain out of scope.
- Linking two or more `-g` COFF objects originally concatenated their `.debug$S` bytes
  verbatim (`BUG-091`); the linker now merges each kept debug section into one conforming
  CodeView 8 stream before layout (`TC-525`, `Fixed`), so every object's `S_LABEL32` labels
  are decodable and single-object `-g` images stay byte-identical.
- `S_LABEL32` records written in the spec field order used by NASM 3.02 and LLVM were not
  decoded until `BUG-092` was fixed (`TC-526`): the writer now emits the canonical order
  (`offset`, `segment`, `flags(u8)`, name at record offset 11) and the decoder reads the
  same layout, so NASM-produced `.debug$S` streams yield label rows too.

**Verification**

- `disasm_symbols_e2e` (`tests/disasm/symbol_labels.py`): `tatum -f win64 -g` object linked
  with `tatum-link -g -e _start` -> labels `_start` and `helper` at their VAs with the
  instruction following each label run, data symbol `gval` absent, label rows stripped ->
  output byte-identical to `--disasm`; the image's COFF `PointerToSymbolTable`/
  `NumberOfSymbols` and export data directory RVA are zero; `tatum-link` without `-g` stays
  label-free; a corrupted `.debug$S` signature or truncated record yields no labels, exit 0,
  unchanged instruction rows; existing Mach-O/ELF/COFF and export-directory assertions
  unchanged.
- Full `python tools/verify.py --force` (9/9 gates, Debug + Release CTest),
  `python tools/format.py --check`, `python tools/gen_test_docs.py --check`,
  `python tools/doc_version.py --check`.
- **Actual results (`TC-524`, 2027-01-02)**: red phase `disasm_symbols_e2e` failed
  `AssertionError: missing expected labels in win64 -g executable: []`; green phase
  `disasm_symbols_e2e`, `container_formats_e2e`, `golden_disasm_*` (7 cases), `unit_disasm`
  and `test_lang_disasm` pass. On the `tatum -f win64 -g` + `tatum-link -g -e _start` fixture
  the PE32+ image has `.text` at RVA `0x1000` (section 1) and `.debug$S` at RVA `0x2000`
  size `0xdc` (raw size `0x200`), `PointerToSymbolTable = 0`, `NumberOfSymbols = 0` and no
  export directory; `--disasm-symbols` prints `_start` at `0x140001000` and `helper` at
  `0x14000100b`, while `gval` (data) stays absent and the link without `-g` stays label-free.
  Zeroing the `.debug$S` signature or truncating a record length yields exit 0, no label rows
  and instruction rows identical to `--disasm`. `python tools/verify.py --force` (NASM 3.02
  first on `PATH`): 9/9 gates OK; Debug CTest 348 (343 passed, 5 expected SKIPs, 0 failed);
  Release `python tools/build.py -c release --test` 348 (343 passed, 5 expected SKIPs);
  `python3 tests/gen_diag_codes.py --check` unchanged (625 codes / 1900 call sites);
  `docs/test-cases.md` regenerated (349 cases).
- **Actual results (`TC-526` / `BUG-092`, 2027-01-02)**: red phase
  `test_win64_label32_canonical_layout` failed against the old writer (name landed at
  payload offset 10, `b'' != b'_start'`); green phase the same test,
  `debug_passthrough_e2e`, `disasm_symbols_e2e`, `container_formats_e2e`,
  `golden_disasm_*`, `unit_disasm` and `test_lang_disasm` pass. Object probe: the
  `S_LABEL32` record is `10 00 05 11 | 00000000 | 0000 | 00 | "_start\0"` — SECREL @4 and
  SECTION @8 hold 0 in the object (SECREL/SECTION relocations fill them at link time),
  flags `u8` @10, name @11. NASM 3.02 `-g -f win64` object linked with `tatum-link -g -e
  _start` now prints `nhelper` at `0x14000100b` (previously no labels, fail-soft).

## 7. Review triggers

- Revisit for `S_GPROC32`/`S_GDATA32`/`S_LDATA32` labels, CodeView line-number annotation,
  PDB-path references, or `.debug$T` type display.
- Revisit for `.debug$S` in COFF relocatable objects if the COFF symbol table is ever stripped
  from them, for MSVC `link.exe` images that merge multiple `.debug$S`-like sections, or for
  a structured `--disasm` output mode.
- `BUG-091` multi-object `-g` CodeView merging is fixed by `TC-525` and `BUG-092` (the
  `S_LABEL32` field order) by `TC-526`; revisit the decoder if a future linker or writer
  change alters subsection order or record layouts.

## 8. Basis

- `ADR-0305` D2/D4; `ADR-0308` D1/D2/§3/§7; `ADR-0101`/`ADR-0102` (CodeView 8 `.debug$S`
  layout); `ADR-0282` D7 (`tatum-link -g` keeps `.debug$S`/`.debug$T`).
- Code: `src/codeview.c:14-23,143-150,261-301` (subsection and record layout),
  `src/disasm_symbols.c:382-464` (`collect_pe_exports` magic/image_base rules),
  `src/disasm_symbols.c:488-495` (PE dispatch), `src/link/link_coff.c:67-69,620-624` and
  `src/link/link_pe.c:62-65` (debug-section retention).
- `tests/disasm/symbol_labels.py:155-252` (PE export-directory cases).
- Owner selection 2027-01-02: continuation after `TC-523` chose "PE CodeView labels".
