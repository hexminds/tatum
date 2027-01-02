---
title: "Headless C11 embedding API Phase 25: FS/GS selector moves, protected-mode LFS/LGS/LSS, and 64-bit segment-register stack semantics (L2)"
adr_id: ADR-0326
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-03
source_of_truth: false
---

# ADR-0326 Headless C11 embedding API Phase 25: FS/GS Selector Moves, Protected-Mode `LFS`/`LGS`/`LSS`, and 64-bit Segment-Register Stack Semantics (L2)

- **Status**: Accepted (2027-01-03; owner approved via "批准")
- **Date**: 2027-01-03
- **Scope**: Complete the segment-register instruction family in the offline execution engine (`src/exec.c`): `0x8C`/`0x8E` accept FS/GS selector slots and `0x8C` register destinations are written at operand size (fixing `BUG-098`); `0F B2/B4/B5` (`LSS`/`LFS`/`LGS`) execute the `m16:32` (and `66` `m16:16`) forms in 32-bit protected mode; 64-bit mode executes the valid `0F A0/A1/A8/A9` `PUSH`/`POP FS/GS` and raises architectural `#UD` for the invalid `0x06/0x07/0x0E/0x16/0x17/0x1E/0x1F` `PUSH`/`POP ES/CS/SS/DS`. Unit tests in `tests/unit/test_exec.c` and `tests/unit/test_tatum_embed.c`; document sync in `docs/design-execution-engine.md`.
- **Related**: `ADR-0286` (Phase 4 segment `MOV`/`PUSH`/`POP`; D3 rule 3 superseded for `0x8C` register-destination width), `ADR-0018` §1.4 (`0x8C` hardware width measurement), `ADR-0324` M2/M4 (segment descriptor caches and long mode), `ADR-0325` (Phase 24 `LFS`/`LGS`/`PUSH`/`POP FS/GS` and segmented `0x64`/`0x65`; its "Not in this batch" 64-bit premise corrected in §1), `ADR-0322` (`LSS` real-mode form), `TC-566`, `BUG-098`, `INV-01`, `INV-05`, `INV-08`.
- **Technical selection sync**: [`docs/technology-selection.md`](../technology-selection.md) §7.24 (approved 2027-01-03; discussion recorded in §3 below).

## 1. Background and problem

After `ADR-0325` / `TC-565` (Phase 24), FS/GS selectors live in `ExecCpu.seg_cache[4/5].sel`, `PUSH`/`POP FS`/`GS` work in 16/32-bit modes, and segmented 16-bit `0x64`/`0x65` prefixes translate through `seg_cache[4/5].sel << 4`. The segment-register family is still incomplete in three places, and one Phase 24 premise was factually wrong:

1. **`0x8C`/`0x8E` reject FS/GS slots.** `src/exec.c` lines 1497–1506 (`case 0x8C`) and 1507–1524 (`case 0x8E`) treat ModRM reg fields 4 and 5 as unsupported in every mode, even though `seg_cache[4/5].sel` is already the architectural FS/GS selector source and `exec_i_pm_load_seg` already accepts slots 4 and 5 (`src/exec_pm.c` line 96).
2. **`LSS`/`LFS`/`LGS` (`0F B2/B4/B5`) only run in segmented 16-bit real mode.** `src/exec.c` lines 1688–1710 (`LSS`) and 1715–1745 (`LFS`/`LGS`) require `c->segmented && md.bits == 16`; 32-bit protected-mode (`CR0.PE=1`, `md.bits == 32`) returns `EXEC_ERR_UNSUPPORTED`, although `exec_i_pm_load_seg`/`exec_i_pm_raise_exc` already provide the descriptor checks and exception delivery those instructions need.
3. **64-bit segment-register stack opcodes do not follow the SDM.**
   - `ADR-0325` §2 "Not in this batch" claimed "architectural `#UD` delivery for `LFS`/`LGS` / `PUSH`/`POP FS/GS` in 64-bit mode". That premise is wrong for both families. Intel SDM Vol. 2 lists `LFS`/`LGS`/`LSS` as valid in 64-bit mode (`LFS r32, m16:32` = `0F B4 /r`; `LFS r64, m16:64` = `48 0F B4 /r`), and `PUSH`/`POP FS`/`GS` as valid in 64-bit mode (`0F A0`/`0F A9`; NASM 3.02 assembles both under `bits 64`). The segment-stack opcodes that are actually invalid in 64-bit mode are `PUSH ES/CS/SS/DS` (`06/0E/16/1E`) and `POP ES/SS/DS` (`07/17/1F`).
   - Current behavior is therefore inconsistent in 64-bit mode: the valid `0F A0/A1/A8/A9` return `EXEC_ERR_UNSUPPORTED` (`src/exec.c` lines 1754–1757), and the invalid `06/07/0E/16/17/1E/1F` also return `EXEC_ERR_UNSUPPORTED` (`src/exec.c` lines 1538–1541, 1553–1556) instead of raising `#UD`.
4. **`0x8C` register-destination width is wrong (`BUG-098`, `INV-01`).** `tools/insns.dat` lines 2045–2066 and `ADR-0018` §1.4 (hardware measurement, 2026-11-20 `TC-068`, `temp/masm/hwprobe/`) establish that `8C /r` writes 16/32/64 bits zero-extended to a register destination and exactly 2 bytes to a memory destination: `8C C0` with `RAX=0xFFFFFFFFFFFFFFFF`, `ES=0x2B` leaves `RAX=0x000000000000002B`; `66 8C C0` leaves `FF FF FF FF FF FF 00 2B`; `48 8C C0` leaves `00 00 00 00 00 00 00 2B`; `8C 00`/`66 8C 00`/`48 8C 00` all write only `2B 00` to memory. The executor always writes 2 bytes (`exec_i_rm_put(c, &rm, 2, md.rex, ...)` at `src/exec.c:1503`), and `ADR-0286` D3 rule 3 / `docs/design-execution-engine.md` §2.7 codified "operand width is fixed at 16 bits regardless of `66`/`REX.W`", with `tests/unit/test_exec.c:2621-2632` locking `48 8C C0` to "upper bits kept". The assembler side already emits the correct widths (`bits 32`: `mov eax, es` = `8C C0`; `bits 64`: `mov rax, es` = `48 8C C0`), so the executor contradicts both the SDM/hardware and the assembler contract (`INV-01`).

## 2. Decision

D1–D3 are L2 (new instruction semantics in the execution engine). No new public API field, `ExecResult` code, `TatumEmbedCpuState` field, CLI option, or diagnostic code is added.

### D1 — `0x8C`/`0x8E` FS/GS selector slots and `0x8C` register-destination width (`BUG-098`)

- **`0x8C` (`MOV r/m16, Sreg`)**:
  - Accept ModRM reg fields 0..5 (`0=ES, 1=CS, 2=SS, 3=DS, 4=FS, 5=GS`); reg fields 6/7 (including `REX.R` values >= 8) stay `EXEC_ERR_UNSUPPORTED` with zero state change.
  - Selector source: fields 0..3 keep `c->seg[exec_i_seg_slot[rm.reg]]`; fields 4/5 read `c->seg_cache[EXEC_SEG_FS/EXEC_SEG_GS].sel`.
  - Width: when `rm.mod == 3` (register destination), write `w = md.width` (2 in 16-bit mode or with `66`; 4 by default in 32/64-bit modes; 8 with `REX.W`) with the selector zero-extended to `w` bits via `exec_i_op_set(c, rm.rm, w, md.rex, sel)` — in 64-bit mode the existing `exec_i_reg_set` rule (`ADR-0300`, 32-bit write zero-extends to 64 bits) applies for `w == 4`. When `rm.mod != 3` (memory destination), keep the 2-byte `exec_i_rm_put(c, &rm, 2, md.rex, sel)` (`m16`). This conforms to SDM Vol. 2 `MOV` and `ADR-0018` §1.4, and supersedes `ADR-0286` D3 rule 3's fixed 16-bit write.
- **`0x8E` (`MOV Sreg, r/m16`)**:
  - Accept reg fields 0, 2, 3, 4, 5; reg field 1 (`CS`) and 6/7 stay `EXEC_ERR_UNSUPPORTED`.
  - Source is always the low 16 bits of the r/m16 operand (2-byte register read or `m16` memory read), unchanged from `ADR-0286` D3 rule 3 (SDM: `8E` always loads a 16-bit selector; `66`/`REX.W` do not change the encoding).
  - Slot map becomes `{EXEC_SEG_ES, EXEC_SEG_CS, EXEC_SEG_SS, EXEC_SEG_DS, EXEC_SEG_FS, EXEC_SEG_GS}`.
  - Protected mode (`exec_i_pm_active(c)`, 32-bit PM or 64-bit LM): call `exec_i_pm_load_seg(c, slot, sel)`; on error map `exec_i_pm_err_to_vec(r)` and deliver through `exec_i_pm_raise_exc(c, vec, true, sel, snap_ip, &ip, r)` (same pattern as the existing 0x8E arm). On success in 64-bit long mode (`exec_i_lm_active(c)`), sync `c->fs_base`/`c->gs_base` from `c->seg_cache[4/5].base` (the zero-extended 32-bit descriptor base; a null selector yields base 0).
  - Non-protected mode: slots 0..3 keep `c->seg[slot] = sel`; slots 4/5 set `c->seg_cache[slot].sel = sel`, and in segmented 16-bit real mode also set `c->fs_base`/`c->gs_base = (uint64_t)sel << 4`, mirroring `ADR-0325` D3's `POP FS/GS` convention. In flat 32/64-bit non-PM mode only the selector cache is updated.
  - Flags unchanged; cycle count 1; memory source counts 2 data bytes (existing).

### D2 — 32-bit protected-mode `LSS`/`LFS`/`LGS` (`0F B2/B4/B5`)

- **Mode gate**: allow `(c->segmented && md.bits == 16)` (existing segmented 16-bit real mode, unchanged) or `(exec_i_pm_active(c) && md.bits == 32)` (32-bit protected mode). Flat 32-bit non-PM (`CR0.PE=0`) and 64-bit modes stay `EXEC_ERR_UNSUPPORTED`.
- **Prefixes**: reject `LOCK` and `REP` in both modes. Segmented 16-bit still rejects `66` (unchanged). In PM32, `66` selects the 16-bit offset form (`md.width == 2`, `m16:16`), default operand size is 32-bit (`md.width == 4`, `m16:32`).
- **PM32 execution**:
  - `GATE_FEAT(CPU_FEAT_I386)` before ModRM decode (same order as the existing arm), then `DECODE_RM()`. Memory operand only: `rm.mod == 3` → `EXEC_ERR_UNSUPPORTED`.
  - Address is the flat `rm.addr` computed by `exec_i_decode_modrm` (existing PM32 instructions access memory the same way; paging and bounds checks happen inside `exec_i_mem_get`). Read the offset (`md.width` bytes) at `rm.addr` and the selector (2 bytes) at `rm.addr + md.width` via `exec_i_mem_get`; on `c->step_err != EXEC_OK` propagate `c->step_err` (memory range / page fault) with zero state change.
  - Validate and load the segment with `exec_i_pm_load_seg(c, slot, (uint16_t)sel)` where `slot` is `EXEC_SEG_SS` (`0F B2`), `EXEC_SEG_FS` (`0F B4`) or `EXEC_SEG_GS` (`0F B5`). On error compute `vec = exec_i_pm_err_to_vec(r)` and call `exec_i_pm_raise_exc(c, vec, true, (uint32_t)(uint16_t)sel, snap_ip, &ip, r)`: with an IDT gate present this delivers the architectural exception (`#GP`/`#NP`/`#SS`, error code = selector) and returns `EXEC_ERR_FAULT`; with the default IDT it returns the fallback error with full rollback.
  - Write the offset into `rm.reg` at `md.width` (`exec_i_reg_set(c, rm.reg, md.width, offset)`) **after** the segment load succeeds, so the destination register is unchanged when the selector check faults (SDM precise-exception semantics for restartable far-pointer loads). `LSS` updates `c->seg[3]` and `seg_cache[SS]` through `exec_i_pm_load_seg` and enforces the SS checks (writable data segment, DPL = CPL = RPL, present → `#SS`/`#NP`/`#GP`). The one-instruction interrupt shadow after loading SS is not modeled (same as `ADR-0286`/`ADR-0322`).
  - Data bytes/cycles follow existing accounting (`exec_i_mem_get` counts the `md.width + 2` memory bytes).

### D3 — 64-bit segment-register stack semantics

- **Invalid-in-64-bit opcodes** `0x06`/`0x0E`/`0x16`/`0x1E` (`PUSH ES/CS/SS/DS`) and `0x07`/`0x17`/`0x1F` (`POP ES/SS/DS`) when `md.bits == 64`: raise `#UD` through `exec_i_raise_ud(c, snap_ip, &nip)` (the same call `GATE_FEAT` uses): with an IDT gate present in PM/LM the vector-6 frame is delivered and the step returns `EXEC_ERR_FAULT`; with the default IDT or flat 64-bit mode it returns `EXEC_ERR_UD` with zero state change. This replaces `EXEC_ERR_UNSUPPORTED`.
- **Valid-in-64-bit opcodes** `0F A0/A1/A8/A9` (`PUSH`/`POP FS/GS`) when `md.bits == 64`: execute instead of rejecting. `PUSH` uses `sp_w = 8`, `step = md.stack_w` (8 default, 2 with `66`), value = the FS/GS selector zero-extended to `md.stack_w`, writes the slot and subtracts `step` from `SP`/`RSP`. `POP` reads one `md.stack_w` slot, takes the low 16 bits as the selector, advances `SP`/`RSP`, then commits the selector exactly as in D1: PM/LM active → `exec_i_pm_load_seg` with `exec_i_pm_err_to_vec` + `exec_i_pm_raise_exc` error mapping, and in long mode sync `fs_base`/`gs_base` from `seg_cache[4/5].base`; non-PM flat 64-bit → set `seg_cache[slot].sel` only. `LOCK`/`REP` rejection and the `i386` `GATE_FEAT` are unchanged.

### Not in this batch (ADR-0326)

- 64-bit `LFS`/`LGS`/`LSS` forms (`m16:32`/`m16:64`), flat 32-bit non-PM `LFS`/`LGS`/`LSS`, 32-bit PM `0x64`/`0x65` `FS:`/`GS:` prefixes and PM32 data-segment base/limit translation for ordinary memory operands (the engine's PM32 data path stays flat).
- `0x8E` reg field 1 (`CS`) and reserved fields 6/7 architectural `#UD` delivery (they keep the existing `EXEC_ERR_UNSUPPORTED` convention in every mode), `LAR`/`LSL`/`VERR`/`VERW`/`CLTS`/`INVD`/`WBINVD`/`ARPL`, hint NOPs/CET, `MOVDIRI`/`MOVDIR64B`, and M6 floating-point/vector execution (`ADR-0324` §2).

## 3. Alternatives and reasons for rejection

1. **Keep `ADR-0286` D3 rule 3's fixed 16-bit `0x8C` register write while adding FS/GS slots**: rejected — it contradicts Intel SDM Vol. 2 `MOV`, the `ADR-0018` §1.4 hardware measurement table, and the assembler's own `8C C0`/`48 8C C0` encodings (`INV-01`), and would leave `BUG-098` open while only fixing the easy half of the instruction.
2. **Convert 64-bit `0F A0/A1/A8/A9` to `#UD` (reading `ADR-0325`'s "64-bit `#UD` delivery" note literally)**: rejected — `PUSH`/`POP FS`/`GS` are valid in 64-bit mode (SDM Vol. 2 `PUSH`/`POP`; NASM 3.02 assembles them under `bits 64`); raising `#UD` would be architecturally wrong and would stop 64-bit code from saving/restoring FS/GS on the stack.
3. **Implement 64-bit `LFS`/`LGS`/`LSS` in this batch**: rejected — expands beyond the owner-selected Phase 25 scope and needs the `m16:64` memory shape and 64-bit destination rules; recorded as a follow-on trigger.
4. **Translate the PM32 `LFS`/`LGS`/`LSS` memory operand through `exec_i_pm_translate` over segment caches**: rejected — existing PM32 instruction memory operands use the flat EA from `exec_i_decode_modrm`/`exec_i_mem_get`; wiring full PM32 data-segment base/limit translation is a separate design change.

## 4. Complete examples (positive and negative)

Positive (bytes verified with NASM 3.02 and `tatum` where applicable; semantics from Intel SDM Vol. 2 and `ADR-0018` §1.4):

```nasm
bits 16
mov ax, fs              ; 8C E0: 16-bit write of seg_cache[4].sel
mov fs, ax              ; 8E E0: seg_cache[4].sel = sel, fs_base = sel << 4
bits 32
mov eax, es             ; 8C C0: EAX = ES selector zero-extended to 32 bits (BUG-098)
mov fs, eax             ; 8E E0: PM32 descriptor load through exec_i_pm_load_seg
lfs eax, [ebx]          ; 0F B4 03: PM32 m16:32, offset at [ebx], selector at [ebx+4]
lgs eax, [ebx]          ; 0F B5 03
lss esp, [ebx]          ; 0F B2 23: PM32, SS descriptor checks (#SS/#NP/#GP)
bits 64
mov rax, fs             ; 48 8C E0: RAX = selector zero-extended to 64 bits (BUG-098)
push fs                 ; 0F A0: 8-byte stack slot (66 -> 2-byte slot)
pop gs                  ; 0F A9: selector in low 16 bits, loads GS descriptor
```

Negative (deterministic rejections with zero state change, or architectural exceptions):

```nasm
bits 32
mov cs, ax              ; 8E C8: EXEC_ERR_UNSUPPORTED (CS load out of this batch)
lfs eax, [ebx]          ; flat 32-bit non-PM: EXEC_ERR_UNSUPPORTED
bits 64
push es                 ; 06: architectural #UD (EXEC_ERR_UD or delivered frame)
pop ds                  ; 1F: architectural #UD
lss rsp, [rbx]          ; 0F B2: valid in 64-bit mode but unimplemented -> EXEC_ERR_UNSUPPORTED
lock push fs            ; F0 0F A0: EXEC_ERR_UNSUPPORTED (LOCK rejected)
```

## 5. Compatibility and impact

- **Behavior changes**: `0x8C` register destinations in 32/64-bit modes now write 32/64 bits zero-extended (`BUG-098`; memory destinations stay 2 bytes); `0x8E`/`0x8C` reg fields 4/5 now execute; PM32 `LSS`/`LFS`/`LGS` now execute; 64-bit `0F A0/A1/A8/A9` now execute; 64-bit `06/07/0E/16/17/1E/1F` now raise `#UD` (`EXEC_ERR_UD` in flat 64-bit, delivered vector-6 frame in PM/LM).
- **Existing tests to update**: `tests/unit/test_exec.c` — `48 8C C0` expectation at lines 2621–2632 (now zero-extended 64-bit), seed `bad` arrays at lines 2653–2660 and 2699–2707 (FS/GS 0xE0/0xE8 become valid; keep 6/7 and CS), 64-bit `PUSH ES` (0x06) expectation at lines 2749–2754 and `POP DS` (0x1F) at lines 2792–2795 (`EXEC_ERR_UNSUPPORTED` → `EXEC_ERR_UD`), `phase24_push_pop_fs_gs` 64-bit expectations at lines 13273–13279 (now execute: 8-byte slot push/pop). Flat 32-bit `LSS`/`LFS`/`LGS` tests at lines 11874–11878 and 13181–13185 remain valid (`CR0.PE=0`).
- **No change**: `ExecCpu`/`TatumEmbedCpuState` layout, `ExecResult` values, CLI contract, diagnostics, generated artifacts, and segmented 16-bit / 32-bit flat behaviors outside the above. `docs/design-execution-engine.md` §1.1, §2.7, §6.5, §6.1, §9, §10 and `docs/zh-Hans/design-execution-engine.md` version alignment are synced (`INV-01`).

## 6. Consequences

### Positive

- The segment-register instruction family is consistent across 16/32/64-bit modes for the implemented forms: FS/GS selectors are readable/writable with `0x8C`/`0x8E`, `LSS`/`LFS`/`LGS` work in PM32, 64-bit can push/pop FS/GS, and invalid 64-bit segment-stack opcodes raise architectural `#UD`.
- `BUG-098` is fixed and the executor once again matches the SDM, the `ADR-0018` §1.4 hardware rows, and the assembler's encoding widths (`INV-01`).

### Negative

- `ADR-0286` D3 rule 3 is partially superseded (register-destination `0x8C` width) while its "no selector validation in real mode" and fixed `m16` memory rule stay; the supersession is recorded in this ADR and the design document so the two ADRs are not read as contradictory.
- PM32 `LFS`/`LGS`/`LSS` use the flat EA path like the rest of the PM32 engine; 64-bit `LFS`/`LGS`/`LSS` and flat-32 forms remain unsupported.

## 7. Review triggers

1. A downstream consumer requires 64-bit `LFS`/`LGS`/`LSS` (`m16:32`/`m16:64`), flat-32 non-PM far-pointer loads, or PM32 `FS:`/`GS:` base translation → open a new L2 ADR extending Phase 25.
2. A Bochs differential trace disagrees with `0x8C` widths or PM32 `LFS`/`LGS`/`LSS` exception ordering → fix as a defect (`tracking/bug-log.md`) against SDM Vol. 2 and `ADR-0018` §1.4.
3. A consumer requires `LAR`/`LSL`/`VERR`/`VERW`/`CLTS`/`INVD`/`WBINVD`/`ARPL` or `0x8E` CS/reserved `#UD` delivery → open a separate system-instruction ADR.

## 8. Basis

- `tools/insns.dat` lines 2045–2066 (`mov r16/m16,sreg`, `sreg,r16/m16`, `r32/m16,sreg`, `r64/m16,sreg`, `sreg,r32/m16`, `sreg,r64/m16` and the hardware-probe comments), 2543–2544/2558–2559 (`push`/`pop fs`/`gs`), 2861–2863 (`lss`/`lfs`/`lgs`).
- Intel SDM Vol. 2A `MOV` (`8C`/`8E` operand widths and FS/GS reg fields), Vol. 2B `LSS`/`LFS`/`LGS`, `PUSH`/`POP` (64-bit-mode validity), `PUSH`/`POP` segment variants; Vol. 3A Ch. 3/5 for protected-mode segment loading and exception codes.
- `docs/adr/0018-mov-sreg-operand-width.md` §1.4 (hardware measurement table rows `8C C0`, `66 8C C0`, `48 8C C0`, `8C 00`/`66 8C 00`/`48 8C 00`); `docs/adr/0286-headless-c11-embedding-api-phase4-*.md` D3 rules 3–4; `docs/adr/0325-headless-c11-embedding-api-phase24-shld-shrd-fsgs.md` §2 D3 and "Not in this batch".
- `src/exec.c` `case 0x8C`/`0x8E` (lines 1497–1524), `0x06/0x07/0x16/0x1E/0x17/0x1F` (lines 1531–1558), `0x0F` `cc == 0xB2` `LSS` (lines 1688–1710), `cc == 0xB4/B5` `LFS`/`LGS` (lines 1715–1745), `cc == 0xA0/A1/A8/A9` (lines 1747–1794); `src/exec_pm.c` `exec_i_pm_load_seg` (line 96), `exec_i_pm_err_to_vec`, `exec_i_pm_raise_exc` (line 723); `src/exec_core.c` `exec_i_raise_ud` (line 473); `src/exec_decode.c` `decode_modrm` segment-base handling (lines 224–228); `tests/unit/test_exec.c` lines 2603–2707, 2749–2795, 11815–11883, 13107–13290.
- `tests/unit/test_exec.c` `setup_pm32_flat`/`setup_lm64_flat`/`put_desc`/`put_gdt_desc64`/`put_idt_gate32`/`put_idt_gate64` fixtures (lines 12258–12680).
