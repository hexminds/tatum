---
title: "Headless C11 embedding API Phase 20: real-mode LDS/LES and INS/OUTS (L2)"
adr_id: ADR-0320
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
source_of_truth: false
---

# ADR-0320 Headless C11 Embedding API Phase 20: Real-Mode `LDS`/`LES` and `INS`/`OUTS` (L2)

- **Status**: Accepted (2027-01-02; owner approved via "批准")
- **Date**: 2027-01-02
- **Scope**: Extend the offline execution engine (`src/exec.c`) with 16-bit real-mode far pointer
  loads (`C5` `LDS r16, m16:16`, `C4` `LES r16, m16:16`) and string port I/O (`6C..6F`
  `INSB`/`INSW`/`INSD`/`OUTSB`/`OUTSW`/`OUTSD`) with `REP`/`DF`/`0x67` support and
  `CPU_FEAT_I80186` gating, plus unit tests in `tests/unit/test_exec.c` and
  `tests/unit/test_tatum_embed.c` and document sync in `docs/design-execution-engine.md`.
- **Related**: `ADR-0281` (Phase 1), `ADR-0284` (Phase 2 segmented real mode), `ADR-0285`
  (Phase 3 port I/O hooks), `ADR-0287` (Phase 5 string instructions), `ADR-0288` (Phase 6
  `i80186` gating), `ADR-0296`/`ADR-0297` (VEX3 `0xC4`), `ADR-0318` (Phase 18 `0x67` override),
  `ADR-0319` (Phase 19 far control flow), `TC-550`, INV-01, INV-05, INV-07, INV-08.

## 1. Background and problem

`ADR-0319` completed real-mode far control flow (`CALL`/`JMP`/`RET`), but bootloader, DOS,
and BIOS code still commonly loads far data pointers with `LDS`/`LES` (`C5`/`C4`) and transfers
buffers over I/O ports with `INS`/`OUTS` (`6C..6F`, often with `REP`). Currently `src/exec.c`
rejects `C5`, 16-bit `C4`, and `6C..6F` with `EXEC_ERR_UNSUPPORTED`.

### Examples

Positive:

```nasm
bits 16                 ; segmented = 1
lds si, [bx]            ; C5 37: SI = [DS:BX], DS = [DS:BX+2]
les di, [bx]            ; C4 3F: DI = [DS:BX], ES = [DS:BX+2]
rep insb                ; F3 6C: read CX bytes from port DX to ES:DI
rep outsw               ; F3 6F: write CX words from DS:SI to port DX
```

Negative:

```nasm
bits 16                 ; segmented = 0 (flat mode)
lds si, [bx]            ; C5 -> EXEC_ERR_UNSUPPORTED
bits 16                 ; segmented = 1
les ax, bx              ; C4 with mod == 3 -> EXEC_ERR_UNSUPPORTED
bits 32
lds esi, [ebx]          ; C5 -> EXEC_ERR_UNSUPPORTED (protected-mode selectors out of scope)
```

## 2. Decision

All items are L2 (new instruction semantics in `src/exec.c`). No new public API field,
`TatumEmbedCpuState` field, CLI option, result code, or diagnostic code is added.

### D1 — Real-mode `LDS` (`0xC5`) and `LES` (`0xC4`)

- Accepted **only** when `c->segmented && md.bits == 16` (and `!md.lock && !md.rep && !md.op66`).
- In 32/64-bit modes, `0xC4` continues to the existing VEX3 GPR prefix decoder (`ADR-0296` /
  `ADR-0297`) with zero behavior change.
- Flat 16-bit `0xC4`/`0xC5` and 32/64-bit `0xC5` return `EXEC_ERR_UNSUPPORTED` with zero state
  change.
- Decode ModRM via `decode_modrm`; reject `rm.mod == 3` with `EXEC_ERR_UNSUPPORTED`.
- When `rm.addr_w == 4` (from `0x67`), enforce the 64 KiB real-mode segment limit
  (`rm.addr <= 0xFFFC`) with `EXEC_ERR_MEM_RANGE`.
- Read `off16 = mem_get_seg(c, rm.seg, rm.addr, 2)` and
  `seg16 = mem_get_seg(c, rm.seg, (uint16_t)(rm.addr + 2), 2)`.
- Write `reg_set(c, rm.reg, 2, off16)` and `c->seg[op == 0xC5 ? 1 : 2] = (uint16_t)seg16`
  (`1` = `DS`, `2` = `ES`). Flags are unchanged. Baseline `i8086` (no new feature key).

### D2 — String port I/O `INS`/`OUTS` (`0x6C..0x6F`)

- Add `0x6C..0x6F` to the `md.rep != 0` allowlist alongside `0xA4..0xAF`.
- Gate all four opcodes with `GATE_FEAT(CPU_FEAT_I80186)` (introduced on 80186).
- Port is `DX` (low 16 bits). Width is `1` for `0x6C`/`0x6E`; for `0x6D`/`0x6F`,
  `w = (md.bits == 16 || md.op66) ? 2 : 4` (`REX.W` ignored, matching `EC..EF` in `ADR-0285`).
- Address width is `md.addr_w`, `amask = width_mask(md.addr_w)`, `step = bit(c, EXEC_F_DF) ? -w : w`.
- When `md.rep != 0 && count == 0`, return immediately with zero memory accesses and zero port
  callbacks.
- For each iteration (or once when `!md.rep`):
  - `INS` (`0x6C`/`0x6D`): require `c->on_port_in != NULL` (else `EXEC_ERR_UNSUPPORTED`), read
    `v = c->on_port_in(c->on_port_user, port, w)`, store `v` to `ES:DI` (segmented 16-bit) or
    `DI` (flat), advance `DI` by `step` (masked by `amask`), increment `c->step_port_accesses`.
  - `OUTS` (`0x6E`/`0x6F`): read `v` from `src_seg:SI` (honoring `md.seg_override` in
    segmented 16-bit) or `SI` (flat); if `c->step_err != EXEC_OK`, break before invoking any
    callback; require `c->on_port_out != NULL` (else `EXEC_ERR_UNSUPPORTED`), call
    `c->on_port_out(c->on_port_user, port, w, (uint32_t)(v & width_mask(w)))`, advance `SI` by
    `step` (masked by `amask`), increment `c->step_port_accesses`.
  - When `md.rep != 0`, decrement `count` (masked by `amask`) and stop when `count == 0`.
- Commit `SI`/`DI` (and `CX` if `md.rep`) after the loop. Flags are unchanged.
- Existing `exec_step_core` snapshot and write-log rollback apply on `EXEC_ERR_MEM_RANGE` and
  `EXEC_ERR_UNSUPPORTED`.

## 3. Alternatives considered and rejected

1. **Allow `LDS`/`LES` in flat 16-bit mode**: rejected — flat mode ignores `DS`/`ES` for data
   translation, so updating them would diverge from real-mode semantics (same reason as
   `ADR-0319` §3).
2. **Allow `INS`/`OUTS` on 8086 profile without `i80186` gating**: rejected — `INS`/`OUTS`
   were introduced on the 80186; gating them matches `PUSHA`/`POPA`/`ENTER`/`LEAVE` (`ADR-0288`).
3. **Add `LFS`/`LGS`/`LSS` (`0F B2/B4/B5`) in the same batch**: rejected — `ExecCpu` does not
   model `FS`/`GS` selectors in 16/32-bit modes (only 64-bit `fs_base`/`gs_base` from `ADR-0316`).

## 4. Consequences

### Positive

- Completes the common real-mode far-pointer and port-buffer primitives in `tatum_embed`.
- Zero ABI, `TatumEmbedCpuState`, CLI, or diagnostic-code changes.

### Negative / Risks

- `LDS`/`LES` in 32-bit protected mode and `LFS`/`LGS`/`LSS` remain unsupported by design.

## 5. Verification and Examples

- TDD red before green:
  - `tests/unit/test_exec.c`:
    - `phase20_lds_les`: `C5`/`C4` in segmented 16-bit mode (including `ES:` override and
      `0x67` 64 KiB segment-limit check), `mod == 3` rejection, flat 16-bit rejection, 32-bit
      `C5` rejection, and 32/64-bit `C4` VEX3 regression.
    - `phase20_ins_outs`: `6C..6F` single and `REP` forms with `DF=0/1`, `count=0` no-op,
      `0x66` operand width, `0x67` address width, `seg_override` on `OUTS`, missing callback
      rejection, `i80186` gate (and real-mode `#UD` delivery), and `step_port_accesses` /
      `cycle_count` verification.
  - `tests/unit/test_tatum_embed.c`:
    - `cpu_phase20_public_contract`: `lds`/`les` and `rep insb`/`rep outsb` end-to-end via the
      public embedding API.
- Expected values derived from Intel SDM Vol. 2 (`LDS`/`LES`, `INS`/`OUTS`).
- Full verification: Debug/Release CTest + `python tools/verify.py --gates-only`.
