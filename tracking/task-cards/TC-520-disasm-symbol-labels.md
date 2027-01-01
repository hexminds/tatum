---
card_id: TC-520
title: "Add opt-in --disasm-symbols label rows for Mach-O / ELF / PE(COFF) containers"
level: L2
status: Done
owner: funnyddq
created: 2027-01-02
confirmed: 2027-01-02
related_adr: [ADR-0305]
related_task: [P30 / ADR-0304 slice 2]
related_inv: [INV-01, INV-05, INV-06, INV-07, INV-08]
---

# TC-520 Add Opt-In `--disasm-symbols` Label Rows

## Goal
`tatum --disasm --disasm-symbols --color=never <Mach-O|ELF|PE(COFF)>` prints `ADDR  NAME:`
label rows immediately before the instruction at each symbol's virtual address in executable
code sections, while default `--disasm` output and the round-trip criterion remain byte-for-byte
unchanged.

## Basis
- Specification clause: `docs/charter.md` §2 (disassembler), `docs/requirements.md` FR-89,
  INV-01 (spec/implementation/test agreement), INV-05 (C11 stdlib + Python 3 stdlib only),
  INV-07 (CLI contract), INV-08 (cross-OS identical bytes)
- Design section: `docs/design-disassembler.md` §1 (round-trip criterion, no-symbolication non-goal),
  §9 (`--disasm` exits)
- ADR: [ADR-0305](../../docs/adr/0305-disasm-symbol-labels.md) (`Accepted`, v0.2)
- Predecessor: `TC-517` / `ADR-0304` §2.3 (symbol labels deferred to a separate ADR/card)
- Technical selection sync: `docs/technology-selection.md` §7.4 (to be added on ADR acceptance)

## Change Level and Rationale
L2: adds a public CLI option (`--disasm-symbols`) and an opt-in output presentation row.
Requires an `Accepted` ADR (ADR-0305). No existing Golden, diagnostic code, or flat-binary
behaviour changes.

## Design Proposal (mandatory before coding)
1. **Change points and files**:
   - `src/disasm_symbols.c` / `.h` (new): self-contained C11 symbol-table reader for Mach-O
     (`LC_SYMTAB` nlist/nlist_64), ELF (`SHT_SYMTAB` / `SHT_DYNSYM` + `sh_link` strtab), and
     PE/COFF (18-byte COFF records + adjacent string table). Returns sorted, deduplicated
     `(va, name)` entries pointing into the caller-owned file buffer.
   - `src/disasm_container.h` / `.c`: extend `DisasmContainer` with optional `DisasmSymbol`
     array parsed by `disasm_symbols.c` during `disasm_container_probe()`; freed in
     `disasm_container_free()`.
   - `src/disasm_cmd.h` / `.c`: add `show_symbols` parameter to `disasm_run_auto_limited()`;
     in `disasm_decode_chunks()`, emit `ADDR  NAME:` label rows in VA order before the
     instruction at that address. Flat path and `show_symbols == 0` take the exact existing
     code path.
   - `src/cli_internal.h`, `src/cli_args.c`, `src/cli_run.c`: add `bool disasm_symbols`, parse
     `--disasm-symbols`, enforce `CL006` when `--disasm` is absent, update `--help`, pass the
     flag to `disasm_run_auto_limited()`.
   - `src/CMakeLists.txt`: add `disasm_symbols.c` to the `tatum` target.
   - `docs/design-disassembler.md` §1/§9, `docs/operations.md`, `docs/technology-selection.md`
     §7.4, `docs/high-level-design.md` (new source file registration), + existing `zh-Hans`
     mirrors of edited docs: document the opt-in flag and its scope boundary.
   - `tests/disasm/symbol_labels.py` (new), `tests/test-cases.cmake`, regenerated
     `docs/test-cases.md`: `disasm_symbols_e2e` CTest case.
2. **Approach**: reuse the existing `DisasmContainer` probe result rather than adding a second
   file loader; symbols are resolved against the container's executable section VA ranges so
   data labels never appear. Label rows use the same lowercase hex address width as
   `lang_disasm_print_row()` (`addr_digits(ch->bits)`) plus two spaces and `NAME:`; they are
   plain (uncoloured) and never modify the instruction text column. Symbol name length is
   capped (256 bytes) and non-printable bytes are rejected; malformed/truncated symbol tables
   are skipped silently (no new `DS` code). No demangling, no operand substitution.
3. **Compatibility and impact**: default `--disasm` output, all `disasm_*` Goldens, fuzz cases,
   and the byte round-trip criterion are unchanged. `--disasm-symbols` without `--disasm`
   returns `CL006` exit 2 (same rule as `--disasm-flat`); combined with `--disasm-flat` or
   `--disasm-bits` / `--base` it is accepted but emits no label rows. `docs/diagnostics.md`
   stays unchanged (no new call sites). No PE export-directory support in this slice.
4. **Rejected alternatives** (see ADR-0305 §3): always-on symbolication (breaks round-trip and
   Goldens), operand substitution (`jmp _start`), shelling out to `otool`/`readelf`/`dumpbin`
   (INV-05/INV-08), and new `DS` warnings for bad symbol tables (unnecessary for optional
   metadata).
5. **Verification**:
   - `tests/disasm/symbol_labels.py` (`disasm_symbols_e2e`) builds Mach-O 64/32, ELF64, and
     win64 COFF objects with named global symbols, links where applicable, and asserts exact
     `ADDR  NAME:` rows preceding the expected instructions. Expected values come from
     hand-derived symbol-table layouts (Mach-O `LC_SYMTAB`/`nlist`, ELF `SHT_SYMTAB`, COFF
     18-byte records) and `otool -tV` comparison on macOS for Mach-O output.
   - Negative paths: default `--disasm` output identical to `--disasm-symbols` output with
     labels stripped; `--disasm-symbols` without `--disasm` → `CL006` exit 2; flat escape
     emits zero label rows; truncated/corrupt symbol table falls back to clean instruction
     decoding with no crash and no extra diagnostics.
   - Full verification per `AGENTS.md` §2.2 ("CLI 选项/诊断/退出码" + "新增/修改 CTest 用例"
     rows): `python tools/gen_test_docs.py` + `--check`, `python tools/verify.py --force`
     (9/9 gates, Debug/Release full CTest), `python tools/format.py` on edited C/H files.

## Whitelisted Files
- `src/disasm_symbols.c`, `src/disasm_symbols.h` (new)
- `src/disasm_container.c`, `src/disasm_container.h`
- `src/disasm_cmd.c`, `src/disasm_cmd.h`
- `src/cli_args.c`, `src/cli_internal.h`, `src/cli_run.c`, `src/CMakeLists.txt`
- `docs/adr/0305-disasm-symbol-labels.md`, `docs/adr/README.md`
- `docs/design-disassembler.md`, `docs/operations.md`, `docs/technology-selection.md`,
  `docs/high-level-design.md` (+ their `docs/zh-Hans/` mirrors where present)
- `tests/disasm/symbol_labels.py`, `tests/test-cases.cmake`, `docs/test-cases.md` (generated)
- `.ai/handoff-practices.md`, `.ai/sessions/SESSION-20270101-09.md`,
  `tracking/task-cards/TC-520-disasm-symbol-labels.md`

## Test Plan
- Red phase: add `tests/disasm/symbol_labels.py` and register `disasm_symbols_e2e`; run
  `python tools/build.py -c debug --test -R "^disasm_symbols_e2e$"` before implementation and
  record the failure (missing `--disasm-symbols` / absent label rows).
- Failure paths: `CL006` without `--disasm`, flat override, malformed symbol table offsets and
  string-table sizes, symbol outside executable VA range, overlong/non-printable symbol names.

## Acceptance
- [x] ADR-0305 promoted to `Accepted` (v0.3) and synced to `docs/technology-selection.md` §7.4
      in the same batch.
- [x] Red phase: `disasm_symbols_e2e` failed with `--help does not document --disasm-symbols`.
- [x] Green phase: `disasm_symbols_e2e` passes; `otool -tV` comparison on macOS Mach-O output
      recorded (`_main` at `0x100000b60`).
- [x] Full verification per `AGENTS.md` §2.2 (Debug + Release CTest 347, 9/9 gates, generated
      artifacts passing `--check`).
- [x] Controlled documents bumped; no new compiler warnings. Commit message contains a type
      prefix and a number anchor (`026787f4`, owner-authorized).

## Documents to Sync
- [x] `docs/design-disassembler.md` §1/§9 (+ zh-Hans mirror)
- [x] `docs/operations.md` `--disasm` option reference (+ zh-Hans mirror)
- [x] `docs/high-level-design.md` (`disasm_symbols.c` registration; + zh-Hans mirror)
- [x] `docs/technology-selection.md` §7.4 (+ zh-Hans mirror version alignment)
- [x] `docs/adr/README.md` (ADR-0305 Accepted)
- [x] `docs/test-cases.md` (regenerated, 348 cases)
- [x] `docs/diagnostics.md` (regenerated, 625 codes / 1898/1898 call sites)

## Actual Changes / Deviations (fill in when done)
- **Fact clarification recorded in ADR-0305 §5 (v0.3)**: `tatum-link` executables currently emit
  no symbol table (all-zero `LC_SYMTAB`, no `SHT_SYMTAB`, `NumberOfSymbols = 0`). Labels therefore
  appear for relocatable objects from `tatum -f <fmt>` and images linked by external toolchains
  (verified against `build/debug/bin/tatum` with `otool -tV`); `disasm_symbols_e2e` asserts
  zero labels on `tatum-link` executables. The design decision is unchanged.
- **Extra generated artifact**: the second `CL006` call site in `src/cli_args.c` raised the
  covered diagnostic call-site count to 1898; `docs/diagnostics.md` was regenerated with
  `tests/gen_diag_codes.py`.
- **Implementation fixes during green phase**: COFF `PointerToSymbolTable` is at header offset 8
  (not 24) and ELF `ET_REL` `st_value` must be added to `st_shndx`'s `sh_addr`; both were caught
  by `disasm_symbols_e2e` and fixed before the final run.
- **Verification details**: `tests/disasm/symbol_labels.py` registered as CTest
  `disasm_symbols_e2e` (347 total CTest cases); Debug and Release full CTest 343 passed,
  4 expected SKIPs, 0 failed; `python tools/verify.py --force` 9/9 gates OK.
