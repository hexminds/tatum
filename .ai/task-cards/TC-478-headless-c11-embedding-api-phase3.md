---
card_id: TC-478
title: Headless C11 embedding API Phase 3 (port I/O hooks, real-mode traps, IRQ injection, counters and state snapshot)
level: L2
status: Done
owner: funnyddq
created: 2026-12-29
confirmed: 2026-12-29
related_adr: [ADR-0285]
related_task: [tatum-playground M3 peripheral bus integration]
related_inv: [INV-01, INV-02, INV-05, INV-06, INV-07, INV-08]
---

# TC-478 Headless C11 Embedding API Phase 3 (`tatum_embed`)

## Goal

A pure C11 consumer (`tatum-playground/wasm/`, Emscripten) linking `tatum_embed` and including
`<tatum/tatum_embed.h>` can, in addition to Phases 1–2 (`TC-475` / `TC-477`):

1. route `IN`/`OUT` port accesses to host callbacks (`tatum_embed_cpu_set_port_cb`) so a guest
   program can talk to PIT/PIC/keyboard/console ports owned by the host bus;
2. execute `INT imm8`/`INT3`/`IRET`/`STI`/`CLI`/`SYSCALL`, with an optional host trap callback
   (`tatum_embed_cpu_set_trap_cb`) and real-mode IVT frame delivery in segmented 16-bit mode;
3. inject an interrupt vector (`tatum_embed_cpu_inject_irq`) that honors `IF`, wakes `HLT`, pushes
   `FLAGS`/`CS`/`IP` through the IVT and reports the stack writes to the write callback;
4. read deterministic `insn_count`/`cycle_count` counters and enforce `HLT` in all modes;
5. snapshot and restore the architectural CPU state atomically (`TatumEmbedCpuState`,
   `get_state`/`set_state`).

Existing Phase 1/2 behavior (assembly, disassembly, anatomy, CPU gating/`CPUID`, segmented
translation/A20, flat memory, write tracking), `tatum`/`tatum-dbg` CLIs, emitted bytes, Goldens
and `TatumOptions` ABI stay unchanged when the new hooks are unused. Protected-mode/IDT, fault
and `#UD` IVT delivery, NMI, `SYSENTER`/`SYSEXIT`, `PUSHF`/`POPF`, `SYSCALL` hardware side
effects and memory snapshot are **out of scope** (ADR-0285 D1).

## Basis

- Specification: `AGENTS.md` §3 INV-01/02/05/06/07/08; `docs/charter.md` §3 Non-goals.
- Design: `docs/design-execution-engine.md` §1–§2.2, §5–§7, §10; `docs/high-level-design.md` §1
  (`tatum_embed`).
- ADR: `ADR-0285` (`Accepted` 2026-12-29 by owner approval; this card `Confirmed` by the same
  owner confirmation).
- Prior ADRs: `ADR-0281` D1/D5/D6 (Phase 3 list, write tracking, commit-only callbacks),
  `ADR-0284` D1/D5 (Phase 2/3 boundary, segmented 16-bit translation), `ADR-0112`, `ADR-0269`.
- Upstream request: `tatum-playground` M3 (TC-006 peripheral bus; `packages/wasm-bridge/src/
  io-hooks.ts` `EngineIoHooks`).

## Change Level and Rationale

`L2`: new public header symbols/types (`TatumEmbedPortInFn`/`OutFn`/`TrapFn`,
`tatum_embed_cpu_set_port_cb`/`set_trap_cb`, `tatum_embed_cpu_inject_irq`,
`TATUM_EMBED_EXEC_IRQ_MASKED`, `insn_count`/`cycle_count` accessors,
`TatumEmbedCpuState`/`state_init`/`get_state`/`set_state`), appended internal `ExecResult` value,
new whitelist opcodes and execution semantics, and an explicit amendment of
`docs/design-execution-engine.md` §1.2 non-goals. Not `L3`: no charter Non-goal, invariant or
`AGENTS.md` red-line change; no third-party dependency; no CLI contract change.

## Design Proposal (mandatory before coding)

Normative decisions are `ADR-0285` D1–D6.

1. **Change points and files**

   Slice A — port I/O:
   - `src/exec.h`: `ExecPortInFn`/`ExecPortOutFn`, `on_port_in`/`on_port_out`/`on_port_user`
     fields on `ExecCpu`, `exec_set_port_cb`.
   - `src/exec.c`: whitelist arms for `E4`–`E7`/`EC`–`EF` (accumulator, imm8/DX port, 1/2/4-byte
     width, `66` handling, `REX.W` ignored); callback invocation after fetch validation;
     `EXEC_ERR_UNSUPPORTED` when the direction's callback is `NULL`.
   - `include/tatum/tatum_embed.h`, `src/tatum_embed.c`: `TatumEmbedPortInFn`/`OutFn`,
     `tatum_embed_cpu_set_port_cb`; preserve callbacks across `tatum_embed_cpu_reset`.

   Slice B — traps and real-mode interrupt frame:
   - `src/exec.h`: `ExecTrapFn`, `on_trap`/`on_trap_user`, `exec_set_trap_cb`.
   - `src/exec.c`: whitelist arms for `CD ib`, `CC`, `CF`, `FA`, `FB`, `0F 05` (64-bit only);
     shared real-mode IVT delivery helper (push `FLAGS`/`CS`/`IP` on `SS` stack, clear `IF`/`TF`,
     read IVT words at `vector*4`/`vector*4+2`, 16-bit wrap, bounds checks + rollback); `IRET`
     pop inverse; host trap override before default delivery.
   - `include/tatum/tatum_embed.h`, `src/tatum_embed.c`: `TATUM_EMBED_TRAP_INT`/
     `TATUM_EMBED_TRAP_SYSCALL`, `TatumEmbedTrapFn`, `tatum_embed_cpu_set_trap_cb`; preserved by
     reset.

   Slice C — IRQ injection, halted enforcement and counters:
   - `src/exec.h`: `EXEC_ERR_IRQ_MASKED = 7`, `insn_count`/`cycle_count`, `exec_inject_irq`,
     counter accessors.
   - `src/exec.c`: `exec_inject_irq` (segmented 16-bit only; `IF == 0` → `EXEC_ERR_IRQ_MASKED`;
     `IF == 1` → IVT delivery + `halted = false` + write-callback commit on success, rollback on
     bounds failure; `in_step` guard); halted check before fetch in all modes; counter commit on
     `EXEC_OK` (`1` base + data-memory bytes + port accesses); `exec_result_message` for the new
     code.
   - `include/tatum/tatum_embed.h`, `src/tatum_embed.c`: `TATUM_EMBED_EXEC_IRQ_MASKED 7` (static
     assert), `tatum_embed_cpu_inject_irq`, `tatum_embed_cpu_insn_count`/`_cycle_count`.

   Slice D — architectural state snapshot/restore:
   - `include/tatum/tatum_embed.h`, `src/tatum_embed.c`: `TatumEmbedCpuState`,
     `tatum_embed_cpu_state_init`/`get_state`/`set_state` with `struct_size` compatibility,
     `bits`/`halted` validation and `in_step` rejection.

   Tests and generated docs:
   - `tests/unit/test_exec.c`: port forms/widths/`DX`/imm8/callback args/`NULL`-callback
     rejection/rollback; `INT`/`INT3`/`IRET`/`STI`/`CLI`/`SYSCALL` host override and IVT frame
     layout/push order/flag clearing/stack wrap; `inject_irq` IF masking, HLT wake, write
     callbacks, rollback; counter model examples; snapshot round-trip/validation; halted
     enforcement in 32/64-bit modes.
   - `tests/unit/test_tatum_embed.c`: public callbacks through the opaque handle, `inject_irq`
     and counter contract, `get_state`/`set_state` including `struct_size` cases, reset
     preservation.
   - `tests/test-cases.cmake` descriptions updated and `docs/test-cases.md` regenerated via
     `python tools/gen_test_docs.py`.

2. **Approach**
   - Ports/traps reuse the existing `ExecCpu` callback pattern (`on_mem_write` + `user`), the
     per-step write log and the `in_step` re-entrancy guard; no heap allocation, no new module.
   - The real-mode IVT frame is one shared helper used by `INT n`/`INT3` default delivery and
     `exec_inject_irq`, implemented with the existing segmented `SS` stack helpers and linear
     IVT reads; bounds are validated before the first write so failures roll back exactly.
   - Counters are accumulated in locals during `exec_step_core` and committed only on `EXEC_OK`;
     data-memory byte counting hooks into the existing `mem_get`/`mem_put`/`mem_get_seg`/
     `mem_put_seg` helpers (not instruction fetch).
   - Snapshot/restore copies the `ExecCpu` architectural fields directly inside `tatum_embed.c`
     (where `TatumEmbedCpu` embeds `ExecCpu`), following the existing `norm_*` `struct_size`
     convention.

3. **Compatibility and impact**
   - Phase 1/2 flat/segmented/A20/anatomy/CPUID behavior, CLI output bytes and Goldens stay
     unchanged; `tatum-dbg` installs no hooks so `IN`/`OUT`/`INT`/`IRET`/`SYSCALL` remain
     `EXEC_ERR_UNSUPPORTED` there.
   - Behavior changes: `STI`/`CLI` become accepted in the whitelist; 32/64-bit `HLT` now returns
     `EXEC_ERR_HALTED` on the following step (INV-01 fix, ADR-0285 D4 rule 5).
   - `ExecCpu` layout grows (internal header); `TatumEmbedCpu` stays opaque; `tatum_embed.h` only
     gains new symbols/structs and the appended `TATUM_EMBED_EXEC_IRQ_MASKED`.
   - Generated files touched: `docs/test-cases.md` (via `gen_test_docs.py`), `.ai` indexes (via
     `tools/gen_ai_index.py`). No `diag_codes.def` change.
   - Controlled docs bumped once each (see Documents to Sync), including the
     `docs/design-execution-engine.md` §1.2 non-goal amendment; zh-Hans mirrors synced or
     baseline-registered.

4. **Rejected alternatives and why**
   - Floating-bus default for `IN`/`OUT` without a callback: breaks Phase 2 rejection and hides
     missing wiring (ADR-0285 A1).
   - Exposing `ExecCpu`/host-side decoding in the glue: leaks internal layout (A2).
   - `INT n` only via host traps, or full IDT/protected-mode delivery: misses guest IVT handlers
     or requires descriptors/paging out of scope (B1, B2).
   - `SYSCALL` hardware effects (`RCX`/`R11`/`LSTAR`): no MSR model (B3).
   - Fault/`#UD` IVT delivery: separate exception model (B4).
   - INTR pin/pending latch in the CPU or per-mnemonic cycle table: host PIC owns arbitration;
     no verified timing data (C1, C2).
   - Memory in the snapshot struct or accessor-loop restore: host owns memory; single struct is
     atomic and cheaper across the WASM boundary (D1, D2).

5. **Verification method**
   - **Slice A**: `test_exec`/`test_tatum_embed` cases with SDM Vol.2 `IN`/`OUT` operands and
     NASM 3.02 encodings: `E4 60` → `in al, 0x60` calls `in_fn(port=0x60, width=1)`; `E5 40` in
     16-bit mode → width 2, port `0x40`; `66 E5 40` in 32-bit mode → width 2; `ED` → port =
     low 16 bits of DX, width 4 in 32/64-bit; `E6`/`E7`/`EE`/`EF` pass masked accumulator;
     missing callback → `EXEC_ERR_UNSUPPORTED` with full snapshot equality; flags unchanged.
   - **Slice B**: SDM Vol.1 §6.4 frame layout: `INT 0x21` (segmented 16-bit, SS:SP =
     0x2000:0xFFF8 after push) writes `[0xFFF2]=IP+2`, `[0xFFF4]=CS`, `[0xFFF6]=FLAGS` (16-bit),
     clears `IF`/`TF`, loads `CS:IP` from linear `0x84`/`0x86`; `INT3` vector 3; host callback
     returning 1 skips frame and advances IP; `IRET` restores flags including `IF`/`TF`;
     `STI`/`CLI` toggle bit 9 only; `SYSCALL` 64-bit handled advances IP by 2 with no register
     change, unhandled → `EXEC_ERR_UNSUPPORTED`, `0F 05` in 32-bit mode unsupported; stack/IVT
     out of range → `EXEC_ERR_MEM_RANGE` with zero writes/callbacks.
   - **Slice C**: `inject_irq` with `IF=0` → `TATUM_EMBED_EXEC_IRQ_MASKED`, unchanged snapshot;
     `IF=1` → frame pushed, `halted` cleared, write callbacks report 6 changed bytes; stack out
     of range → rollback, zero callbacks; invalid vector/wrong mode → `-1`; 32/64-bit `HLT`
     followed by `step` → `EXEC_ERR_HALTED`; counter examples: `NOP` (1/1), `mov [bx],ax`
     (1/3), `push ax` (1/3), `in al,imm8` (1/2), `int 21h` IVT (1/11), failed step (0/0);
     `exec_result_message(EXEC_ERR_IRQ_MASKED)` exact text.
   - **Slice D**: `get_state`/`set_state` round-trip of gpr/ip/flags/seg/halted/counters; bits
     mismatch and bad `halted` → `-1` with no change; `struct_size` 0/small/large handling;
     memory/profile/callbacks/A20 unchanged by `set_state`; `in_step` rejection.
   - **Commands**: targeted `python tools/verify.py --only "test_exec|test_tatum_embed"`; full T3
     `python tools/verify.py` (Debug + Release CTest, matrix rows "编码器/词法/解析器/执行器核心代码"
     and "新增/修改 CTest 用例"); `python tools/gen_test_docs.py --check`;
     `python tools/check_arch_docs.py`; `python tools/format.py --check`;
     `python tools/verify.py --gates-only` after doc closeout.

## Files Allowed to Change (whitelist)

- Slice A: `src/exec.h`, `src/exec.c`, `include/tatum/tatum_embed.h`, `src/tatum_embed.c`
- Slice B: `src/exec.h`, `src/exec.c`, `include/tatum/tatum_embed.h`, `src/tatum_embed.c`
- Slice C: `src/exec.h`, `src/exec.c`, `include/tatum/tatum_embed.h`, `src/tatum_embed.c`
- Slice D: `include/tatum/tatum_embed.h`, `src/tatum_embed.c`
- Tests: `tests/unit/test_exec.c`, `tests/unit/test_tatum_embed.c`, `tests/unit/CMakeLists.txt`
  (only if needed), `tests/test-cases.cmake`, `docs/test-cases.md` (via `gen_test_docs.py` only)
- Docs: `docs/design-execution-engine.md`, `docs/high-level-design.md` (and their
  `docs/zh-Hans/` mirrors or `tests/zh_hans_mirror_baseline.txt`),
  `docs/adr/0285-headless-c11-embedding-api-phase3.md` (status promotion only),
  `docs/adr/README.md` (ADR-0285 status cell and version bump on promotion only)
- AI records: `.ai/task-cards/TC-478-*.md`, `.ai/sessions/` (new file only), `.ai/STATUS.md` /
  `.ai/task-cards/INDEX.md` / `.ai/sessions/INDEX.md` (via `tools/gen_ai_index.py`),
  `.ai/handoff-practices.md` (append-only)

## Explicitly Forbidden

- Implementation code before `ADR-0285` is `Accepted` and this card is `Confirmed`;
  self-promoting ADR/card status; committing/pushing without owner authorization
  (`AGENTS.md` §8–§9).
- Protected-mode descriptors/IDT/paging; exception/fault and `#UD` IVT delivery; NMI;
  `SYSENTER`/`SYSEXIT`/`IRETD`; `PUSHF`/`POPF`/`INTO`; `SYSCALL` hardware side effects
  (`RCX`/`R11`/`LSTAR`); port `0x92` special-casing in the engine; memory snapshot in
  `TatumEmbedCpuState`; `include/tatum/tatum.h` changes; new CLI options; new diagnostic codes;
  Emscripten/JS/GUI dependencies in `tatum`.
- Hand-editing generated artifacts (`docs/test-cases.md`, `.ai` indexes); hand-editing
  `docs/development-status.md`/`development-log.md` on this daily task (TC-474).

## Test Plan (fill in before implementation)

- TDD red first per slice: add the failing unit cases (Slice A ports, Slice B traps/IVT,
  Slice C IRQ/counters/halted, Slice D snapshot), run
  `python tools/verify.py --only "test_exec|test_tatum_embed"`, record the failed check counts
  in this card and the session, then implement green.
  - Slice A red: link failed with undefined `exec_set_port_cb` / `tatum_embed_cpu_set_port_cb`
    (new tests referenced the missing public/internal symbols; 0 test binaries produced).
  - Slice B red: compile failed on `TATUM_EMBED_TRAP_INT` undeclared and implicit
    `tatum_embed_cpu_set_trap_cb`; `test_exec` link failed on `exec_set_trap_cb`.
  - Slice C red: compile failed on `TATUM_EMBED_EXEC_IRQ_MASKED` undeclared and implicit
    `tatum_embed_cpu_inject_irq`/`insn_count`/`cycle_count`/`exec_inject_irq`/counter accessors.
  - Slice D red: compile failed on `TatumEmbedCpuState`/`tatum_embed_cpu_state_init`/
    `get_state`/`set_state` undeclared.
  - Each slice went green with `python tools/verify.py --only "test_exec|test_tatum_embed"`
    before moving to the next slice (0 failures, 0 warnings in the new code).
- Cases: port forms/widths/callbacks/`NULL` rejection; host-handled and IVT-delivered
  `INT`/`INT3`, `IRET`, `STI`/`CLI`, `SYSCALL` handled/unhandled/wrong mode; `inject_irq`
  masked/delivered/woken/rollback; counter model examples; snapshot validation and round-trip;
  32/64-bit halted enforcement.
- Failure paths: truncated port immediate; stack/IVT out-of-range frame delivery; invalid
  `inject_irq` arguments; `set_state` bits/halted/`struct_size`/`in_step` rejection; re-entrant
  calls from callbacks.

## Acceptance

- [x] `ADR-0285` `Accepted` and this card `Confirmed` before any implementation edit
- [x] Red phase recorded per slice, then green: targeted tests + full Debug/Release CTest
- [x] `python tools/verify.py --force`: gates, Debug and Release CTest green, no new warnings
- [x] `tests/test-cases.cmake` + regenerated `docs/test-cases.md` pass `--check`;
      `check_arch_docs.py` passes; `.ai` indexes regenerated
- [x] Byte-identical outputs for existing non-port/non-trap/non-injected paths verified
- [x] Controlled docs bumped once each (`design-execution-engine.md` §1.2 non-goal amendment,
      `high-level-design.md`); zh-Hans mirrors synced or baseline-registered
- [x] Card `Done`, session cites `TC-478`, `handoff-practices.md` updated or explicitly "none"
- [ ] Commit(s) only with owner authorization (`AGENTS.md` §9)

## Documents to Sync

- [x] `docs/design-execution-engine.md` (`+0.1`, 0.11 -> 0.12): §1.2 non-goals amendment,
      §2.3–§2.6 port/trap/IRQ/counter/snapshot semantics, §6 whitelist table + §6.4 additions,
      §7 result code `EXEC_ERR_IRQ_MASKED`, §9 verification row, §10 phased plan
- [x] `docs/high-level-design.md` (`+0.1`, 0.68 -> 0.69): `tatum_embed` Phase 3 surface
- [x] `docs/test-cases.md` (regenerated only)
- [x] `docs/adr/0285-*.md` + `docs/adr/README.md` (already promoted in the confirmation round)
- [x] zh-Hans mirrors of the bumped docs synced (both at 0.12 / 0.69, no baseline entry)

## Actual Changes / Deviations (fill in when done)

- 2026-12-29 draft round: `ADR-0285` (`Proposed`, 0.1) and this `Draft` card created; no
  implementation code. Decisions: port I/O via `set_port_cb` with `NULL`-callback rejection;
  `INT`/`INT3`/`IRET`/`STI`/`CLI`/`SYSCALL` with host trap override and real-mode IVT delivery;
  `inject_irq` honoring `IF`/waking `HLT` with write-callback reporting; `insn_count`/`cycle_count`
  deterministic model (1 base + data-memory bytes + port accesses) and halted enforcement in all
  modes; `TatumEmbedCpuState` architectural snapshot/restore with `struct_size` compatibility.
- 2026-12-29 confirmation round: owner accepted `ADR-0285` (`Proposed` -> `Accepted`, 0.1 -> 0.2)
  and confirmed this card (`Draft` -> `Confirmed`); implementation may start.
- 2026-12-29 implementation round (Slices A–D, red-then-green):
  - `src/exec.h`/`src/exec.c`: port callbacks and `E4`–`E7`/`EC`–`EF` arms; trap callbacks and
    `CD`/`CC`/`CF`/`FA`/`FB`/`0F 05` arms plus shared `ivt_deliver`; `exec_inject_irq`,
    `EXEC_ERR_IRQ_MASKED = 7` + message, `insn_count`/`cycle_count` + accessors, halted check in
    all modes, data-byte/port-access step accounting committed only on `EXEC_OK`; refactored
    commit-time write delivery into `commit_step_writes` shared by step and IRQ injection.
  - `include/tatum/tatum_embed.h`/`src/tatum_embed.c`: `TatumEmbedPortInFn`/`OutFn`/
    `TatumEmbedTrapFn`, trap kind macros, `set_port_cb`/`set_trap_cb`, `inject_irq`, counter
    accessors, `TatumEmbedCpuState` + `state_init`/`get_state`/`set_state`; reset preserves port
    and trap callbacks; static asserts lock trap kinds and `IRQ_MASKED` to `exec.h`.
  - Tests: `test_exec.c` adds `port_io_hooks_and_rejection`, `traps_ivt_and_flags`,
    `irq_injection_and_halted_and_counters`; `test_tatum_embed.c` adds
    `cpu_port_hooks_public_contract`, `cpu_trap_hook_public_contract`,
    `cpu_irq_counters_public_contract`, `cpu_state_snapshot_and_restore`.
  - Deviations:
    1. Card verification note wrote "SS:SP = 0x2000:0xFFF8 after push" together with write
       addresses `[0xFFF2..0xFFF7]`; implemented standard SDM push order (`FLAGS`, `CS`, `IP`)
       so initial `SP=0xFFF8` yields final `SP=0xFFF2` and writes at `0xFFF2..0xFFF7`. Tests
       pin that derivation.
    2. `get_state` keeps the caller's smaller non-zero `struct_size` value in the output struct
       (instead of overwriting it with `sizeof`) so the header field matches the prefix written.
    3. `ivt_deliver` counts the 4 raw IVT bytes as data bytes in addition to the 6 stack bytes
       written through `mem_put_seg`, giving `int 21h` = 1 + 6 + 4 = 11 cycles.
    4. `exec_set_port_cb`/`exec_set_trap_cb`/`state_init` are NULL-safe no-ops (not specified,
       follows existing adapter style).
  - Verification: per-slice red recorded above; targeted `verify.py --only
    "test_exec|test_tatum_embed"` green; full `python tools/verify.py --force` green; docs/gates
    green (see session `SESSION-20261229-12`).
