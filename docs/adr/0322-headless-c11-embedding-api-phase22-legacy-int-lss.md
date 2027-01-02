---
title: "Headless C11 embedding API Phase 22: legacy 16/32-bit integer completion and real-mode LSS (L2)"
adr_id: ADR-0322
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
source_of_truth: false
---

# ADR-0322 Headless C11 Embedding API Phase 22: Legacy 16/32-Bit Integer Completion and Real-Mode `LSS` (L2)

- **Status**: Accepted (2027-01-02; owner approved via "批准")
- **Date**: 2027-01-02
- **Scope**: Extend the offline execution engine (`src/exec.c`) with the remaining non-x87,
  non-undocumented single-byte opcodes and real-mode `LSS`: `0x82` (group-1 `r/m8, imm8`
  alias for `0x80` in 16/32-bit modes), `0x62` (`BOUND` in 16/32-bit modes, `i80186`-gated),
  `0xF1` (`INT1`/`ICEBP` via `int_deliver` vector 1), and `0x0F B2` (`LSS r16, m16:16` in
  segmented 16-bit real mode, `i386`-gated), with unit tests in `tests/unit/test_exec.c` and
  `tests/unit/test_tatum_embed.c` and document sync in `docs/design-execution-engine.md`.
- **Related**: `ADR-0281` (Phase 1), `ADR-0285` (Phase 3 IVT/trap delivery), `ADR-0286`
  (Phase 4 `#UD` delivery), `ADR-0320` (Phase 20 `LDS`/`LES`), `ADR-0321` (Phase 21 BCD),
  `TC-552`, INV-01, INV-05, INV-07, INV-08.

## 1. Background and problem

After `ADR-0321` (Phase 21), 233 of 256 single-byte opcodes are handled in `src/exec.c`.
Excluding prefixes, x87 escapes (`D8..DF`), and undocumented `SALC` (`D6`), only three
single-byte integer/trap opcodes remain (`0x62`, `0x82`, `0xF1`). In addition, `LDS` (`C5`)
and `LES` (`C4`) landed in Phase 20, while the matching 16-bit real-mode `LSS` (`0F B2`) for
the existing `SS` segment register slot is still missing.

### Examples

Positive:

```nasm
bits 16
db 0x82, 0xC0, 0x05     ; alias for add al, 5
bound ax, [bx]          ; 62 07: no-op when lower <= ax <= upper (signed 16-bit)
db 0xF1                 ; INT1 / ICEBP -> trap hook vector 1 or real-mode IVT[1]
lss sp, [bx]            ; 0F B2 27: SP = [DS:BX], SS = [DS:BX+2] (segmented 16-bit)
```

Negative:

```nasm
bits 64
db 0x82, 0xC0, 0x05     ; invalid in 64-bit mode -> EXEC_ERR_UNSUPPORTED
db 0x62, 0x07           ; EVEX prefix in 64-bit mode -> EXEC_ERR_UNSUPPORTED
bits 16
lss sp, ax              ; register operand -> EXEC_ERR_UNSUPPORTED
```

## 2. Decision

All items are L2 (new instruction semantics in `src/exec.c`). No new public API field,
`TatumEmbedCpuState` field, `ExecResult` code, CLI option, or diagnostic code is added.

### D1 — `0x82` (group-1 `r/m8, imm8` alias)

- In 16-bit and 32-bit modes (`md.bits != 64`), `0x82` shares the exact execution path and
  `LOCK` rules (`lock_opcode_allowed`) of `0x80` (`ADD`/`OR`/`ADC`/`SBB`/`AND`/`SUB`/`XOR`/
  `CMP` `r/m8, imm8`).
- In 64-bit mode, `0x82` returns `EXEC_ERR_UNSUPPORTED` with zero state change (per Intel
  SDM Vol. 2: invalid in 64-bit mode).
- Baseline `i8086` (no new `CpuDef` feature key).

### D2 — `0x62` (`BOUND r16, m16&16` / `BOUND r32, m32&32`)

- Valid only in 16-bit and 32-bit modes (`md.bits != 64`); 64-bit mode returns
  `EXEC_ERR_UNSUPPORTED` with zero state change (EVEX space).
- Rejects `LOCK`/`REP` (`EXEC_ERR_UNSUPPORTED`).
- Profile gate: `GATE_FEAT(CPU_FEAT_I80186)` (per Intel SDM Vol. 2).
- Memory operand only (`rm.mod == 3` returns `EXEC_ERR_UNSUPPORTED`).
- Width `w = md.width` (2 or 4). In segmented 16-bit mode with `rm.addr_w == 4`, checks
  `rm.addr > 0x10000u - (uint32_t)(2 * w)` -> `EXEC_ERR_MEM_RANGE`.
- Reads signed `lower = [addr]` and `upper = [addr + w]` at width `w`, and signed
  `index = reg_get(c, rm.reg, w)`.
- If `index < lower || index > upper`: calls
  `raise_fault(c, 5, snap_ip, &ip, EXEC_ERR_UNSUPPORTED)` (segmented 16-bit delivers real-mode
  IVT vector 5 `#BR` and returns `EXEC_ERR_FAULT`; flat 16-bit and 32-bit modes return
  `EXEC_ERR_UNSUPPORTED` with zero state change).
- If in range: no-op, flags unchanged.

### D3 — `0xF1` (`INT1` / `ICEBP`)

- Rejects `LOCK`/`REP` (`EXEC_ERR_UNSUPPORTED`).
- Calls `int_deliver(c, 1, &ip)`: consults host `on_trap(user, EXEC_TRAP_INT, 1)` first (if
  non-zero, `IP` advances by 1 and returns `EXEC_OK`); otherwise segmented 16-bit mode
  delivers real-mode IVT vector 1; all other modes return `EXEC_ERR_UNSUPPORTED` with zero
  state change.
- Baseline `i8086` (no new `CpuDef` feature key).

### D4 — `0x0F B2` (`LSS r16, m16:16`)

- Counterpart to Phase 20's `LDS` (`C5`) and `LES` (`C4`).
- Valid only in segmented 16-bit real mode (`c->segmented && md.bits == 16`); rejects
  flat/32/64-bit modes, `LOCK`, `REP`, and `0x66` (`EXEC_ERR_UNSUPPORTED`).
- Profile gate: `GATE_FEAT(CPU_FEAT_I386)` (per Intel SDM Vol. 2: introduced in 80386).
- Memory operand only (`rm.mod == 3` returns `EXEC_ERR_UNSUPPORTED`).
- With `rm.addr_w == 4`, checks `rm.addr > 0xFFFCu` -> `EXEC_ERR_MEM_RANGE`.
- Reads `off16 = [rm.seg:rm.addr]` (2 bytes) and `seg16 = [rm.seg:rm.addr+2]` (2 bytes),
  then updates `reg_set(c, rm.reg, 2, off16)` and `c->seg[3] = (uint16_t)seg16` (`SS`).
- Flags unchanged.

## 3. Alternatives considered and rejected

1. **Add `EXEC_ERR_BOUND = 10` to `ExecResult` and `TatumEmbedExecResult`**: rejected for this
   phase — keeps the public enum and ABI surface unchanged (matching Phases 19–21). Can be
   revisited if a caller needs to distinguish `#BR` from `EXEC_ERR_UNSUPPORTED` in flat mode.
2. **Bundle `LFS`/`LGS` (`0F B4`/`0F B5`)**: rejected — `ExecCpu.seg[4]` has no `FS`/`GS`
   16-bit selector slots (only 64-bit `fs_base`/`gs_base` exist).
3. **Bundle undocumented `SALC` (`0xD6`)**: rejected — outside Intel SDM Vol. 2.

## 4. Consequences

### Positive

- Closes the remaining non-x87, non-undocumented single-byte opcodes in `src/exec.c` and
  completes the `LDS`/`LES`/`LSS` trio for `ExecCpu.seg[4]`.
- Zero ABI, `ExecResult`, `TatumEmbedCpuState`, CLI, or diagnostic-code changes.

### Negative / Risks

- In flat 16-bit and 32-bit modes, an out-of-bounds `BOUND` returns `EXEC_ERR_UNSUPPORTED`
  rather than a dedicated `#BR` code (review trigger: a host embedding consumer requests
  distinguishing `#BR` in non-segmented mode).

## 5. Verification and Examples

- TDD red before green:
  - `tests/unit/test_exec.c`:
    - `phase22_group1_82`: `0x82` add/sub/cmp in 16/32-bit modes, `LOCK` memory form,
      rejection in 64-bit mode.
    - `phase22_bound`: in-range no-op (16/32-bit), lower/upper out-of-bounds (`#BR` IVT
      vector 5 in segmented 16-bit, `EXEC_ERR_UNSUPPORTED` in flat/32-bit), `i80186` gate,
      64-bit and register-operand rejections.
    - `phase22_int1`: `0xF1` trap hook vector 1, segmented 16-bit IVT vector 1, flat
      `EXEC_ERR_UNSUPPORTED`, `LOCK`/`REP` rejection.
    - `phase22_lss`: segmented 16-bit `LSS` loading `SP`/`SS` (and `DS`/`ES` override),
      `i386` gate, flat/32/64-bit, `0x66`, and register-operand rejections.
  - `tests/unit/test_tatum_embed.c`:
    - `cpu_phase22_public_contract`: end-to-end `0x82`, `BOUND`, `INT1` (trap hook), and
      real-mode `LSS` via the public embedding API.
- Expected values derived from Intel SDM Vol. 2.
- Full verification: Debug/Release CTest + `python tools/verify.py --gates-only`.
