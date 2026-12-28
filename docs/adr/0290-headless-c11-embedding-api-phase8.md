---
title: "Headless C11 embedding API Phase 8: LOCK-prefixed atomic forms, CMPXCHG8B/CMPXCHG16B and RDRAND/RDSEED (L2)"
adr_id: ADR-0290
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-29
source_of_truth: false
---

# ADR-0290 Headless C11 Embedding API Phase 8: LOCK-Prefixed Atomic Forms, CMPXCHG8B/CMPXCHG16B and RDRAND/RDSEED (L2)

- **Status**: Accepted (2026-12-29; owner approved via "确认")
- **Date**: 2026-12-29
- **Scope**: Execution-engine whitelist and semantics for the `LOCK` (`F0`) prefix on the lockable
  memory forms already in the whitelist, `CMPXCHG8B`/`CMPXCHG16B` (`0F C7 /1`) and
  `RDRAND`/`RDSEED` (`0F C7 /6`, `/7`) in `src/exec.c`, their per-instruction CPU profile gating
  (`cx8`/`cx16`/`rdrand`/`rdseed`), unit tests and document sync.
- **Related**: `ADR-0289` §5 review triggers (`LOCK`-prefixed `XADD`/`CMPXCHG`/`BTS`/`BTR`/`BTC`,
  `CMPXCHG8B`/`CMPXCHG16B`, `RDRAND`/`RDSEED`), `ADR-0289` D5 (`GATE_FEAT`), `ADR-0288` D4
  (`GATE_FEAT`, `#UD` delivery, gate precedence), `ADR-0287` D1/D5, `ADR-0286` D4, `ADR-0284`
  D3, `ADR-0281` D1/D5/D6, `ADR-0112`, `TC-483`, INV-01, INV-02, INV-05, INV-06, INV-07, INV-08.

## 1. Context and problem

`ADR-0289` (Phase 7) landed `SETcc`/`CMOVcc`, `BT*`/`BSF`/`BSR`/`SHLD`/`SHRD`, `XADD`/`CMPXCHG`/
`BSWAP` and per-instruction profile gating; its §5 review triggers name the next 586+ integer
group a consumer may need: `LOCK`-prefixed (`F0`) `XADD`/`CMPXCHG`/`BTS`/`BTR`/`BTC`,
`CMPXCHG8B`/`CMPXCHG16B` and `RDRAND`/`RDSEED`. The current tree still rejects all of them:

- The 32/64-bit prefix loop (`src/exec.c:1456-1486`) returns `EXEC_ERR_UNSUPPORTED` for
  `p == 0x67 || p == 0xF0` (`src/exec.c:1481-1484`); the 16-bit prefix loop
  (`src/exec.c:1495-1523`) parses only `F2`/`F3` and (segmented) segment overrides, so a leading
  `F0` is decoded as opcode `0xF0` and falls into the `default:` arm (`src/exec.c:3030-3033`).
- `case 0x0F` (`src/exec.c:2521-2803`) has no `0xC7` arm; `0F C7 /1` (`CMPXCHG8B`/`CMPXCHG16B`),
  `/6` (`RDRAND`) and `/7` (`RDSEED`) return `EXEC_ERR_UNSUPPORTED` with zero state change.
- The assembler already accepts `lock` before any instruction (`src/lang_asm_names.c:11-20`),
  validates it against the lockable mnemonic list (`src/lang_asm_names.c:118-131`) and a memory
  first operand (`src/lang_asm_names.c:134-148`, `AS169`/`AS170`), and emits `F0` first
  (`src/lang_asm_encode.c:3376-3380`). `tools/insns.dat:1715-1722` already carries the
  `rdrand`/`rdseed` (`rdrand`/`rdseed`) and `cmpxchg8b`/`cmpxchg16b` (`cx8`/`cx16`) rows.
  The executor therefore lags the assembler (INV-01).
- The CPU keys already exist: `tools/cpus.dat:59-60,73,84` (`cx8` → `i686`, `cx16` → `cx8`,
  `rdrand` → `xsave`, `rdseed` → `avx2`) and `src/lang_cpu_tables.h:82-83,96,107`
  (`CPU_FEAT_CX8`, `CPU_FEAT_CX16`, `CPU_FEAT_RDRAND`, `CPU_FEAT_RDSEED`); no new key or
  generated-table change is needed.
- The engine is single-threaded and deterministic (INV-08); `LOCK` cannot model contention and
  `RDRAND`/`RDSEED` cannot read a host entropy source. Both need explicit engine conventions.

This ADR decides the Phase 8 instruction scope, their execution semantics (including the
hardware-undefined or host-dependent cases, which get deterministic engine conventions), their
profile gating and the `0F C7` group dispatch, while keeping earlier phases' behavior unchanged
on paths not listed here.

This ADR was drafted as `Proposed` (`version: 0.1`) with `TC-483` (`Draft`) on 2026-12-29 with
no implementation code, then promoted `Proposed` -> `Accepted` (`version: 0.2`) and `TC-483`
confirmed (`Draft` -> `Confirmed`) by owner instruction on 2026-12-29, before any
implementation code.

## 2. Decision

All parts are L2: new execution-time semantics for whitelist opcodes, new prefix handling and
per-instruction profile gates for profiles lacking the `cx8`/`cx16`/`rdrand`/`rdseed` keys
(previously `EXEC_ERR_UNSUPPORTED`, now `#UD`/execution). The work is split into three
independently testable slices under one ADR and one card. No public header,
`TatumEmbedCpuState`, `ExecCpu` field, result code, CLI option or diagnostic code changes.

### D1 — Three slices; other 586+ and remaining legacy groups stay out of scope

- **Slice A — `LOCK` prefix (`F0`)**: parse `F0` in all three modes and accept it only on the
  lockable memory forms that are already in the whitelist (mirroring the assembler list):
  `ADD`/`ADC`/`AND`/`OR`/`SBB`/`SUB`/`XOR` r/m-destination forms, `INC`/`DEC`/`NEG`/`NOT`
  r/m, `XCHG` memory form, `BTS`/`BTR`/`BTC` memory forms, `XADD`, `CMPXCHG`,
  `CMPXCHG8B`/`CMPXCHG16B`. Semantics are the unlocked instruction's semantics.
- **Slice B — `CMPXCHG8B`/`CMPXCHG16B`** (`0F C7 /1`): gate `CPU_FEAT_CX8` for the 8-byte form
  and `CPU_FEAT_CX16` for the 16-byte form (`md.width == 8`, 64-bit `REX.W` only).
- **Slice C — `RDRAND`/`RDSEED`** (`0F C7 /6`, `/7`, register destination): gate
  `CPU_FEAT_RDRAND`/`CPU_FEAT_RDSEED`; deterministic value derived from the existing counters
  and instruction IP, always succeeding.

Not in this ADR (each remains an `ADR-0289` §5 review trigger or a new trigger):

- Other 586+/P6/SSE+ integer and system groups: `RDTSC`/`RDTSCP`/`RDPMC`, `CPUID` leaf
  extensions, `XGETBV`/`XSETBV`, `MOVBE`, `POPCNT`/`LZCNT`, `FCMOVcc`, `SYSENTER`/`SYSEXIT`,
  `UD2`, `PAUSE`, `FXSR` save/restore.
- Remaining legacy groups: `FS`/`GS`, far `CALL`/`JMP`/`RETF`, `INS`/`OUTS`, `67` address-size
  override, BCD adjust, `SALC`, `BOUND`, `LES`/`LDS`, protected mode.
- Alignment `#GP(0)` or other fault delivery beyond the existing `#UD`/`#DE` paths; engine-wide
  32-bit write zero-extension in 64-bit mode; assembler changes, including the pre-existing
  `bits 16` legacy-SSE `66` prefix defect recorded as `BUG-078` (see D6).

### D2 — Slice A: `LOCK` prefix acceptance and validation

1. **Prefix parsing**: `F0` is parsed as a prefix in all three modes. In the 32/64-bit prefix
   loop it is accepted in any position among `66`/REX/`F2`/`F3` and sets `md.lock = 1`
   (repeated `F0` is harmless). In the 16-bit prefix loop it is accepted alongside `F2`/`F3`
   and (segmented mode) segment overrides, in flat and segmented 16-bit mode alike. Prefix
   handling for `66`/`67` is unchanged (`66` unsupported in 16-bit mode, `67` unsupported
   everywhere).
2. **Single-threaded semantics**: the engine has one execution context and no contention, so
   `LOCK` is an ordering hint only. A locked form executes identically to the unlocked form:
   same register/flag results, same write-log entries and write callbacks, same
   `insn_count`/`cycle_count` increment. No lock state is added to `ExecCpu` or memory.
3. **Whitelist** (mirrors `lock_allowed_mnemonic`, `src/lang_asm_names.c:118-131`, and the
   assembler's memory-first-operand rule `AS170`, `src/lang_asm_names.c:142-146`):
   - 8/16/32/64-bit ALU read-modify-write with r/m destination: `ADD`/`OR`/`ADC`/`SBB`/
     `AND`/`SUB`/`XOR` `00/08/10/18/20/28/30` and `01/09/11/19/21/29/31` (r/m ← r direction
     only, not the `02/03/...` register-destination direction), group-1 immediates
     `80/81/83`, `INC`/`DEC` (`FE/FF /0../1`), `NEG`/`NOT` (`F6/F7 /2../3`).
   - `XCHG` `86`/`87` memory form (the `90+r` forms have no memory operand).
   - `BTS`/`BTR`/`BTC` memory forms: `0F AB/B3/BB` (register offset) and `0F BA /5../7`
     (imm8); `0F BA /4` (`BT`) is not lockable.
   - `XADD` (`0F C0/C1`), `CMPXCHG` (`0F B0/B1`), `CMPXCHG8B`/`CMPXCHG16B` (`0F C7 /1`).
4. **Rejection**: `F0` with any other opcode, or with a register destination (`rm.mod == 3`,
   or the register-only `90+r` `XCHG` forms), returns `EXEC_ERR_UNSUPPORTED` with zero state
   change. `F0` with no following opcode byte returns `EXEC_ERR_TRUNCATED` (the prefix was
   consumed and the opcode fetch is missing). `F0` combined with REP (`F2`/`F3`) follows the
   existing REP rule (non-string opcodes with REP are unsupported; string opcodes are not
   lockable, so both `F0 F3 ...` and `F3 F0 ...` end as `EXEC_ERR_UNSUPPORTED`).
5. **Precedence**: the mode-baseline gate (`src/exec.c:1441-1452`) runs first, then prefix
   parsing. A non-lockable opcode with `md.lock` is rejected right after the opcode byte (or
   `0F` second opcode byte) is fetched, before `DECODE_RM()`/immediate fetch and before any
   memory access. For a lockable opcode, the instruction's own `GATE_FEAT` runs at its existing
   position (right after the opcode bytes, before `DECODE_RM()`), so a too-old profile still
   returns `#UD` (or vector-6 `EXEC_ERR_FAULT` in segmented 16-bit mode) even for a
   register-destination locked form or missing ModRM; on a profile with the key, a register
   destination returns `EXEC_ERR_UNSUPPORTED` after decoding and before any memory access.
6. **Implementation note**: `StepMode` gains `int lock;`; a small opcode-class predicate
   (`lock_opcode_allowed`) is consulted before dispatch when `md.lock` is set, and each
   lockable arm requires `rm.mod != 3` when `md.lock` is set; no new module or public field.

### D3 — Slice B: `CMPXCHG8B` and `CMPXCHG16B`

| Instruction | Opcode | Form | Gate | Flags |
| --- | --- | --- | --- | --- |
| `CMPXCHG8B` | `0F C7 /1` | `m64` (16/32/64-bit modes, `md.width != 8`) | `CPU_FEAT_CX8` | `ZF` only |
| `CMPXCHG16B` | `0F C7 /1` + `REX.W` | `m128` (64-bit mode only, `md.width == 8`) | `CPU_FEAT_CX16` | `ZF` only |

Rules:

1. **Decode**: the arm lives in `case 0x0F` before the 16-bit rejection (`src/exec.c:2786-2789`)
   because `CMPXCHG8B` is valid in 16-bit mode (`0f c7 0f` = `cmpxchg8b [bx]`, verified against
   NASM 3.02). ModRM `/1` with `REX.R` clear is required; any other reg field returns
   `EXEC_ERR_UNSUPPORTED` after the ModRM byte. The destination must be memory (`mod != 3`);
   a register operand returns `EXEC_ERR_UNSUPPORTED`. There is no immediate byte.
2. **Width selection**: `md.width == 8` (only reachable in 64-bit mode with `REX.W`) selects
   `CMPXCHG16B`; every other width (`md.width == 2` in 16-bit mode or with `66`, `md.width == 4`
   in 32-bit mode or 64-bit mode without `REX.W`) selects `CMPXCHG8B`. `66` does not change the
   operation size. `CMPXCHG16B` is unreachable outside 64-bit mode: `tools/insns.dat:1722`
   carries `SSE.W`, and tatum/NASM reject `cmpxchg16b` in 16/32-bit modes (`AS234` /
   `instruction not supported in 32-bit mode`, verified 2026-12-29).
3. **Gate placement**: `GATE_FEAT` runs after the `0F C7` second opcode byte is fetched and
   before `DECODE_RM()`/SIB/displacement fetch, using the gate selected by `md.width`
   (`CX16` for 8, `CX8` otherwise). Same precedence as Phase 7: on a profile lacking the key,
   missing ModRM/SIB/displacement bytes and memory bounds are not reached and the step returns
   `#UD`/`EXEC_ERR_UD` (or delivers vector 6 and returns `EXEC_ERR_FAULT` in segmented 16-bit
   mode); on a profile with the key the same bytes return `EXEC_ERR_TRUNCATED`.
4. **`CMPXCHG8B` semantics** (SDM Vol.2 `CMPXCHG8B`/`CMPXCHG16B`):
   - Read the 8-byte memory operand little-endian: low dword at `addr`, high dword at `addr+4`.
   - Expected pair `EDX:EAX` (EDX high 32 bits, EAX low 32 bits); replacement pair `ECX:EBX`
     (ECX high, EBX low).
   - Equal (`EDX:EAX == m64`): `ZF = 1`; write `ECX:EBX` to memory (EBX low dword at `addr`,
     ECX high dword at `addr+4`) through the write log.
   - Not equal: `ZF = 0`; load `m64` into `EDX:EAX` (EAX low dword, EDX high dword); memory is
     unchanged (no write-log entries and no write callbacks).
   - `CF`/`PF`/`AF`/`SF`/`OF` are unchanged; no other flag is touched.
   - Register writes are 32-bit writes (`reg_set(c, ..., 4, ...)`), so in 64-bit mode the upper
     32 bits of RAX/RBX/RCX/RDX are kept (engine width-masking convention, `ADR-0289` D2 rule 4).
5. **`CMPXCHG16B` semantics**:
   - Read the 16-byte memory operand as two little-endian qwords: low qword at `addr`, high
     qword at `addr+8`.
   - Expected pair `RDX:RAX` (RDX high, RAX low); replacement pair `RCX:RBX` (RCX high, RBX low).
   - Equal: `ZF = 1`; write `RCX:RBX` (RBX low qword at `addr`, RCX high qword at `addr+8`).
   - Not equal: `ZF = 0`; load `m128` into `RAX`/`RDX`; memory is unchanged.
   - `CF`/`PF`/`AF`/`SF`/`OF` unchanged; 64-bit register writes.
6. **Bounds, rollback and accounting**: the 8- or 16-byte memory read is bounds-checked before
   any register or memory change; a range crossing `mem_size` returns `EXEC_ERR_MEM_RANGE` with
   full rollback. `step_data_bytes` counts the bytes actually read (8 or 16) plus the bytes
   written (8 or 16 only on the equal path), so the deterministic cycle increment is
   `1 + read + write` (e.g. 32-bit `CMPXCHG8B` equal: `1 + 8 + 8 = 17`, mismatch: `1 + 8 = 9`).
   In segmented 16-bit mode the access goes through the existing segmented read/write helpers
   with 16-bit offset wrap, like other multi-byte accesses.
7. **Alignment convention**: the engine has no alignment fault model (`#GP(0)` is not
   delivered); unaligned `CMPXCHG8B`/`CMPXCHG16B` addresses execute normally. SDM requires
   8-/16-byte alignment and raises `#GP(0)`; the difference is recorded in §4 and §5.

### D4 — Slice C: `RDRAND` and `RDSEED`

| Instruction | Opcode | Form | Gate | Flags |
| --- | --- | --- | --- | --- |
| `RDRAND` | `0F C7 /6` | `r16`/`r32`/`r64` (`mod == 3`) | `CPU_FEAT_RDRAND` | `CF = 1`; `OF`/`SF`/`ZF`/`AF`/`PF = 0` |
| `RDSEED` | `0F C7 /7` | `r16`/`r32`/`r64` (`mod == 3`) | `CPU_FEAT_RDSEED` | `CF = 1`; `OF`/`SF`/`ZF`/`AF`/`PF = 0` |

Rules:

1. **Decode**: ModRM reg field `/6` selects `RDRAND`, `/7` selects `RDSEED`; `REX.R` must be
   clear (reg fields 14/15 are unsupported). The destination is the ModRM `r/m` field (extended
   by `REX.B`) at `md.width` (2 with 16-bit mode or `66`, 4 by default in 32/64-bit mode, 8
   with `REX.W`) and must be a register (`mod == 3`); a memory operand returns
   `EXEC_ERR_UNSUPPORTED` with zero state change. There is no immediate byte.
2. **Gate placement and `0F C7` dispatch**: `/1` vs `/6` vs `/7` lives in the ModRM reg field,
   so the `0F C7` arm fetches the ModRM byte first (`NEED(1)`), computes
   `reg = ((mb >> 3) & 7) | (md.rex_r ? 8 : 0)`, selects the form, runs its `GATE_FEAT`
   (`CX8`/`CX16` for `/1` by width, `RDRAND` for `/6`, `RDSEED` for `/7`) and only then decodes
   SIB/displacement (`decode_modrm`) and validates `mod`. Consequences:
   - a missing ModRM byte returns `EXEC_ERR_TRUNCATED` on every profile (this is a deliberate
     deviation from the Phase 6/7 gate-before-ModRM precedence: the form cannot be identified
     without the ModRM reg field);
   - after the gate, a missing SIB/displacement byte returns `#UD`/`EXEC_ERR_UD` (or vector-6
     `EXEC_ERR_FAULT`) on a profile lacking the key and `EXEC_ERR_TRUNCATED` on a profile with
     the key;
   - any other `/reg` value (`0`, `2..5`, or with `REX.R`) returns `EXEC_ERR_UNSUPPORTED` right
     after the ModRM byte, before any gate;
   - memory operands for `/6`/`/7` and register operands for `/1` return
     `EXEC_ERR_UNSUPPORTED` after the gate and full ModRM decode (the gate still wins on a
     too-old profile).
3. **Deterministic value**: the engine is deterministic (INV-08), so both instructions always
   succeed (`CF = 1`) and produce a value derived from state that is already part of the
   snapshot (`insn_count`, `cycle_count`, the instruction start IP `snap_ip`) plus the form
   selector:
   ```
   x = snap_ip ^ (insn_count * 0x9E3779B97F4A7C15) ^ (cycle_count << 32)
       ^ (0xC7 << 8) ^ reg            /* reg = 6 for RDRAND, 7 for RDSEED */
   x ^= x >> 30; x *= 0xBF58476D1CE4E5B9;
   x ^= x >> 27; x *= 0x94D049BB133111EB;
   x ^= x >> 31;
   value = x & width_mask(md.width);
   ```
   The pre-step counters are used (they are incremented at `done:` after commit). No new
   `ExecCpu` field, no host RNG, no time/ASLR input; restoring a snapshot and re-stepping the
   same instruction yields the same value (time-travel replay); two `RDRAND`s at different IPs
   or counters yield different values. The destination is written with
   `reg_set(c, rm.rm, md.width, value)` (16/32-bit writes keep the upper bits of the 64-bit
   register slot, engine convention).
4. **Flags**: `CF = 1` (success); `OF`, `SF`, `ZF`, `AF`, `PF` are cleared to 0; `TF`/`IF`/`DF`
   and reserved bits are unchanged. SDM allows `CF = 0` when no random value is available; this
   engine always supplies one (see §5 for failure-injection and seeding triggers).
5. **Not lockable**: `0F C7 /6` and `/7` are outside the D2 whitelist, so `F0`-prefixed forms
   return `EXEC_ERR_UNSUPPORTED`.

### D5 — `0F C7` group routing and per-instruction profile gating

1. **Routing**: all `0F C7` arms live inside the existing `case 0x0F` block before the 16-bit
   rejection (`src/exec.c:2786-2789`), like the Phase 6/7 arms, so `CMPXCHG8B`, `RDRAND` and
   `RDSEED` decode in 16-bit mode too (16-bit operand size; `66`-prefixed 32-bit operand size in
   16-bit mode remains engine-wide unsupported). Existing arms (`CPUID`, `SYSCALL`, `IMUL`,
   `MOVZX`/`MOVSX`, `SETcc`/`CMOVcc`, `BT*`, `BSF`/`BSR`, `SHLD`/`SHRD`, `XADD`/`CMPXCHG`,
   `BSWAP`, `Jcc rel32`) keep their order and precedence.
2. **Gate placement summary**: `/1` runs its width-selected gate right after the `0F C7` second
   opcode byte (before `DECODE_RM()`); `/6`/`/7` fetch the ModRM byte, run their gate, then
   decode the rest of the ModRM (rule D4.2).
3. **Requirements**: `CPU_FEAT_CX8` for `CMPXCHG8B`, `CPU_FEAT_CX16` for `CMPXCHG16B`,
   `CPU_FEAT_RDRAND` for `RDRAND`, `CPU_FEAT_RDSEED` for `RDSEED`; the keys already exist and
   chain in `tools/cpus.dat` (`cx16` → `cx8` → `i686`; `rdrand` → `xsave`; `rdseed` → `avx2`),
   so no `CpuDef`, `tools/cpus.dat` or generated-table change is needed.
4. **Profiles**: with `profile == NULL` (legacy `exec_init`/`tatum-dbg` and `tatum_embed`
   `"all"`) no gate applies. Examples from `tools/cpus.dat`: `486dx` lacks `cx8` (rejects
   `CMPXCHG8B`/`CMPXCHG16B`/`RDRAND`/`RDSEED`), `k5` (`i586,x87`) lacks `cx8`, `pentium`
   (`i586,x87,cx8`) accepts `CMPXCHG8B` and rejects `CMPXCHG16B`/`RDRAND`/`RDSEED`,
   `pentium-pro`/`pentium4` accept `CMPXCHG8B` and reject the rest, `sandybridge` lacks
   `rdrand` (`xsave` only), `ivybridge` accepts `RDRAND` and rejects `RDSEED`, `haswell` lacks
   `rdseed`, `broadwell`/`skylake` and every `x86-64`-based model with `cx16` in its closure
   accept all four. The mode-baseline gate at the top of `exec_step_core`
   (`src/exec.c:1441-1452`) is unchanged.

### D6 — Compatibility and verification

- Existing `tatum`/`tatum-dbg`/`tatum-link`/`tatum-ar`/`tatum-nm` CLIs, stdout/stderr split,
  exit codes, emitted bytes, Goldens, `include/tatum/tatum.h`, `TatumOptions` and
  `include/tatum/tatum_embed.h` stay unchanged (INV-07, INV-08). No new result code, no new
  diagnostic code (`src/diag_codes.def` untouched), no `ExecCpu` field, no
  `TatumEmbedCpuState` change, no new callback. Implementation is expected to touch
  `src/exec.c` only (no `src/exec.h` change).
- Behavior changes: `F0`-prefixed lockable memory forms and `0F C7 /1,/6,/7` become executable
  under `tatum-dbg` `T`/`G` (previously `DB012`) and under `tatum_embed` with
  `cpu_profile = NULL`/`"all"`; on a profile lacking the required key they return
  `EXEC_ERR_UD`/`TATUM_EMBED_EXEC_UD` (or deliver vector 6 and return `TATUM_EMBED_EXEC_FAULT`
  in segmented 16-bit mode) instead of `EXEC_ERR_UNSUPPORTED`. `F0` on a non-lockable opcode or
  register destination stays `EXEC_ERR_UNSUPPORTED`; `F0` at the end of the loaded image now
  returns `EXEC_ERR_TRUNCATED` (prefix parsed, opcode byte missing) instead of
  `EXEC_ERR_UNSUPPORTED`.
- **Known pre-existing assembler defect (`BUG-078`, out of Phase 8 scope)**: in `bits 16`,
  legacy-SSE rows whose operand-size prefix is modeled as a forced `SSE.66` prefix emit the
  wrong `66` byte — `rdrand ax` assembles to `66 0f c7 f0` while NASM 3.02 emits `0f c7 f0`,
  and `rdrand eax` assembles to `0f c7 f0` while NASM emits `66 0f c7 f0` (same for `rdseed`,
  `movbe` and other `SSE.66`/`SSE.NP` rows); `emit_legacy_modrm`
  (`src/lang_asm_encode_legacy.c:646-654`) emits `pp` unconditionally. Phase 8 does not change
  the assembler; 16-bit unit fixtures use the NASM-verified bytes (`0f c7 f0`/`0f c7 f8` for
  `RDRAND`/`RDSEED` at 16-bit operand size). `BUG-078` is logged in `.ai/bug-log.md` for a
  separate assembler fix.
- `docs/design-execution-engine.md` 0.16 -> 0.17: §1.1 Phase 8 paragraph, new §2.11 Phase 8
  semantics, §4 flag rules (`CMPXCHG8B`/`CMPXCHG16B` `ZF` only; `RDRAND`/`RDSEED` `CF = 1` and
  `OF`/`SF`/`ZF`/`AF`/`PF = 0`), §6 whitelist rows and a §6.9 Phase 8 subsection, §9
  verification row, §10 phased plan item 10 (renumber "Not planned" to 11);
  `docs/high-level-design.md` 0.73 -> 0.74: the `tatum_embed` bullet mentions Phase 8;
  `docs/zh-Hans/` mirrors are synced in the implementation round; `docs/test-cases.md` is
  regenerated via `gen_test_docs.py`.
- Verification: unit tests in `tests/unit/test_exec.c` (`phase8_lock`, `phase8_cmpxchg`,
  `phase8_rdrand`, `phase8_profile_gating`) and `tests/unit/test_tatum_embed.c`
  (`cpu_phase8_atomics_public_contract`) with the expected values in §6; targeted command
  `python tools/verify.py --only "test_exec|test_tatum_embed"` then full Debug/Release CTest
  (matrix rows "编码器/词法/解析器/执行器核心代码" and "新增/修改 CTest 用例").

## 3. Alternatives and rejection reasons

| Option | Reason for rejection |
| --- | --- |
| A1. Keep rejecting `F0` (`EXEC_ERR_UNSUPPORTED`) | The assembler already accepts `lock` and validates it (`AS169`/`AS170`); refusing every locked form in the executor leaves assembler and executor inconsistent (INV-01) and blocks lock-prefixed atomic teaching examples |
| A2. Accept `F0` before any instruction and ignore validity | Would execute `lock nop`, `lock setcc`, `lock add eax, ebx` that real hardware `#UD`s and the assembler rejects (`AS169`/`AS170`); the whitelist must mirror `lock_allowed_mnemonic` |
| A3. Deliver `#UD` (`EXEC_ERR_UD`/vector 6) for invalid `LOCK` usage instead of `EXEC_ERR_UNSUPPORTED` | The engine reserves `#UD` delivery for CPU-profile gating and treats invalid encodings (non-`/0` `SETcc`, out-of-range `0F BA`, `BSWAP` 16-bit) as `EXEC_ERR_UNSUPPORTED` with zero state change; a second invalid-encoding code path adds no capability |
| A4. Model atomicity, a lock bit in memory, or contention | Single-threaded deterministic engine has no concurrency; the write log and commit-only callbacks already model the access; lock state would be observable state with no consumer need |
| A5. Add new `CpuDef` keys (`lock`, `cmpxchg8b`, `rdrand64`) instead of reusing `cx8`/`cx16`/`rdrand`/`rdseed` | The existing keys already model the generations and match `tools/insns.dat:1715-1722`; new keys would touch `tools/cpus.dat`, regenerate `src/lang_cpu_tables.{h,c}` and diverge from the assembler's gating (INV-01) |
| A6. Reject unaligned `CMPXCHG8B`/`CMPXCHG16B` with `EXEC_ERR_UNSUPPORTED` | The engine has no alignment fault model (`#GP(0)` is not delivered) and flat-memory tests use arbitrary addresses; rejecting would make valid SDM encodings depend on address alignment in a way no other whitelist instruction does |
| A7. Use a host RNG, time seed or ASLR input for `RDRAND`/`RDSEED` | Violates INV-08 cross-platform determinism and the playground's time-travel replay (stepping back and re-stepping would change the value) |
| A8. Add an `rng_state` field to `ExecCpu`/`TatumEmbedCpuState` | Public snapshot ABI change for no gain; deriving the value from the existing snapshot counters and IP is stateless and replay-safe |
| A9. Gate `0F C7` before the ModRM fetch (Phase 6/7 precedence) | Impossible: `/1` vs `/6` vs `/7` is encoded in the ModRM reg field; fetching the ModRM byte first is the minimum needed to select the instruction and its gate. The consequence (missing ModRM returns `EXEC_ERR_TRUNCATED` on every profile) is documented in D4.2 |
| A10. Treat `66 0F C7 /1` as `CMPXCHG16B`, or make `CMPXCHG16B` available in 32-bit mode | `CMPXCHG16B` requires 64-bit mode (`tools/insns.dat:1722` `SSE.W`; tatum/NASM reject it with `AS234`/not-supported in 32-bit mode); `CMPXCHG8B` ignores operand-size prefixes, so only `md.width == 8` selects the 16-byte form |
| A11. Fix the `bits 16` legacy-SSE `66` prefix defect (`BUG-078`) inside Phase 8 | Separate assembler encoding defect affecting every `SSE.66`/`SSE.NP` row in 16-bit mode (`rdrand`, `rdseed`, `movbe`, ...), unrelated to executor semantics; it gets its own bug entry and card, and Phase 8 fixtures use NASM-verified bytes |

## 4. Negative consequences

- The whitelist grows by the lockable forms of the existing ALU/bit/exchange instructions plus
  `CMPXCHG8B`/`CMPXCHG16B`/`RDRAND`/`RDSEED`; `docs/design-execution-engine.md`
  §2/§4/§6/§9/§10 and the unit suites grow with it, and each form must pin flags, bounds,
  rollback and cycle accounting.
- `F0` is now parsed as a prefix in every mode: `F0` at the end of the loaded image changes
  from `EXEC_ERR_UNSUPPORTED` to `EXEC_ERR_TRUNCATED`, and `F0` followed by a non-lockable
  opcode remains `EXEC_ERR_UNSUPPORTED`; existing fixtures that used `F0` as an unsupported
  opcode must be re-checked (none currently does in `tests/unit/test_exec.c` /
  `tests/unit/test_tatum_embed.c`).
- Invalid `LOCK` usage returns `EXEC_ERR_UNSUPPORTED`, not `#UD`; unaligned `CMPXCHG8B`/
  `CMPXCHG16B` execute instead of raising `#GP(0)`; `RDRAND`/`RDSEED` never fail (`CF` is always
  1) and produce reproducible pseudo-random values rather than hardware entropy. Consumers
  relying on hardware fault/entropy behavior will observe differences.
- `CMPXCHG8B`/`CMPXCHG16B` memory forms read 8/16 bytes and write 8/16 bytes on the equal
  path (fits the 4,096-byte write log; no change needed); 32-bit register writes in 64-bit mode
  keep the upper 32 bits (existing engine convention, §3/§6.2), unlike x86's zero-extension.
- The `0F C7` group deviates from the Phase 6/7 gate-before-ModRM precedence: a missing ModRM
  byte returns `EXEC_ERR_TRUNCATED` on too-old profiles instead of `#UD`.

## 5. Review triggers

- A consumer needs `#UD` for invalid `LOCK` usage, `#GP(0)` for unaligned `CMPXCHG8B`/
  `CMPXCHG16B`, or fault injection for `RDRAND`/`RDSEED` (`CF = 0`) -> revise this ADR while
  `Proposed` or open a follow-up ADR.
- A consumer needs a seedable or host-provided entropy source for `RDRAND`/`RDSEED` -> new L2
  ADR (new callback or state field, public header change).
- A consumer needs 32-bit writes in 64-bit mode to zero-extend into the 64-bit register ->
  engine-wide semantics ADR (applies to every phase, not only Phase 8).
- A consumer needs other 586+/P6/SSE+ groups (`RDTSC`/`RDTSCP`/`RDPMC`, `CPUID` leaf
  extensions, `XGETBV`/`XSETBV`, `MOVBE`, `POPCNT`/`LZCNT`, `FCMOVcc`, `SYSENTER`/`SYSEXIT`,
  `UD2`, `PAUSE`, `FXSR`) or remaining legacy groups (`FS`/`GS`, far `CALL`/`JMP`/`RETF`,
  `INS`/`OUTS`, `67`, BCD adjust, `SALC`, `BOUND`, `LES`/`LDS`, protected mode) -> open a new
  L2 ADR.
- A consumer relies on the assembler assembling `rdrand`/`rdseed`/`movbe` in `bits 16` ->
  `BUG-078` needs its own fix card (assembler data rows / legacy prefix emission).

## 6. Basis and sources

- `ADR-0289` §5 review triggers (`LOCK`-prefixed `XADD`/`CMPXCHG`/`BTS`/`BTR`/`BTC`,
  `CMPXCHG8B`/`CMPXCHG16B`, `RDRAND`/`RDSEED`), D5 (`GATE_FEAT` placement); `ADR-0288` D4;
  `ADR-0286` D4 (`raise_ud`, `EXEC_ERR_FAULT`); `ADR-0284` D3 (mode-baseline gate,
  `EXEC_ERR_UD`); `ADR-0287` D1/D5; `ADR-0281` D1/D5/D6 (flat memory, write log, commit-only
  callbacks).
- `src/exec.c:1456-1486` (32/64-bit prefix loop, `0x67 || 0xF0` rejection), `1495-1523`
  (16-bit prefix loop), `2521-2803` (`case 0x0F` arms, 16-bit rejection `2786-2789`),
  `1441-1452` (mode-baseline gate), `1406-1418` (`GATE_FEAT`), `103-147` (`width_mask`,
  `reg_get`/`reg_set`, `op_get`/`op_set`), `149-175` (`mem_range_ok`/`mem_get`), `598-615`
  (`mem_get_seg`), `3030-3033` (`default:` unsupported), `3040-3085` (`done:` rollback and
  counter commit).
- `src/lang_asm_names.c:118-148` (`lock_allowed_mnemonic`, `AS169`/`AS170`),
  `src/lang_asm_encode.c:3376-3380` (`F0` emitted before segment/address prefixes),
  `src/lang_asm_encode_legacy.c:646-654` (unconditional forced `pp` prefix, `BUG-078`).
- `tools/insns.dat:1715-1722` (`rdrand`/`rdseed` r16/r32/r64 `rdrand`/`rdseed`,
  `cmpxchg8b m64 cx8`, `cmpxchg16b m128 SSE.W cx16`), `2136-2142`
  (`xadd`/`cmpxchg`/`bswap`), `2491-2509` (`bt*`/`shld`/`shrd`/`bsf`/`bsr`), `2884-2892`
  (`$cmovcc`/`$setcc`); `tools/cpus.dat:59-60,73,84` (ISA keys and parents), `185-230`
  (models: `486dx`, `pentium`, `pentium-pro`, `sandybridge`, `ivybridge`, `haswell`,
  `broadwell`, `skylake`, `k5`); `src/lang_cpu_tables.h:82-83,96,107`.
- `docs/design-execution-engine.md` §1.1, §2.10, §4, §6, §6.8, §9, §10;
  `docs/high-level-design.md:55-56`.
- SDM Vol.2 pages `LOCK` (Vol.1 §8.1.4), `CMPXCHG8B`/`CMPXCHG16B`, `RDRAND`, `RDSEED`,
  `XCHG`, `XADD`, `CMPXCHG`, `BTS`/`BTR`/`BTC`, `ADD`/`ADC`/`AND`/`OR`/`SBB`/`SUB`/`XOR`,
  `INC`/`DEC`/`NEG`/`NOT`; SDM Vol.1 §3.4.3 (flags).
- Encodings verified 2026-12-29 with `build/debug/bin/tatum.exe` (byte-identical to NASM 3.02
  for every form below except the `bits 16` `rdrand`/`rdseed` rows noted as `BUG-078`):
  - 16-bit: `f0 0f c1 07` (`lock xadd [bx], ax`), `f0 0f b1 07` (`lock cmpxchg [bx], ax`),
    `f0 0f ab 07` (`lock bts word [bx], ax`), `f0 0f ba 37 03` (`lock btr word [bx], 3`),
    `f0 0f ba 3f 05` (`lock btc word [bx], 5`), `f0 83 07 01` (`lock add word [bx], 1`),
    `f0 11 07` (`lock adc word [bx], ax`), `f0 ff 07` (`lock inc word [bx]`),
    `f0 fe 0f` (`lock dec byte [bx]`), `f0 f7 1f` (`lock neg word [bx]`),
    `f0 f7 17` (`lock not word [bx]`), `f0 87 07` (`lock xchg [bx], ax`),
    `0f c7 0f` (`cmpxchg8b [bx]`), `f0 0f c7 0f` (`lock cmpxchg8b [bx]`);
    `rdrand ax` = `0f c7 f0` and `rdseed ax` = `0f c7 f8` in NASM (tatum emits a spurious
    `66`, `BUG-078`).
  - 32-bit: `f0 0f c1 0b` (`lock xadd [ebx], ecx`), `f0 0f b1 0b` (`lock cmpxchg [ebx], ecx`),
    `f0 0f ab 03` (`lock bts dword [ebx], eax`), `f0 0f ba 33 03` (`lock btr dword [ebx], 3`),
    `f0 0f ba 3b 05` (`lock btc dword [ebx], 5`), `f0 83 03 01` (`lock add dword [ebx], 1`),
    `f0 11 0b` (`lock adc dword [ebx], ecx`), `f0 ff 03` (`lock inc dword [ebx]`),
    `f0 fe 0b` (`lock dec byte [ebx]`), `f0 f7 1b` (`lock neg dword [ebx]`),
    `f0 f7 13` (`lock not dword [ebx]`), `f0 87 03` (`lock xchg [ebx], eax`),
    `0f c7 0b` (`cmpxchg8b [ebx]`), `f0 0f c7 0b` (`lock cmpxchg8b [ebx]`),
    `66 0f c7 f0` (`rdrand ax`), `0f c7 f0` (`rdrand eax`), `66 0f c7 f8` (`rdseed ax`),
    `0f c7 f8` (`rdseed eax`), `f0 0f b1 51 04` (`lock cmpxchg [ecx+4], edx`).
  - 64-bit: `f0 48 0f c1 0b` (`lock xadd [rbx], rcx`), `f0 48 0f b1 0b`
    (`lock cmpxchg [rbx], rcx`), `f0 48 0f ab 03` (`lock bts qword [rbx], rax`),
    `f0 48 0f ba 3b 05` (`lock btc qword [rbx], 5`), `f0 48 ff 03` (`lock inc qword [rbx]`),
    `0f c7 0b` (`cmpxchg8b [rbx]`), `f0 0f c7 0b` (`lock cmpxchg8b [rbx]`),
    `48 0f c7 0b` (`cmpxchg16b [rbx]`), `f0 48 0f c7 0b` (`lock cmpxchg16b [rbx]`),
    `66 0f c7 f0` (`rdrand ax`), `0f c7 f0` (`rdrand eax`), `48 0f c7 f0` (`rdrand rax`),
    `66 0f c7 f8` (`rdseed ax`), `0f c7 f8` (`rdseed eax`), `48 0f c7 f8` (`rdseed rax`),
    `f0 48 0f b1 51 08` (`lock cmpxchg [rcx+8], rdx`).
  - Rejected by tatum/NASM: `cmpxchg16b` in 16/32-bit modes (`AS234` / not supported);
    `lock bt` and `lock rdrand` (`AS169`).
- `AGENTS.md` §3 (INV-01/02/05/06/07/08), §5 (L2 requires ADR).
