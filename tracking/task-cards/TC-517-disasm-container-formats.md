---
card_id: TC-517
title: "Add Mach-O / ELF / PE container auto-detection to tatum --disasm (slice 1)"
level: L2
status: Draft
owner: funnyddq
created: 2027-01-01
related_adr: [ADR-0304]
related_task: [P30 / cross-repo handoff MATUM-20270101-disasm-container-formats]
related_inv: [INV-01, INV-05, INV-07, INV-08]
---

# TC-517 Add Mach-O / ELF / PE Container Auto-Detection to `tatum --disasm` (slice 1)

## Goal
`tatum --disasm --color=never <macho64|elf64|win64 executable>` decodes the executable code
section at its virtual address in the container's native width (32/64) instead of decoding the
header magic as 16-bit instructions; `tatum --disasm --disasm-flat --disasm-bits 32 <blob>`
continues to decode raw bytes as before.

## Basis
- Specification clause: `docs/charter.md` §2 (disassembler), `docs/requirements.md` FR-xx (disassembly round-trip), INV-07 (CLI contract)
- Design section: `docs/design-disassembler.md` §1 (flat-binary non-goal superseded for container inputs by ADR-0304)
- ADR: [ADR-0304](../../docs/adr/0304-disasm-container-format-detection.md) (`Accepted`)
- Upstream plan item: `docs/plan/roadmap.md` P30 / `matum` handoff `MATUM-20270101-disasm-container-formats.md`
- Technical selection sync: `docs/technology-selection.md` §7.3

## Change Level and Rationale
L2: language-visible CLI behaviour and output contract of `--disasm` change for container inputs,
requiring an `Accepted` ADR (ADR-0304). Flat-binary behaviour and existing mutual-exclusion rules
remain unchanged, so no existing Golden changes.

## Design Proposal (mandatory before coding)
1. **Change points and files**:
   - `src/disasm_container.c` / `src/disasm_container.h` (new): magic probe and executable-section reader for Mach-O, ELF, PE/COFF, returning `(width, [(va, bytes)])`.
   - `src/disasm_cmd.c`: dispatch between flat and container paths; reuse existing `disasm_run_bytes()` core per code section.
   - `src/cli_args.c` / `src/cli_internal.h`: add `--disasm-flat` flag; track whether `--disasm-bits` / `--base` were explicitly supplied; update `--help` text; keep mutual exclusions.
   - `docs/design-disassembler.md` §1, `docs/guide-user-manual.md`: update scope and option table.
   - `tests/test-cases.cmake` + new golden/fixture scripts under `tests/disasm/`: container cases and flat-escape case.
2. **Approach**: reuse section-layout concepts already in `src/obj/` and `src/link/` without duplicating object-writer code; a self-contained C11 reader (INV-05) parses only headers and section tables needed to locate executable sections, then calls the existing instruction decoder once per section with the section's virtual address. Malformed or truncated headers fall back to a clear diagnostic (or flat mode when explicitly requested), never a crash.
3. **Compatibility and impact**: no existing `--disasm` golden, fuzz case, stdout/stderr split, exit code, or diagnostic code changes when no container magic is present or when `--disasm-flat` is used. A flat blob beginning with a container magic requires `--disasm-flat` (documented escape hatch). Symbol labels are explicitly out of scope for slice 1.
4. **Rejected alternatives and why**: shelling out to `otool`/`readelf`/`dumpbin` (violates INV-05/INV-08); ignoring `--disasm-bits` and always auto-detecting (breaks the flat contract and fuzz expectations); adding symbolication in slice 1 (symbol-table formats are a separate scope, ADR-0304 §3).
5. **Verification method**: for each of `macho64`, `elf64`, `win64`, assemble a minimal fixture via `tatum` + `tatum-link`, disassemble the produced executable, and compare decoded instructions and virtual addresses against the source fixture and `otool -tV` / `readelf -d` / `dumpbin /disasm` where available on the host; flat-mode negative case uses a magic-prefixed blob and `--disasm-flat --disasm-bits 32`; full Debug/Release ctest across Windows/Linux/macOS.

## Files Allowed to Change (whitelist)
- `src/disasm_container.c`, `src/disasm_container.h` (new)
- `src/disasm_cmd.c`, `src/cli_args.c`, `src/cli_internal.h`, `src/CMakeLists.txt`
- `docs/design-disassembler.md`, `docs/guide-user-manual.md`, `docs/test-cases.md` (generated via `tests/gen_test_docs.py`)
- `tests/test-cases.cmake`, `tests/disasm/*` (new fixtures/golden runners)

## Explicitly Forbidden
- No changes to instruction tables (`tools/insns.dat`, generated `src/lang_*tables.h`) or encoder core.
- No runtime or build-time third-party dependencies (INV-05).
- No symbol-table / function-label output in this slice (separate ADR/card).
- No edits to generated `docs/test-cases.md` by hand; regenerate with `tests/gen_test_docs.py`.

## Test Plan (fill in before implementation)
- Tests added/modified: 3 container golden cases (`macho64`, `elf64`, `win64`) + 1 magic-prefixed flat negative case + help-text golden update.
- Red-phase command and expected failure: `python tools/build.py -c debug --test -R "^disasm_container_"` fails on missing fixtures/flag before implementation.
- Failure paths: truncated header, unknown magic, non-executable section only, explicit `--disasm-flat` overriding magic, existing `--disasm` mutual exclusions.

## Acceptance
- [ ] Red phase: tests written first and seen failing (record command + failure count)
- [ ] Green phase: the relevant tests all green after implementation (record command + pass count)
- [ ] Full verification run per the matching row of `AGENTS.md` §2.2 (state which row)
- [ ] Generated artifacts regenerated and passing their check scripts
- [ ] Controlled documents bumped and this card did only one `+0.1` round
- [ ] ADR approval synced to `docs/technology-selection.md` in the same batch; close-out backfilled actual diagnostics and regression paths
- [ ] Commit message contains a type prefix and a number anchor
- [ ] No new compiler warnings

## Documents to Sync
- [ ] `docs/development-status.md` (snapshot)
- [ ] `tracking/development-log.md` (chronicle entry)
- [ ] `docs/design-disassembler.md` §1, `docs/guide-user-manual.md`, `docs/adr/README.md`

## Actual Changes / Deviations (fill in when done)
none (Draft — awaiting owner `Confirmed` before implementation code).

## Status Note
This card is a design draft produced with `ADR-0304` from handoff `MATUM-20270101-disasm-container-formats.md`.
No implementation code is authorized until `status: Confirmed`.
