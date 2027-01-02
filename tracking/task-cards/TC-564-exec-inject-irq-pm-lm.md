---
doc_id: TC-564
version: 0.1
status: Done
owner: funnyddq
created: 2027-01-03
task_group: Interrupt subsystem completion (ADR-0324 M2/M4/M5)
related: ADR-0324, TC-562, TC-563, ADR-0285, INV-01, INV-06, INV-08
---

# TC-564 — `exec_inject_irq` in protected and long mode

## Goal

Extend the public single-vector interrupt injection API `exec_inject_irq` (exposed as `tatum_embed_cpu_inject_irq`, ADR-0285 Phase 3) from segmented 16-bit real mode to 32-bit protected mode and 64-bit long mode, reusing the M2/M4 IDT delivery machinery (`exec_i_pm_deliver_vec`, which internally dispatches to `exec_i_lm_deliver_vec`). This gives the TC-562/TC-563 APIC subsystem its PM/LM delivery outlet: a vector raised by the Local APIC can now be injected by the host in every system mode. L1 under ADR-0324 (delivery machinery already authorized and Accepted; pure addition, existing calls unaffected).

## Design

### Changes by file

- `src/exec_core.c`: extend `exec_inject_irq`. After the existing NULL/vector-range/re-entry guards, branch on mode: when `exec_i_pm_active(c)` (covers LM via its definition), check `IF` (flags bit 9, same position in EFLAGS/RFLAGS) → `EXEC_ERR_IRQ_MASKED` with zero state change; take a full state snapshot (same field set as `exec_i_step_core`: gpr, seg, fs/gs base, flags, cr, gdtr, idtr, ldtr, tr, seg_cache, cpl, ip, halted, plus `step_writes` memory journal), then call `exec_i_pm_deliver_vec(c, vector, false, false, 0, cpu->ip, &nip)` — `is_sw_int=false` so the gate-DPL privilege check is skipped (hardware interrupts bypass gate DPL per SDM Vol. 3 Ch. 6); IF clearing follows the gate type already implemented in delivery (interrupt gate 0xE clears, trap gate 0xF preserves). Result mapping: `EXEC_OK` → frame delivered, clear `halted` (wake `HLT`, parity with the 16-bit path), return `0`; `EXEC_ERR_FAULT` (delivery escalated to #DF and the #DF frame was delivered) → also `0` (a gate frame was entered; guest-visible state is consistent); `EXEC_ERR_TRIPLE_FAULT` → returned as-is with no rollback (`halted=true` set by delivery is the terminal architectural state); any other result → full snapshot restore (including replaying the write journal) and return `-1`. Never touches `insn_count`/`cycle_count`. The legacy segmented-16-bit path and flat-mode rejection are byte-for-byte unchanged.
- `tests/unit/test_exec_irq_modes.c` (new, TDD red FIRST): expected values hand-derived from Intel SDM Vol. 3 Ch. 6 (gate/frame layout) and Vol. 3 Ch. 12 (vector delivery): 32-bit interrupt-gate delivery from PM32 flat (frame push order EFLAGS/CS/EIP, IF cleared on gate 0xE, preserved on trap gate 0xF), ring-0 same-privilege and ring-3→ring-0 TSS stack switch (reuse the M2b test setup pattern: direct `cr[0]`, `idtr`, GDT memory writes), `IF=0` masked with zero state change, corrupted-gate failure with full rollback (segment cache, CPL, IDTR untouched), 64-bit long-mode delivery through a 64-bit IDT gate (canonical frame, SS:RSP push, IST path optional), halted wake, re-entry rejection, vector range, and flat-16/32/64 non-PM rejection regression (`-1`, zero state change).
- `tests/unit/CMakeLists.txt`: register the `test_exec_irq_modes` executable.
- `tests/test-cases.cmake` + `docs/test-cases.md` (regenerated): case description.
- `docs/design-execution-engine.md`: update the `exec_inject_irq` contract paragraph (currently "segmented 16-bit mode" only) with the PM/LM semantics and result mapping; add a §1.1 history note for TC-564.
- `docs/zh-Hans/design-execution-engine.md`: version alignment (framework-stage body).
- `tracking/task-cards/TC-564-exec-inject-irq-pm-lm.md`: this card.

(`docs/test-cases.md` version stays at its generator-owned 0.1; `development-status.md` untouched — milestone-only snapshot, TC-562/563 precedent.)

### Orientation

- Pure extension of an existing public API at the `exec_core.c` boundary; no new callback types, no `ExecCpu` struct changes, no new CTest infrastructure. Reuses only machinery already Accepted under ADR-0324 M2/M4.

### Compatibility & impact

- Additive: callers on segmented-16-bit or flat CPUs observe byte-for-byte identical behavior (returns, state). PM/LM CPUs previously always got `-1`; they now get delivery or the documented error codes — no existing test or Golden exercises inject in PM/LM (verified: `exec_inject_irq` is referenced only in `test_exec.c` real-mode cases). Public contract text in `design-execution-engine.md` §2.x is updated accordingly (INV-01).

### Rejected alternatives

1. **New parallel API (`exec_inject_irq_ex`)**: splits the injection channel in two; the old name would be permanently dead in PM/LM. ADR-0285 keeps the embedding API surface minimal; extending in place is the smaller contract.
2. **Pending-IRQ queue serviced inside `exec_step`** (async interrupt model): changes the determinism contract — injection stays an explicit host action between steps per ADR-0285 D-design; a queue also needs enable/disable semantics the device model does not require (M5a devices raise/ack, the host decides when).
3. **APIC device calling `exec_inject_irq` directly**: violates the M5a convention (devices never touch `ExecCpu`); delivery stays host-driven.
4. **IF-preserving injection variant (`exec_inject_nmi`)**: NMI semantics (ignored-IF, window blocking) are a separate behavior; out of scope here.

### Verification

- TDD red first (`test_exec_irq_modes`), then green; expected values hand-derived from Intel SDM Vol. 3 Ch. 6 + Vol. 3 Ch. 12.
- Full Debug + Release `ctest` (0 warnings); `python tools/verify.py` T3 closeout; docs gates + doc version bump for `design-execution-engine.md`.

## DoD

- [x] Owner sets `TC-564` to `Confirmed` before implementation code.
- [x] TDD red recorded; `test_exec_irq_modes` passes Debug & Release, 0 warnings.
- [x] Full Debug & Release `ctest` green; existing `test_exec` / `test_tatum_embed` / `test_emu_apic*` unchanged-green.
- [x] Docs synced (`design-execution-engine` contract + history, `test-cases.md` regenerated, zh-Hans alignment); handoff written; `.ai` indexes regenerated; no bug-log entry (feature work).

## Deviations

- The card's "corrupted-gate failure with full rollback" scenario does not exist: with the M2b bounded escalation, every PM/LM delivery failure is architecturally #DF (gate present) or triple fault (both absent/bad) — there is no reachable ordinary-failure path, so `-1` after delivery start is unreachable. The defensive rollback branch (full snapshot restore) stays in `exec_inject_irq` for non-architectural result codes; tests assert the architectural outcomes instead (documented in SESSION-20270103-06).
- `docs/high-level-design.md` needed no content change (its `exec_core.c` ownership text already covers `exec_inject_irq` without mode restriction); only `design-execution-engine.md` was bumped (0.37 → 0.38). `development-status.md` untouched (milestone-only snapshot, TC-562/563 precedent). `test-cases.md` version stays generator-owned 0.1.
