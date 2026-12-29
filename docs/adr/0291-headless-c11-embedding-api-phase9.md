---
title: "Headless C11 embedding API Phase 9: timing, hint and system instructions (L2)"
adr_id: ADR-0291
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-29
source_of_truth: false
---

# ADR-0291 Headless C11 Embedding API Phase 9: Timing, Hint and System Instructions (L2)

- **Status**: Accepted (2026-12-29; owner approved via "确认")
- **Date**: 2026-12-29
- **Scope**: Execution-engine whitelist and semantics for `RDTSC`/`RDTSCP`/`RDPMC`, `PAUSE`,
  `UD2`, `XGETBV`/`XSETBV`, `SYSENTER`/`SYSEXIT` and `FXSAVE`/`FXRSTOR` in `src/exec.c`,
  their per-instruction CPU profile gating (`i586`/`rdtscp`/`i686`/`sse2`/`i386`/`xsave`/`fxsr`),
  unit tests and document sync.
- **Related**: `ADR-0290` §5 review triggers (other 586+/P6/SSE+ groups), `ADR-0290` D4.2
  (ModRM-first gating for groups whose form selector is the ModRM reg field), `ADR-0289` D5
  (`GATE_FEAT`), `ADR-0288` D4 (`GATE_FEAT`, `#UD` delivery, gate precedence), `ADR-0287` D1
  (`#DE` delivery, `raise_fault`), `ADR-0286` D4 (`raise_ud`, `EXEC_ERR_FAULT`), `ADR-0285` D3
  (`SYSCALL` host trap `EXEC_TRAP_SYSCALL`), `ADR-0284` D3/D4 (mode-baseline gate, `CPUID`),
  `ADR-0281` D1/D5/D6 (flat memory, write log, commit-only callbacks), `ADR-0112`, `TC-484`,
  INV-01, INV-02, INV-05, INV-06, INV-07, INV-08.

## 1. Context and problem

`ADR-0290` (Phase 8) landed the `LOCK` prefix, `CMPXCHG8B`/`CMPXCHG16B` and `RDRAND`/`RDSEED`;
its §5 review triggers name the remaining 586+/P6/SSE+ system and timing group a consumer may
need: `RDTSC`/`RDTSCP`/`RDPMC`, `PAUSE`, `UD2`, `XGETBV`/`XSETBV`, `SYSENTER`/`SYSEXIT` and
`FXSAVE`/`FXRSTOR`. The current tree rejects all of them:

- `case 0x0F` (`src/exec.c:2616-3039`) has no arms for `0B`, `31`, `33`, `34`, `35`, `01` or
  `AE`: after the existing arms, `md.bits == 16` returns `EXEC_ERR_UNSUPPORTED`
  (`src/exec.c:3022-3025`), and 32/64-bit modes fall through `cc < 0x80` to
  `EXEC_ERR_UNSUPPORTED` (`src/exec.c:3026-3029`).
- `F3 90` (`PAUSE`) is caught by the REP check (`src/exec.c:1595-1612`), which accepts `F2`/`F3`
  only on the string opcodes `A4..AF`, and returns `EXEC_ERR_UNSUPPORTED` for `90`.
- The assembler already accepts all of these mnemonics with profile gating from
  `tools/insns.dat` (`rdtsc` `i586`, `rdpmc`/`sysenter`/`sysexit` `i686`, `pause`/`lfence`/
  `mfence`/`sfence` `sse2`, `ud2` `i386`, `rdtscp` `rdtscp`, `xgetbv`/`xsetbv` `xsave`,
  `fxsave`/`fxsave64`/`fxrstor`/`fxrstor64` `fxsr`) and emits `F3 90` for `pause`; the executor
  therefore lags the assembler (INV-01).
- The CPU keys already exist: `tools/cpus.dat:54-55,61-63,67,71-72,100` and
  `src/lang_cpu_tables.h` (`CPU_FEAT_I386` bit 2, `CPU_FEAT_I586` bit 4, `CPU_FEAT_I686` bit 5,
  `CPU_FEAT_SSE2` bit 12, `CPU_FEAT_RDTSCP` bit 17, `CPU_FEAT_XSAVE` bit 22, `CPU_FEAT_FXSR`
  bit 50); no new key or generated-table change is needed.
- Several of these instructions are host-dependent or privileged on real hardware (time-stamp
  counter, performance counters, XCR0, MSR-based ring transition, x87/SSE state image) while
  the engine is a deterministic, single-threaded integer interpreter with no MSR, ring, XCR or
  FPU/SSE register file (INV-08, `docs/design-execution-engine.md` §1.2). Each needs an explicit
  deterministic engine convention.
- Two existing unit fixtures use `0F 0B` (`UD2`) as an off-whitelist sample
  (`tests/unit/test_exec.c:218`, `:2806`) and two use `F3 90` as "REP on non-string is
  unsupported" (`tests/unit/test_exec.c:4243`, `:4262`); implementing this phase changes their
  result codes and the fixtures must be replaced (D6).

This ADR decides the Phase 9 instruction scope, their execution semantics (including the
hardware-undefined or host-dependent cases, which get deterministic engine conventions), their
profile gating and the `0F 01`/`0F AE` group dispatch, while keeping earlier phases' behavior
unchanged on paths not listed here.

This ADR was drafted as `Proposed` (`version: 0.1`) with `TC-484` (`Draft`) on 2026-12-29 with
no implementation code, then promoted `Proposed` -> `Accepted` (`version: 0.2`) and `TC-484`
confirmed (`Draft` -> `Confirmed`) by owner instruction on 2026-12-29, before any
implementation code.

## 2. Decision

All parts are L2: new execution-time semantics for whitelist opcodes, new prefix handling
(`F3 90`) and per-instruction profile gates that change observable behavior for profiles lacking
the `i586`/`rdtscp`/`i686`/`sse2`/`i386`/`xsave`/`fxsr` keys (previously
`EXEC_ERR_UNSUPPORTED`, now `#UD`/execution). The work is split into three independently testable
slices under one ADR and one card. No public header, `TatumEmbedCpuState`, `ExecCpu` field,
result code, CLI option or diagnostic code changes.

### D1 — Three slices; other groups stay out of scope

- **Slice A — deterministic timing, hints and `UD2`**: `RDTSC` (`0F 31`), `RDTSCP` (`0F 01 F9`),
  `RDPMC` (`0F 33`), `PAUSE` (`F3 90`) and `UD2` (`0F 0B`).
- **Slice B — extended control registers and legacy system entry**: `XGETBV` (`0F 01 D0`),
  `XSETBV` (`0F 01 D1`), `SYSENTER` (`0F 34`) and `SYSEXIT` (`0F 35`).
- **Slice C — FXSR state save/restore**: `FXSAVE`/`FXRSTOR` (`0F AE /0`, `/1`) and the
  `REX.W` `FXSAVE64`/`FXRSTOR64` forms.

Not in this ADR (each remains an `ADR-0290` §5 review trigger or a new trigger):

- P6/SSE4 data instructions: `MOVBE`, `POPCNT`, `LZCNT`, `FCMOVcc` (x87 stack required for the
  `FCMOVcc` forms).
- Other `0F AE` group members: `LDMXCSR`/`STMXCSR` (`/2`, `/3`), `LFENCE`/`MFENCE`/`SFENCE`
  (`/5..7` with `mod == 3`) and `CLFLUSH`/`CLFLUSHOPT` (`/7` memory); other `0F 01` system
  forms (`SGDT`/`SIDT`/`LGDT`/`LIDT`/`SMSW`/`LMSW`/`INVLPG`/`SWAPGS`).
- `CPUID` leaf extensions, `CLFLUSH*`/`PREFETCH*`, the assembler's `ud2 gprW,gprmW` operand row,
  remaining legacy groups (`FS`/`GS`, far `CALL`/`JMP`/`RETF`, `INS`/`OUTS`, `67` address-size
  override, BCD adjust, `SALC`, `BOUND`, `LES`/`LDS`, protected mode).
- `#GP(0)` or other fault delivery beyond the existing `#UD`/`#DE` paths; alignment checks;
  MSR/ring/privilege modeling; engine-wide 32-bit write zero-extension in 64-bit mode;
  `tools/cpus.dat` data changes (`fxsr` modeling, D5); assembler changes including `BUG-078`.

### D2 — Slice A: timing, hints and `UD2`

| Instruction | Opcode | Form | Gate | Result |
| --- | --- | --- | --- | --- |
| `RDTSC` | `0F 31` | all modes | `CPU_FEAT_I586` | `EDX:EAX = cycle_count` |
| `RDTSCP` | `0F 01 F9` | all modes | `CPU_FEAT_RDTSCP` | `EDX:EAX = cycle_count`, `ECX = 0` |
| `RDPMC` | `0F 33` | all modes | `CPU_FEAT_I686` | `ECX = 0` cycles, `1` instructions |
| `PAUSE` | `F3 90` | all modes | `CPU_FEAT_SSE2` | no-op hint |
| `UD2` | `0F 0B` | all modes | `CPU_FEAT_I386` | raises `#UD` |

Rules:

1. **`RDTSC`** (`0F 31`): the time-stamp counter is the pre-step `cycle_count` (the engine's
   deterministic cycle counter, `docs/design-execution-engine.md` §2.5; pre-step values match the
   Phase 8 `RDRAND` convention). `EAX = (uint32_t)tsc`, `EDX = (uint32_t)(tsc >> 32)` written
   with `reg_set(c, ..., 4, ...)`; in 64-bit mode the upper 32 bits of `RAX`/`RDX` are preserved
   (engine convention, deviation from hardware zero-extension, §4). Flags unchanged, no data
   bytes, cycle increment 1. `66` and `REX.W` are ignored (operand size is always 32 bits per
   register). Valid in 16/32/64-bit modes; `F0`/`F2`/`F3` prefixes are rejected before dispatch.
2. **`RDTSCP`** (`0F 01 F9`): same TSC into `EDX:EAX` plus `ECX = TSC_AUX = 0` (32-bit write;
   single logical processor, no MSR state). Flags unchanged, cycle increment 1; `66`/`REX.W`
   ignored.
3. **`RDPMC`** (`0F 33`): the selector is the low 32 bits of `ECX`; `ECX == 0` returns
   `cycle_count` in `EDX:EAX` and `ECX == 1` returns `insn_count` (pre-step values, 32-bit
   writes as in rule 1); any other selector returns `EXEC_ERR_UNSUPPORTED` with zero state
   change (`#GP(0)` is not modeled and `CR4.PCE`/CPL are not modeled). Flags unchanged, cycle
   increment 1.
4. **`PAUSE`** (`F3 90`): recognized only when the REP prefix is `F3` and `REX.B` is clear
   (`md.rep == 1 && !md.rex_b`); the `90` arm then executes it as a no-op hint (no register,
   flag, memory or counter change other than `insn_count += 1`, `cycle_count += 1`, `IP += 2`).
   `F2 90` and `F3 41..4F 90` (`REX.B` set, i.e. `XCHG r8..r15, rAX` with a stray `F3`) keep
   returning `EXEC_ERR_UNSUPPORTED` through the REP-on-non-string rule; `66`/`REX.W`/`REX.R`/
   `REX.X` are ignored. All modes, 16-bit included (`F3 90` is valid in real mode on SSE2
   capable CPUs). `F0 90` is rejected by the LOCK predicate (tatum `AS169`; NASM accepts
   `lock pause` — see §4).
5. **`UD2`** (`0F 0B`): raises `#UD` through `raise_ud(c, snap_ip, &new_ip)`: flat/32/64-bit
   modes return `EXEC_ERR_UD` with zero state change; segmented 16-bit mode delivers vector 6
   and returns `EXEC_ERR_FAULT` (frame committed, `insn_count`/`cycle_count` unchanged). Only
   the two-byte void form is modeled: the executor does not fetch a ModRM byte after `0B` (the
   assembler's `ud2 gprW,gprmW` row, which assembles `ud2 eax, ebx` to `0F 0B C3` in both NASM
   and tatum, is an assembler-only row; hardware decodes `0F 0B` as a two-byte instruction).
   On a profile lacking `CPU_FEAT_I386` the gate raises `#UD` first with the same observable
   result.
6. **Placement and precedence**: the `0B`, `31`, `33` arms live in the existing `case 0x0F`
   block before the 16-bit rejection (`src/exec.c:3022-3025`) and gate right after the `0F`
   second opcode byte is fetched (Phase 6/7 precedence); a missing second opcode byte returns
   `EXEC_ERR_TRUNCATED` on every profile. `RDTSCP` is in the `0F 01` group whose form lives in
   the ModRM byte, so the `0F 01` arm fetches the ModRM byte first and gates after selecting the
   form (D3 rule 4). `PAUSE` is a special case in the existing `0x90..0x97` arm
   (`src/exec.c:1639-1655`): the REP check (`src/exec.c:1595-1612`) is relaxed for exactly
   `op == 0x90 && md.rep == 1 && !md.rex_b`, and the arm runs `GATE_FEAT(CPU_FEAT_SSE2)` before
   doing nothing; on a too-old profile `F3 90` returns `#UD`/`EXEC_ERR_UD` (or vector-6
   `EXEC_ERR_FAULT` in segmented 16-bit mode) with zero state change.
7. **Determinism**: the TSC and PMU values come only from the snapshot counters (`cycle_count`,
   `insn_count`), so restoring a snapshot and re-stepping the same instruction yields the same
   value (time-travel replay, INV-08); no host clock, RNG or ASLR input.

### D3 — Slice B: XCR and legacy system entry

| Instruction | Opcode | Form | Gate | Result |
| --- | --- | --- | --- | --- |
| `XGETBV` | `0F 01 D0` | all modes | `CPU_FEAT_XSAVE` | `EDX:EAX = XCR0` (ECX must be 0) |
| `XSETBV` | `0F 01 D1` | all modes | `CPU_FEAT_XSAVE` | validated no-op (ECX must be 0) |
| `SYSENTER` | `0F 34` | all modes | `CPU_FEAT_I686` | `EXEC_TRAP_SYSCALL` host trap |
| `SYSEXIT` | `0F 35` | all modes | `CPU_FEAT_I686` | `EXEC_TRAP_SYSCALL` host trap |

Rules:

1. **`XGETBV`**: `ECX` must be 0 (only `XCR0` exists in the engine); any other `ECX` returns
   `EXEC_ERR_UNSUPPORTED` with zero state change (`#GP(0)` is not modeled). `EDX:EAX = XCR0`
   derived from the profile keys: bit 0 (`x87`) if `CPU_FEAT_X87`, bit 1 (`SSE`) if
   `CPU_FEAT_SSE`, bit 2 (`AVX`) if `CPU_FEAT_AVX`, bits 5/6/7 (`opmask`/`ZMM_Hi256`/
   `Hi16_ZMM`) if `CPU_FEAT_AVX512F`; with `profile == NULL`/`"all"` all four groups count as
   present, giving `0x000000E7`. 32-bit writes via `reg_set(c, ..., 4, ...)` (upper halves
   preserved in 64-bit mode). Flags unchanged, cycle increment 1.
2. **`XSETBV`**: `ECX` must be 0 and the value `EDX:EAX` must satisfy: bit 0 set; no bit outside
   the profile-supported `XCR0` mask (`0xE7` with no profile); bit 2 (`AVX`) requires bit 1
   (`SSE`); bits 5/6/7 require bits 1 and 2. A valid request is accepted as a no-op (no XCR
   state is stored; `XGETBV` always reports the profile-derived `XCR0`); an invalid selector or
   value returns `EXEC_ERR_UNSUPPORTED` with zero state change. Flags unchanged, cycle
   increment 1.
3. **`SYSENTER` / `SYSEXIT`**: the engine has no MSR, ring or privilege model, so both follow
   the existing `SYSCALL` host-trap convention (`src/exec.c:2664-2674`) in every mode
   (16/32/64-bit): after `GATE_FEAT(CPU_FEAT_I686)`, consult
   `c->on_trap(c->on_trap_user, EXEC_TRAP_SYSCALL, 0)`; a non-zero return means handled (`IP`
   advances past the 2-byte instruction, no register/flag/memory change, cycle increment 1);
   `NULL` or a zero return gives `EXEC_ERR_UNSUPPORTED` with zero state change. Unlike
   `SYSCALL` (64-bit only), the hook is consulted in all modes because `SYSENTER`/`SYSEXIT` are
   the legacy-mode entry points. No new trap kind and no public header change. Deviations from
   hardware: no `CS`/`EIP`/`ESP` MSR loads, no stack switch, `IF` not cleared.
4. **`0F 01` group dispatch**: the arm lives in `case 0x0F` before the 16-bit rejection. It
   fetches the ModRM byte first (`NEED(1)`; a missing ModRM byte returns `EXEC_ERR_TRUNCATED`
   on every profile), computes `mod = mb >> 6`, `reg = ((mb >> 3) & 7) | (REX.R ? 8 : 0)`,
   `rm = (mb & 7) | (REX.B ? 8 : 0)`, and requires `mod == 3` with the exact pattern
   `(reg, rm) == (2, 0)` `XGETBV`, `(2, 1)` `XSETBV` or `(7, 1)` `RDTSCP`. Any other byte
   (including the `0F 01 /0..7` memory forms `SGDT`/`SIDT`/`LGDT`/`LIDT`/`INVLPG`/`SMSW`/`LMSW`
   and any `mod != 3`) returns `EXEC_ERR_UNSUPPORTED` right after the ModRM byte before any
   gate; the selected form then runs its `GATE_FEAT` (`XSAVE` or `RDTSCP`). This is the same
   ModRM-first deviation from the Phase 6/7 gate-before-ModRM precedence as ADR-0290 D4.2 (the
   form selector is in the ModRM reg field). `66`/`REX.W` are ignored.
5. **`0F 01` and LOCK**: `lock_0f_allowed(0x01)` stays false (`src/exec.c:1024-1039`), so
   `F0 0F 01 ...` returns `EXEC_ERR_UNSUPPORTED` right after the `01` byte before the ModRM
   fetch (matches tatum `AS169`).

### D4 — Slice C: `FXSAVE` / `FXRSTOR`

| Instruction | Opcode | Form | Gate | Result |
| --- | --- | --- | --- | --- |
| `FXSAVE` | `0F AE /0` | memory | `CPU_FEAT_FXSR` | writes the 512-byte deterministic image |
| `FXRSTOR` | `0F AE /1` | memory | `CPU_FEAT_FXSR` | reads and discards 512 bytes |
| `FXSAVE64` / `FXRSTOR64` | `REX.W` + `0F AE /0`, `/1` | memory, 64-bit mode | `CPU_FEAT_FXSR` | same as above, 64-bit layout |

Rules:

1. **Decode**: the `0F AE` arm lives in `case 0x0F` before the 16-bit rejection. It fetches the
   ModRM byte first (`NEED(1)`; a missing ModRM byte returns `EXEC_ERR_TRUNCATED` on every
   profile), computes `reg = ((mb >> 3) & 7) | (REX.R ? 8 : 0)`; `reg == 0` is `FXSAVE`,
   `reg == 1` is `FXRSTOR`, any other `reg` (including `REX.R` set) returns
   `EXEC_ERR_UNSUPPORTED` right after the ModRM byte before any gate. This keeps the other
   `0F AE` forms unsupported on every profile: `LDMXCSR`/`STMXCSR` (`/2`, `/3`),
   `LFENCE`/`MFENCE`/`SFENCE` (`/5..7` with `mod == 3`) and `CLFLUSH` (`/7` memory). The
   selected form then runs `GATE_FEAT(CPU_FEAT_FXSR)` and only then decodes the rest of the
   ModRM (`decode_modrm`); `rm.mod == 3` returns `EXEC_ERR_UNSUPPORTED` after the gate (tatum
   `AS103` rejects register operands). `REX.W` (`FXSAVE64`/`FXRSTOR64`, 64-bit mode) is
   accepted and selects the 64-bit layout; `66` is ignored (the operand is always 512 bytes).
   Same ModRM-first deviation as D3 rule 4.
2. **Memory model**: the operand is the 512-byte legacy FXSAVE region at the ModRM memory
   address (16-bit addressing table in 16-bit mode, 32/64-bit addressing otherwise; segmented
   16-bit uses `rm.seg` with the usual `DS`/`SS` defaults and overrides and 16-bit offset
   wrap). The whole 512-byte range is checked before the first write (flat:
   `mem_range_ok(c, rm.addr, 512)`; segmented: each translated byte) and a range crossing
   `mem_size` returns `EXEC_ERR_MEM_RANGE` with full rollback. The 512-byte store fits the
   4096-byte write log (`EXEC_STEP_WRITE_CAP`).
3. **Deterministic image**: the engine has no x87/SSE register file, so `FXSAVE` writes 512
   bytes: all zero except offset 0 `FCW = 0x037F` (bytes `7F 03`), offset 4 `FTW = 0xFF`
   (abridged tag word, all registers empty), offset 24 `MXCSR = 0x1F80` (bytes
   `80 1F 00 00`) and offset 28 `MXCSR_MASK = 0xFFFF` (bytes `FF FF 00 00`). Those offsets are
   identical in the 32-bit and 64-bit layouts (the `FIP`/`FDP` fields are zero in both, so
   `FXSAVE` and `FXSAVE64` produce identical bytes). Every byte goes through the write log
   (`step_data_bytes = 512`, cycle = `1 + 512 = 513`); the public write callback still emits
   only bytes whose value changed.
4. **`FXRSTOR`**: reads and discards the 512-byte image (bounds-checked, `step_data_bytes =
   512`, cycle = `1 + 512 = 513`) and changes no register, flag or memory: there is no
   x87/SSE/AVX state to load and no field validation (hardware `#GP(0)` for bad reserved bits
   or misalignment is not modeled). Any 512-byte image, including all zero, succeeds.
5. **Flags**: both instructions leave all flags unchanged.

### D5 — Profile gating summary

1. **Gates** (mirroring `tools/insns.dat`, no new `CpuDef` key or generated-table change):
   `CPU_FEAT_I586` for `RDTSC`; `CPU_FEAT_RDTSCP` for `RDTSCP`; `CPU_FEAT_I686` for `RDPMC`,
   `SYSENTER` and `SYSEXIT`; `CPU_FEAT_SSE2` for `PAUSE`; `CPU_FEAT_I386` for `UD2`;
   `CPU_FEAT_XSAVE` for `XGETBV`/`XSETBV`; `CPU_FEAT_FXSR` for `FXSAVE`/`FXRSTOR`. The
   mode-baseline gate at the top of `exec_step_core` (`src/exec.c:1497-1508`) is unchanged.
2. **Gate placement**: the `0B`/`31`/`33`/`34`/`35` arms gate right after the `0F` second
   opcode byte is fetched; `PAUSE` gates after the relaxed REP check; the `0F 01` and `0F AE`
   arms fetch the ModRM byte first and gate after selecting the form (D3 rule 4, D4 rule 1);
   in all cases a profile lacking the key returns `#UD`/`EXEC_ERR_UD` (or delivers vector 6 and
   returns `EXEC_ERR_FAULT` in segmented 16-bit mode) with zero state change, and never reaches
   a memory access. On a profile with the key, missing bytes return `EXEC_ERR_TRUNCATED` and
   out-of-range memory returns `EXEC_ERR_MEM_RANGE`.
3. **Profile boundaries** (feature closures in `tools/cpus.dat`; the engine mirrors the
   assembler gating, INV-01):
   - `8086`/`80186`/`286`: every Phase 9 form raises `#UD` (the `UD2` gate also raises `#UD`).
   - `386dx`/`486dx`: only `UD2` passes its gate and still raises `#UD`; all others `#UD`.
   - `k5` (`i586,x87`): `RDTSC` executes; `UD2` raises `#UD`; `RDPMC`/`SYSENTER`/`SYSEXIT`
     (i686) raise `#UD`; `PAUSE`/`FXSAVE`/`XGETBV`/`RDTSCP` raise `#UD`.
   - `pentium` (`i586,x87,cx8`): the closure pulls `i686` through `cx8`, so
     `RDTSC`/`RDPMC`/`SYSENTER`/`SYSEXIT` execute; `PAUSE` (sse2), `FXSAVE`/`FXRSTOR` (fxsr),
     `XGETBV`/`XSETBV` (xsave) and `RDTSCP` (rdtscp) raise `#UD`.
   - `pentium2` (`i686,x87,cx8,mmx,fxsr`): adds `FXSAVE`/`FXRSTOR`; `PAUSE`,
     `XGETBV`/`XSETBV` and `RDTSCP` raise `#UD`.
   - `pentium3` (`i686,x87,cx8,mmx,sse`): `PAUSE` raises `#UD` (needs `sse2`);
     `FXSAVE`/`FXRSTOR` raise `#UD` (no `fxsr` key, see rule 4).
   - `pentium4` (`i686,x87,cx8,mmx,sse,sse2`): `PAUSE` executes; `FXSAVE`/`FXRSTOR`,
     `XGETBV`/`XSETBV` and `RDTSCP` raise `#UD`.
   - `athlon` (`i686,x87,mmx,amd3dnow,fxsr,prefetchw`): `FXSAVE`/`FXRSTOR` execute; `PAUSE`,
     `XGETBV`/`XSETBV` and `RDTSCP` raise `#UD`.
   - `sandybridge` (`x86-64,x87,mmx,avx,xsave,aes`): the closure pulls
     `abm`/`movbe`/`popcnt`/`rdtscp`/`sse42`/`sse41`/`ssse3`/`sse3`/`sse2`/`sse`/`cx16`/`cx8`/
     `i686`/`i586`, so `RDTSC`/`RDTSCP`/`RDPMC`/`PAUSE`/`XGETBV`/`XSETBV`/`SYSENTER`/`SYSEXIT`
     execute (`XCR0 = 0x7`); `FXSAVE`/`FXRSTOR` raise `#UD` (no `fxsr` key).
   - `icelake` (adds `avx512f`): `XCR0 = 0xE7`; `FXSAVE`/`FXRSTOR` raise `#UD` (no `fxsr` key).
   - With `profile == NULL` or `"all"` no gate applies; `XCR0` reads as `0xE7`.
4. **`fxsr` modeling quirk (documented, not fixed here)**: `tools/cpus.dat:100` models `fxsr`
   as a child of `sse`, and only `pentium2` and `athlon` list it; newer profiles that list
   `sse`/`sse2` (`pentium3`, `pentium4`, `core2`, `sandybridge`, `haswell`, `broadwell`,
   `skylake`, ...) do not inherit it. The assembler already rejects `fxsave`/`fxrstor` under
   `[cpu pentium4]` with `AS083` ("requires FXSR, which is not enabled by cpu 'pentium4'"), and
   the engine mirrors that gating exactly (INV-01). Changing `tools/cpus.dat` would alter
   assembler gating and the generated `src/lang_cpu_tables.{h,c}` and needs its own data-table
   card (§5).
5. **`LOCK`/REP on Phase 9 opcodes**: `F0` on any Phase 9 opcode returns
   `EXEC_ERR_UNSUPPORTED` right after the opcode (or `0F` second byte) is fetched because
   `lock_opcode_allowed`/`lock_0f_allowed` (`src/exec.c:991-1039`) do not list them; this
   matches tatum `AS169` for `lock pause`/`lock rdtsc`/`lock rdtscp`/`lock xgetbv`/
   `lock fxsave` (NASM accepts `lock pause` and `lock rdtsc`, emitting `F0 F3 90`/`F0 0F 31`;
   tatum is the contract, §4). `F2`/`F3` on the non-`90` Phase 9 opcodes stay rejected by the
   REP-on-non-string rule.

### D6 — Compatibility and verification

- Existing `tatum`/`tatum-dbg`/`tatum-link`/`tatum-ar`/`tatum-nm` CLIs, stdout/stderr split,
  exit codes, emitted bytes, Goldens, `include/tatum/tatum.h`, `TatumOptions` and
  `include/tatum/tatum_embed.h` stay unchanged (INV-07, INV-08). No new result code, no new
  diagnostic code (`src/diag_codes.def` untouched), no `ExecCpu` field, no
  `TatumEmbedCpuState` change, no new callback. Implementation is expected to touch
  `src/exec.c` only (no `src/exec.h` change).
- Behavior changes: `0F 31`/`0F 33`/`0F 34`/`0F 35`/`0F 0B`/`0F 01 D0`/`0F 01 D1`/`0F 01 F9`/
  `0F AE /0`/`0F AE /1` and `F3 90` become executable under `tatum-dbg` `T`/`G` (previously
  `DB012`) and under `tatum_embed` with `cpu_profile = NULL`/`"all"`; on a profile lacking the
  required key they return `EXEC_ERR_UD`/`TATUM_EMBED_EXEC_UD` (or deliver vector 6 and return
  `TATUM_EMBED_EXEC_FAULT` in segmented 16-bit mode) instead of `EXEC_ERR_UNSUPPORTED`.
  `SYSENTER`/`SYSEXIT` with an installed `EXEC_TRAP_SYSCALL` hook that returns non-zero now
  advance `IP` instead of failing. `UD2` always returns `EXEC_ERR_UD` (flat) or delivers vector
  6 (`EXEC_ERR_FAULT`, segmented 16-bit). `F3 90` becomes `PAUSE`; `F3 41 90` and `F2 90`
  stay `EXEC_ERR_UNSUPPORTED`. The other `0F 01` and `0F AE` forms stay
  `EXEC_ERR_UNSUPPORTED` on every profile.
- **Existing fixtures that must be replaced in the implementation round**:
  `tests/unit/test_exec.c:218` (`failure_keeps_state` uses `{0x0F, 0x0B}` expecting
  `EXEC_ERR_UNSUPPORTED`), `tests/unit/test_exec.c:2806` (segmented `#UD` delivery test uses
  `{0x0F, 0x0B}` with the `8086` profile expecting `EXEC_ERR_UNSUPPORTED`), and
  `tests/unit/test_exec.c:4243`/`:4262` (`phase5_strings_and_rep` uses `{0xF3, 0x90}` as
  "REP on non-string is unsupported" in 16-bit and 64-bit mode). Replace them with opcodes
  that stay outside the whitelist (e.g. `{0x0F, 0x04}` for the off-whitelist samples and
  `{0xF3, 0xC3}` for the REP samples). No `tests/unit/test_tatum_embed.c` fixture uses these
  bytes.
- **Known pre-existing assembler defect (`BUG-078`, out of Phase 9 scope)**: in `bits 16`,
  legacy-SSE rows with a forced `SSE.66`/`SSE.NP` prefix emit the wrong `66` byte
  (`emit_legacy_modrm`, `src/lang_asm_encode_legacy.c:646-654`); Phase 9 instructions are
  `FIXED` rows (`0F 31`, `0F 01 xx`, `0F 34`, `0F 35`, `0F 0B`, `0F AE /0,/1`, `F3 90`) and are
  unaffected. Phase 9 does not touch the assembler.
- `docs/design-execution-engine.md` 0.17 -> 0.18: §1.1 Phase 9 paragraph, new §2.12 Phase 9
  semantics, §4 flag rules, §6 whitelist rows and a §6.10 Phase 9 subsection, §9 verification
  row, §10 phased plan item 11 (renumber "Not planned" to 12); `docs/high-level-design.md`
  0.74 -> 0.75: the `tatum_embed` bullet mentions Phase 9; `docs/zh-Hans/` mirrors are synced
  in the implementation round; `docs/test-cases.md` is regenerated via `gen_test_docs.py`.
- Verification: unit tests in `tests/unit/test_exec.c` (`phase9_timing`, `phase9_system`,
  `phase9_fxsr`, `phase9_profile_gating`) and `tests/unit/test_tatum_embed.c`
  (`cpu_phase9_system_public_contract`) with the expected values in §6; targeted command
  `python tools/verify.py --only "test_exec|test_tatum_embed"` then full Debug/Release CTest
  (matrix rows "编码器/词法/解析器/执行器核心代码" and "新增/修改 CTest 用例").

## 3. Alternatives and rejection reasons

| Option | Reason for rejection |
| --- | --- |
| A1. Keep rejecting the Phase 9 opcodes (`EXEC_ERR_UNSUPPORTED`) | The assembler already accepts every Phase 9 mnemonic with profile gating from `tools/insns.dat`; refusing them in the executor leaves assembler and executor inconsistent (INV-01) and blocks timing/hint/system teaching examples |
| A2. Use a host clock or RNG for `RDTSC`/`RDTSCP`/`RDPMC` | Violates INV-08 cross-platform determinism and the playground's time-travel replay (stepping back and re-stepping would change the value); the snapshot counters already advance deterministically per step |
| A3. Add `tsc`/`xcr0`/`fpu_state` fields to `ExecCpu`/`TatumEmbedCpuState` | Public snapshot ABI change for no gain; counters-derived TSC/PMU values are stateless and replay-safe, and `XGETBV`/`FXSAVE` can report/emit the canonical profile-derived state |
| A4. Deliver `#GP(0)` for invalid `RDPMC`/`XGETBV`/`XSETBV` selectors or `FXRSTOR`/`FXSAVE` alignment | The engine has no `#GP` fault model (`#UD` and `#DE` only); invalid encodings/operands return `EXEC_ERR_UNSUPPORTED` with zero state change, matching every earlier phase |
| A5. Model `SYSENTER`/`SYSEXIT` MSR/ring transition (fixed MSRs or a new trap kind) | No MSR, ring or privilege model exists; a new trap kind changes the public header and `TATUM_EMBED_TRAP_*`; reusing the existing `EXEC_TRAP_SYSCALL` host trap adds no public surface |
| A6. Model real x87/SSE/AVX state in `FXSAVE`/`FXRSTOR` | Vector/FPU state is an explicit non-goal (`docs/design-execution-engine.md` §1.2); a deterministic canonical 512-byte image plus a validated discard gives a useful, testable contract without an FPU register file |
| A7. Include the other `0F AE` group members (`LDMXCSR`/`STMXCSR`, `LFENCE`/`MFENCE`/`SFENCE`, `CLFLUSH`) in Phase 9 | Separate SSE2 memory-ordering/MXCSR group; keeping them unsupported avoids widening this phase's surface and can be a follow-up ADR |
| A8. Fix the `tools/cpus.dat` `fxsr` modeling inside Phase 9 | Changing `cpus.dat` alters assembler gating (`AS083`) and the generated `src/lang_cpu_tables.{h,c}`; it is a data-table decision with its own review, recorded as a §5 trigger |
| A9. Treat `F3 90` with `REX.B` as `PAUSE`, or `F2 90` as `PAUSE` | `F3 41 90` is `XCHG r8d, eax` with a stray `F3` and `F2 90` is `REPNE NOP`; the engine keeps rejecting REP on non-string opcodes for every form except the exact `F3 90` |
| A10. Accept the assembler's `ud2 gprW,gprmW` operand row in the executor | The executor decodes `0F 0B` as the two-byte `UD2` (hardware behavior); fetching a ModRM byte after `0B` would consume the following instruction byte. The assembler row is out of scope |
| A11. Gate `RDTSC`/`RDPMC`/`UD2`/`SYSENTER`/`SYSEXIT` before the `0F` second byte or gate `0F 01`/`0F AE` before the ModRM fetch | `0F` alone is shared with dozens of instructions; `0F 01`/`0F AE` forms are selected by the ModRM reg field, so the ModRM byte must be fetched first (same deviation as ADR-0290 D4.2) |
| A12. Write full 64-bit `RDX:RAX` for `RDTSC`/`RDTSCP` in 64-bit mode | The engine-wide convention is that 32-bit register writes in 64-bit mode keep the upper 32 bits (ADR-0289 D2 rule 4); a phase-specific zero-extension would make `RDTSC` differ from every other 32-bit write |

## 4. Negative consequences

- The whitelist grows by the Phase 9 opcodes; `docs/design-execution-engine.md`
  §2/§4/§6/§9/§10 and the unit suites grow with it, and each form must pin flags, bounds,
  rollback, profile gating and cycle accounting.
- `F3 90` changes from `EXEC_ERR_UNSUPPORTED` to `PAUSE` (`EXEC_OK`); `0F 0B` changes from
  `EXEC_ERR_UNSUPPORTED` to `#UD` (`EXEC_ERR_UD`, or vector-6 `EXEC_ERR_FAULT` in segmented
  16-bit mode); `0F 31`/`0F 33`/`0F 34`/`0F 35`/`0F 01 D0`/`0F 01 D1`/`0F 01 F9`/`0F AE /0,/1`
  become executable or gated `#UD`. Existing negative fixtures that used these bytes must be
  replaced (D6); no production caller depends on the old codes.
- `SYSENTER`/`SYSEXIT` with an installed `on_trap` hook now advance `IP` when the hook returns
  non-zero (previously `EXEC_ERR_UNSUPPORTED`); a host hook that accepts every
  `EXEC_TRAP_SYSCALL` call will silently handle them in 16/32/64-bit modes.
- `FXSAVE` writes 512 bytes per call (`cycle_count += 513`, up to 512 write-log entries and
  write callbacks for changed bytes); `FXRSTOR` accepts any 512-byte image without validating
  reserved fields or alignment (hardware would `#GP(0)`).
- `XSETBV` is a validated no-op: `XGETBV` keeps reporting the profile-derived `XCR0` even after
  a program clears the AVX/AVX-512 bits; programs that disable AVX state via `XSETBV` observe no
  change.
- The `fxsr` data-table quirk makes `FXSAVE`/`FXRSTOR` raise `#UD` on most modern profiles
  (`pentium3`/`pentium4`/`core2`/`sandybridge`/`haswell`/...); this mirrors the assembler
  `AS083` gating and needs a separate data-table decision.
- `0F 01` and `0F AE` deviate from the Phase 6/7 gate-before-ModRM precedence: a missing ModRM
  byte returns `EXEC_ERR_TRUNCATED` on every profile, and a too-old profile sees
  `EXEC_ERR_UNSUPPORTED` (not `#UD`) for the non-Phase-9 forms of those groups.
- `RDTSC`/`RDTSCP`/`RDPMC` in 64-bit mode keep the upper halves of `RAX`/`RDX`/`RCX` (engine
  convention), unlike x86 zero-extension.
- tatum rejects `lock pause`/`lock rdtsc`/`lock rdtscp`/`lock xgetbv`/`lock fxsave` (`AS169`)
  while NASM accepts `lock pause`/`lock rdtsc`; the executor follows tatum.

## 5. Review triggers

- A consumer needs a host-time TSC, a settable TSC offset/aux, or real performance counters
  (including `RDPMC` selectors beyond 0/1) -> new L2 ADR (state field or callback, public
  header change).
- A consumer needs `LFENCE`/`MFENCE`/`SFENCE`, `CLFLUSH`/`CLFLUSHOPT`, `LDMXCSR`/`STMXCSR` or
  other `0F 01` system forms (`SGDT`/`SIDT`/`LGDT`/`LIDT`/`SMSW`/`LMSW`/`INVLPG`/`SWAPGS`) ->
  new L2 ADR.
- A consumer needs `MOVBE`/`POPCNT`/`LZCNT`/`FCMOVcc` or `CPUID` leaf extensions -> new L2 ADR.
- A consumer needs `#GP(0)` delivery for `RDPMC`/`XGETBV`/`XSETBV` selectors or
  `FXSAVE`/`FXRSTOR` alignment/reserved-field checks -> new L2 ADR (fault-delivery model).
- A consumer assembles `fxsave`/`fxrstor` under `pentium3`/`pentium4`/`core2`/`sandybridge`/
  `haswell`/... -> `tools/cpus.dat` `fxsr` modeling needs its own data-table card; that card
  also unblocks engine execution on those profiles.
- A consumer needs `SYSENTER`/`SYSEXIT` MSR/ring semantics or a distinct trap kind -> new L2
  ADR (public header change).
- A consumer needs `UD2` operand-form (`ud2 gprW,gprmW`, `0F 0B /r`) semantics -> assembler
  data-row review; the executor keeps the two-byte `0F 0B`.

## 6. Basis and sources

- `ADR-0290` §5 review triggers (other 586+/P6/SSE+ groups), D4.2 (ModRM-first gating);
  `ADR-0289` D5 (`GATE_FEAT` placement); `ADR-0288` D4; `ADR-0287` D1 (`raise_fault`);
  `ADR-0286` D4 (`raise_ud`, `EXEC_ERR_FAULT`); `ADR-0285` D3 (`EXEC_TRAP_SYSCALL` host trap);
  `ADR-0284` D3/D4 (mode-baseline gate, `CPUID`); `ADR-0281` D1/D5/D6.
- `src/exec.c:1595-1612` (REP-on-non-string check), `1639-1655` (`0x90..0x97` arm),
  `2616-3039` (`case 0x0F` arms), `3022-3025` (16-bit rejection), `1024-1039`
  (`lock_0f_allowed`), `991-1021` (`lock_opcode_allowed`), `1464-1474` (`GATE_FEAT`),
  `1497-1508` (mode-baseline gate), `732-746` (`raise_fault`/`raise_ud`), `156-202`
  (`mem_get`/`mem_put`), `599-649` (`mem_get_seg`/`mem_put_seg`), `2664-2674` (`SYSCALL` host
  trap), `3276-3320` (`done:` rollback and counter commit).
- `tools/insns.dat:1726` (`pause` `sse2`), `1727-1729` (`lfence`/`mfence`/`sfence`, out of
  scope), `1734` (`rdtscp` `rdtscp`), `1735-1736` (`xgetbv`/`xsetbv` `xsave`), `2583-2584`
  (`ud2` `i386`, including the `ud2 gprW,gprmW` operand row), `2604` (`rdtsc` `i586`), `2605`
  (`rdpmc` `i686`), `2610-2611` (`sysenter`/`sysexit` `i686`), `2660-2663`
  (`fxsave`/`fxsave64`/`fxrstor`/`fxrstor64` `fxsr`).
- `tools/cpus.dat:54-55` (`i586`/`i686`), `61-63` (`sse`/`sse2`/`sse3`), `67` (`rdtscp`),
  `71-72` (`avx`/`xsave`), `100` (`fxsr`, child of `sse`), models `8086`, `386dx`, `486dx`,
  `pentium`, `pentium2`, `pentium3`, `pentium4`, `core2`, `sandybridge`, `icelake`, `k5`,
  `athlon`; `src/lang_cpu_tables.h` feature bits (`CPU_FEAT_I386` bit 2, `CPU_FEAT_I586` bit 4,
  `CPU_FEAT_I686` bit 5, `CPU_FEAT_SSE2` bit 12, `CPU_FEAT_RDTSCP` bit 17, `CPU_FEAT_XSAVE`
  bit 22, `CPU_FEAT_FXSR` bit 50).
- `src/lang_asm_names.c:118-131` (`lock_allowed_mnemonic` excludes every Phase 9 mnemonic),
  `AS169`/`AS170`; `src/lang_asm_encode_legacy.c:646-654` (`BUG-078`, out of scope).
- `docs/design-execution-engine.md` §1.1, §1.2, §2.11, §4, §6.9, §9, §10;
  `docs/high-level-design.md:55-56`.
- SDM Vol.2 pages `RDTSC`, `RDTSCP`, `RDPMC`, `PAUSE`, `UD2`, `XGETBV`, `XSETBV`, `SYSENTER`,
  `SYSEXIT`, `FXSAVE`, `FXRSTOR`; SDM Vol.1 §10.5 (FXSAVE region layout, abridged FTW),
  §8.1.4 (`LOCK`-qualified instructions), §3.4.3 (flags).
- Encodings verified 2026-12-29 with NASM 3.02 and `build/debug/bin/tatum.exe` (byte-identical
  in every case below):
  - 16-bit: `0f 31` (`rdtsc`), `0f 01 f9` (`rdtscp`), `0f 33` (`rdpmc`), `f3 90` (`pause`),
    `0f 0b` (`ud2`), `0f 01 d0` (`xgetbv`), `0f 01 d1` (`xsetbv`), `0f 34` (`sysenter`),
    `0f 35` (`sysexit`), `0f ae 07` (`fxsave [bx]`), `0f ae 0f` (`fxrstor [bx]`),
    `0f ae e8`/`0f ae f0`/`0f ae f8` (`lfence`/`mfence`/`sfence`), `0f ae 3f` (`clflush [bx]`).
  - 32-bit: the same bytes; `0f ae 03` (`fxsave [ebx]`), `0f ae 0b` (`fxrstor [ebx]`),
    `0f ae 43 08` (`fxsave [ebx+8]`).
  - 64-bit: the same bytes; `48 0f ae 03` (`fxsave64 [rbx]`), `0f ae 03` (`fxsave [rbx]`),
    `0f ae 0b` (`fxrstor [rbx]`).
  - `ud2 eax, ebx` assembles to `0f 0b c3` in both NASM and tatum (assembler row only).
  - `lock pause`/`lock rdtsc` are accepted by NASM (`f0 f3 90`/`f0 0f 31`) and rejected by
    tatum (`AS169`); `fxsave` under `[cpu pentium4]` is rejected by tatum (`AS083`).
  - `o16 rdtsc`/`o16 xgetbv`/`o16 pause` emit a `66` prefix in NASM (`66 0f 31` etc.); the
    executor accepts and ignores `66` for these fixed forms.
- `AGENTS.md` §3 (INV-01/02/05/06/07/08), §5 (L2 requires ADR).
