---
title: "Headless C11 embedding API Phase 11: CRC32 (SSE4.2), ADCX/ADOX (ADX) and CLFLUSHOPT/CLWB (L2)"
adr_id: ADR-0293
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-29
source_of_truth: false
---

# ADR-0293 Headless C11 Embedding API Phase 11: `CRC32` (SSE4.2), `ADCX`/`ADOX` (ADX) and `CLFLUSHOPT`/`CLWB` (L2)

- **Status**: Accepted (2026-12-29; owner approved via "批准")
- **Date**: 2026-12-29
- **Scope**: Execution-engine whitelist and semantics for `CLFLUSHOPT`/`CLWB`, `CRC32`, and
  `ADCX`/`ADOX` in `src/exec.c`, their per-instruction CPU profile gating
  (`sse2`/`sse42`/`adx`), unit tests and document sync.
- **Related**: `ADR-0292` §5 review triggers (`CRC32` `F2 0F 38 F0/F1`), `ADR-0291` D4
  (ModRM-first gating for `0F AE`), `ADR-0289` D2 rule 4 / D5 (`GATE_FEAT`), `ADR-0288` D4,
  `ADR-0286` D4 (`raise_ud`), `ADR-0281` D1/D5/D6, `TC-489`, INV-01, INV-02, INV-05, INV-06,
  INV-07, INV-08.

## 1. Context and problem

`ADR-0292` (Phase 10) completed the core `0F AE` members (`LFENCE`/`MFENCE`/`SFENCE`,
`CLFLUSH`, `LDMXCSR`/`STMXCSR`) and `POPCNT`/`TZCNT`/`LZCNT`/`MOVBE`, and its §5 review
triggers explicitly list `CRC32` (`F2 0F 38 F0/F1`) as the next cohesive `0F 38` integer
instruction. Alongside it, `ADCX`/`ADOX` (`66/F3 0F 38 F6`) and `CLFLUSHOPT`/`CLWB`
(`66 0F AE /7`, `66 0F AE /6`) are pure GPR/cache-hint instructions that reuse the exact same
`0F 38` and `0F AE` dispatch arms with zero vector/FPU state and no public ABI change.

The assembler already accepts all five mnemonics from `tools/insns.dat`, and all required
feature bits already exist in `src/lang_cpu_tables.h`:

- `CPU_FEAT_SSE2` (bit 12) for `CLFLUSHOPT`/`CLWB`
- `CPU_FEAT_SSE42` (bit 16) for `CRC32`
- `CPU_FEAT_ADX` (bit 46) for `ADCX`/`ADOX`

No new `CpuDef` key, generated table, public header, `TatumEmbedCpuState` field, `ExecCpu`
field, result code, CLI option or diagnostic code is needed.

## 2. Decision

All parts are L2: new execution-time semantics for whitelist opcodes, relaxed `F2 0F 38` /
`F3 0F 38` prefix handling strictly for `F0`/`F1` (`CRC32`) and `F6` (`ADOX`), and
per-instruction profile gates. The work is split into three small slices under one ADR and
one card.

### D1 — Three slices; other groups stay out of scope

- **Slice A — `0F AE` cache hints**: `CLFLUSHOPT m` (`66 0F AE /7`), `CLWB m` (`66 0F AE /6`).
- **Slice B — `CRC32`**: `F2 0F 38 F0 /r` (`r32/r64, r/m8`), `F2 0F 38 F1 /r`
  (`r32, r/m32`, `r32, r/m16` with `66`, `r64, r/m64` with `REX.W`).
- **Slice C — `ADCX` / `ADOX`**: `ADCX r, r/m` (`66 0F 38 F6 /r`), `ADOX r, r/m`
  (`F3 0F 38 F6 /r`).
- **Out of scope**: `FCMOVcc`, other `0F 38`/`0F 3A` instructions, `0F 01` system forms
  (`SGDT`/`SIDT`/`LGDT`/`LIDT`/`SMSW`/`LMSW`/`INVLPG`/`SWAPGS`), `XSAVE`, real `MXCSR`
  storage, and `#GP(0)` delivery.

### D2 — Slice A: `CLFLUSHOPT` and `CLWB`

Extends the existing ModRM-first `if (cc == 0xAE)` arm in `src/exec.c`:

| Instruction | Encoding | Form | Gate | Result |
| --- | --- | --- | --- | --- |
| `CLFLUSHOPT m` | `66 0F AE /7` | `mod!=3, reg==7` (`md.op66 != 0`) | `CPU_FEAT_SSE2` | bounds-checked 1-byte no-op |
| `CLWB m` | `66 0F AE /6` | `mod!=3, reg==6` (`md.op66 != 0`) | `CPU_FEAT_SSE2` | bounds-checked 1-byte no-op |

Rules:
1. `0F AE /6` without `66` remains `EXEC_ERR_UNSUPPORTED` before any gate.
2. `CLFLUSHOPT` and `CLWB` share the exact bounds-checking behavior of `CLFLUSH` (1-byte
   `mem_range_ok`, `EXEC_ERR_MEM_RANGE` if out of range, flags unchanged, cycle increment 1).
3. `mod == 3` or `REX.R` set returns `EXEC_ERR_UNSUPPORTED` before any gate.

### D3 — Slice B: `CRC32` (Castagnoli, reflected polynomial `0x82F63B78`)

#### 1. `F2 0F` / `F3 0F` prefix relaxation

In `src/exec.c`:
- Top-level REP check right after `FETCH8(op)`: allow `op == 0x0F && (md.rep == 1 || md.rep == 2)`.
- Inside `case 0x0F`, right after `FETCH8(cc)`: allow only:
  - `md.rep == 0`
  - `md.rep == 1 && (cc == 0xB8 || cc == 0xBC || cc == 0xBD || cc == 0x38)`
  - `md.rep == 2 && cc == 0x38`
- All other `F2 0F *` and `F3 0F *` stay `EXEC_ERR_UNSUPPORTED`.

#### 2. Semantics and flags

| Instruction | Encoding | Mode | `dst_w` | `src_w` | Gate |
| --- | --- | --- | --- | --- | --- |
| `CRC32 r32, r/m8` | `F2 0F 38 F0 /r` | 32/64 | 4 | 1 | `CPU_FEAT_SSE42` |
| `CRC32 r64, r/m8` | `F2 REX.W 0F 38 F0 /r` | 64 | 8 | 1 | `CPU_FEAT_SSE42` |
| `CRC32 r32, r/m16` | `66 F2 0F 38 F1 /r` | 32/64 | 4 | 2 | `CPU_FEAT_SSE42` |
| `CRC32 r32, r/m32` | `F2 0F 38 F1 /r` | 32/64 | 4 | 4 | `CPU_FEAT_SSE42` |
| `CRC32 r64, r/m64` | `F2 REX.W 0F 38 F1 /r` | 64 | 8 | 8 | `CPU_FEAT_SSE42` |

Rules:
1. Portable C11 bit-by-bit CRC-32C helper using reflected polynomial `0x82F63B78` (no lookup
   table, zero global state, INV-05/INV-08).
2. Accumulator starts from the low 32 bits of `rm.reg`; source bytes are fed LSB-first for
   `src_w` bytes.
3. For `dst_w == 8`, the 32-bit CRC result is zero-extended into the 64-bit register via
   `op_set(..., 8, ...)`. For `dst_w == 4`, `op_set(..., 4, ...)` follows the engine-wide
   convention (preserving upper 32 bits in 64-bit mode).
4. `md.op66 && md.rex_w` on `F1`, `md.op66` on `F0`, and 16-bit mode return
   `EXEC_ERR_UNSUPPORTED` before the gate.
5. Both register and memory sources (`rm.mod == 3` and `rm.mod != 3`) are accepted. Flags are
   unchanged. `LOCK` (`F0`) is rejected.

### D4 — Slice C: `ADCX` and `ADOX`

Inside `if (cc == 0x38)` for `op3 == 0xF6` (32/64-bit modes only):

| Instruction | Encoding | Prefix | Width | Gate | Flag updated |
| --- | --- | --- | --- | --- | --- |
| `ADCX r, r/m` | `66 0F 38 F6 /r` | `op66 && rep==0` | `rex_w ? 8 : 4` | `CPU_FEAT_ADX` | `CF` only |
| `ADOX r, r/m` | `F3 0F 38 F6 /r` | `rep==1 && !op66` | `rex_w ? 8 : 4` | `CPU_FEAT_ADX` | `OF` only |

Rules:
1. `ADCX` computes `dst + src + CF`, writes the low `width` bytes to `rm.reg`, and sets only
   `CF` to the unsigned carry-out. `OF`, `SF`, `ZF`, `AF`, `PF` are unchanged.
2. `ADOX` computes `dst + src + OF`, writes the low `width` bytes to `rm.reg`, and sets only
   `OF` to the unsigned carry-out. `CF`, `SF`, `ZF`, `AF`, `PF` are unchanged.
3. 64-bit carry-out uses portable C11 unsigned overflow checks (no `__int128`).
4. Any other prefix combination on `0F 38 F6` (neither `66` nor `F3`, both `66` and `F3`, or
   `F2`) and 16-bit mode return `EXEC_ERR_UNSUPPORTED` before the gate.
5. Both register and memory sources are accepted. `LOCK` (`F0`) is rejected.

### D5 — Profile gating summary

All gates use `GATE_FEAT(...)`:
- `CLFLUSHOPT` / `CLWB`: `CPU_FEAT_SSE2`
- `CRC32`: `CPU_FEAT_SSE42`
- `ADCX` / `ADOX`: `CPU_FEAT_ADX`

## 3. Rejected alternatives

| Alternative | Reason rejected |
| --- | --- |
| A1. Use a 256-entry static CRC32C lookup table | Bit-by-bit 8-iteration loop is ~8 lines, zero extra data tables, trivially verifiable against SDM |
| A2. Use `__int128` for 64-bit `ADCX`/`ADOX` carry | Violates strict C11 portability (`INV-05`/`INV-08`); two-step unsigned overflow check is exact |
| A3. Also allow `CRC32` in 16-bit mode | `tools/insns.dat` defines no 16-bit destination forms; 16-bit mode prefix loop does not parse `66` |
| A4. Zero-extend 32-bit `CRC32`/`ADCX`/`ADOX` in 64-bit mode | Engine-wide convention (`op_set`, `ADR-0289` D2 rule 4) keeps upper 32 bits for 32-bit writes |

## 4. Negative consequences

- `0F 38` and `0F AE` keep ModRM/op3-first dispatch: missing `op3`/`ModRM` returns
  `EXEC_ERR_TRUNCATED` and invalid prefix/sub-opcode combinations return
  `EXEC_ERR_UNSUPPORTED` on every profile.
- 32-bit `CRC32`/`ADCX`/`ADOX` writes in 64-bit mode keep upper 32 bits (engine convention).
- `CRC32`, `ADCX`, and `ADOX` are available in 32/64-bit modes only.

## 5. Review triggers

- A consumer needs `0F 01` system forms (`SGDT`/`SIDT`/`LGDT`/`LIDT`/`SMSW`/`LMSW`/`INVLPG`/
  `SWAPGS`) or `CPUID` leaf extensions -> new L2 ADR.
- A consumer needs real `MXCSR` storage or `#GP(0)` validation -> new L2 ADR.
- A consumer needs `FCMOVcc` or other `0F 38`/`0F 3A` integer instructions -> new L2 ADR.

## 6. Basis and sources

- `ADR-0292` §5 review triggers (`CRC32`).
- `src/exec.c`: top-level REP check (lines 1626-1648), `case 0x0F` prefix check (line 2665),
  `0F 38` dispatch (line 3203), `0F AE` dispatch (line 3234).
- `src/lang_cpu_tables.h`: `CPU_FEAT_SSE2` (12), `CPU_FEAT_SSE42` (16), `CPU_FEAT_ADX` (46).
- `tools/insns.dat`: `clflushopt`, `clwb`, `crc32`, `adcx`, `adox`.
- Intel SDM Vol.2 entries for `CLFLUSHOPT`, `CLWB`, `CRC32`, `ADCX`, `ADOX`.
- `AGENTS.md` §3 (INV-01/02/05/06/07/08), §5 (L2 requires ADR).
