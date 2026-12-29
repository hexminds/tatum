---
title: "Headless C11 embedding API Phase 13: multi-byte NOP (0F 1F /0), CLDEMOTE, 3DNow! PREFETCH and WAIT/FWAIT (L2)"
adr_id: ADR-0295
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-29
source_of_truth: false
---

# ADR-0295 Headless C11 Embedding API Phase 13: multi-byte `NOP` (`0F 1F /0`), `CLDEMOTE`, 3DNow! `PREFETCH` and `WAIT`/`FWAIT` (L2)

- **Status**: Accepted (2026-12-29; owner approved via "确认")
- **Date**: 2026-12-29
- **Scope**: Execution-engine whitelist and semantics for multi-byte `NOP` (`0F 1F /0`),
  `CLDEMOTE` (`0F 1C /0`), 3DNow! `PREFETCH` (`0F 0D /0`), and `WAIT`/`FWAIT` (`9B`) in
  `src/exec.c`, their per-instruction CPU profile gating (`i686`/`cldemote`/`amd3dnow`/
  baseline), unit tests and document sync.
- **Related**: `ADR-0294` (Phase 12), `ADR-0293` (Phase 11), `ADR-0292` (Phase 10),
  `ADR-0289` D5 (`GATE_FEAT`), `ADR-0281`, `TC-492`, INV-01, INV-02, INV-05, INV-06,
  INV-07, INV-08.

## 1. Context and problem

`ADR-0294` (Phase 12) added `ENDBR32`/`64`, `SERIALIZE`, `RDPID`, and `PREFETCH` hints
(`0F 18 /0..3`, `0F 0D /1..2`). Four small, deterministic, non-vector instructions already
fit cleanly into the existing `src/exec.c` dispatch arms with zero new public headers,
`ExecCpu` fields, `TatumEmbedCpuState` fields, result codes, or generated tables:

- **`NOP r/m` (`0F 1F /0`)**: ubiquitous multi-byte alignment padding emitted by
  compilers and linkers in 32/64-bit x86 binaries.
- **`CLDEMOTE m8` (`0F 1C /0`)**: cache-line demote hint, already keyed by
  `CPU_FEAT_CLDEMOTE` in `tools/cpus.dat` and listed in `tools/insns.dat`.
- **3DNow! `PREFETCH m8` (`0F 0D /0`)**: completes the `0F 0D /0..2` prefetch family
  alongside Phase 12's `PREFETCHW` (`/1`) and `PREFETCHWT1` (`/2`), already keyed by
  `CPU_FEAT_AMD3DNOW`.
- **`WAIT`/`FWAIT` (`9B`)**: baseline 8086 synchronization opcode that acts as a
  deterministic no-op in an interpreter without x87 exception state.

## 2. Decision

All parts are L2: new execution-time semantics for whitelist opcodes and per-instruction
CPU profile gating. The work is split into three small slices under one ADR and one card.

### D1 — Three slices; other groups stay out of scope

- **Slice A — Multi-byte `NOP`**: `NOP r/m` (`0F 1F /0`, `mod` 0..3).
- **Slice B — `CLDEMOTE` and `PREFETCH`**: `CLDEMOTE m8` (`0F 1C /0`, `mod != 3`) and
  3DNow! `PREFETCH m8` (`0F 0D /0`, `mod != 3`).
- **Slice C — `WAIT`/`FWAIT`**: `9B` (single-byte no-op).
- **Out of scope**: VEX-encoded GPR instructions (`BMI1`/`BMI2`), `0F 1F /1..7` reserved
  NOP sub-opcodes, `0F 18 /4..7` reserved hint NOPs, `RDFSBASE`/`RDGSBASE`/`WRFSBASE`/
  `WRGSBASE` (would require new `ExecCpu` / `TatumEmbedCpuState` fields), `MONITOR`/`MWAIT`,
  `0F 01` system descriptor instructions, and `#GP(0)` delivery.

### D2 — Slice A: Multi-byte `NOP` (`0F 1F /0`)

| Instruction | Encoding | Form | Gate | Result |
| --- | --- | --- | --- | --- |
| `NOP r/m` | `0F 1F /0` | `mod` 0..3 | `CPU_FEAT_I686` | decode-and-skip no-op (flags unchanged, cycle +1) |

Rules:
1. ModRM-first dispatch: missing ModRM byte returns `EXEC_ERR_TRUNCATED` on every profile.
2. `reg != 0` (including `REX.R`) or `LOCK` (`F0`) returns `EXEC_ERR_UNSUPPORTED` before
   gating.
3. On a profile with `CPU_FEAT_I686` (or `profile == NULL`), `decode_modrm` consumes any
   SIB/displacement bytes (returning `EXEC_ERR_TRUNCATED` if truncated). **No memory access
   or bounds check is performed** (SDM Vol.2 `NOP` does not dereference the effective
   address), no write callback is emitted, `step_data_bytes` stays `0`, flags are unchanged,
   and `cycle_count` advances by `1`.
4. `66` and `REX.W`/`REX.X`/`REX.B` prefixes are accepted and ignored after decoding;
   segment overrides in segmented 16-bit mode are accepted and ignored. `F2`/`F3` prefixes
   return `EXEC_ERR_UNSUPPORTED` (existing `case 0x0F` rule).

### D3 — Slice B: `CLDEMOTE` (`0F 1C /0`) and 3DNow! `PREFETCH` (`0F 0D /0`)

| Instruction | Encoding | Form | Gate | Result |
| --- | --- | --- | --- | --- |
| `CLDEMOTE m8` | `0F 1C /0` | `mod != 3` | `CPU_FEAT_CLDEMOTE` | bounds-checked 1-byte no-op |
| `PREFETCH m8` | `0F 0D /0` | `mod != 3` | `CPU_FEAT_AMD3DNOW` | bounds-checked 1-byte no-op |

Rules:
1. Both arms use ModRM-first dispatch matching Phase 12 `0F 18`/`0F 0D`: missing ModRM byte
   returns `EXEC_ERR_TRUNCATED`; `mod == 3`, unsupported `reg` (including `REX.R`), or
   `LOCK` (`F0`) returns `EXEC_ERR_UNSUPPORTED` before any gate.
2. Bounds check matches `CLFLUSH`/`CLFLUSHOPT`/`CLWB`/`PREFETCH*`: 1-byte `mem_range_ok`
   (segmented 16-bit uses `seg_lin`, flat non-`wrap_64k` checks `rm.addr`), returning
   `EXEC_ERR_MEM_RANGE` with zero state change if out of range.
3. No memory write, no write callback, flags unchanged, `cycle_count` advances by `1`.

### D4 — Slice C: `WAIT`/`FWAIT` (`9B`)

| Instruction | Encoding | Gate | Result |
| --- | --- | --- | --- |
| `WAIT` / `FWAIT` | `9B` | mode baseline (`i8086`+) | no-op (flags unchanged, cycle +1) |

Rules:
1. Single-byte no-op in 16/32/64-bit modes.
2. `LOCK` (`F0`) and `F2`/`F3` prefixes return `EXEC_ERR_UNSUPPORTED`.
3. Flags are unchanged, no memory access, `cycle_count` advances by `1`.

### D5 — Public ABI and generated tables

No public header, `TatumEmbedCpuState` field, `ExecCpu` field, result code, CLI option,
diagnostic code, or generated table changes.

## 3. Alternatives considered and rejected

1. **Include VEX-encoded GPR instructions (`BMI1`/`BMI2`) in Phase 13**: rejected — adding a
   VEX prefix decoder is larger and deserves its own focused ADR/phase.
2. **Bounds-check `0F 1F /0` memory operands**: rejected — per Intel SDM Vol.2 `NOP`, the
   multi-byte NOP never dereferences its memory operand; alignment padding commonly encodes
   arbitrary base/disp combinations such as `0F 1F 84 00 00 00 00 00`.
3. **Add `FSGSBASE` (`RDFSBASE`/`RDGSBASE`/`WRFSBASE`/`WRGSBASE`)**: rejected — `ExecCpu`
   does not model FS/GS base registers, so adding them would expand `ExecCpu` and
   `TatumEmbedCpuState` (public ABI change).
4. **Accept `0F 1F /1..7`**: rejected — only `/0` is the documented `NOP r/m16/32/64` form;
   keeping `/1..7` rejected preserves strict whitelist discipline.

## 4. Consequences

### Positive

- Real compiled 32/64-bit alignment padding (`0F 1F /0`) executes cleanly without
  `EXEC_ERR_UNSUPPORTED`.
- Completes the `0F 0D /0..2` prefetch family (`PREFETCH`, `PREFETCHW`, `PREFETCHWT1`)
  and covers `CLDEMOTE` (`0F 1C /0`) and `WAIT`/`FWAIT` (`9B`).
- Zero ABI or generated-table churn; deterministic across platforms (INV-05/INV-08).

### Negative / Risks

- `WAIT`/`FWAIT` is a no-op because x87 exception state is not modeled.
- `CLDEMOTE` and `PREFETCH` only check 1-byte bounds rather than a full cache line, matching
  `CLFLUSH`/`CLFLUSHOPT`/`CLWB`/`PREFETCH*`.
- `cldemote` is an `[isa]` key in `tools/cpus.dat` without model-row attachments yet;
  attaching it to specific CPU models is outside this L2 card.
