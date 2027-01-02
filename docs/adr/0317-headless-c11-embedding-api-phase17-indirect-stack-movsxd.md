---
title: "Headless C11 embedding API Phase 17: indirect CALL/JMP, PUSH/POP r/m and MOVSXD (L2)"
adr_id: ADR-0317
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
source_of_truth: false
---

# ADR-0317 Headless C11 Embedding API Phase 17: Indirect `CALL`/`JMP`, `PUSH`/`POP r/m` and `MOVSXD` (L2)

- **Status**: Accepted (2027-01-02; owner approved via "确认")
- **Date**: 2027-01-02
- **Scope**: Extend the offline execution engine (`src/exec.c`) with near indirect control flow
  (`FF /2` `CALL r/m`, `FF /4` `JMP r/m`), memory/register stack forms (`FF /6` `PUSH r/m`,
  `8F /0` `POP r/m`), and 64-bit `MOVSXD` (`0x63`), with unit tests in `tests/unit/test_exec.c`
  and `tests/unit/test_tatum_embed.c`, and document sync in `docs/design-execution-engine.md`.
- **Related**: `ADR-0281` (Phase 1), `ADR-0288` (Phase 6 stack/width rules), `ADR-0290` (Phase 8
  `LOCK` rules), `ADR-0316` (Phase 16), `TC-547`, INV-01, INV-05, INV-07, INV-08.

## 1. Background and problem

After `ADR-0316` (Phase 16), `ExecCpu` still rejects five of the most frequent integer,
control-flow, and stack encodings emitted by C compilers and hand-written assembly:

1. `FF /2` (`CALL r/m`) and `FF /4` (`JMP r/m`) — function pointers, virtual calls, and jump
   tables.
2. `FF /6` (`PUSH r/m`) and `8F /0` (`POP r/m`) — direct memory stack saves/restores.
3. `0x63` (`MOVSXD`) in 64-bit mode — sign-extending 32-bit array indices to 64-bit pointers.

Today `case 0xFF` rejects `rm.reg > 1`, and neither `0x8F` nor `0x63` has an arm in `src/exec.c`.

### Examples

Positive:

```nasm
bits 64
call rax              ; FF D0: push next RIP, jump to rax
jmp qword [rsi*8+rbx] ; FF 24 F3: jump to target read from table
push qword [rbp-8]    ; FF 75 F8: push memory operand (reads before SP -= 8)
pop qword [rsp]       ; 8F 04 24: pop value, SP += 8, then store at [new RSP]
movsxd rax, ecx       ; 48 63 C1: sign-extend ecx to 64-bit rax
```

Negative:

```nasm
bits 64
call far [rax]        ; FF /3 -> EXEC_ERR_UNSUPPORTED (far forms out of scope)
lock push qword [rbx] ; F0 FF /6 -> EXEC_ERR_UNSUPPORTED
bits 32
arpl ax, bx           ; 63 -> EXEC_ERR_UNSUPPORTED (16/32-bit ARPL out of scope)
```

## 2. Decision

All items are L2 (new instruction semantics in `src/exec.c`). No new public API field,
`TatumEmbedCpuState` field, CLI option, result code, or diagnostic code is added.

### D1 — `FF /2` (`CALL r/m`), `FF /4` (`JMP r/m`), `FF /6` (`PUSH r/m`)

In `case 0xFF` (`src/exec.c`), keep `FE` restricted to `/0` and `/1` (8-bit `INC`/`DEC`). For
`FF` with `rm.reg` in `{2, 4, 6}`:

- Reject `md.lock` (`F0` prefix) with `EXEC_ERR_UNSUPPORTED` (none of `/2`, `/4`, `/6` are
  lockable; applies to both register and memory forms).
- Operand width is `w = (md.stack_w == 8) ? 8 : md.width` (64-bit default in 64-bit mode; `66`
  selects 16-bit in 16/32/64-bit modes per `md.width`; 32-bit default in 32-bit mode).
- Stack pointer width is `sp_w = (md.bits == 16) ? 2 : (md.bits == 32 ? 4 : 8)`.
- `FF /2` (`CALL r/m`, flags unchanged): read `target = rm_get(c, &rm, w, md.rex)` first (bounds
  checked before touching stack); compute `sp = reg_get(c, EXEC_SP, sp_w) - md.stack_w`; write
  return address `ip` via `stack_put(cpu, &md, sp, md.stack_w, ip)`; update `SP`; set
  `ip = target & width_mask(w)`.
- `FF /4` (`JMP r/m`, flags unchanged): read `target = rm_get(c, &rm, w, md.rex)`; set
  `ip = target & width_mask(w)`.
- `FF /6` (`PUSH r/m`, flags unchanged): read `val = rm_get(c, &rm, w, md.rex)` *before*
  decrementing `SP` (so `push [rsp]` reads the pre-decrement stack slot); push `val` at
  `sp = reg_get(c, EXEC_SP, sp_w) - md.stack_w` via `stack_put`; update `SP`.
- `FF /3` (far `CALL`), `FF /5` (far `JMP`), and `FF /7` remain `EXEC_ERR_UNSUPPORTED`.
- Note on `REX.R`: existing `FF /0` and `/1` already reject `rm.reg > 1` (including `REX.R`),
  so `/2`, `/4`, and `/6` follow the exact same convention.

### D2 — `8F /0` (`POP r/m`)

Add `case 0x8F`:

- Reject `md.lock` (`F0` prefix) with `EXEC_ERR_UNSUPPORTED`.
- Fetch the ModRM byte (`NEED(1)`), reject any non-`/0` reg field (including `REX.R`) with
  `EXEC_ERR_UNSUPPORTED`.
- Save `rm_ip = ip`, call `DECODE_RM()` first so truncated SIB/displacement bytes report
  `EXEC_ERR_TRUNCATED` before any stack bounds error.
- Read `sp = reg_get(c, EXEC_SP, sp_w)` and `val = stack_get(cpu, &md, sp, md.stack_w)`.
- Increment `SP` to `sp + md.stack_w` *before* writing the destination (per Intel SDM Vol. 2
  `POP`).
- If `rm.mod != 3`, re-decode from `rm_ip` with the updated `SP` so forms like `pop [rsp]` or
  `pop [rsp+8]` compute their effective address using the post-increment `RSP`/`ESP`/`SP`.
- Write `rm_put(cpu, &rm, dst_w, md.rex, val)` where `dst_w = (md.stack_w == 8) ? 8 : md.width`;
  flags unchanged.

### D3 — `0x63` (`MOVSXD`, 64-bit mode only)

Add `case 0x63`:

- Reject non-64-bit modes (`md.bits != 64`, where `0x63` is protected-mode `ARPL`) and
  `md.lock` with `EXEC_ERR_UNSUPPORTED`.
- Call `DECODE_RM()`.
- Source width is `src_w = (md.width == 8) ? 4 : md.width` (matching Intel SDM Vol. 2 `MOVSXD`:
  `REX.W=1` → `r64, r/m32` sign-extended; no `REX.W` → `r32, r/m32` zero-extended to 64 bits;
  `66` without `REX.W` → `r16, r/m16` preserving upper 48 bits).
- Read `v = rm_get(cpu, &rm, src_w, md.rex)`; if `md.width == 8`, apply `sign_extend(v, 4)`;
  write `op_set(cpu, rm.reg, md.width, md.rex, v)`. Flags unchanged.

### D4 — Rollback and CPU gating

- All five forms are baseline for their modes (`i8086` for 16-bit `FF /2`/`/4`/`/6` and
  `8F /0`, `i386` for 32-bit, `x86-64` for 64-bit including `0x63`); no new `CpuDef` feature
  key is added.
- Existing `exec_step_core` snapshot/write-log rollback ensures bounds errors (`EXEC_ERR_MEM_RANGE`)
  and truncation (`EXEC_ERR_TRUNCATED`) leave registers, flags, `IP`, and memory unchanged.

## 3. Alternatives considered and rejected

1. **Bundle far `CALL`/`JMP`/`RET` (`FF /3`, `FF /5`, `EA`, `9A`, `CB`, `CA`)**: rejected —
   requires segmented `CS` updates and real-mode vs protected-mode boundary decisions that belong
   in a separate ADR.
2. **Decode `8F /0` destination address only once before incrementing `SP`**: rejected —
   violates Intel SDM Vol. 2 `POP` semantics for `pop [rsp]` / `pop [rsp+disp]`.
3. **Also add `0x67` address-size override in the same batch**: rejected — touches every
   addressing path (ModRM, string ops, `LOOP*`, `XLAT`), better isolated as its own ADR.

## 4. Consequences

### Positive

- Unblocks function pointers, jump tables, direct memory `push`/`pop`, and C-compiled 64-bit
  signed index extensions in `tatum_embed` / `tatum-playground`.
- Zero ABI or `TatumEmbedCpuState` changes; existing tests and goldens remain unaffected.

### Negative / Risks

- Far indirect `CALL`/`JMP` (`FF /3`, `FF /5`) remain unsupported.
- Re-decoding `8F /0` on memory operands adds a small branch cost on that opcode only, which is
  negligible for an offline interpreter.

## 5. Verification and Examples

- TDD red before green:
  - `tests/unit/test_exec.c`:
    - `phase17_indirect_call_jmp`: `FF /2` and `FF /4` (reg + mem) across 16/32/64-bit, `66`
      16-bit target mask, flags unchanged, stack-range rollback on `CALL`, segmented 16-bit
      `SS` stack + `DS` target.
    - `phase17_push_pop_rm`: `FF /6` (reg + mem + `push [rsp]`), `8F /0` (reg + mem +
      `pop [rsp]` / `pop [rsp+8]` post-increment address), bounds rollback, truncation precedence.
    - `phase17_movsxd`: `48 63 /r` (`r64, r/m32` negative/positive), `63 /r` (`r32, r/m32`
      zero-extend), `66 63 /r` (`r16, r/m16` upper 48 bits kept), 16/32-bit `ARPL` rejection.
    - `phase17_rejections`: `FF /3`, `FF /5`, `FF /7`, `8F /1..7` (incl. `REX.R`), `LOCK` on
      all five opcodes.
  - `tests/unit/test_tatum_embed.c`:
    - `cpu_phase17_public_contract`: assemble & step a 64-bit jump-table + `movsxd` +
      `push`/`pop [mem]` sequence end-to-end.
- Expected values derived from Intel SDM Vol. 2 (`CALL`, `JMP`, `PUSH`, `POP`, `MOVSXD`).
- Full verification: Debug/Release CTest + `python tools/verify.py --gates-only`.
