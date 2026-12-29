---
title: "Headless C11 embedding API Phase 12: ENDBR32/64 (CET), SERIALIZE, RDPID and PREFETCH hints (L2)"
adr_id: ADR-0294
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-29
source_of_truth: false
---

# ADR-0294 Headless C11 Embedding API Phase 12: `ENDBR32`/`ENDBR64` (CET), `SERIALIZE`, `RDPID` and `PREFETCH` hints (L2)

- **Status**: Accepted (2026-12-29; owner approved via "批准")
- **Date**: 2026-12-29
- **Scope**: Execution-engine whitelist and semantics for `ENDBR64`/`ENDBR32`, `SERIALIZE`,
  `RDPID`, and `PREFETCHNTA`/`T0`/`T1`/`T2`/`PREFETCHW`/`PREFETCHWT1` in `src/exec.c`, their
  per-instruction CPU profile gating (`cet`/`serialize`/`rdpid`/`sse`/`prefetchw`/
  `prefetchwt1`), unit tests and document sync.
- **Related**: `ADR-0293` (Phase 11), `ADR-0292` (Phase 10), `ADR-0291` D3/D4 (ModRM-first
  gating for `0F 01` and `0F AE`), `ADR-0290` D4.2 (ModRM-first gating for `0F C7`),
  `ADR-0289` D5 (`GATE_FEAT`), `ADR-0281`, `TC-490`, INV-01, INV-02, INV-05, INV-06,
  INV-07, INV-08.

## 1. Context and problem

`ADR-0293` (Phase 11) completed `CLFLUSHOPT`/`CLWB`, `CRC32`, and `ADCX`/`ADOX`. Several
small, high-value, non-vector instructions already present in `tools/insns.dat` fit cleanly
into the existing `0F 01`, `0F C7`, `0F 18`, `0F 0D`, and `F3 0F` dispatch arms with zero
new public ABI, `ExecCpu` fields, `TatumEmbedCpuState` fields, result codes, or generated
tables:

- `CPU_FEAT_CET` (bit 49) for `ENDBR64`/`ENDBR32` (`F3 0F 1E FA`/`FB`) — ubiquitous CET
  indirect-branch landing pads in modern x86/x86-64 binaries.
- `CPU_FEAT_SERIALIZE` (bit 107) for `SERIALIZE` (`0F 01 E8`) — deterministic ordering
  barrier no-op.
- `CPU_FEAT_RDPID` (bit 58) for `RDPID r32/r64` (`F3 0F C7 /7`) — deterministic
  `IA32_TSC_AUX` read returning `0`, matching Phase 9 `RDTSCP`'s `ECX = 0`.
- `CPU_FEAT_SSE` (bit 11) for `PREFETCHNTA`/`T0`/`T1`/`T2` (`0F 18 /0..3`),
  `CPU_FEAT_PREFETCHW` (bit 54) for `PREFETCHW` (`0F 0D /1`), and
  `CPU_FEAT_PREFETCHWT1` (bit 55) for `PREFETCHWT1` (`0F 0D /2`) — bounds-checked cache
  prefetch hints matching `CLFLUSH`/`CLFLUSHOPT`/`CLWB`.

## 2. Decision

All parts are L2: new execution-time semantics for whitelist opcodes, relaxed `F3 0F` prefix
handling strictly for `cc == 0x1E` (`ENDBR32`/`64`) and `cc == 0xC7` (`RDPID`), and
per-instruction profile gates. The work is split into three small slices under one ADR and
one card.

### D1 — Three slices; other groups stay out of scope

- **Slice A — CET landing pads and `SERIALIZE`**: `ENDBR64` (`F3 0F 1E FA`), `ENDBR32`
  (`F3 0F 1E FB`), `SERIALIZE` (`0F 01 E8`).
- **Slice B — `RDPID`**: `RDPID r32/r64` (`F3 0F C7 /7`, `mod == 3`).
- **Slice C — `PREFETCH` hints**: `PREFETCHNTA`/`T0`/`T1`/`T2` (`0F 18 /0..3`),
  `PREFETCHW` (`0F 0D /1`), `PREFETCHWT1` (`0F 0D /2`).
- **Out of scope**: VEX-encoded GPR instructions (`BMI1`/`BMI2`), multi-byte `NOP r/m`
  (`0F 1F /0`), `0F 01` system descriptor forms (`SGDT`/`SIDT`/`LGDT`/`LIDT`/`SMSW`/`LMSW`/
  `INVLPG`/`SWAPGS`), shadow-stack CET instructions, and `#GP(0)` delivery.

### D2 — `F3 0F` prefix relaxation

Inside `case 0x0F`, right after `FETCH8(cc)`: allow:
- `md.rep == 0`
- `md.rep == 1 && (cc == 0xB8 || cc == 0xBC || cc == 0xBD || cc == 0x38 || cc == 0x1E || cc == 0xC7)`
- `md.rep == 2 && cc == 0x38`

All other `F2 0F *` and `F3 0F *` stay `EXEC_ERR_UNSUPPORTED`. Inside `cc == 0xC7`, `F3` is
accepted only for `reg == 7 && mod == 3` (`RDPID`); `F3 0F C7 /1` (`CMPXCHG8B/16B`),
`F3 0F C7 /6` (`RDRAND`), and memory `F3 0F C7 /7` return `EXEC_ERR_UNSUPPORTED`.

### D3 — Slice A: `ENDBR64`, `ENDBR32` and `SERIALIZE`

| Instruction | Encoding | Gate | Result |
| --- | --- | --- | --- |
| `ENDBR64` | `F3 0F 1E FA` | `CPU_FEAT_CET` | no-op (flags unchanged, cycle +1) |
| `ENDBR32` | `F3 0F 1E FB` | `CPU_FEAT_CET` | no-op (flags unchanged, cycle +1) |
| `SERIALIZE` | `0F 01 E8` | `CPU_FEAT_SERIALIZE` | no-op (flags unchanged, cycle +1) |

Rules:
1. `0F 1E` requires `md.rep == 1` (`F3`) and `mb == 0xFA` or `0xFB`; all other forms
   return `EXEC_ERR_UNSUPPORTED` before any gate.
2. `ENDBR64`/`ENDBR32` accept no `LOCK` (`F0`) prefix and behave as single-threaded no-ops
   with flags unchanged in all modes (16/32/64-bit, matching SDM NOP-space behavior on
   non-CET/inactive-IBT CPUs and keeping the interpreter deterministic).
3. `SERIALIZE` is added to the existing ModRM-first `if (cc == 0x01)` arm
   (`mod == 3 && reg == 5 && rm == 0`, i.e., `0xE8` with no `REX.R`/`REX.B`).

### D4 — Slice B: `RDPID`

| Instruction | Encoding | Mode | Gate | Result |
| --- | --- | --- | --- | --- |
| `RDPID r32` | `F3 0F C7 /7` (`mod == 3`) | 32 | `CPU_FEAT_RDPID` | `r32 = 0`, flags unchanged |
| `RDPID r64` | `F3 0F C7 /7` (`mod == 3`) | 64 | `CPU_FEAT_RDPID` | `r64 = 0`, flags unchanged |

Rules:
1. `RDPID` writes `0` (matching Phase 9 `RDTSCP`'s deterministic `IA32_TSC_AUX` value of
   `0`) via `reg_set(cpu, rm.rm, md.bits == 64 ? 8 : 4, 0)`.
2. In 16-bit mode, `F3 0F C7 /7` returns `EXEC_ERR_UNSUPPORTED` before the gate.
3. `REX.B` extended registers (`r8..r15`) are supported. `66` and `REX.W` are ignored for
   width (32-bit in 32-bit mode, 64-bit in 64-bit mode per SDM Vol.2 `RDPID`).
4. `LOCK` (`F0`) is rejected.

### D5 — Slice C: `PREFETCH` hints

| Instruction | Encoding | Form | Gate | Result |
| --- | --- | --- | --- | --- |
| `PREFETCHNTA m` | `0F 18 /0` | `mod != 3` | `CPU_FEAT_SSE` | bounds-checked 1-byte no-op |
| `PREFETCHT0 m` | `0F 18 /1` | `mod != 3` | `CPU_FEAT_SSE` | bounds-checked 1-byte no-op |
| `PREFETCHT1 m` | `0F 18 /2` | `mod != 3` | `CPU_FEAT_SSE` | bounds-checked 1-byte no-op |
| `PREFETCHT2 m` | `0F 18 /3` | `mod != 3` | `CPU_FEAT_SSE` | bounds-checked 1-byte no-op |
| `PREFETCHW m` | `0F 0D /1` | `mod != 3` | `CPU_FEAT_PREFETCHW` | bounds-checked 1-byte no-op |
| `PREFETCHWT1 m` | `0F 0D /2` | `mod != 3` | `CPU_FEAT_PREFETCHWT1` | bounds-checked 1-byte no-op |

Rules:
1. Both `0F 18` and `0F 0D` use ModRM-first dispatch: missing ModRM byte returns
   `EXEC_ERR_TRUNCATED`; `mod == 3`, unsupported `reg` (including `REX.R`), or `LOCK` (`F0`)
   returns `EXEC_ERR_UNSUPPORTED` before any gate.
2. Bounds check matches `CLFLUSH`/`CLFLUSHOPT`/`CLWB`: 1-byte `mem_range_ok` (segmented
   16-bit uses `seg_lin`, flat non-`wrap_64k` checks `rm.addr`), returning
   `EXEC_ERR_MEM_RANGE` if out of range.
3. Flags are unchanged and cycle increment is 1.

## 3. Rejected alternatives

| Alternative | Reason rejected |
| --- | --- |
| A1. Implement `BMI1`/`BMI2` VEX GPR instructions in Phase 12 | Requires introducing a full 2/3-byte VEX prefix parser in `src/exec.c`; better as its own focused ADR/phase |
| A2. Return `EXEC_ERR_UNSUPPORTED` for `ENDBR32`/`64` when `profile` lacks `cet` | Consistent with existing `GATE_FEAT` policy: too-old profile returns `#UD` (`EXEC_ERR_UD` or vector-6 `EXEC_ERR_FAULT`) |
| A3. Treat `PREFETCH*` as unchecked no-ops ignoring invalid addresses | Diverges from `CLFLUSH`/`CLFLUSHOPT`/`CLWB` (`ADR-0292`/`ADR-0293`) which bounds-check 1 byte in flat/segmented embedding mode |
| A4. Return a non-zero synthetic `IA32_TSC_AUX` for `RDPID` | Would contradict Phase 9 `RDTSCP` which already defines `ECX = 0` |

## 4. Negative consequences

- `0F 01`, `0F 18`, `0F 0D`, and `0F C7` keep ModRM-first dispatch: missing ModRM returns
  `EXEC_ERR_TRUNCATED` and invalid sub-opcodes return `EXEC_ERR_UNSUPPORTED` on every
  profile.
- `ENDBR32`/`64` and `SERIALIZE` do not model hardware IBT state machines or pipeline
  serialization.
- `PREFETCH*` hints do not model cache lines or prefetch buffers.

## 5. Review triggers

- A consumer needs VEX-encoded GPR instructions (`BMI1`/`BMI2`) -> new L2 ADR.
- A consumer needs multi-byte `NOP r/m` (`0F 1F /0`) or `0F 01` system forms -> new L2 ADR.
- A consumer needs configurable `IA32_TSC_AUX` shared by `RDTSCP` and `RDPID` -> new L2 ADR.

## 6. Basis and sources

- `ADR-0291` D3/D4, `ADR-0292`, `ADR-0293`.
- `src/exec.c`: `case 0x0F` prefix check (line 2685), `0F C7` dispatch (line 3015),
  `0F 01` dispatch (line 3176), `0F AE` dispatch (line 3311).
- `src/lang_cpu_tables.h`: `CPU_FEAT_SSE` (11), `CPU_FEAT_CET` (49),
  `CPU_FEAT_PREFETCHW` (54), `CPU_FEAT_PREFETCHWT1` (55), `CPU_FEAT_RDPID` (58),
  `CPU_FEAT_SERIALIZE` (107).
- `tools/insns.dat`: `endbr64`, `endbr32`, `serialize`, `rdpid`, `prefetchnta`,
  `prefetcht0`, `prefetcht1`, `prefetcht2`, `prefetchw`, `prefetchwt1`.
- Intel SDM Vol.2 entries for `ENDBR32`, `ENDBR64`, `SERIALIZE`, `RDPID`, `PREFETCHh`,
  `PREFETCHW`, `PREFETCHWT1`.
- `AGENTS.md` §3 (INV-01/02/05/06/07/08), §5 (L2 requires ADR).
