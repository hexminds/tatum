---
title: "Add a standalone `tatum-nm` symbol inspector tool (L3)"
adr_id: ADR-0262
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-24
category: decision
source_of_truth: false
---

# ADR-0262 Add a standalone `tatum-nm` symbol inspector tool (L3)

- **Status**: Accepted (2026-12-24)
- **Date**: 2026-12-24
- **Scope**: A new fifth toolchain component `tatum-nm`; `docs/charter.md` §1 Vision and §2 capability table; a new `src/nm/` module and `tatum-nm` build target; tests and Golden files. Does not change the assembler, disassembler, linker, or archiver behaviour or their existing output.
- **Supersedes**: —
- **Related**: ADR-0028 (listing symbol table and cross-reference appendix — the only existing symbol output), ADR-0006 / ADR-0260 (front-end and CLI structure), ADR-0236 (L3 object-output scope precedent).

## 1. Background and problem

tatum already writes object files and archives, and the linker (`src/link/link_*.c`) and archiver (`src/ar/ar_*.c`) already parse their symbol tables in full. However, there is no way to inspect the symbol table of a previously produced `.o` or `.a` file: the only symbol output is the assembler `-l` listing appendix (ADR-0028), which is generated at assembly time and does not read an existing artifact.

This is the binutils `nm` gap users hit on Linux, where `nm` is the standard way to list symbols from object files and archives. The toolchain currently has no equivalent.

## 2. Decision

Introduce a standalone, read-only symbol inspector binary `tatum-nm`, a **fifth toolchain component**. This expands `docs/charter.md` §1 Vision from four tools ("assembler, disassembler, linker and archiver") to five and adds a `§2` capability row. Because it changes project positioning, this is an **L3 change** and requires explicit approval from funnyddq before `status` may move to `Accepted`.

### D1 Form and name

- A standalone binary named `tatum-nm`, consistent with the existing `tatum-ar`, `tatum-link`, and `tatum-dbg` targets.
- Read-only: it prints symbol tables to stdout and never modifies its inputs.

### D2 Input scope (phased)

- **Phase 1 (the immediate scope of this ADR)**: ELF64/ELF32 relocatable object files (`.o`) and ELF `.a` archives.
- **Later phases** (separate ADRs/task cards, not decided here): COFF `win64`/`win32` (`.obj`/`.lib`), Mach-O, and OMF.

### D3 CLI contract (public; INV-07)

- Usage: `tatum-nm [options] <file>...`
- Options (Phase 1):
  - `-S` / `--print-size` — add a size column.
  - `-g` / `--extern-only` — global/external symbols only.
  - `-u` / `--undefined-only` — undefined symbols only.
  - `-n` / `--numeric-sort` — sort by address instead of name.
- Output columns: `<address> [<size>] <type> <name>`, one symbol per line. The size column appears only with `-S`. Address and size are zero-padded hexadecimal (8 digits for ELF32, 16 for ELF64). Undefined symbols print an empty (space-aligned) address field.
- Default ordering is alphabetical by name; `-n` orders by ascending address with undefined symbols sorted last.
- Symbol listing goes to stdout; diagnostics go to stderr; exit code `0` on success and non-zero on an unreadable or unsupported file, matching existing CLI exit-code conventions.

### D4 Type letters

- Map symbol binding (global/local/weak) × section class to GNU `nm`-compatible letters: `T`/`t` text, `D`/`d` data, `B`/`b` bss, `R`/`r` read-only data, `A` absolute, `U` undefined, `W`/`w` weak, `V`/`v` weak object, `?` for anything unsupported. The exact field mapping from `LangObj`/`LinkImage` symbols is specified in the implementation task card.

### D5 Reuse

- Reuse the existing readers rather than writing new object/archive parsers: `src/link/link_elf.c` for `.o` symbol tables, and `src/ar/ar_lib.c` + `src/ar/ar_elf.c` for `.a` member enumeration and the archive symbol index. The tool is a thin read-and-print layer over those existing read paths.

### D6 Non-goals

- No reading of executables or shared objects (stays clear of the loader boundary in `docs/charter.md` §3).
- No DWARF/debug-info parsing, no demangling, no symbolication.
- No archive modification and no `ranlib` (already covered by `tatum-ar s`).

## 3. Alternatives considered

- **A1 — A subcommand on an existing binary (L2).** Rejected: the user explicitly asked for a standalone binary matching `nm`, and the input scope (object files + archives) spans two existing tools so no single host fits cleanly; a subcommand would also leave the charter §1 Vision unchanged, which contradicts the chosen direction.
- **A2 — Wrap the system `nm`/`llvm-nm`.** Rejected: introduces an external tool dependency and breaks the cross-platform byte-equality and "no external runtime dependency" expectations (INV-05).

## 4. Consequences

- `docs/charter.md` §1 Vision gains a fifth tool and §2 gains a "Symbol inspection" capability row (authoritative doc: this ADR plus `docs/design-object-files.md`).
- New `src/nm/` module, new `tatum-nm` build target, and new tests/Golden files.
- INV-07 now covers the `tatum-nm` CLI, output, and exit-code contract.

## 5. Review triggers

- Extending to executables/shared objects, demangling, or DWARF/debug-info.
- Adding COFF, Mach-O, or OMF (Phases 2+).

## 6. Basis

- User requirement: a Linux `nm`-equivalent symbol inspection capability; confirmed missing (only the `-l` listing appendix exists today).
- `docs/charter.md` §1/§2 (scope and positioning), `docs/process/change-control.md` §1 (L3 trigger = project positioning and non-goals).
