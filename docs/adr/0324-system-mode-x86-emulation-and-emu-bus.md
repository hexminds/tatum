---
title: "System-mode x86-64 emulation scope (M0-M5) and isolated PC device bus (L3)"
adr_id: ADR-0324
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
source_of_truth: false
---

# ADR-0324 System-Mode x86-64 Emulation Scope (M0–M5) and Isolated PC Device Bus (L3)

- **Status**: Accepted (2027-01-02; owner approved via "批准")
- **Date**: 2027-01-02
- **Scope**: Expand the offline execution engine scope from the real-mode/flat integer subset to deterministic, pure-C11, clean-room system-mode x86-64 emulation across milestones **M0–M5** (protected mode, paging, long-mode system state, unified exception delivery, and an isolated PC chipset/peripheral bus under `src/emu/`), with optional black-box differential verification against Bochs. Floating-point/vector execution (M6: SoftFloat, x87, MMX, SSE, AVX) is explicitly deferred until M0–M5 closes.
- **Related**: `ADR-0112` (offline execution engine), `ADR-0281` (configurable flat memory & write tracking), `ADR-0284`–`ADR-0323` (Phases 2–23), `docs/charter.md` §3 & §5, `docs/design-execution-engine.md` §1.2, `INV-05`, `INV-08`.

## 1. Background and problem

After `ADR-0323` (Phase 23 / `TC-553`), `src/exec.c` has grown to 4,984 lines and implements a substantial 16/32/64-bit integer subset, segmented real mode with A20, IVT interrupts, port/trap host callbacks, CPUID/profile gating, and atomic per-step rollback. However, `docs/design-execution-engine.md` §1.2 explicitly excludes protected mode, paging, PIC/APIC, and long-mode system state.

To validate 32-bit protected-mode and 64-bit long-mode bootloaders and minimal kernels deterministically without requiring external emulators, the project needs a bounded, clean-room system-mode roadmap — without violating `INV-05` (C11 stdlib + CMake only), `INV-08` (cross-platform determinism, no JIT), Apache-2.0 licensing, or `tatum_core` lean embedding.

## 2. Decision

1. **Clean-room pure C11 implementation (no code porting from Bochs or QEMU)**:
   - Normative semantics come exclusively from the Intel SDM (and relevant PC hardware datasheets for chipset devices).
   - Local Bochs (LGPL-2.1+) and QEMU (GPL-2.0) sources may be consulted **read-only** as behavioral/architectural references only; copying or line-by-line translating code from either repository into `tatum` is prohibited to preserve Apache-2.0 compliance.
   - Reference division: Bochs guides CPU/privilege/exception/paging accuracy and serves as the optional black-box differential oracle; QEMU informs minimal C bus/region/IRQ layering concepts only (explicitly excluding TCG/JIT, `setjmp`/`longjmp` unwinding, lazy condition flags, and GLib/QOM).

2. **First delivery boundary is M0–M5 (M6 deferred)**:
   - **M0**: This L3 ADR, contract freeze for expanded CPU state, exception delivery, `step_writes` capacity, and `TatumEmbedCpuState` `struct_size` compatibility.
   - **M1**: Behavior-preserving split of `src/exec.c` into internal C11 translation units (`exec_internal.h`, `exec_core.c`, `exec_decode.c`, `exec_alu.c`, `exec_sys.c`, `exec_string.c`) plus optional Bochs black-box differential harness.
   - **M2**: 32-bit protected mode (`EFLAGS` 32-bit, `CR0`/`CR2`/`CR3`/`CR4`, `GDTR`/`IDTR`/`LDTR`/`TR`, descriptor caches, CPL/RPL/DPL checks, TSS stack switching, unified fault/trap/abort delivery `#DE`–`#AC`, double/triple fault).
   - **M3**: Paging (32-bit 2-level + PSE, PAE, 64-bit 4-level with 4 KiB/2 MiB/1 GiB pages, `U/S`/`R/W`/`WP`/`NX`, `CR2`, transactional `A`/`D` updates participating in `step_writes` rollback, `INVLPG`/`CR3` flush).
   - **M4**: 64-bit long-mode system state (`EFER`, core MSR table, canonical address checks, 64-bit IDT gates, `IST`, `SWAPGS`, `SYSCALL`/`SYSRET`, `SYSENTER`/`SYSEXIT`, `IRETQ`, `PUSHFQ`/`POPFQ`).
   - **M5**: Minimal deterministic PC chipset and peripheral bus under `src/emu/` (8259A PIC, 8254 PIT, 16550 UART, MC146818 CMOS/RTC, 8042 PS/2 + A20, VGA/Bochs VBE framebuffer buffer without GUI, PCI config space, IDE/ATA PIO over caller-supplied memory/callbacks; optional APIC).
   - **Deferred (not in this ADR)**: M6 (SoftFloat C11, x87, MMX, SSE–SSE4.2, AVX/AVX2) and M7 (SMP, AHCI/NVMe, NIC, VMX/SVM, AVX-512).

3. **Architectural isolation (`src/exec_*` pure CPU vs. `src/emu/` device bus)**:
   - `ExecCpu` (`src/exec_*`) remains strictly a pure CPU state machine with no global mutable state, no host wall-clock access, and no device models compiled into `tatum_core`.
   - PC chipset/devices live in an independent module/CMake target (`src/emu/`, `tatum_emu`) wired through explicit C11 function-pointer tables (`read`, `write`, `tick`, `reset`, `user`) attached via `ExecCpu` port/memory/IRQ hooks.
   - All device timers and RTC counters advance deterministically from caller-driven ticks / `cycle_count`, never host wall-clock time (`INV-08`).

4. **Transactional rollback and ABI compatibility**:
   - Every state mutation performed during an instruction step (including page-table `A`/`D` bit updates and exception-frame writes) must either participate in the `step_writes` transaction or be restored from the pre-step snapshot on non-commit exits.
   - `step_writes` capacity/strategy will be finalized in M0 design docs before M2 starts (no silent truncation).
   - `TatumEmbedCpuState` continues to use `struct_size` prefix compatibility for newly appended fields.

5. **Optional Bochs black-box differential verification**:
   - Differential tests comparing `tatum` execution traces against a local Bochs binary are opt-in and return SKIP (`77`) when Bochs is unavailable, keeping CI and fresh clones dependency-free (`INV-05`).
   - On any discrepancy between `tatum` and Bochs, the Intel SDM is authoritative.

6. **Scope amendment (upon acceptance)**:
   - Accepting this ADR authorizes amending `docs/design-execution-engine.md` §1.2 and (where referenced) `docs/charter.md` to carve out deterministic system-mode emulation (`M0–M5`) and the headless `src/emu/` bus.
   - GUI backends, JIT/host code execution (`INV-08`), third-party runtime dependencies (`INV-05`), host filesystem passthrough, and bundled BIOS binaries remain explicit non-goals.

## 3. Alternatives considered and rejected

1. **Port Bochs C++ codebase directly into `tatum`**: rejected — LGPL-2.1+ conflicts with Apache-2.0, C++ and GUI/system dependencies violate `INV-05`, global mutable state breaks reentrancy and `step_writes` rollback, and total code size dwarfs `tatum`'s execution engine.
2. **Port QEMU CPU/TCG core into `tatum`**: rejected — GPL-2.0 conflicts with Apache-2.0; TCG/JIT violates `INV-08`; GLib/QOM violates `INV-05`; `setjmp`/`longjmp` and lazy flags complicate atomic per-step rollback.
3. **Keep M0–M5 devices inside `src/exec.c`**: rejected — mixes CPU instruction semantics with PC chipset state, bloats `tatum_core`, and prevents lightweight CPU-only embedding.
4. **Include M6 (x87/SSE/AVX) in the initial approval scope**: rejected — IEEE-754 SoftFloat and vector families add 8–16+ weeks of orthogonal work not required to boot 32/64-bit integer kernels.

## 4. Consequences

### Positive

- Preserves Apache-2.0 licensing, pure C11 zero-dependency builds (`INV-05`), and cross-platform determinism (`INV-08`).
- Splits `src/exec.c` (4,984 lines) before adding protected-mode, paging, and long-mode complexity.
- Keeps `tatum_core` lean by isolating PC peripherals in `src/emu/`.
- Enables self-contained 16/32/64-bit kernel regression tests with optional Bochs black-box cross-checks.

### Negative

- Clean-room implementation requires substantial engineering effort (estimated 4–6.5 months single-engineer full-time for M0–M5).
- Pure interpretation without JIT will be significantly slower than QEMU/Bochs trace-cache execution (acceptable for regression/debugging/minimal kernel boot; deterministic software TLB can be evaluated post-M5).
- Expanding `ExecCpu` with control registers, descriptor caches, and MSR state increases struct size and snapshot copy cost.

## 5. Review triggers

Revisit this ADR if any of the following occur:
1. A downstream consumer requires x87/SSE/AVX execution before M5 completes (trigger M6 scope ADR).
2. `step_writes` rollback overhead or `ExecCpu` stack/struct size measurably degrades existing `test_exec` or `tatum_embed` performance by more than 2× in Release builds.
3. A single-step pure interpreter cannot boot the target 64-bit test kernel within 60 seconds in Release builds (trigger evaluation of a deterministic, non-JIT software TLB or decode cache).
4. Any proposal arises to bundle third-party BIOS binaries, GUI libraries, or copyleft code (requires a new L3 ADR).

## 6. Verification plan

- **M0 gate**: `ADR-0324` accepted by `funnyddq`; `docs/charter.md`, `docs/design-execution-engine.md`, and `docs/technology-selection.md` updated and passing `python tools/verify.py --gates-only`.
- **M1–M5**: per-milestone TDD unit tests (`test_exec_*`, `test_emu_*`), Debug/Release 0-warning builds, full `python tools/verify.py`, ASan/UBSan checks, and optional Bochs differential traces (SKIP 77 when absent).

## 7. Examples

Positive (clean-room C11 device bus attached via explicit callbacks, no global state):

```c
typedef struct EmuDevOps {
    uint32_t (*read)(void *user, uint64_t addr, int width);
    void (*write)(void *user, uint64_t addr, int width, uint32_t val);
    void (*tick)(void *user, uint64_t cycles);
    void (*reset)(void *user);
} EmuDevOps;

/* Caller owns both ExecCpu and EmuBus; ticks advance deterministically. */
void emu_bus_attach(ExecCpu *cpu, EmuBus *bus);
```

Negative (forbidden copyleft, host-clock, JIT, or global mutable state):

```c
/* WRONG: violates Apache-2.0, INV-05, INV-08, and reentrancy */
#include <glib.h>
#include <time.h>

static ExecCpu g_cpu;
uint64_t read_pit_counter(void) { return (uint64_t)clock(); }
```
