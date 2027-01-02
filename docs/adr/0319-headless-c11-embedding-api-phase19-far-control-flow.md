---
title: "Headless C11 embedding API Phase 19: real-mode far CALL/JMP/RET (L2)"
adr_id: ADR-0319
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
source_of_truth: false
---

# ADR-0319 Headless C11 Embedding API Phase 19: Real-Mode Far `CALL`/`JMP`/`RET` (L2)

- **Status**: Accepted (2027-01-02; owner approved via "1")
- **Date**: 2027-01-02
- **Scope**: Extend the offline execution engine (`src/exec.c`) with 16-bit real-mode far
  control-flow instructions: `9A` (`CALL ptr16:16`), `EA` (`JMP ptr16:16`), `FF /3`
  (`CALL m16:16`), `FF /5` (`JMP m16:16`), `CB` (`RETF`), and `CA` (`RETF imm16`), with unit
  tests in `tests/unit/test_exec.c` and `tests/unit/test_tatum_embed.c`, and document sync in
  `docs/design-execution-engine.md`.
- **Related**: `ADR-0281` (Phase 1), `ADR-0284` (Phase 2 segmented real mode), `ADR-0285`
  (Phase 3 IVT/`IRET`), `ADR-0317` (Phase 17 near indirect `CALL`/`JMP`), `ADR-0318` (Phase
  18 `0x67` override), `TC-549`, INV-01, INV-05, INV-07, INV-08.

## 1. Background and problem

`ADR-0317` §3 deferred far `CALL`/`JMP`/`RET` (`FF /3`, `FF /5`, `EA`, `9A`, `CB`, `CA`)
because they modify `CS` and require a clear boundary between 16-bit real mode and
protected/64-bit modes.

In `tatum_embed`'s segmented 16-bit real mode (bootloaders, DOS `.COM`/`.EXE` stubs, BIOS
vector trampolines), cross-segment `call seg:off`, `jmp seg:off`, `call far [ptr]`,
`jmp far [ptr]`, and `retf` / `retf imm16` are ubiquitous, and `ExecCpu` currently rejects all
six with `EXEC_ERR_UNSUPPORTED`.

### Examples

Positive (segmented 16-bit real mode):

```nasm
bits 16
call 0x2000:0x0010      ; 9A 10 00 00 20: push CS, push IP, CS:IP = 2000:0010
jmp 0x3000:0x0000       ; EA 00 00 00 30: CS:IP = 3000:0000
call far [bx]           ; FF 1F: load off16/seg16 from DS:BX, push CS:IP, jump
jmp far [bx]            ; FF 2F: load off16/seg16 from DS:BX, jump
retf                    ; CB: pop IP, pop CS
retf 4                  ; CA 04 00: pop IP, pop CS, SP += 4
```

Negative:

```nasm
bits 64
retf                    ; CB -> EXEC_ERR_UNSUPPORTED (flat / protected / 64-bit out of scope)
bits 16                 ; segmented = 0 (flat mode)
jmp 0x1000:0x0000       ; EA -> EXEC_ERR_UNSUPPORTED
bits 16                 ; segmented = 1
call far ax             ; FF /3 with mod == 3 -> EXEC_ERR_UNSUPPORTED
```

## 2. Decision

All items are L2 (new instruction semantics in `src/exec.c`). No new public API field,
`TatumEmbedCpuState` field, CLI option, result code, or diagnostic code is added.

### D1 — Mode boundary (segmented 16-bit real mode only)

All six opcodes (`9A`, `EA`, `FF /3`, `FF /5`, `CB`, `CA`) are accepted **only** when
`c->segmented && md.bits == 16`. In flat 16-bit, 32-bit, and 64-bit modes they return
`EXEC_ERR_UNSUPPORTED` with zero state change (protected-mode descriptors, call gates, and
64-bit `m16:64` far control flow remain out of scope).

### D2 — Direct far `CALL` (`9A`) and `JMP` (`EA`)

- Fetch `new_ip` (16-bit LE) then `new_cs` (16-bit LE) via `NEED(4)`.
- `9A` (`CALL ptr16:16`, flags unchanged):
  - Compute `sp1 = (uint16_t)(sp - 2)` and `sp2 = (uint16_t)(sp - 4)`.
  - Write old `CS` (`c->seg[0]`) at `SS:sp1` and return `IP` (next instruction offset,
    16-bit wrapped) at `SS:sp2` via `stack_put`.
  - Update `SP = sp2`, `CS = (uint16_t)new_cs`, `ip = (uint16_t)new_ip`.
- `EA` (`JMP ptr16:16`, flags unchanged):
  - Update `CS = (uint16_t)new_cs`, `ip = (uint16_t)new_ip`.

### D3 — Indirect far `CALL` (`FF /3`) and `JMP` (`FF /5`)

In `case 0xFF` (`op == 0xFF`, `!md.lock`):

- Reject non-segmented / non-16-bit mode and register operands (`rm.mod == 3`) with
  `EXEC_ERR_UNSUPPORTED`.
- Read `new_ip` (2 bytes) at `rm.seg:rm.addr` and `new_cs` (2 bytes) at
  `rm.seg:(rm.addr + 2)`. When `rm.addr_w == 4` (from `0x67`), enforce the 64 KiB real-mode
  segment limit (`rm.addr <= 0xFFFC`) with `EXEC_ERR_MEM_RANGE`.
- For `rm.reg == 3` (`CALL m16:16`), push old `CS` then return `IP` (16-bit wrapped) on the
  `SS` stack exactly as in D2, then update `SP`, `CS`, and `ip`.
- For `rm.reg == 5` (`JMP m16:16`), update `CS` and `ip`.
- Flags are unchanged. `FF /7` and `REX.R` remain `EXEC_ERR_UNSUPPORTED`.

### D4 — Far return `RETF` (`CB`) and `RETF imm16` (`CA`)

- `CA` fetches `imm16` (2-byte LE) via `NEED(2)`; `CB` uses `imm16 = 0`.
- Read `new_ip` from `SS:SP` (2 bytes) and `new_cs` from `SS:(uint16_t)(SP + 2)` (2 bytes) via
  `stack_get`.
- Update `SP = (uint16_t)(SP + 4 + imm16)`, `CS = (uint16_t)new_cs`, `ip = (uint16_t)new_ip`.
- Flags are unchanged.

### D5 — Rollback, counters, and CPU gating

- All six opcodes are baseline `i8086` instructions; no new `CpuDef` feature key is added.
- Existing `exec_step_core` snapshot and write-log rollback ensure truncation and bounds
  failures (`EXEC_ERR_TRUNCATED`, `EXEC_ERR_MEM_RANGE`) leave `CS`, `IP`, `SP`, flags, and
  memory untouched. `step_data_bytes` accounts for the far pointer and stack reads/writes
  automatically via `mem_get_seg`/`stack_get`/`stack_put`.

## 3. Alternatives considered and rejected

1. **Allow `9A`/`EA`/`CB`/`CA` in flat 16-bit mode by silently updating `CS`**: rejected —
   flat mode ignores `CS` for fetch (`seg_lin` is disabled), so updating `CS` would appear to
   work while jumping to the wrong linear address.
2. **Model protected-mode descriptors / call gates for 32/64-bit far calls**: rejected —
   requires GDT/LDT, privilege levels, and TSS, explicitly listed as a non-goal in
   `docs/design-execution-engine.md` §1.2.
3. **Also bundle `IRETD`/`IRETQ` or `CALLF`/`JMPF` with `0x66` operand-size override**:
   rejected — 32-bit far offsets in real mode are rare and can be added separately if needed.

## 4. Consequences

### Positive

- Completes real-mode control-flow coverage in `tatum_embed` alongside `INT`/`IRET`
  (`ADR-0285`) and near indirect `CALL`/`JMP` (`ADR-0317`).
- Zero ABI, `TatumEmbedCpuState`, CLI, or diagnostic-code changes.

### Negative / Risks

- Flat 16-bit and 32/64-bit far control flow remain unsupported by design.

## 5. Verification and Examples

- TDD red before green:
  - `tests/unit/test_exec.c`:
    - `phase19_far_direct`: `9A` (`CALL ptr16:16`) and `EA` (`JMP ptr16:16`) in segmented
      16-bit mode, verifying `CS:IP` linear fetch of next instruction, stack order
      (`[SP] = ret_ip`, `[SP+2] = old_cs`), flags unchanged, truncation rollback, and
      stack-bounds rollback.
    - `phase19_far_indirect`: `FF /3` and `FF /5` with `DS` and `ES:` override, `0x67` 64 KiB
      segment-limit check, `mod == 3` rejection, `LOCK` rejection.
    - `phase19_far_ret`: `CB` (`RETF`) and `CA iw` (`RETF imm16`) round-tripping with `9A` and
      `FF /3`, 16-bit `SP` wrap, bounds rollback.
    - `phase19_far_rejections`: all six opcodes rejected in flat 16-bit, 32-bit, and 64-bit
      modes with zero state change.
  - `tests/unit/test_tatum_embed.c`:
    - `cpu_phase19_public_contract`: segmented 16-bit `call seg:off` → `retf` and
      `jmp far [bx]` end-to-end via the public embedding API.
- Expected values derived from Intel SDM Vol. 2 (`CALL`, `JMP`, `RET`).
- Full verification: Debug/Release CTest + `python tools/verify.py --gates-only`.
