---
card_id: TC-562
title: "Local APIC (xAPIC) device under src/emu/ with ExecCpu MMIO routing (ADR-0324 M5 optional)"
status: Done
level: L1
adr: [ADR-0324]
created: 2027-01-03
owner: funnyddq
whitelist:
  - src/exec.h
  - src/exec_core.c
  - src/emu/emu_bus.h
  - src/emu/emu_bus.c
  - src/emu/emu_apic_local.h
  - src/emu/emu_apic_local.c
  - tests/unit/test_emu_apic.c
  - tests/CMakeLists.txt
  - tests/test-cases.cmake
  - docs/design-execution-engine.md
  - docs/development-status.md
  - tracking/task-cards/TC-562-emu-local-apic-mmio-routing.md
---

# TC-562 — Local APIC (xAPIC) Device with `ExecCpu` MMIO Routing (`ADR-0324` M5 Optional)

- **Goal**: Deliver the `ADR-0324` M5 optional Local APIC as a clean-room, deterministic `src/emu/` device: xAPIC-mode MMIO register file at a caller-chosen 4 KiB base (default `0xFEE00000`), interrupt delivery into the existing `ExecCpu` interrupt path, and the missing `ExecCpu` physical-memory MMIO routing hook that makes any `src/emu/` MMIO device reachable from guest code.
- **Related**: `ADR-0324` (M5 optional APIC), `TC-559` (M5a bus), `TC-560` (M5b), `INV-01`, `INV-05`, `INV-08`, `TC-563` (planned follow-up: I/O APIC).

## Design Plan

1. **Changes per file**:
   - `src/exec.h`: declare `ExecMmioReadFn` / `ExecMmioWriteFn` (return `bool`, `false` = range not handled, CPU falls back to normal physical-memory access) and `exec_set_mmio_cb()`, following the existing `exec_set_port_cb` / `exec_set_mem_write_cb` hook family pattern.
   - `src/exec_core.c`: implement `exec_set_mmio_cb()`; consult the MMIO callbacks at the top of the unified internal accessors `exec_i_mem_get()` / `exec_i_mem_put()` (the single choke point for every memory access across flat/segmented/paged modes). Untranslated address is passed to the callback and the host decides the hit range (identity-mapped MMIO pages such as the APIC page behave correctly); `false` return or unset callback keeps the existing path byte-for-byte unchanged (zero overhead when unset).
   - `src/emu/emu_bus.h` / `src/emu/emu_bus.c`: add `emu_bus_attach_mmio(ExecCpu *, EmuBus *)` that wires the callbacks to the existing `emu_bus_mmio_read` / `emu_bus_mmio_write` range dispatch.
   - `src/emu/emu_apic_local.h` / `src/emu/emu_apic_local.c` (new): clean-room xAPIC Local APIC — ID, VER, TPR/PPR, EOI (clears highest-priority ISR bit), LDR, DFR, SVR (enable bit), ISR[8]/TMR[8]/IRR[8], ESR (basic bits), LVT entries (timer/thermal/perf/LINT0/LINT1/error, masked by default), ICR low/high (self-IPI in the single-core model), APIC timer (divide configuration, initial count, current count) driven only by `emu_bus_tick` cycles, 16-byte (128-bit) register stride within a 4 KiB MMIO page at a caller-chosen base (default `0xFEE00000`), following the existing `emu_*` module conventions (pure C11, no globals, no heap, no wall clock).
   - `tests/unit/test_emu_apic.c` (new): unit tests for register layout/stride, enable semantics, TPR priority filtering, EOI/ISR behavior, self-IPI delivery, timer decrement/divide, and MMIO routing through `emu_bus_attach_mmio`.
   - `tests/CMakeLists.txt` / `tests/test-cases.cmake`: register the new test target and CTest case.
   - `docs/design-execution-engine.md`: sync the §1.2 carve-out text with the Local APIC delivery (ADR-0324 authorization covers this).
   - `docs/development-status.md`: milestone-snapshot update at closeout.
2. **Approach**:
   - MMIO routing is generic bus infrastructure (any registered MMIO range becomes guest-reachable); the APIC is one consumer. Read/write callbacks are host-configured; the bus layer performs range lookup and returns "not handled" for misses so ordinary RAM keeps the exact current path.
   - Interrupt delivery follows the M5a device convention (`emu_pic8259_raise_irq` → host injects): the APIC device only records pending vectors in IRR (filtered by TPR/priority) and exposes `emu_apic_local_ack()` that moves the highest-priority deliverable vector from IRR to ISR and returns it; the host decides how to inject (today `exec_inject_irq` covers 16-bit real mode; protected/long-mode injection is a host/engine concern outside this card). ICR self-IPI in the single-core model raises the vector against the same IRR. The device never calls into `ExecCpu` directly.
   - `msr_apic_base` already exists (`src/exec_lm.c`); the MMIO range is configured by the host/builder, MSR→range re-linking is left to the caller in this card (documented in the module header).
3. **Compatibility and impact**:
   - Purely additive public surface (new hook functions + new `src/emu/` module). No existing byte, CLI contract, Golden, or generated artifact changes.
   - Adding fields to `ExecCpu` must follow the `ADR-0324` M0 `struct_size` compatibility mechanism; before coding, verify whether `TatumEmbedCpuState`/`TatumEmbedCpu` layout exposure is affected and apply the established versioning convention if so.
   - With no MMIO callback installed, all existing tests/behavior are unchanged by construction (fallback path untouched).
4. **Alternatives rejected**:
   - One card covering Local APIC + I/O APIC + x2APIC (rejected: verification surface too large; M5a/M5b split-card precedent; x2APIC MSR mode is outside `ADR-0324` scope; I/O APIC deferred to a follow-up card `TC-563`).
   - Exposing the APIC behind port I/O (rejected: contradicts SDM xAPIC MMIO semantics, `INV-01`).
   - Bus-layer-only tests without CPU MMIO routing (rejected: guest code could never reach the APIC; no end-to-end value).
   - Host wall-clock driven APIC timer (rejected: breaks determinism, `INV-05`/`INV-08`; timer advances only via `emu_bus_tick` cycles).
5. **Verification**:
   - TDD red first in `tests/unit/test_emu_apic.c` (new tests fail before the APIC module exists / before routing lands).
   - Expected values: Intel SDM Vol. 3 Ch. 12 manual derivation (register layout, 128-byte stride, EOI/TPR/ICR/ESR/LVT/timer semantics); read-only reference to Bochs `apic` and pcjs allowed, no copying (per `.local/AGENTS.local.md`).
   - `test_emu_apic` green; full Debug & Release `ctest` green with 0 warnings (`/W4`); `python tools/format.py` clean; closeout with full `python tools/verify.py` (T3), then `--gates-only` after doc sync.

## DoD

- [x] Owner sets `TC-562` to `Confirmed` before writing implementation code.
- [x] TDD red recorded in `test_emu_apic.c` (skeleton: 63 checks, 48 failed).
- [x] `test_emu_apic` passes (Debug & Release, 0 warnings): 64 checks, 0 failed.
- [x] Full Debug & Release `ctest` green (357/357, 2 known SKIPs); existing `test_emu` / `test_emu_m5b` unchanged-green.
- [x] `docs/design-execution-engine.md` and milestone snapshot synced; handoff written; `.ai` indexes regenerated; `tracking/bug-log.md` requires no entry (feature work, no defect).

## Deviations

- Design Plan corrected during implementation (card updated before code landed, per the design-first rule): xAPIC register stride is 16 bytes (128-bit space), not 128 bytes; interrupt delivery follows the M5a host-injection convention (device raises into IRR, host acks) instead of calling `exec_inject_irq`; only fixed/lowest ICR delivery modes accepted (SMI/NMI/INIT/StartUp documented gaps).
- Two implementation bugs found by TDD and fixed: `icr_high` stored pre-shifted but consumed with a double shift; LVT write mask `0x1FFFF` truncated the periodic bit (now `0x3FFFF`).
- ICR-low register reads return 0 in this model (write-only semantics for the single-core card).
