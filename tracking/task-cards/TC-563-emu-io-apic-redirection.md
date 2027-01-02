---
doc_id: TC-563
version: 0.1
status: Done
owner: funnyddq
created: 2027-01-03
task_group: APIC subsystem (ADR-0324 M5 optional)
related: ADR-0324, TC-562, INV-01, INV-05, INV-06, INV-08
---

# TC-563 — I/O APIC (82093AA) with interrupt redirection

## Goal

Add a clean-room Intel 82093AA-compatible I/O APIC device under `src/emu/`, completing the APIC subsystem started in TC-562 (Local APIC). Authorized as the second half of ADR-0324 M5's "optional APIC" item; L1, no new ADR.

## Design

### Changes by file

- `src/emu/emu_apic_io.h` / `src/emu/emu_apic_io.c` (new): clean-room I/O APIC — indirect register access through a caller-mapped 4 KiB MMIO page (default base 0xFEC00000): `IOREGSEL` at offset 0x00 selects the dword register, `IOWIN` at offset 0x10 reads/writes it. Register space: `IOAPICID` (index 0x00, bits 24..27), `IOAPICVER` (0x01, version 0x11 / 24 redirection entries, read-only), `IOAPICARB` (0x02, read-only), and 24 redirection table entries `IOREDTBL[n]` (indices 0x10 + 2n / 0x11 + 2n, 64-bit). RTE fields per SDM Vol. 3 Ch. 12: vector (7:0), delivery mode (10:8, fixed/lowest supported; others recorded), destination mode (11, physical only — logical matching is a non-goal with a single core), delivery status (12, read-only), pin polarity (13), remote IRR (14, read-only, level-triggered delivery), trigger mode (15, edge/level), mask (16), destination APIC ID (63:56, physical). Input pins: `emu_apic_io_raise_pin()` / `emu_apic_io_lower_pin()` translate through the unmasked RTE and forward `emu_apic_local_raise()` / `emu_apic_local_lower()` on the attached Local APIC; masked entries and destination-ID mismatches drop the request. Follows existing `emu_*` module conventions (pure C11, no globals, no heap, no wall clock, INV-05/INV-08).
- `tests/unit/test_emu_apic_io.c` (new): unit tests written FIRST (TDD red before implementation completes): indirect select/window access, ID write masking, VER/ARB read-only, REDTBL store/load round-trip, masked-pin drop, unmasked edge delivery into Local APIC IRR + `ack`, destination-ID mismatch drop, level-triggered remote-IRR recording, `emu_bus_tick`/`reset` behavior, and an end-to-end guest MMIO test writing `IOREDTBL[0]` through `IOWIN` via `emu_bus_attach_mmio()` then raising a pin.
- `tests/unit/CMakeLists.txt`: register `test_emu_apic_io` executable linked against `tatum_emu` + `tatum_asm`.
- `tests/test-cases.cmake` + `docs/test-cases.md` (regenerated): case description entry.
- `docs/high-level-design.md`: extend the `emu` module registry entry with `emu_apic_io`.
- `docs/design-execution-engine.md`: §1.1 history note for TC-563.
- `docs/zh-Hans/high-level-design.md` / `docs/zh-Hans/design-execution-engine.md`: copy English `version:`/`last_reviewed:` (contract; body stays at framework-stage baseline).
- `docs/development-status.md`: test/case counts from measured commands.
- `tracking/task-cards/TC-563-emu-io-apic-redirection.md`: this card.

### Orientation

- Reuses TC-562 infrastructure unchanged: `EmuBus` MMIO ranges + `emu_bus_attach_mmio()` (no new CPU-side code), `EmuDevOps` device slot convention, `emu_apic_local_raise/lower/ack` delivery channel (M5a device convention: devices never touch `ExecCpu`).
- Attachment: `emu_apic_io_attach_local(io, apic)` stores a pointer to the one `EmuApicLocal` in the system (single-core model); unmapped state raises nothing.
- Determinism: no wall clock, no threads; remote-IRR and delivery-status are pure state transitions.

### Compatibility & impact

- Pure addition: no existing bytes, public APIs, CLI contracts, or Golden outputs change. New CTest case adds one entry to `docs/test-cases.md` (regenerated via `--check`).

### Rejected alternatives

1. **Message-based EOI broadcast from Local APIC to I/O APIC** (level-triggered interrupt re-arm loop): requires device-to-device back-coupling and an EOI notification path the single-core deterministic model does not need; remote IRR is recorded as status, re-assert requires a new pin edge. Documented non-goal in the module header.
2. **Logical destination mode with LDR/DFR matching**: meaningless with one Local APIC; recorded delivery mode, drop on physical-ID mismatch only.
3. **IRQ-line callback fan-out (`EmuIrqLineFn`)**: no current producer needs broadcast wiring; direct raise/lower matches the PIC precedent.
4. **One card covering x2APIC or MSI**: already rejected in TC-562 as scope creep.

### Verification

- TDD red first (`test_emu_apic_io`), then green; expected values hand-derived from Intel SDM Vol. 3 Ch. 12 and the 82093AA register map (no code copied).
- Full Debug + Release `ctest` (build must be warning-free); `python tools/verify.py` T3 closeout; docs gates + doc version bump.

## DoD

- [x] Owner sets `TC-563` to `Confirmed` before implementation code.
- [x] TDD red recorded; `test_emu_apic_io` passes Debug & Release, 0 warnings.
- [x] Full Debug & Release `ctest` green; TC-562 tests unchanged-green.
- [x] Docs synced (`high-level-design`, `design-execution-engine`, `test-cases.md`, zh-Hans version alignment); handoff written; `.ai` indexes regenerated; no bug-log entry (feature work).

## Deviations

- `docs/development-status.md` not updated: it is a milestone-level snapshot rewritten only at milestone transitions (its own header rule; TC-562 precedent). Daily closeout lives in `.ai/STATUS.md` + this card + session record.
- `test-cases.md` not version-bumped: `gen_test_docs.py` owns the file's header (fixed 0.1); zh-Hans mirror aligned to 0.1 accordingly.
- TDD red was 89 checks / 31 failed on the skeleton; TDD also caught a real design bug — an early `emu_apic_io_reset` draft cleared the attached Local APIC pointer (board-level wiring), which would silently disable delivery after any reset; reset now preserves the wiring and masks all RTEs per the 82093AA default.
