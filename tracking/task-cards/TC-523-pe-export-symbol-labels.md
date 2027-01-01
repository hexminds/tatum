---
card_id: TC-523
title: "Add PE export-directory labels to tatum --disasm --disasm-symbols"
level: L2
status: Done
owner: funnyddq
created: 2027-01-02
related_adr: [ADR-0308]
related_task: [ADR-0305 §6 PE export-directory review trigger]
related_inv: [INV-01, INV-05, INV-07, INV-08]
---

# TC-523 Add PE Export-Directory Labels to `tatum --disasm --disasm-symbols`

## Goal
`tatum --disasm --disasm-symbols` on a PE32/PE32+ image such as a DLL built by
`tatum-link -shared --export <name>` reads the optional-header export directory
(`IMAGE_DIRECTORY_ENTRY_EXPORT`, `.edata`) and emits the usual `ADDR  NAME:` label rows for
named exports whose RVA resolves into an executable code section. When the image also has a
COFF symbol table both sources are merged and deduplicated; default `--disasm` output, all
other container paths and the `--disasm-symbols` label format stay byte-identical.

## Basis
- Specification clause: `docs/charter.md` §2 (toolchain presentation), INV-01/INV-05/INV-07/
  INV-08
- ADR: [ADR-0308](../../docs/adr/0308-pe-export-symbol-labels.md) (`Accepted`, v0.2)
- Predecessors: `ADR-0305` (D2 defers PE export-directory symbolication, §6 review trigger),
  `ADR-0280` (PE DLL `.edata` export-directory writer), `ADR-0304` (PE container probe),
  `TC-520`
- Technical selection sync: `docs/technology-selection.md` §7.7

## Change Level and Rationale
L2: widens `--disasm-symbols` output for PE images (CLI-visible behaviour on inputs that
previously had no labels). Requires an `Accepted` ADR (ADR-0308). No new option, no diagnostic
change, no default-path or Golden change.

## Design Proposal (mandatory before coding)
1. **Change points and files**:
   - `src/disasm_symbols.c`: add `collect_pe_exports(buf, n, coff_off, c, out)` — parse the
     PE data directory 0 (`VirtualAddress`/`Size`) using the optional-header magic (PE32
     directory offset 96, `NumberOfRvaAndSizes` at 92; PE32+ 112 / 108), translate RVAs via
     the section table into file offsets, walk `NumberOfNames` entries (`AddressOfNames` →
     `AddressOfNameOrdinals` index → `AddressOfFunctions`), keep named exports whose
     `image_base + function_rva` passes `va_in_code` (and is not a forwarder inside
     `[export_rva, export_rva + export_size)`), validate names with `name_ok`, push with
     `push_symbol`. Call it from the `DISASM_CONTAINER_PE` branch of
     `disasm_symbols_collect()` after `collect_coff()`; a malformed export table returns
     without labels (fail-soft).
   - `tests/disasm/symbol_labels.py`: add a PE DLL case using `--tatum-link` (`tatum -f win64`
     object + `tatum-link -shared --export ...`), an aliased-export case, and a corrupt
     export-directory case (RVA beyond EOF → no labels, exit 0, instruction rows unchanged).
   - `tests/test-cases.cmake`: update `disasm_symbols_e2e` `PURPOSE`/`RESULTS`; regenerate
     `docs/test-cases.md`.
   - Docs: `docs/design-disassembler.md` (§1/§9 rows), `docs/operations.md` (`--disasm-symbols`
     bullet), `docs/high-level-design.md` (`cli_run` summary), `docs/technology-selection.md`
     (§7.4 cross-reference note + new §7.7), `docs/adr/README.md` (ADR-0308 row), plus
     `docs/zh-Hans/` mirrored version bumps.
   - `docs/adr/0308-pe-export-symbol-labels.md`: promote to `Accepted` and backfill results at
     close-out.
2. **Approach**: keep the reader inside `src/disasm_symbols.c` (self-contained C11, no linker
   dependency); reuse `fits()`, `rd16/rd32/rd64()`, `name_ok()`, `push_symbol()`, `va_in_code()`
   and the existing global sort/dedup in `disasm_symbols_collect()`. Exports are appended after
   COFF symbol-table entries, so merging is automatic. Ordinal-only exports and forwarders are
   skipped; `Base` is not used because `AddressOfNameOrdinals` entries index
   `AddressOfFunctions` directly.
3. **Compatibility and impact**: only adds label rows for PE images with named exports when
   `--disasm-symbols` is passed; default `--disasm`, Mach-O/ELF/COFF-object paths and every
   Golden stay byte-identical. No new CTest name (count unchanged); `docs/test-cases.md`
   regenerated; `docs/diagnostics.md` expected unchanged.
4. **Rejected alternatives** (see ADR-0308 §3): CodeView `.debug$S` labels from `tatum-link -g`
   (separate symbol model, deferred); reusing the linker's export parser (layering dependency);
   synthetic names for ordinal-only exports; shelling out to `objdump`/`dumpbin` (INV-05/08);
   PE import-table labels; new `DS` diagnostics for malformed export directories.
5. **Verification**: `disasm_symbols_e2e` — DLL built by `tatum-link -shared --export addone`
   shows the `addone` label row at the exported function VA followed by its instruction; two
   exports alias-free and aliased ordering; labels stripped → identical to `--disasm`; corrupt
   export RVA → no labels, no crash, unchanged rows; existing Mach-O/ELF/COFF and linked-exe
   checks untouched. Expected VAs are derived from the DLL's export directory
   (`image_base + AddressOfFunctions[AddressOfNameOrdinals[k]]`) and cross-checked against the
   disassembly address column.

## Whitelisted Files
- `src/disasm_symbols.c`
- `tests/disasm/symbol_labels.py`, `tests/test-cases.cmake`, `docs/test-cases.md` (generated)
- `docs/adr/0308-pe-export-symbol-labels.md`, `docs/adr/README.md`
- `docs/design-disassembler.md`, `docs/operations.md`, `docs/high-level-design.md`,
  `docs/technology-selection.md` (+ `docs/zh-Hans/` mirrors of edited docs)
- `docs/diagnostics.md` (only if the generator check reports drift)
- `.ai/handoff-practices.md`, `.ai/sessions/SESSION-20270102-02.md`,
  `tracking/task-cards/TC-523-pe-export-symbol-labels.md`

## Explicitly Forbidden
- No hand edits to generated artifacts (`docs/test-cases.md`, `docs/diagnostics.md`; update
  the source descriptions in `tests/test-cases.cmake` and regenerate).
- No changes to Mach-O/ELF symbol readers, default `--disasm` output, label format, CLI
  options, or existing diagnostic codes/messages.
- Common prohibitions of `AGENTS.md` §8.

## Test Plan
- Tests modified: `tests/disasm/symbol_labels.py` (new PE DLL export cases + corrupt export
  directory case).
- Red-phase command and expected failure:
  `python tools/build.py -c debug --test -R "^disasm_symbols_e2e$"` → DLL case fails with
  `win64 DLL has no labels` (no `addone` label row today).
- Failure paths: export directory RVA past EOF → silent no-label result; COFF object and
  export-less PE executable unchanged; default `--disasm` untouched.

## Acceptance
- [x] ADR-0308 promoted to `Accepted` (v0.2, close-out backfill v0.3) and synced to
      `docs/technology-selection.md` §7.7 in the same batch.
- [x] Red phase: `disasm_symbols_e2e` failed `AssertionError: missing expected labels in
      win64 DLL exports: []`.
- [x] Green phase: `disasm_symbols_e2e`, `container_formats_e2e`, `golden_disasm_*` (7),
      `unit_disasm`, `test_lang_disasm` pass; PE32+ DLL exports `_start` `0x140001000` /
      `helper` `0x140001006` (data export `gval` filtered), PE32 DLL `addone` `0x401000`,
      `.def` alias `helper`/`helper_alias` at one address, corrupt export RVA yields no
      labels with exit 0 (recorded in ADR-0308 §6).
- [x] Full verification per `AGENTS.md` §2.2: `python tools/format.py` on `src/disasm_symbols.c`,
      `python tools/gen_test_docs.py --check` (349 cases), `python tools/verify.py --force`
      with NASM 3.02 first on `PATH` (9/9 gates OK, Debug CTest 348: 343 passed, 5 expected
      SKIPs, 0 failed) and Release `build.py -c release --test` 348 (343 passed, 5 expected
      SKIPs); `tests/gen_diag_codes.py --check` unchanged (625 codes / 1900 call sites).
- [x] Controlled documents bumped once; `docs/test-cases.md` regenerated; no new compiler
      warnings. Commit message pending owner authorization.

## Documents to Sync
- [x] `docs/adr/README.md` (ADR-0308 row, v1.292)
- [x] `docs/technology-selection.md` §7.4 note / §7.7 (v0.19; + zh-Hans version alignment)
- [x] `docs/design-disassembler.md` §1/§9 (v0.34; + zh-Hans row sync)
- [x] `docs/operations.md` (`--disasm-symbols` bullet + DLL example, v0.76; + zh-Hans sync)
- [x] `docs/high-level-design.md` (`cli_run` summary, v0.86; + zh-Hans sync)
- [x] `docs/test-cases.md` (regenerated, 349 cases)
- [x] `docs/diagnostics.md` (unchanged; `tests/gen_diag_codes.py --check` OK)

## Actual Changes / Deviations (fill in when done)
- `src/disasm_symbols.c`: header comment updated; added `pe_rva_to_off()` (section-table RVA
  translation with raw-size and file bounds checks) and `collect_pe_exports()` (PE32/PE32+
  data directory 0, named exports via `AddressOfNames` → `AddressOfNameOrdinals` →
  `AddressOfFunctions`, forwarders inside the export directory and non-code RVAs filtered by
  the explicit range check plus `va_in_code`, `name_ok` filter, `push_symbol` cap); called
  from the `DISASM_CONTAINER_PE` branch after `collect_coff()` so labels merge through the
  existing sort/dedup.
- `tests/disasm/symbol_labels.py`: `export_dir_offset()` helper; `check_pe_dll_exports()`
  covering PE32+ DLL (`--export _start/helper/gval`), `.def` alias DLL
  (`helper`/`helper_alias`), PE32 DLL (`--export addone`) and corrupt export-directory
  fail-soft; docstring updated. `tests/test-cases.cmake` `disasm_symbols_e2e` PURPOSE /
  CONDITIONS / RESULTS updated; `docs/test-cases.md` regenerated (349 cases).
- **Deviations from initial proposal**: (1) PE32 (win32) DLL case added beyond the initial
  plan so the `0x10b` optional-header offsets (92/96) are covered alongside PE32+ (108/112);
  (2) the alias label assertion allows a contiguous label run at one address before the
  instruction (mirrors how `--disasm-symbols` emits multiple names at one VA); (3) no other
  deviations.
