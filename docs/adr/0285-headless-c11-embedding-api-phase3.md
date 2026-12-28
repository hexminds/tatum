---
title: "Headless C11 embedding API Phase 3: port I/O hooks, real-mode traps, IRQ injection, counters, state snapshot (L2)"
adr_id: ADR-0285
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-29
source_of_truth: false
---

# ADR-0285 Headless C11 Embedding API Phase 3: Port I/O Hooks, Real-Mode Traps, IRQ Injection, Counters, State Snapshot (L2)

- **Status**: Accepted (2026-12-29; owner approved via "1 接受")
- **Date**: 2026-12-29
- **Scope**: Public additions to `include/tatum/tatum_embed.h` (port callbacks, trap callback,
  `tatum_embed_cpu_inject_irq`, counters, `TatumEmbedCpuState`/get/set,
  `TATUM_EMBED_EXEC_IRQ_MASKED`); execution engine whitelist and semantics for `IN`/`OUT`,
  `INT n`/`INT3`/`IRET`/`STI`/`CLI`/`SYSCALL`, real-mode IVT frame delivery, IRQ injection,
  instruction/cycle counters and halted enforcement (`src/exec.{h,c}`); unit tests and document
  sync (`docs/design-execution-engine.md` §1.2 non-goals revisited).
- **Related**: `ADR-0281` (Phase 1; D1 defers Phase 3 here), `ADR-0284` (Phase 2; D1 and §5
  review triggers hand `#UD` delivery, ports, traps, IRQ, cycles and snapshot to this ADR),
  `ADR-0112`, `ADR-0269`, `TC-475`, `TC-477`, `TC-478`, INV-01, INV-02, INV-05, INV-06, INV-07,
  INV-08.

## 1. Context and problem

`ADR-0281` D1 defines the headless C11 embedding API in three phases. Phase 1 (`TC-475`,
`tatum_embed`) landed in-memory assembly, one-instruction disassembly and flat-memory execution.
Phase 2 (`TC-477`, `ADR-0284`) added encoding anatomy, CPU-profile gating/`CPUID`, segmented
16-bit real mode and A20. `tatum-playground`'s M3 (peripheral bus: PIT/PIC/keyboard/console)
needs the capabilities both earlier phases deferred:

1. **Port I/O**: `IN`/`OUT` are currently rejected as off-whitelist, so a guest program cannot
   talk to a host peripheral bus (PIT `0x40`–`0x43`, PIC `0x20`/`0x21`, keyboard `0x60`/`0x64`,
   Bochs console `0xE9`). The host bus owns device state; the CPU only needs to route port
   accesses through callbacks.
2. **Traps and the real-mode interrupt frame**: `INT n`, `INT3`, `IRET`, `STI`/`CLI` and
   `SYSCALL` are not in the whitelist. Guest programs install their own real-mode IVT handlers
   (e.g. keyboard IRQ1 → vector 9, timer IRQ0 → vector 8), while DOS-style services (`INT 21h`)
   and 64-bit `SYSCALL` need a host trap hook that can take over without an IVT frame.
3. **IRQ injection**: `tatum-playground`'s PIC/keyboard/PIT model decides which vector to
   deliver; the CPU must accept a vector, honor `IF`, wake `HLT`, push `FLAGS`/`CS`/`IP` through
   the real-mode IVT and report the stack writes to the existing write callback.
4. **Counters**: the WASM adapter currently fakes `step`/`cycle` from its own step counter; the
   engine has no `insn_count`/`cycle_count`.
5. **Bulk state snapshot/restore**: the playground restores registers one call at a time and owns
   its own counters; a single atomic architectural-state struct is needed (memory stays host-owned).

Current tree facts that constrain the design (2026-12-29, after `TC-477` / `d459e838`):

- `exec_step_core` (`src/exec.c:825`) has a 16/32/64-bit integer whitelist; 16-bit prefixes are
  limited to segment overrides in segmented mode (`26/2E/36/3E`), `66`/`67`/`F0`/`F2`/`F3` are
  rejected, and there is no arm for `E4`–`E7`, `EC`–`EF`, `CD`, `CC`, `CF`, `FA`, `FB`, or
  `0F 05`. `HLT` (`F4`) sets `halted`, but only `md.bits == 16` checks it on entry
  (`src/exec.c:868`).
- The per-step write log (`ExecCpu.step_writes`, `n_step_writes`) and commit-only `on_mem_write`
  delivery (`src/exec.c:1303-1353`) already give exact rollback and coalesced change events;
  `in_step` guards re-entrant `exec_step` (`src/exec.c:1356`).
- Segmented 16-bit translation (`seg_lin`, `mem_get_seg`/`mem_put_seg`, `stack_get`/`stack_put`)
  exists (`src/exec.c:295-368`); the IVT at linear `0x00000`–`0x003FF` is ordinary memory.
- `ExecResult` ends at `EXEC_ERR_UD = 6`; `tatum_embed.h` ends at `TATUM_EMBED_EXEC_UD = 6` and
  `TatumEmbedCpu` wraps `ExecCpu` opaquely (`src/tatum_embed.c:371`), with callbacks normalized
  in `norm_cpu_config` and preserved across `tatum_embed_cpu_reset`.
- `docs/design-execution-engine.md` §1.2 still lists "System I/O, interrupts" as a non-goal and
  says "port instructions are always rejected"; `ADR-0281` D1 requires this ADR to revisit that
  boundary explicitly.

This ADR decides the public port/trap/IRQ/counter/snapshot surface and the execution semantics,
and keeps every earlier phase's output bytes and behavior unchanged when the new hooks are unused.

This ADR was drafted as `Proposed` (`version: 0.1`) with `TC-478` (`Draft`) on 2026-12-29 with no
implementation code, then promoted `Proposed` -> `Accepted` (`version: 0.2`) and `TC-478` confirmed
(`Draft` -> `Confirmed`) by owner instruction on 2026-12-29, before any implementation code.

## 2. Decision

All parts are L2: new public header symbols and structs, appended execution result value,
execution-time semantics for new whitelist opcodes, and an explicit amendment of the execution
engine's §1.2 non-goals. The work is split into four independently testable slices under one ADR
and one card.

### D1 — Four slices; protected mode, exceptions and memory snapshot stay out of scope

- **Slice A — port I/O**: `IN`/`OUT` whitelist forms and `TatumEmbedPortInFn`/
  `TatumEmbedPortOutFn` callbacks.
- **Slice B — traps and real-mode interrupt frame**: `INT imm8`, `INT3`, `IRET`, `STI`, `CLI`,
  `SYSCALL`, the `TatumEmbedTrapFn` host override, and real-mode IVT delivery in segmented
  16-bit mode.
- **Slice C — IRQ injection and counters**: `tatum_embed_cpu_inject_irq`, `insn_count`/
  `cycle_count` and their deterministic increment model; halted enforcement in all modes.
- **Slice D — architectural state snapshot/restore**: `TatumEmbedCpuState`,
  `tatum_embed_cpu_state_init`/`get_state`/`set_state`.

Not in this ADR: protected-mode descriptors/IDT/paging; exception/fault delivery through the
IVT (including `#UD`; `EXEC_ERR_UD` keeps returning with zero state change and does not consult
the trap hook); NMI; `SYSENTER`/`SYSEXIT`/`IRETD`; `PUSHF`/`POPF`/`INTO`; `SYSCALL` hardware
side effects (`RCX`/`R11`/`LSTAR`); port `0x92` special-casing (the host's `out` callback may
call `tatum_embed_cpu_set_a20`); memory snapshot (host owns memory via `mem_read`/`mem_write`);
Emscripten/JS glue (stays in `tatum-playground`).

### D2 — Port I/O hooks (Slice A)

Whitelist additions (SDM Vol.2 `IN`/`OUT` pages; NASM 3.02 encodings):

| Opcode | Instruction | Port | Width |
| --- | --- | --- | --- |
| `E4 ib` / `E5 ib` | `IN AL, imm8` / `IN AX|EAX, imm8` | `imm8` zero-extended to 16 bits | 1 / 2 or 4 |
| `E6 ib` / `E7 ib` | `OUT imm8, AL` / `OUT imm8, AX|EAX` | `imm8` zero-extended to 16 bits | 1 / 2 or 4 |
| `EC` / `ED` | `IN AL, DX` / `IN AX|EAX, DX` | low 16 bits of `DX` | 1 / 2 or 4 |
| `EE` / `EF` | `OUT DX, AL` / `OUT DX, AX|EAX` | low 16 bits of `DX` | 1 / 2 or 4 |

Public additions to `<tatum/tatum_embed.h>`:

```c
typedef uint32_t (*TatumEmbedPortInFn)(void *user, uint16_t port, int width);
typedef void (*TatumEmbedPortOutFn)(void *user, uint16_t port, int width, uint32_t value);
void tatum_embed_cpu_set_port_cb(TatumEmbedCpu *cpu, TatumEmbedPortInFn in_fn,
                                 TatumEmbedPortOutFn out_fn, void *user);
```

Rules:

1. Operand width for `E5`/`E7`/`ED`/`EF`: `2` in 16-bit mode, `4` in 32/64-bit modes, `2` when
   the `66` prefix is present; `REX.W` is ignored (no 64-bit port form). `E4`/`E6`/`EC`/`EE` are
   always width `1`. The accumulator is `AL`/`AX`/`EAX` (`gpr[0]` masked to width).
2. `in_fn` is called for `IN` with `(user, port, width)`; its return value is masked to `width`
   bytes and written to the accumulator. `out_fn` is called for `OUT` with
   `(user, port, width, accumulator & width_mask)`. All flags are unchanged.
3. If the callback required by the executed direction is `NULL` (`in_fn` for `IN`, `out_fn` for
   `OUT`), the step returns `EXEC_ERR_UNSUPPORTED` with zero state change. This keeps Phase 2's
   rejection behavior for callers (including `tatum-dbg`) that install no hooks; the two
   callbacks are independent.
4. Callbacks run synchronously on the calling thread after all instruction bytes have been
   validated; `IN`/`OUT` have no post-access failure point, so a failing step never invokes a
   port callback. Re-entrant `step`/`inject_irq`/`reset` from a callback is rejected by the
   existing `in_step` guard; read-only accessors and `tatum_embed_cpu_set_a20` are allowed.
5. `tatum_embed_cpu_set_port_cb` replaces both callbacks and the user pointer atomically;
   `NULL, NULL` clears them; `tatum_embed_cpu_reset` preserves them. `EXEC_ERR_UD` profile gating
   requires only the mode baseline (`IN`/`OUT` exist since 8086).

### D3 — Traps, real-mode interrupt frame and host trap hook (Slice B)

Whitelist additions (SDM Vol.2 `INT n`, `INT3`, `IRET`, `STI`, `CLI`, `SYSCALL`; SDM Vol.1
§6.4 real-mode interrupt handling):

| Opcode | Instruction | Mode |
| --- | --- | --- |
| `CD ib` | `INT imm8` (vector 0–255) | all modes (delivery rules below) |
| `CC` | `INT3` (vector 3) | all modes (delivery rules below) |
| `CF` | `IRET` (16-bit pop of `IP`, `CS`, `FLAGS`) | segmented 16-bit only |
| `FB` / `FA` | `STI` / `CLI` (set / clear `IF`) | all modes |
| `0F 05` | `SYSCALL` | 64-bit only |

Public additions to `<tatum/tatum_embed.h>`:

```c
#define TATUM_EMBED_TRAP_INT 0
#define TATUM_EMBED_TRAP_SYSCALL 1

typedef int (*TatumEmbedTrapFn)(void *user, int kind, int vector);
void tatum_embed_cpu_set_trap_cb(TatumEmbedCpu *cpu, TatumEmbedTrapFn fn, void *user);
```

Rules:

1. **Host override first**: for `INT n`/`INT3`, if `fn != NULL` and
   `fn(user, TATUM_EMBED_TRAP_INT, vector) != 0`, the trap is handled by the host: no stack
   frame, no flag change, `IP` advances past the instruction (`CD ib` is 2 bytes, `CC` is 1
   byte). This works in all modes and lets a host service DOS-style calls (`INT 21h`) without
   an IVT handler.
2. **Default delivery**: if the trap is not handled (no callback or callback returned 0):
   - in segmented 16-bit mode, perform real-mode IVT delivery: push 16-bit `FLAGS`, `CS`, `IP`
     (in that order, high to low) on the `SS` stack, decrement `SP` by 6 (16-bit wrap), clear
     `IF` (bit 9) and `TF` (bit 8), load `IP = word[vector*4]` and `CS = word[vector*4+2]` from
     linear IVT addresses (read from raw memory at `vector*4`/`vector*4+2`, not translated);
   - otherwise (flat mode or 32/64-bit modes) return `EXEC_ERR_UNSUPPORTED` with zero state
     change, preserving Phase 2 behavior.
   Frame/IVT bounds failures return `EXEC_ERR_MEM_RANGE` with full rollback (no writes, no
   callbacks).
3. **`SYSCALL`**: recognized only in 64-bit mode (2 bytes); `fn` is called with
   `(user, TATUM_EMBED_TRAP_SYSCALL, 0)`. If it returns non-zero, `IP` advances past the
   instruction with no register/flag/memory change (no `RCX`/`R11`/`LSTAR` modeling). If `fn`
   is `NULL` or returns 0, the step returns `EXEC_ERR_UNSUPPORTED` with zero state change. In
   16/32-bit modes `0F 05` stays `EXEC_ERR_UNSUPPORTED`.
4. **`IRET`**: segmented 16-bit mode only; otherwise `EXEC_ERR_UNSUPPORTED`. Pops `IP`, `CS`,
   `FLAGS` (16-bit) from the `SS` stack (inverse of delivery), restores all 16 flag bits
   including `IF`/`TF`, and advances `SP` by 6 (16-bit wrap). Bounds failure rolls back fully.
5. **`STI`/`CLI`**: set/clear `IF` in all modes, change no other flag or register, and have no
   delayed-interrupt shadow (the CPU has no pending-interrupt latch; a host IRQ injection after
   `STI` is accepted immediately).
6. **Callback invocation point**: trap callbacks are invoked after all instruction bytes have
   been validated. For `INT`, a callback that returns 0 may observe a vector for a step that
   then fails on frame/IVT bounds; the step still leaves CPU and memory unchanged (the callback
   is a host query, not CPU state).
7. **`#UD`/faults**: unchanged — `EXEC_ERR_UD` returns with zero state change and does not
   consult the trap hook or the IVT (see D1 and §5 review triggers).

### D4 — IRQ injection, halted enforcement and counters (Slice C)

Public additions to `<tatum/tatum_embed.h>`:

```c
#define TATUM_EMBED_EXEC_IRQ_MASKED 7

int tatum_embed_cpu_inject_irq(TatumEmbedCpu *cpu, int vector);
uint64_t tatum_embed_cpu_insn_count(const TatumEmbedCpu *cpu);
uint64_t tatum_embed_cpu_cycle_count(const TatumEmbedCpu *cpu);
```

Rules:

1. **`inject_irq` argument contract**: valid only when `segmented != 0` (16-bit real mode) and
   `0 <= vector <= 255`; returns `-1` for `NULL`, out-of-range vector, or wrong mode with zero
   state change. The host PIC decides which vector is delivered; the CPU has no IRQ lines,
   priorities, or pending queue.
2. **Masked**: if `IF == 0`, returns `TATUM_EMBED_EXEC_IRQ_MASKED` (`= 7`, locked to internal
   `EXEC_ERR_IRQ_MASKED = 7`) with zero state change; a halted CPU stays halted. The caller
   retries after the guest executes `STI`.
3. **Delivery**: if `IF == 1`, performs the same real-mode IVT frame delivery as D3 rule 2
   (push `FLAGS`, `CS`, `IP` on the `SS` stack, clear `IF`/`TF`, load `CS:IP` from the IVT),
   also clears `halted` (waking `HLT`), and returns `TATUM_EMBED_EXEC_OK`. Frame/IVT bounds
   failures return `TATUM_EMBED_EXEC_MEM_RANGE` with full rollback and zero write callbacks.
4. **Write reporting**: delivery writes go through the existing per-step write log and are
   delivered to `on_mem_write` callbacks (coalesced, only on success) even though `inject_irq`
   is not `step()`. Re-entrant `inject_irq`/`step` from a callback is rejected (`in_step`
   guard). `inject_irq` never changes `insn_count` or `cycle_count`.
5. **Halted enforcement in all modes**: `exec_step` returns `EXEC_ERR_HALTED` before fetching
   when `halted` is set, in 16/32/64-bit modes (Phase 2 checked only 16-bit mode, so a 32/64-bit
   program could step past `HLT`). `HLT` itself still advances `IP` past the `HLT` byte.
6. **Counters**: `ExecCpu` gains `uint64_t insn_count; uint64_t cycle_count;`, zeroed by
   `exec_init_mem` (and therefore by `tatum_embed_cpu_reset`) and restored by `set_state`.
   Counters advance only on a successful `exec_step` (never on failed steps or `inject_irq`):
   - `insn_count += 1` per executed instruction (including host-handled traps and `HLT`);
   - `cycle_count += 1` base per instruction, plus `1` per data-memory byte read or written by
     that instruction (ModRM operands, stack, and IVT vector reads during `INT` delivery;
     instruction fetch bytes are not counted), plus `1` per port I/O access (`IN` or `OUT`,
     regardless of width).
   The model is a deterministic, documented approximation (not hardware timing): e.g. `NOP` = 1,
   `MOV r16, imm16` = 1, `MOV [bx], ax` = 3, `PUSH ax` = 3, `IN AL, imm8` = 2, `INT 21h` with
   IVT frame = 1 + 6 (stack bytes) + 4 (IVT bytes) = 11. Accessors return 0 on `NULL`.
   `exec_result_message(EXEC_ERR_IRQ_MASKED)` returns `"interrupt masked by IF=0"`.

### D5 — Architectural state snapshot/restore (Slice D)

Public additions to `<tatum/tatum_embed.h>`:

```c
typedef struct {
    size_t struct_size; /* 0 = current version, or sizeof via init */
    int bits;
    uint64_t ip;
    uint16_t flags;
    uint64_t gpr[16];
    uint16_t seg[4];
    int halted;
    uint64_t insn_count;
    uint64_t cycle_count;
} TatumEmbedCpuState;

void tatum_embed_cpu_state_init(TatumEmbedCpuState *state);
int tatum_embed_cpu_get_state(const TatumEmbedCpu *cpu, TatumEmbedCpuState *state);
int tatum_embed_cpu_set_state(TatumEmbedCpu *cpu, const TatumEmbedCpuState *state);
```

Rules:

1. `tatum_embed_cpu_state_init` zeroes the struct and sets `struct_size = sizeof`.
2. Forward-compatible `struct_size` handling (same convention as `TatumEmbedCpuConfig`,
   `ADR-0269`): `struct_size == 0` means the current size; `> sizeof(TatumEmbedCpuState)` is
   rejected with `-1`; a smaller non-zero size reads/writes only that many leading bytes
   (missing trailing fields read as zero for `set_state`, and are not written by `get_state`).
3. `get_state` copies the architectural state verbatim: `bits`, `ip`, `flags` (low 16 bits),
   `gpr[0..15]` (raw 64-bit slots, not masked, so `CPUID`'s full 32-bit writes in 16-bit mode
   round-trip exactly), `seg[0..3]`, `halted` (0/1), `insn_count`, `cycle_count`. Returns 0 on
   success, `-1` on `NULL` or bad `struct_size`.
4. `set_state` validates `bits == handle bits`, `halted` in `{0,1}`, and rejects `NULL`, bad
   `struct_size`, or calls while a step/callback is in progress (`in_step`), returning `-1` with
   no state change. On success it assigns `ip` (masked to mode width), `flags` (low 16 bits),
   `gpr[0..15]`, `seg[0..3]`, `halted`, `insn_count`, `cycle_count` atomically.
5. Neither function touches memory, `profile`, `segmented`, `a20_enabled`, callbacks,
   `initial_sp`, or the step write log. Memory snapshot/restore remains the host's job through
   `tatum_embed_cpu_mem_read`/`mem_write`.
6. `tatum_embed_cpu_reset` keeps its Phase 1/2 behavior (registers/IP/flags/halted re-initialized,
   RAM kept, config/callbacks preserved) and zeroes both counters.

### D6 — Compatibility and verification

- Existing `tatum`/`tatum-dbg`/`tatum-link`/`tatum-ar`/`tatum-nm` CLIs, stdout/stderr split,
  exit codes, emitted bytes, Goldens and `include/tatum/tatum.h`/`TatumOptions` stay unchanged
  (INV-07, INV-08). `tatum-dbg` uses legacy `exec_init` and installs no callbacks, so `IN`/`OUT`,
  `INT`/`IRET`/`SYSCALL` remain `EXEC_ERR_UNSUPPORTED` there; `STI`/`CLI` become accepted no-ops
  on flags; 32/64-bit `HLT` now returns `EXEC_ERR_HALTED` on the following step (D4 rule 5, an
  INV-01 consistency fix).
- `include/tatum/tatum_embed.h` only gains new symbols, trailing fields and the appended
  `TATUM_EMBED_EXEC_IRQ_MASKED`; existing Phase 1/2 functions keep their signatures and
  semantics. `TATUM_EMBED_EXEC_IRQ_MASKED` is locked to `EXEC_ERR_IRQ_MASKED` by a compile-time
  assertion.
- `docs/design-execution-engine.md` §1.2 is amended: "System I/O, interrupts, protected mode,
  paging" is narrowed to "protected-mode descriptors/IDT/paging, fault/NMI delivery, `#UD` IVT
  delivery"; port I/O through host callbacks and real-mode IVT interrupt/IRQ delivery become
  documented scope (§2, §5, §6, §7, §10). No diagnostic codes are added or changed
  (`src/diag_codes.def` untouched); `docs/zh-Hans/` mirrors are synced in the implementation
  round.
- Verification: unit tests in `tests/unit/test_exec.c` (port forms/widths/DX/imm8/callback
  arguments/NULL-callback rejection/rollback; `INT`/`INT3`/`IRET`/`STI`/`CLI`/`SYSCALL` host
  override and IVT frame layout/push order/flag clearing/stack wrap; `inject_irq` IF masking,
  HLT wake, write-callback delivery, rollback; counter model examples; snapshot round-trip and
  validation; halted enforcement in 32/64-bit modes) and `tests/unit/test_tatum_embed.c`
  (public callbacks through the opaque handle, `inject_irq`/counter/state contract, reset
  preservation, `struct_size` handling). Expected values come from SDM Vol.2 instruction pages,
  SDM Vol.1 §6.4 real-mode interrupt handling, NASM 3.02 encodings and hand derivation; targeted
  `verify.py --only "test_exec|test_tatum_embed"` then full Debug/Release CTest (matrix rows
  "编码器/词法/解析器/执行器核心代码" and "新增/修改 CTest 用例").

## 3. Alternatives and rejection reasons

| Option | Reason for rejection |
| --- | --- |
| A1. Default floating-bus port behavior (`IN` = all ones, `OUT` ignored) when no callback is installed | Changes Phase 2's rejection of `IN`/`OUT` for existing callers and `tatum-dbg`, and hides missing host wiring behind a silent `0xFF` polling loop; requiring the direction's callback keeps backward compatibility and makes wiring explicit |
| A2. Expose `ExecCpu` and let the host implement port/trap logic in the WASM glue | Leaks internal struct layout into the public header (ADR-0281 D2 rejected this for the CPU handle); callbacks keep `TatumEmbedCpu` opaque |
| A3. Route port `0x92` A20 writes inside the engine | Port semantics belong to the host bus; the host `out` callback can call `tatum_embed_cpu_set_a20`; engine special-casing would make `0x92` behave differently with and without callbacks |
| B1. Deliver `INT n` only through host traps (no IVT) | Guest programs install their own IVT handlers (keyboard/timer demos); host override as a first layer plus real-mode IVT delivery covers both teaching programs and DOS-style host services |
| B2. Implement protected-mode IDT/interrupt gates or `SYSENTER`/`IRETD` | Requires descriptors, selectors and privilege levels the engine explicitly does not model (§1.2); real-mode IVT matches the Phase 2 segmented mode |
| B3. Implement `SYSCALL` hardware effects (`RCX`/`R11`/`LSTAR`) | No MSR model exists; a host trap with plain `IP` advance is deterministic and sufficient for teaching workloads |
| B4. Deliver faults (`#UD`, `#DE`, …) through the IVT in this ADR | Fault classification/priority and error-code frames are a separate exception model; Phase 2's `EXEC_ERR_UD` result stays the contract and the host can decide how to react |
| C1. Keep an INTR pin/pending latch inside the CPU | Priority, masking and EOI belong to the host PIC (`tatum-playground`'s `PicDevice`); a single-vector `inject_irq` honoring `IF`/`HLT` is deterministic and easy to test |
| C2. Per-mnemonic cycle timing table | No verified timing data exists in the repo and it would add a large data surface; the 1 + data-byte + port model is reproducible and documented as an approximation |
| C3. Defer halted enforcement in 32/64-bit modes | Inconsistent with 16-bit mode and with `tatum_embed_cpu_halted`; fixing it is small, matches INV-01, and is needed for mode-independent IRQ wake semantics |
| D1. Include memory in the snapshot struct | Copying up to 1 MiB+ per snapshot is expensive and duplicates the host's memory history; the host already reads/writes memory in bulk |
| D2. Keep snapshot/restore as register/flag accessor loops | Works but costs one call per register across the WASM boundary and cannot restore counters atomically; one `struct_size`-guarded struct call is simpler and forward compatible |

## 4. Negative consequences

- `ExecCpu` grows by two callbacks pairs, `insn_count`/`cycle_count` and step accounting fields;
  all consumers rebuild (`src/exec.h` is internal, `TatumEmbedCpu` stays opaque).
- `IN`/`OUT`, `INT`/`IRET`/`SYSCALL` are now accepted in the whitelist depending on mode and
  hooks: the same bytes can be `EXEC_ERR_UNSUPPORTED` (no hook, flat mode), handled (trap hook),
  or delivered through the IVT (segmented mode). Tests and docs must pin each combination.
- Trap callbacks can observe a vector for an `INT` step that then fails on frame/IVT bounds; the
  CPU state and memory still roll back, but a host that logs traps must tolerate this.
- The cycle model is an approximation with no hardware timing claims; consumers must not use it
  for performance measurements.
- 32/64-bit programs that previously stepped past `HLT` now receive `EXEC_ERR_HALTED`; this is
  intentional (INV-01) but is a behavior change for that path.
- Real-mode IVT delivery assumes the IVT lives in raw linear memory at `vector*4` and the stack
  in `SS:SP`; flat-mode or 32/64-bit callers that want traps must use the host trap hook.

## 5. Review triggers

- `tatum-playground` needs protected-mode/IDT interrupt gates, exception/fault delivery through
  the IVT (including `#UD`), NMI, `SYSENTER`/`SYSEXIT`/`IRETD`, `PUSHF`/`POPF`, or `INTO` →
  open a new L2 ADR; do not extend this ADR after `Accepted`.
- Port or trap callbacks need to fail/abort the instruction (e.g. a device error that must fault
  the step) → new ADR adding a status-returning hook contract.
- The cycle model needs verified per-instruction timing or memory-mapped device wait states →
  new ADR with timing data sources.
- Memory snapshot/restore, multi-CPU or threaded stepping, or a serialized state blob for
  save/restore → new ADR.
- `tatum-playground` M3 integration shows the port/trap/IRQ/snapshot surface forces awkward JS
  glue (e.g. callback re-entrancy, 64-bit counter crossing) → revise this ADR while `Proposed`.

## 6. Basis and sources

- `ADR-0281` D1 (Phase 3 scope list, §5 review triggers), D5 (flat memory, write tracking),
  D6 (commit-only coalesced write callbacks, re-entrancy guard).
- `ADR-0284` D1 (Phase 2/3 boundary, `#UD` delivery deferred here), D5 (segmented 16-bit
  translation, A20), §5 review triggers.
- `src/exec.c:21-182,295-368,825-969,1173-1209,1303-1367` (`exec_init_mem`, segmented helpers,
  `exec_step_core` prefix/whitelist arms, `0F` arm, rollback and write-callback commit, `in_step`
  guard); `src/exec.h:59-100` (`ExecResult`, `ExecCpu`).
- `src/tatum_embed.c:371-414,483-561,580-660` (`TatumEmbedCpu`, config normalization, reset
  preservation, step/result wrappers, callback registration).
- `include/tatum/tatum_embed.h:29-36,188-269` (existing result codes, CPU handle surface).
- `docs/design-execution-engine.md` §1.2 (non-goals to amend), §2.2, §5, §6.2/§6.3, §7, §10.
- `tatum-playground` `packages/wasm-bridge/src/io-hooks.ts` (`EngineIoHooks` port/tick/IRQ
  boundary), `.ai/task-cards/TC-006-m3-peripherals.md` (PIT/PIC/keyboard/console ports and
  vectors), `packages/wasm-bridge/src/wasm-loader.ts:183,479` (Phase 3 notes).
- SDM Vol.2 `IN`/`OUT`/`INT n`/`INT3`/`IRET`/`STI`/`CLI`/`SYSCALL`/`HLT` pages; SDM Vol.1 §6.4
  (real-mode interrupt handling); NASM 3.02 encodings.
- `AGENTS.md` §3 (INV-01/02/05/06/07/08), §5 (L2 requires ADR).
