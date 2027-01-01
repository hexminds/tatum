---
title: "PE export-directory symbol labels in tatum --disasm --disasm-symbols (L2)"
adr_id: ADR-0308
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
category: decision
source_of_truth: true
---

# ADR-0308 PE Export-Directory Symbol Labels in `tatum --disasm` (L2)

- **Status**: Accepted (2027-01-02; design approved by owner, implemented by `TC-523`)
- **Date**: 2027-01-02
- **Scope**: `src/disasm_symbols.c`, `tests/disasm/symbol_labels.py`, `tests/test-cases.cmake`, `docs/test-cases.md` (generated), `docs/design-disassembler.md`, `docs/operations.md`, `docs/high-level-design.md`, `docs/technology-selection.md`, `docs/adr/README.md` (+ `docs/zh-Hans/` mirrors)
- **Related**: `ADR-0305` (D2 defers PE export-directory symbolication; §6 review trigger), `ADR-0280` (PE DLL `.edata` export-directory writer `-shared`/`--export`/`--def`), `ADR-0304` (PE container probe), `TC-520`
- **Technical selection sync**: [`docs/technology-selection.md`](../technology-selection.md) §7.7

## 1. Background and problem

1. `ADR-0305` / `TC-520` added opt-in `--disasm-symbols` label rows reading Mach-O `LC_SYMTAB`,
   ELF `SHT_SYMTAB`/`SHT_DYNSYM`, and the PE/COFF 18-byte symbol table. Its D2 explicitly put
   **PE export-directory symbolication out of scope** and §6 registers it as the first review
   trigger of that ADR.
2. `tatum-link -shared --export <name>` (`ADR-0280`) emits PE32+/PE32 DLLs whose only symbol
   source is the `.edata` export directory: `PointerToSymbolTable` / `NumberOfSymbols` in the
   COFF header are zero. Verified 2027-01-02 on `tatum -f win64` + `tatum-link -shared --export
   addone`: the DLL carries an `IMAGE_EXPORT_DIRECTORY` at RVA `0x3000` (entry `helper` at RVA
   `0x1006`), yet `tatum --disasm --disasm-symbols --color=never addone.dll` prints no label
   rows at all.
3. External release DLLs (MinGW/`link.exe` output stripped of COFF symbols) have the same gap:
   the export directory is the only name source the image still carries, and `dumpbin
   /exports` / `objdump -p` both read it.
4. The PE container probe (`src/disasm_container.c` `probe_pe`) already computes the image
   base and code sections; `disasm_symbols.c` already computes `image_base` for PE images in
   `collect_coff`. Only the export-directory reader is missing.

## 2. Decision

### D1. Source and selection rules

- Applies to **PE32 / PE32+ images only** (`DISASM_CONTAINER_PE`); COFF objects, Mach-O and
  ELF containers are unchanged. The data-directory offset follows the optional-header magic
  (`0x10b`: 96, `0x20b`: 112; `NumberOfRvaAndSizes` at 92 / 108) and both image-base widths
  are handled as in `collect_coff`.
- Read `IMAGE_DIRECTORY_ENTRY_EXPORT` (data directory 0): `VirtualAddress` + `Size`. When both
  are zero there are no exports.
- **Named exports only**: iterate `NumberOfNames` entries of `AddressOfNames`; each name index
  `k` maps through `AddressOfNameOrdinals[k]` (an unbiased index into the export address
  table, not an ordinal biased by `Base`) to `AddressOfFunctions[index]`. An entry yields
  `(image_base + function_rva, name)`. Ordinal-only exports have no printable name and are
  skipped; `Base` is not used.
- Keep only entries whose `image_base + function_rva` falls inside an executable code section
  (`va_in_code`, same rule as `ADR-0305`). Forwarders (`function_rva` inside
  `[export_rva, export_rva + export_size)`) are additionally skipped explicitly; data exports
  fall out of `va_in_code`. Aliased names sharing one function RVA each produce a label row.

### D2. Union with the COFF symbol table

- `collect_coff()` keeps running first when `PointerToSymbolTable`/`NumberOfSymbols` are
  non-zero (relocatable objects and unstripped images keep their COFF labels); named exports
  are appended after it. The existing global sort and `(va, name)` dedup in
  `disasm_symbols_collect()` merges both sources, so an unstripped DLL that carries both does
  not print duplicates.
- Same name filter as `ADR-0305` (`name_ok`: non-empty, ≤ 255 bytes, printable ASCII
  0x21–0x7E, NUL-terminated inside the file) and the same `DISASM_SYM_MAX_COUNT` cap.

### D3. Bounds checking and fail-soft behaviour

- Every RVA is translated through the section table (`VirtualAddress`, `VirtualSize`,
  `SizeOfRawData`, `PointerToRawData`): the containing section must satisfy
  `rva - VirtualAddress < max(VirtualSize, SizeOfRawData)` and the delta must stay inside
  `SizeOfRawData`; the resulting file offset plus the requested length must pass `fits(n, …)`.
- A missing/zero data directory, out-of-range export directory, truncated name/ordinal/function
  table, invalid string RVA or malformed section table adds **no** export labels and returns
  silently, consistent with `ADR-0305` D4 (no new diagnostic code, no abort, code sections
  still disassemble). `NumberOfNames` work is bounded by requiring the whole name table
  (`NumberOfNames * 4`) and ordinal table (`NumberOfNames * 2`) to fit in the file.

### D4. Output contract

- No new CLI option, no new diagnostics, no new `DS` codes: labels keep the `ADR-0305` format
  (`ADDR  NAME:` plain text, sorted by `(va, name)`, deduplicated, immediately before the
  instruction at that address). Default `--disasm` output (without `--disasm-symbols`) stays
  byte-for-byte identical; flat mode still emits no labels; instruction operands stay numeric.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Read CodeView `.debug$S` `S_LABEL32` records from `tatum-link -g` PE output | A second symbol model (debug-build-only, line/label metadata) with its own scope; export names are what release DLLs carry. Deferred to a review trigger. |
| Reuse the linker's export parser (`src/link/link_import.c` / `link_export.c`) | Linker modules carry layout/import state and depend on the linker layer; `ADR-0305` D2 keeps the disassembler symbol reader self-contained C11. Duplicating ~100 bounded lines is cheaper than a layering dependency. |
| Also label ordinal-only exports under synthetic names (`ord_5`) | Synthetic names do not exist in the image and diverge from `dumpbin /exports` / `objdump -p`; label rows must only show names the binary actually carries. |
| Shell out to `objdump -p` / `dumpbin /exports` | Breaks INV-05 / INV-08; host-specific tools, unavailable everywhere. |
| Read the PE import table as a label source | Imports are undefined references, not definitions; labelling them would mislead address comparisons. |
| Warn via a new `DS` code when the export directory is malformed | Export metadata is optional; warning would turn malformed inputs into failures and force a `docs/diagnostics.md` regeneration for a presentation-only source. |

## 4. Complete examples (positive and negative)

**Positive — a DLL built by `tatum-link` shows its named exports:**

```sh
tatum -f win64 -o lib.obj lib.asm
tatum-link -shared --export addone -o lib.dll lib.obj
tatum --disasm --disasm-symbols --color=never lib.dll
```

```text
0000000140001000  addone:
0000000140001000  8D 41 01                lea eax, dword [rcx+0x1]
0000000140001003  C3                      ret
```

**Negative — forbidden behaviour and inputs that must stay label-free:**

```text
tatum --disasm --disasm-symbols --color=never exe-without-exports.dll   # no .edata names -> no labels
tatum --disasm --disasm-symbols --color=never lib.obj                   # COFF object: symbol table only
```

```text
"PE export-directory symbolication needs a COFF symbol table"   # WRONG: exports are the source
"ordinal-only exports are labelled ord_2"                        # WRONG: synthetic names rejected
"a forwarder RVA is emitted as a code label"                     # WRONG: filtered by va_in_code
```

```c
/* Forbidden: dereferencing the export directory without RVA translation/bounds checks */
uint32_t fn = rd32(buf + function_rva);  /* WRONG: RVA is not a file offset */
```

## 5. Compatibility and impact

- **Output compatibility**: only adds label rows when `--disasm-symbols` is given and the
  input is a PE image with named exports; default `--disasm`, all Mach-O/ELF/COFF paths and
  every existing Golden stay byte-identical. `tatum-link` executables without exports, COFF
  objects and ELF/Mach-O containers keep their current output.
- **CLI/diagnostics**: unchanged (no new options, codes or call sites); `docs/diagnostics.md`
  expected unchanged.
- **Tests**: `tests/disasm/symbol_labels.py` gains a win64 DLL case built with `--tatum-link`
  (`-shared --export`), an aliased-export case, and a corrupt-export-directory fail-soft case;
  `tests/test-cases.cmake` `PURPOSE`/`RESULTS` texts for `disasm_symbols_e2e` are updated and
  `docs/test-cases.md` is regenerated (no new CTest name; CTest count stays at the current
  total).
- **Cross-platform**: structural assertions run on every host; nothing here depends on a
  Windows runtime or external tools.

## 6. Consequences

**Positive**

- `tatum --disasm --disasm-symbols` labels PE DLLs that only carry an export directory,
  including DLLs produced by `tatum-link -shared --export`, closing the first review trigger
  of `ADR-0305` §6.
- Self-contained in `src/disasm_symbols.c`; no new options, diagnostics, or default-path
  changes; Linux/macOS hosts can verify everything structurally.

**Negative**

- Re-parses a small portion of the PE headers already read by `disasm_container.c` (image base
  and section table), because the symbol module keeps its own bounds-checked reader.
- Ordinal-only, forwarder and data exports remain unlabelled; CodeView labels from
  `tatum-link -g` PE images stay out of scope.

**Verification**

- `disasm_symbols_e2e` (`tests/disasm/symbol_labels.py`): `tatum -f win64` object linked with
  `tatum-link -shared --export addone` → label row at `addone`'s VA with the instruction
  following it; aliased exports print both names sorted by name; labels removed → output
  byte-identical to `--disasm`; corrupt export directory (`VirtualAddress` beyond EOF) yields
  no labels, exit 0, unchanged instruction rows; existing Mach-O/ELF/COFF and linked-exe
  assertions unchanged.
- Full `python tools/verify.py --force` (9/9 gates, Debug + Release CTest),
  `python tools/format.py --check`, `python tools/gen_test_docs.py --check`,
  `python tools/doc_version.py --check`.
- **Actual results (`TC-523`, 2027-01-02)**: red phase `disasm_symbols_e2e` failed
  `AssertionError: missing expected labels in win64 DLL exports: []`; green phase
  `disasm_symbols_e2e`, `container_formats_e2e`, `golden_disasm_*` (7 cases), `unit_disasm` and
  `test_lang_disasm` pass. On the PE32+ fixture (`tatum-link -shared --export _start --export
  helper --export gval`) the DLL has export directory RVA `0x3000` size `0x5f` at image base
  `0x140000000`; `--disasm-symbols` prints `_start` at `0x140001000` and `helper` at
  `0x140001006` while data export `gval` (RVA `0x2000`) is filtered. The PE32 (win32) DLL
  prints `addone` at `0x401000`; the `.def` alias case prints `helper` then `helper_alias` at
  one address; corrupting the export directory RVA to `0xFFFFFFFF` yields exit 0, no labels
  and unchanged instruction rows. `python tools/verify.py --force`: 9/9 gates OK; Debug CTest
  348 (343 passed, 5 expected SKIPs, 0 failed); Release `build.py -c release --test` 348 (343
  passed, 5 expected SKIPs). `docs/test-cases.md` regenerated (349 cases); `docs/diagnostics.md`
  unchanged (625 codes / 1900 call sites).

## 7. Review triggers

- Revisit for CodeView `.debug$S` labels from `tatum-link -g` PE images, PE import-table
  annotation (`__imp_`), or demangling of decorated exports.
- Revisit if `--disasm` gains a structured output mode (JSON/CSV) where label rows need a
  distinct schema.

## 8. Basis

- `ADR-0305` D2/D4/§6; `ADR-0280` (PE `.edata` writer); `ADR-0304` (PE container probe).
- Code: `src/disasm_symbols.c:255-341` (`collect_coff`), `src/disasm_symbols.c:345-394`
  (`disasm_symbols_collect`), `src/disasm_container.c:237-268` (`probe_pe`),
  `src/link/link_export.c` (export-directory writer shape).
- `tests/disasm/symbol_labels.py:197-227` (linked-image cases).
- Owner selection 2027-01-02: continuation after `TC-522` chose "PE export-directory labels".
