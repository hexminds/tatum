---
card_id: TC-416
title: Implement `tatum-nm` Phase 1 — ELF64/ELF32 object symbol-table listing
level: L3
status: Confirmed
owner: funnyddq
created: 2026-12-24
related_adr: [ADR-0262]
related_task: []
related_inv: [INV-07]
---

# TC-416 Implement `tatum-nm` Phase 1 — ELF64/ELF32 object symbol-table listing

## Goal

Add a standalone `tatum-nm` binary that reads an ELF64/ELF32 relocatable object file (`.o`) and prints its
symbol table to stdout in `address [size] type name` form, matching the `nm -S`-style layout and type-letter
mapping in ADR-0262. This is Phase 1 only: single/multiple `.o` inputs and the base `-S -g -u -n` flags; archive
(`.a`) traversal and the remaining flags are later batches.

## Basis

- ADR: ADR-0262 (Accepted 2026-12-24) — this card states only the implementation approach for Phase 1.
- Specification clause: `docs/charter.md` §1 Vision / §2 capability table (symbol inspection, "Planned").
- Invariant: INV-07 (CLI / stdout / stderr / exit-code contract).
- Reuse: `src/link/link_elf.c` (existing ELF object reader) and `src/ar/ar_*.c` (archive index; deferred).

## Change Level and Rationale

L3 — new fifth toolchain component / project positioning, authorized by ADR-0262 (Accepted). The decision is made
at ADR level; this card carries the implementation.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `src/nm/nm_main.c` (new) — CLI entry: parse `-S -g -u -n` and input paths, dispatch, print, exit-code handling.
   - `src/nm/nm_elf.c` / `src/nm/nm_internal.h` (new) — load an ELF object via the existing `link_elf` reader,
     walk its symbol table, and map `(binding, section-class)` to `nm` type letters per ADR-0262 §D4.
   - `src/nm/nm_print.c` (new) — the shared `address [size] type name` renderer shared by later object formats.
   - Build wiring (CMake) — add the `tatum-nm` target; keep existing targets untouched.
   - `tests/` — new Golden fixtures (hand-built `.o` via `tatum` with `global`/`local` symbols) and a new test case
     registered in the case list.
   - `docs/` — `design-object-files.md` (symbol-inspection section), `design-frontends.md` (CLI contract),
     user-manual and `development-status.md`/`development-log.md` sync.
2. **Approach**: no new ELF parser. Reuse the `link_elf` read path to obtain the symbol list, add a thin print
   layer above the format layer inside a new `src/nm/` module, isolated from assembler/linker/archiver code paths.
3. **Compatibility and impact**: new binary and new CLI contract only; no change to existing object emitters,
   linker, archiver, or their byte output. Only additive Golden files and one new CMake target.
4. **Rejected alternatives and why**:
   - (a) A subcommand on `tatum`/`tatum-ar` — rejected by ADR-0262 §D1 (standalone binary).
   - (b) Re-parsing ELF from scratch — rejected; duplicates existing `link_elf.c` logic and risks drift.
5. **Verification method**: fixture `.o` assembled by `tatum` with known symbols; expected output derived by hand
   from the symbol IR and cross-checked against `llvm-nm -S` (dev-only reference, not a gate).

## Files Allowed to Change (whitelist)

- `src/nm/` (new module)
- build/CMake wiring for the new `tatum-nm` target
- `tests/` new fixtures + case registration
- `docs/` (design-object-files.md, design-frontends.md, user manual, status/log sync)

## Explicitly Forbidden

- No change to existing object emitters, linker, or archiver behaviour or output.
- No hand edits to generated artifacts (ADR-0003).

## Test Plan (fill in before implementation)

- Tests added/modified: new `tatum_nm_elf64_symbols` case (plus ELF32 if the reader path is shared) with fixtures.
- Red-phase command and expected failure: test registered but `tatum-nm` target absent → configure/build/ctest fails.
- Failure paths: nonexistent file, non-ELF input, unsupported architecture → nonzero exit + stderr diagnostic (INV-07).

## Acceptance

- [ ] Red phase: tests written first and seen failing
- [ ] Green phase: relevant tests green after implementation
- [ ] Full verification run per AGENTS.md §2.2 "CLI 选项/诊断/退出码" row
- [ ] Generated artifacts regenerated and passing their check scripts
- [ ] Controlled documents bumped (one +0.1 round)
- [ ] Commit message contains a type prefix and a number anchor
- [ ] No new compiler warnings

## Documents to Sync

- [ ] `docs/development-status.md`
- [ ] `docs/development-log.md`
- [ ] `docs/design-object-files.md` (symbol-inspection section)
- [ ] `docs/design-frontends.md` (CLI contract)

## Actual Changes / Deviations (fill in when done)

<none yet>
