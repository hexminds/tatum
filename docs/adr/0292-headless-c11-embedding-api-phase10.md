---
title: "Headless C11 embedding API Phase 10: 0F AE fences/cache/MXCSR and POPCNT/TZCNT/LZCNT/MOVBE (L2)"
adr_id: ADR-0292
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-29
source_of_truth: false
---

# ADR-0292 Headless C11 Embedding API Phase 10: `0F AE` Fences/Cache/MXCSR and `POPCNT`/`TZCNT`/`LZCNT`/`MOVBE` (L2)

- **Status**: Accepted (2026-12-29; owner approved via "批准")
- **Date**: 2026-12-29
- **Scope**: Execution-engine whitelist and semantics for `LFENCE`/`MFENCE`/`SFENCE`, `CLFLUSH`,
  `LDMXCSR`/`STMXCSR`, `POPCNT`, `TZCNT`, `LZCNT` and `MOVBE` in `src/exec.c`, their
  per-instruction CPU profile gating (`sse`/`sse2`/`popcnt`/`bmi1`/`abm`/`movbe`), unit tests
  and document sync.
- **Related**: `ADR-0291` §5 review triggers (remaining `0F AE` members, `MOVBE`/`POPCNT`/
  `LZCNT`), `ADR-0291` D4 (ModRM-first gating for `0F AE`), `ADR-0290` D4.2, `ADR-0289` D2 rule
  4 / D5 (`GATE_FEAT`), `ADR-0288` D4, `ADR-0286` D4 (`raise_ud`), `ADR-0281` D1/D5/D6,
  `TC-488`, INV-01, INV-02, INV-05, INV-06, INV-07, INV-08.

## 1. Context and problem

`ADR-0291` (Phase 9) landed `RDTSC`/`RDTSCP`/`RDPMC`, `PAUSE`, `UD2`, `XGETBV`/`XSETBV`,
`SYSENTER`/`SYSEXIT` and `FXSAVE`/`FXRSTOR`, and its §5 review triggers explicitly name two
remaining cohesive instruction groups:

1. **The remaining core `0F AE` members** (`LFENCE`, `MFENCE`, `SFENCE`, `CLFLUSH`, `LDMXCSR`,
   `STMXCSR`). `src/exec.c` already dispatches `0F AE` (`FXSAVE`/`FXRSTOR`), rejecting `/2../7`
   before the gate.
2. **Bit-manipulation and byte-swap GPR data instructions** (`POPCNT`, `TZCNT`, `LZCNT`,
   `MOVBE`). All four operate solely on GPRs and memory with no vector/FPU register file.

The assembler already accepts all ten mnemonics with profile gating from `tools/insns.dat`,
and all required feature bits already exist in `src/lang_cpu_tables.h`:

- `CPU_FEAT_SSE` (bit 11) for `LDMXCSR`/`STMXCSR`
- `CPU_FEAT_SSE2` (bit 12) for `LFENCE`/`MFENCE`/`SFENCE`/`CLFLUSH`
- `CPU_FEAT_POPCNT` (bit 18) for `POPCNT`
- `CPU_FEAT_MOVBE` (bit 19) for `MOVBE`
- `CPU_FEAT_ABM` (bit 20) for `LZCNT`
- `CPU_FEAT_BMI1` (bit 24) for `TZCNT`

No new `CpuDef` key, generated table, public header, `TatumEmbedCpuState` field, `ExecCpu`
field, result code, CLI option or diagnostic code is needed.

## 2. Decision

All parts are L2: new execution-time semantics for whitelist opcodes, relaxed `F3 0F` prefix
handling for `B8`/`BC`/`BD`, and per-instruction profile gates that change observable behavior
for profiles lacking the corresponding keys. The work is split into two independently testable
slices under one ADR and one card.

### D1 — Two slices; other groups stay out of scope

- **Slice A — remaining core `0F AE` members**: `LFENCE` (`0F AE E8`), `MFENCE` (`0F AE F0`),
  `SFENCE` (`0F AE F8`), `CLFLUSH m` (`0F AE /7`), `LDMXCSR m32` (`0F AE /2`) and `STMXCSR m32`
  (`0F AE /3`).
- **Slice B — bit-manipulation and byte-swap GPR instructions**: `POPCNT` (`F3 0F B8 /r`),
  `TZCNT` (`F3 0F BC /r`), `LZCNT` (`F3 0F BD /r`) and `MOVBE` (`0F 38 F0 /r`, `0F 38 F1 /r`).
- **Out of scope**: `FCMOVcc`, `CRC32` (`F2 0F 38 F0/F1`), `CLFLUSHOPT`/`CLWB`/`XSAVE`, other
  `0F 01` system forms (`SGDT`/`SIDT`/`LGDT`/`LIDT`/`SMSW`/`LMSW`/`INVLPG`/`SWAPGS`), `CPUID`
  leaf extensions, real MXCSR state modeling, and `#GP(0)` delivery.

### D2 — Slice A: `0F AE` fences, `CLFLUSH` and `LDMXCSR`/`STMXCSR`

Extends the existing ModRM-first `if (cc == 0xAE)` arm in `src/exec.c` (same ModRM-first
precedence as `ADR-0291` D4 rule 1):

| Instruction | Encoding | Form | Gate | Result |
| --- | --- | --- | --- | --- |
| `LFENCE` | `0F AE E8` | `mod==3, reg==5, rm==0` | `CPU_FEAT_SSE2` | no-op fence (all modes) |
| `MFENCE` | `0F AE F0` | `mod==3, reg==6, rm==0` | `CPU_FEAT_SSE2` | no-op fence (all modes) |
| `SFENCE` | `0F AE F8` | `mod==3, reg==7, rm==0` | `CPU_FEAT_SSE2` | no-op fence (all modes) |
| `CLFLUSH m` | `0F AE /7` | `mod!=3, reg==7` | `CPU_FEAT_SSE2` | bounds-checked memory no-op |
| `LDMXCSR m32` | `0F AE /2` | `mod!=3, reg==2` | `CPU_FEAT_SSE` | read & discard 4 bytes |
| `STMXCSR m32` | `0F AE /3` | `mod!=3, reg==3` | `CPU_FEAT_SSE` | write canonical `0x00001F80` |

Rules:

1. **ModRM dispatch**: `mod = (mb >> 6) & 3`, `reg = ((mb >> 3) & 7) | (md.rex_r ? 8 : 0)`,
   `rm = (mb & 7) | (md.rex_b ? 8 : 0)`. Unmatched patterns (e.g. `REX.R` set, `reg == 4`,
   `mod == 3` with `reg == 0..3`, or `mod == 3` with `reg == 5..7` and `rm != 0`) return
   `EXEC_ERR_UNSUPPORTED` before any gate.
2. **Fences**: `LFENCE`/`MFENCE`/`SFENCE` are no-ops in the single-threaded interpreter; flags
   unchanged, cycle increment 1.
3. **`CLFLUSH`**: decodes the ModRM memory operand, checks bounds for 1 byte (flat:
   `mem_range_ok(c, rm.addr, 1)` unless `wrap_64k`; segmented 16-bit: `seg_lin` +
   `mem_range_ok(..., 1)`), returns `EXEC_ERR_MEM_RANGE` if out of range, otherwise no-op;
   flags unchanged, cycle increment 1.
4. **`LDMXCSR` / `STMXCSR`**: consistent with `FXSAVE`/`FXRSTOR` (`ADR-0291` D4), no MXCSR
   state field is added. `STMXCSR` writes little-endian `0x00001F80` (default masked MXCSR)
   through the write log; `LDMXCSR` reads and discards 4 bytes with full bounds checking
   (segmented 16-bit wraps offset mod 65536). Both leave flags unchanged and add 4 data bytes
   to `step_data_bytes` (cycle = `1 + 4 = 5`).
5. **`FXSAVE`/`FXRSTOR` unchanged**: `reg == 0` and `reg == 1` keep their exact Phase 9
   behavior (`CPU_FEAT_FXSR`, memory only, 512 bytes).

### D3 — Slice B: `POPCNT`, `TZCNT`, `LZCNT` and `MOVBE`

#### 1. `F3 0F` prefix relaxation

In `src/exec.c` right after `FETCH8(op)`:
- Allow `op == 0x0F && md.rep == 1` through the top-level REP check.
- Inside `case 0x0F`, right after `FETCH8(cc)`: reject `md.rep != 0` unless
  `md.rep == 1 && (cc == 0xB8 || cc == 0xBC || cc == 0xBD)`.
- This keeps `F2 0F *` (including `CRC32`), `F3 0F` on all other opcodes, and `0F B8` without
  `F3` returning `EXEC_ERR_UNSUPPORTED`.
- `0F BC` / `0F BD` without `F3` remain `BSF` / `BSR` (`CPU_FEAT_I386`) unchanged.

#### 2. Semantics and flags

Operand width `md.width` is 2, 4, or 8 bytes (from `bits` + `66` + `REX.W`), `nbits = md.width * 8`.
32-bit register writes in 64-bit mode follow the engine-wide convention (`op_set`, preserving
upper 32 bits, matching `BSF`/`BSR`/`RDTSC`).

| Instruction | Encoding | Gate | Result | Flags |
| --- | --- | --- | --- | --- |
| `POPCNT r, r/m` | `F3 0F B8 /r` | `CPU_FEAT_POPCNT` | count of 1-bits in `src` | `ZF=(res==0)`, `CF=OF=SF=AF=PF=0` |
| `TZCNT r, r/m` | `F3 0F BC /r` | `CPU_FEAT_BMI1` | trailing zero count (`nbits` if `src==0`) | `CF=(src==0)`, `ZF=(res==0)`, `OF=SF=AF=PF=0` |
| `LZCNT r, r/m` | `F3 0F BD /r` | `CPU_FEAT_ABM` | leading zero count (`nbits` if `src==0`) | `CF=(src==0)`, `ZF=(res==0)`, `OF=SF=AF=PF=0` |
| `MOVBE r, m` | `0F 38 F0 /r` | `CPU_FEAT_MOVBE` | byte-swap `m` -> `r` (mem only) | unchanged |
| `MOVBE m, r` | `0F 38 F1 /r` | `CPU_FEAT_MOVBE` | byte-swap `r` -> `m` (mem only) | unchanged |

3. **`0F 38` dispatch**: fetches the third opcode byte `op3` (`NEED(1)`; missing byte returns
   `EXEC_ERR_TRUNCATED`). Only `op3 == 0xF0` and `op3 == 0xF1` are accepted; any other `op3`
   returns `EXEC_ERR_UNSUPPORTED` before the gate. After `GATE_FEAT(CPU_FEAT_MOVBE)` and
   `DECODE_RM()`, `rm.mod == 3` returns `EXEC_ERR_UNSUPPORTED` (memory operand only).
4. **`LOCK` prefix**: `lock_0f_allowed` stays unchanged, so `LOCK` on `0F AE`, `0F B8`,
   `0F BC`, `0F BD`, and `0F 38` returns `EXEC_ERR_UNSUPPORTED`.

### D4 — Profile gating summary

All gates use the existing `GATE_FEAT(...)` macro:
- `LDMXCSR`/`STMXCSR`: `CPU_FEAT_SSE`
- `LFENCE`/`MFENCE`/`SFENCE`/`CLFLUSH`: `CPU_FEAT_SSE2`
- `POPCNT`: `CPU_FEAT_POPCNT`
- `TZCNT`: `CPU_FEAT_BMI1`
- `LZCNT`: `CPU_FEAT_ABM`
- `MOVBE`: `CPU_FEAT_MOVBE`

## 3. Rejected alternatives

| Alternative | Reason rejected |
| --- | --- |
| A1. Add an `mxcsr` field to `ExecCpu` / `TatumEmbedCpuState` | Public snapshot ABI change for no integer-execution gain; canonical `0x00001F80` matches `FXSAVE` (`ADR-0291` A3/A6) |
| A2. Leave `LDMXCSR`/`STMXCSR` out and only add fences + `CLFLUSH` | Including them completes the core `0F AE` group in one pass with trivial, deterministic semantics |
| A3. Also add `CRC32` (`F2 0F 38 F0/F1`) in Phase 10 | Requires relaxing `F2 0F` prefix handling and byte-width operand paths (`r32, r/m8`); better kept in its own ADR if requested |
| A4. Deliver `#GP(0)` for invalid `LDMXCSR` reserved bits | No `#GP` fault model exists (`ADR-0291` A4) |
| A5. Zero-extend 32-bit `POPCNT`/`TZCNT`/`LZCNT`/`MOVBE` in 64-bit mode | Engine-wide convention (`op_set`, `ADR-0289` D2 rule 4) keeps upper 32 bits for 32-bit writes |

## 4. Negative consequences

- `LDMXCSR` discards the value, so a subsequent `STMXCSR` or `FXSAVE` always reports the
  canonical `0x00001F80`.
- `0F AE` and `0F 38` deviate from gate-before-ModRM/op3 precedence: missing ModRM/op3 returns
  `EXEC_ERR_TRUNCATED` and unsupported sub-opcodes return `EXEC_ERR_UNSUPPORTED` on every
  profile.
- `POPCNT`/`TZCNT`/`LZCNT`/`MOVBE` 32-bit writes in 64-bit mode keep upper 32 bits (engine
  convention).
- Any existing negative fixture asserting `0F AE E8`/`F0`/`F8`, `F3 0F B8`/`BC`/`BD`, or
  `0F 38 F0`/`F1` is `EXEC_ERR_UNSUPPORTED` will need updating if encountered during TDD.

## 5. Review triggers

- A consumer needs real `MXCSR` storage or `#GP(0)` validation -> new L2 ADR (public header
  change).
- A consumer needs `CRC32` (`F2 0F 38 F0/F1`), `FCMOVcc`, or other `0F 38`/`0F 3A` integer
  instructions -> new L2 ADR.
- A consumer needs `0F 01` system forms (`SGDT`/`SIDT`/`LGDT`/`LIDT`/`SMSW`/`LMSW`/`INVLPG`/
  `SWAPGS`) or `CPUID` leaf extensions -> new L2 ADR.

## 6. Basis and sources

- `ADR-0291` §5 review triggers and D4 (ModRM-first `0F AE` dispatch).
- `src/exec.c`: top-level REP check (lines 1618-1639), `lock_0f_allowed` (lines 1045+),
  `BSF`/`BSR` (lines 2814-2843), `0F AE` (lines 3145-3222).
- `src/lang_cpu_tables.h`: `CPU_FEAT_SSE` (11), `CPU_FEAT_SSE2` (12), `CPU_FEAT_POPCNT` (18),
  `CPU_FEAT_MOVBE` (19), `CPU_FEAT_ABM` (20), `CPU_FEAT_BMI1` (24), `CPU_FEAT_FXSR` (50).
- `tools/insns.dat`: `clflush`, `lfence`, `mfence`, `sfence`, `ldmxcsr`, `stmxcsr`, `popcnt`,
  `tzcnt`, `lzcnt`, `movbe`.
- Intel SDM Vol.2 entries for `LFENCE`, `MFENCE`, `SFENCE`, `CLFLUSH`, `LDMXCSR`, `STMXCSR`,
  `POPCNT`, `TZCNT`, `LZCNT`, `MOVBE`.
- `AGENTS.md` §3 (INV-01/02/05/06/07/08), §5 (L2 requires ADR).
