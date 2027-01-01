---
title: "Add opt-in symbol labels to tatum --disasm (L2)"
adr_id: ADR-0305
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
category: decision
source_of_truth: true
---

# ADR-0305 Add Opt-In Symbol Labels to `tatum --disasm` (L2)

- **Status**: Accepted (2027-01-02; design approved by owner, implemented by `TC-520`)
- **Date**: 2027-01-02
- **Scope**: `src/disasm_symbols.c` / `.h` (new), `src/disasm_container.c` / `.h`, `src/disasm_cmd.c` / `.h`, `src/cli_args.c`, `src/cli_internal.h`, `src/cli_run.c`, `src/CMakeLists.txt`, `docs/design-disassembler.md` §1/§9, `docs/operations.md`, `docs/technology-selection.md` §7.4, `tests/disasm/symbol_labels.py`, `tests/test-cases.cmake`
- **Related**: `ADR-0304` (§2.3 defers symbol labels to a separate ADR/card), `ADR-0053` (shared instruction tables), `ADR-0058` (unrecognized-byte diagnostics), `ADR-0103` (disassembly theming), `docs/design-disassembler.md` §1 (round-trip criterion), `TC-517`
- **Technical selection sync**: [`docs/technology-selection.md`](../technology-selection.md) §7.4

## 1. Background and problem

1. `TC-517` / `ADR-0304` taught `tatum --disasm` to auto-detect Mach-O, ELF, and PE/COFF containers, derive instruction width, and decode executable code sections at their virtual addresses. That made it possible to inspect `tatum` / `tatum-link` outputs directly, but the output still has no symbol names: `0000000100000fb0  55  push rbp` gives no hint that the address is `_start`.
2. Comparing a Mach-O executable with `otool -tV` (the original `matum` handoff `MATUM-20270101-disasm-container-formats.md`) shows symbol labels as the main remaining readability gap. The same applies to ELF `symtab`/`dynsym` and COFF symbol tables.
3. `docs/design-disassembler.md` §1 defines the **round-trip criterion** (`bytes --disasm--> text --assemble--> bytes'`) as the sole core acceptance standard and explicitly lists "No symbolication" as a non-goal. Unconditionally inserting symbol names into instruction text would break that contract and every existing `disasm_*` Golden, so symbol labels must be an opt-in presentation layer rather than a change to the instruction text column.
4. `ADR-0304` §2.3 explicitly defers symbol labels to a separate ADR and task card; this ADR is that slice.

## 2. Decision

1. **Add an opt-in `--disasm-symbols` flag** (default off). It requires `--disasm` (otherwise `CL006` exit 2, matching `--disasm-flat`), and has no effect in flat mode or on inputs without a recognised container. When off, stdout, stderr, exit codes, and the round-trip criterion are byte-for-byte identical to today; no existing Golden changes.
2. **Parse the native symbol table inside the existing container reader** using only the C11 standard library (INV-05), with no external `otool`/`readelf`/`dumpbin` calls (INV-05/INV-08):
   - Mach-O 32/64 (LE/BE): `LC_SYMTAB` → `nlist` / `nlist_64`, keeping `N_SECT` entries with `N_STAB == 0` and a non-empty name whose `n_value` falls inside an executable section.
   - ELF 32/64 (LE/BE): `SHT_SYMTAB` (falling back to `SHT_DYNSYM`), `sh_link` → `SHT_STRTAB`, keeping `STT_FUNC` / `STT_NOTYPE` definitions whose `st_value` falls inside an executable section.
   - PE/COFF: COFF symbol table at `PointerToSymbolTable` / `NumberOfSymbols` (18-byte records, including `/<offset>` long names in the adjacent string table), keeping external/function symbols in executable sections. PE export-directory symbolication is out of scope for this slice.
3. **Emit label lines, never alter instruction text.** Immediately before the instruction at a symbol's virtual address, print one line `ADDR  NAME:` using the same lowercase hex address width as instruction rows, followed by two spaces and the printable symbol name with a trailing colon. Sort symbols by `(va, name)` and deduplicate; cap name length and reject control characters so a malformed string table cannot corrupt the terminal. Label lines are plain (uncoloured) even when `--color=always` is used; `DS` diagnostic coordinates and aggregation stay unchanged.
4. **Fail soft on malformed or truncated symbol tables.** A bad symbol table is skipped silently rather than adding a new diagnostic code or aborting decoding; valid code sections still disassemble. This keeps `docs/diagnostics.md` and the `DS001`–`DS005` contract unchanged.
5. **No demangling, no indirect/branch-target substitution, no `tatum-dbg` `U` change.** `jmp 0x107` remains a numeric operand; only label rows at symbol addresses are added.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Always print symbols for container inputs | Changes default `--disasm` output, breaks the round-trip criterion in `docs/design-disassembler.md` §1 and invalidates existing `disasm_*` Goldens without an opt-in. |
| Annotate operands (`jmp _start`) or replace immediates with symbol names | Requires instruction-level relocation/operand rewriting, diverges from the shared `lang_disasm_print_row()` rendering, and breaks byte-exact round-trip even under the flag. |
| Shell out to `otool -tV` / `readelf -s` / `dumpbin /symbols` | Adds host-specific runtime dependencies and breaks INV-05 and INV-08; unavailable on other platforms. |
| Add new `DS` warning codes for malformed symbol tables | Symbol tables are optional metadata; rejecting or warning on them would turn harmless stripped/corrupt inputs into failures and force a `docs/diagnostics.md` regeneration for a presentation-only feature. |

## 4. Complete examples (positive and negative)

**Positive — opt-in symbol labels on a Mach-O executable:**

```sh
tatum --disasm --disasm-symbols --color=never build/release/bin/tatum-link
```

```text
0000000100000fb0  _start:
0000000100000fb0  55                      push rbp
0000000100000fb1  48 89 E5                mov rbp, rsp
0000000100000fb4  C3                      ret
```

**Positive — flat mode and legacy behaviour remain exact:**

```sh
tatum --disasm --color=never main.bin
tatum --disasm --disasm-flat --disasm-symbols --color=never main.bin
```

```text
# Both commands produce the same `ADDR  BYTES  TEXT` rows as before ADR-0305;
# the second has no label rows because a flat binary has no symbol table.
```

**Negative — contracts that must not be introduced:**

```sh
tatum --disasm-symbols main.bin                 # WRONG: CL006 exit 2, requires --disasm
tatum --disasm --disasm-symbols --color=never main.bin   # WRONG: flat input has no symbol table
```

```text
"tatum --disasm now prints symbol names by default"      # WRONG: --disasm-symbols is opt-in
"tatum --disasm --disasm-symbols prints `jmp _start`"    # WRONG: operands stay numeric
"tatum --disasm --disasm-symbols requires otool"         # WRONG: C11 stdlib only (INV-05)
```

```c
/* Forbidden: mutating instruction text or the shared row renderer */
if (sym) fprintf(out, "  ; %s", sym->name);  /* WRONG: round-trip criterion broken */
```

## 5. Consequences

- **Positive**: Mach-O / ELF / PE(COFF) containers that carry a symbol table — relocatable objects from `tatum -f <fmt>` and images linked by external toolchains such as clang — can be inspected with function boundaries directly comparable to `otool -tV` / `objdump -d`, while the flat-binary round-trip contract stays intact.
- **Negative**: one new CLI option and one new C module to maintain; symbol-name output is plain text even with `--color=always`; `tatum-link` executables currently emit no symbol table (Mach-O `LC_SYMTAB` is zero-filled, ELF omits `SHT_SYMTAB`, PE sets `NumberOfSymbols = 0`) and PE export-only binaries have no COFF symbol table, so those inputs show no labels in this slice.
- **Verification**: new `tests/disasm/symbol_labels.py` registered as CTest `disasm_symbols_e2e`, covering Mach-O 64/32, ELF64, and COFF/win64 objects plus linked executables; default-output identity, `CL006` contract, flat escape, mangled symbol-table tolerance, and `otool -tV` comparison on macOS; full Debug/Release CTest and `python tools/verify.py --force` green.

## 6. Review triggers

- Revisit for PE export-directory symbols, Mach-O `N_INDR` / chained fixups, demangling, or branch-target annotation; each requires its own ADR and card.
- Revisit if `--disasm` gains a structured output mode (JSON/CSV) where label rows need a distinct schema.

## 7. Basis

- `ADR-0304` §2.3 ("Symbol labels are an enhancement, not part of the core slice").
- `matum/.ai/inbox/MATUM-20270101-disasm-container-formats.md` (`otool -tV` comparison).
- `docs/design-disassembler.md` §1 (round-trip criterion) and §9 (`--disasm` exits).
- `src/disasm_container.c` / `.h`, `src/disasm_cmd.c`, `src/cli_args.c:952-959,1080-1084`, `src/cli_run.c:92-102`, `src/lang_disasm.c:468` (`lang_disasm_print_row` layout).
