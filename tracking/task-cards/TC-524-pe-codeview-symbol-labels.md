---
card_id: TC-524
title: "Add PE CodeView S_LABEL32 labels to tatum --disasm --disasm-symbols"
level: L2
status: Done
owner: funnyddq
created: 2027-01-02
related_adr: [ADR-0309]
related_task: [ADR-0308 §7 CodeView review trigger]
related_inv: [INV-01, INV-05, INV-07, INV-08]
---

# TC-524 Add PE CodeView `S_LABEL32` Labels to `tatum --disasm --disasm-symbols`

## Goal
`tatum --disasm --disasm-symbols` on a PE32/PE32+ image carrying a `.debug$S` section (such
as a `tatum-link -g` executable or DLL with no COFF symbol table and no exports) reads the
CodeView 8 SYMBOLS subsection and emits the usual `ADDR  NAME:` label rows for `S_LABEL32`
records whose VA resolves into an executable code section. Existing label sources (COFF
symbol table, PE export directory) are merged and deduplicated as before; default
`--disasm` output, all other container paths and the `--disasm-symbols` label format stay
byte-identical.

## Basis
- Specification clause: `docs/charter.md` §2 (toolchain presentation), INV-01/INV-05/INV-07/
  INV-08
- ADR: [ADR-0309](../../docs/adr/0309-pe-codeview-symbol-labels.md) (`Accepted`, v0.2)
- Predecessors: `ADR-0305` (`--disasm-symbols`), `ADR-0308` (§3/§7 defer CodeView
  `.debug$S` `S_LABEL32` labels), `ADR-0101`/`ADR-0102` (CodeView writer), `ADR-0282` D7
  (`tatum-link -g` keeps `.debug$S`), `TC-520`, `TC-523`
- Technical selection sync: `docs/technology-selection.md` §7.8

## Change Level and Rationale
L2: widens `--disasm-symbols` output for PE images that previously had no labels. Requires
an `Accepted` ADR (ADR-0309). No new option, no diagnostic change, no default-path or Golden
change.

## Design Proposal (mandatory before coding)
1. **Change points and files**:
   - `src/disasm_symbols.c`: add `collect_pe_codeview(buf, n, coff_off, c, out)` — walk the
     PE section table for `.debug$S`, read raw data clamped to `min(VirtualSize,
     SizeOfRawData)` when `VirtualSize` is non-zero, require signature `4`, walk 4-byte
     aligned subsections `{kind:u32, size:u32, payload}`, decode only `0xf1` (SYMBOLS)
     records `{len:u16, kind:u16, payload}` (total = `len + 2`) and only `S_LABEL32`
     (`0x1105`: `flags:u32`, `offset:u32` SECREL, `segment:u16` 1-based SECTION, name at
     record offset 14), compute `image_base + section[segment-1].VirtualAddress + offset`
     using the same optional-header magic/image-base rules as `collect_pe_exports()`,
     validate the name with `name_ok`, keep only VA passing `va_in_code`, push with
     `push_symbol`. Call it from the `DISASM_CONTAINER_PE` branch after `collect_coff()` and
     `collect_pe_exports()`; malformed data returns silently with no CodeView labels.
   - Factor a small `pe_image_base(buf, coff_off, &base)` helper if it avoids duplicating
     the magic/offset rules between the two collectors (internal only).
   - `tests/disasm/symbol_labels.py`: add `check_pe_codeview_labels(exe, link_exe, tmp)` —
     `tatum -f win64 -g` object + `tatum-link -g -e _start` image: assert COFF
     `PointerToSymbolTable`/`NumberOfSymbols` and export directory RVA are zero (only `.debug$S`
     can be the label source), labels `_start`/`helper` at matching instruction addresses,
     `gval` absent, `strip_labels` identical to `--disasm`, `tatum-link` without `-g`
     stays label-free, and corrupted `.debug$S` (bad signature; truncated record) yields no
     labels, exit 0, unchanged instruction rows.
   - `tests/test-cases.cmake`: update `disasm_symbols_e2e` `PURPOSE`/`CONDITIONS`/`RESULTS`;
     regenerate `docs/test-cases.md`.
   - Docs: `docs/design-disassembler.md` (§1/§9 rows), `docs/operations.md`
     (`--disasm-symbols` bullet), `docs/high-level-design.md` if wording touched,
     `docs/technology-selection.md` (new §7.8 with background/alternatives/examples/close-out
     backfill), `docs/adr/README.md` (ADR-0309 row), plus `docs/zh-Hans/` mirrored version
     alignment.
   - `docs/adr/0309-pe-codeview-symbol-labels.md`: promote to `Accepted` and backfill results
     at close-out.
2. **Approach**: keep the decoder inside `src/disasm_symbols.c` (self-contained C11, no
   dependency on `src/codeview.c`); reuse `fits()`, `rd16/rd32/rd64()`, `name_ok()`,
   `push_symbol()`, `va_in_code()` and the existing global sort/dedup in
   `disasm_symbols_collect()`. CodeView labels are appended last so merging with COFF/export
   sources is automatic.
3. **Compatibility and impact**: only adds label rows for PE images with a valid `.debug$S`
   when `--disasm-symbols` is passed; default `--disasm`, Mach-O/ELF/COFF-object paths and
   every Golden stay byte-identical. No new CTest name (count unchanged); `docs/test-cases.md`
   regenerated; `docs/diagnostics.md` expected unchanged.
4. **Rejected alternatives** (see ADR-0309 §3): continue deferring; linker fabricating a COFF
   symbol table (breaks `ADR-0282` D7 bytes); decoding COFF object `.debug$S` (symbol table
   already supplies labels); `S_GDATA32`/`S_LDATA32` labels (filtered by `va_in_code`); reusing
   `src/codeview.c` writer helpers; shelling out to `llvm-pdbutil`/`dumpbin`/`objdump`;
   new `DS` diagnostics; PDB/`.debug$T` types.
5. **Verification**: `disasm_symbols_e2e` — `-g` PE executable shows `_start`/`helper` label
   rows at the VA derived from `image_base + section RVA + SECREL`, instruction follows each
   label, label rows stripped -> identical to `--disasm`; non-`-g` control image has no
   labels; corrupt `.debug$S` (signature `0`, and truncated record length) stays fail-soft.
   Expected VAs are cross-checked against the disassembly address column and the section RVA
   from the image headers; existing Mach-O/ELF/COFF and PE export checks untouched.

## Whitelisted Files
- `src/disasm_symbols.c`
- `tests/disasm/symbol_labels.py`, `tests/test-cases.cmake`, `docs/test-cases.md` (generated)
- `docs/adr/0309-pe-codeview-symbol-labels.md`, `docs/adr/README.md`
- `docs/design-disassembler.md`, `docs/operations.md`, `docs/high-level-design.md`,
  `docs/technology-selection.md` (+ `docs/zh-Hans/` mirrors of edited docs)
- `docs/diagnostics.md` (only if the generator check reports drift)
- `tracking/bug-log.md` (BUG-091 found during the multi-object probe)
- `.ai/handoff-practices.md`, `.ai/sessions/SESSION-20270102-03.md`,
  `tracking/task-cards/TC-524-pe-codeview-symbol-labels.md`

## Explicitly Forbidden
- No hand edits to generated artifacts (`docs/test-cases.md`, `docs/diagnostics.md`; update
  `tests/test-cases.cmake` texts and regenerate).
- No changes to the linker, assembler, `src/codeview.c`, Mach-O/ELF symbol readers, default
  `--disasm` output, label format, CLI options, or existing diagnostic codes/messages.
- Common prohibitions of `AGENTS.md` §8.

## Test Plan
- Tests modified: `tests/disasm/symbol_labels.py` (new `check_pe_codeview_labels()` called
  when `--tatum-link` is available).
- Red-phase command and expected failure:
  `python tools/build.py -c debug --test -R "^disasm_symbols_e2e$"` → `-g` PE image case
  fails with `missing expected labels` (no CodeView labels today).
- Failure paths: `.debug$S` with bad signature or truncated record -> no labels, exit 0,
  unchanged instruction rows; non-`-g` image -> no labels; COFF/export paths unchanged.

## Acceptance
- [x] ADR-0309 promoted to `Accepted` (v0.2, close-out backfill v0.3) and §7.8 written into
      `docs/technology-selection.md` in the same batch.
- [x] Red phase: `disasm_symbols_e2e` failed `AssertionError: missing expected labels in win64 -g executable: []`.
- [x] Green phase: `disasm_symbols_e2e`, `container_formats_e2e`, `golden_disasm_*`,
      `unit_disasm`, `test_lang_disasm` pass; actual VAs `_start 0x140001000` / `helper
      0x14000100b` recorded in ADR-0309 §6.
- [x] Full verification per `AGENTS.md` §2.2: `python tools/format.py` on
      `src/disasm_symbols.c`, `python tools/gen_test_docs.py --check` (349 cases),
      `python tools/verify.py --force` with NASM 3.02 first on `PATH` (9/9 gates OK, Debug
      CTest 348: 343 passed, 5 expected SKIPs, 0 failed) and Release
      `python tools/build.py -c release --test` 348 (343 passed, 5 expected SKIPs);
      `python3 tests/gen_diag_codes.py --check` unchanged (625 codes / 1900 call sites).
- [x] Controlled documents bumped once; `docs/test-cases.md` regenerated; no new compiler
      warnings. Changes uncommitted pending owner authorization.

## Documents to Sync
- [x] `docs/adr/README.md` (ADR-0309 row, v1.293)
- [x] `docs/technology-selection.md` §7.8 (v0.20; + zh-Hans version alignment)
- [x] `docs/design-disassembler.md` §1/§9 (v0.35; + zh-Hans)
- [x] `docs/operations.md` (`--disasm-symbols` bullet + `-g` example, v0.77; + zh-Hans)
- [x] `docs/high-level-design.md` (`cli_run` summary, v0.87; + zh-Hans)
- [x] `docs/test-cases.md` (regenerated, 349 cases)
- [x] `docs/diagnostics.md` (unchanged; `python3 tests/gen_diag_codes.py --check` OK)

## Actual Changes / Deviations (fill in when done)
- `src/disasm_symbols.c`: header comment updated; factored `pe_opt_image_base()` (optional-header
  magic `0x10b`/`0x20b` + image base) shared by `collect_pe_exports()` and the new
  `collect_pe_codeview()`; added `collect_cv_symbols()` (record `len + 2` total size,
  `S_LABEL32 0x1105` only: `flags:u32`, SECREL `offset:u32`, 1-based `segment:u16`, name at
  record offset 14, `name_ok`, `va_in_code`, `push_symbol`) and `collect_pe_codeview()`
  (section table scan for `.debug$S`, raw data clamped to `min(VirtualSize, SizeOfRawData)`,
  signature `4`, 4-byte aligned subsections, only `0xf1` SYMBOLS); called from the
  `DISASM_CONTAINER_PE` branch after `collect_coff()` and `collect_pe_exports()`.
- `tests/disasm/symbol_labels.py`: added `pe_section()`, `codeview_symbols_offset()` and
  `check_pe_codeview_labels()` (`tatum -f win64 -g` + `tatum-link -g` image with zero COFF
  symbol pointer/count and zero export RVA; labels `_start`/`helper`; `gval` absent; link
  without `-g` label-free; bad signature and truncated record lengths fail-soft); docstring
  updated. `tests/test-cases.cmake` `disasm_symbols_e2e` PURPOSE/CONDITIONS/RESULTS updated;
  `docs/test-cases.md` regenerated (349 cases).
- `tracking/bug-log.md`: added `BUG-091` (`Open`) — linking multiple `-g` COFF objects
  concatenates their `.debug$S`/`.debug$T` bytes verbatim (`link_coff.c`
  `link_section_find_or_add`), producing a non-conforming CodeView stream where only the
  first object's labels are decodable; found by a multi-object probe during this task,
  out of scope of `TC-524`. Whitelist extended accordingly.
- **Deviations from initial proposal**: (1) `pe_opt_image_base()` factored and reused by
  `collect_pe_exports()` (the card allowed this optional internal refactor); (2) `BUG-091`
  registered in `tracking/bug-log.md` and added to the whitelist; (3) no other deviations.
