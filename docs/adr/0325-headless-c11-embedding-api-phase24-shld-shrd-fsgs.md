---
title: "Headless C11 embedding API Phase 24: SHLD/SHRD, LFS/LGS, and PUSH/POP FS/GS (L2)"
adr_id: ADR-0325
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-03
source_of_truth: false
---

# ADR-0325 Headless C11 Embedding API Phase 24: `SHLD`/`SHRD`, `LFS`/`LGS`, and `PUSH`/`POP FS/GS` (L2)

- **Status**: Accepted (2027-01-03; owner approved via "批准"; §2 D1 amended 2027-01-03 per owner decision "(a)" to defer to `ADR-0289`)
- **Date**: 2027-01-03
- **Scope**: Extend the offline execution engine (`src/exec.c`, `src/exec_alu.c`, `src/exec_core.c`) with the Option A integer/segment gap bundle from the Phase 24 gap audit: `0F A4/A5` `SHLD`, `0F AC/AD` `SHRD`, `0F B4/B5` `LFS`/`LGS`, `0F A0/A8` `PUSH FS/GS`, `0F A1/A9` `POP FS/GS`, and segmented 16-bit `0x64`/`0x65` `FS:`/`GS:` prefix support so loaded selectors are usable. Unit tests in `tests/unit/test_exec.c` and `tests/unit/test_tatum_embed.c`; document sync in `docs/design-execution-engine.md`.
- **Related**: `ADR-0289` (Phase 7, authoritative for `SHLD`/`SHRD`), `ADR-0281` (Phase 1), `ADR-0284` (Phase 2), `ADR-0316` (Phase 16 `fs_base`/`gs_base`), `ADR-0320` (Phase 20 `LDS`/`LES`), `ADR-0322` (Phase 22 `LSS`), `ADR-0323` (Phase 23), `ADR-0324` (M2 segment descriptor caches), `TC-565`, INV-01, INV-05, INV-08.
- **Technical selection sync**: [`docs/technology-selection.md`](../technology-selection.md) §7.23 (approved 2027-01-03; amended 2027-01-03 with the D1 deferral).

## 1. Background and problem

After `ADR-0323` (Phase 23 / `TC-553`), the Phase 24 gap audit compared the pure-integer legacy rows of `tools/insns.dat` against the `case 0x0F:` dispatch of `src/exec.c`. Two coherent families remain that need no floating-point/vector state and no new public API:

1. **Far-pointer loads** `0F B4` (`LFS`) and `0F B5` (`LGS`), `i386`-gated (`tools/insns.dat` lines 2862–2863). `LDS`/`LES` (`ADR-0320`) and `LSS` (`ADR-0322`) are already implemented; `LFS`/`LGS` complete the family.
2. **Segment-register stack operations** `0F A0/A8` (`PUSH FS`/`PUSH GS`) and `0F A1/A9` (`POP FS`/`POP GS`), `i386`-gated (`tools/insns.dat` lines 2543–2544, 2558–2559). `0x8C`/`0x8E` currently reject FS/GS (`src/exec.c` lines 1497, 1507).

**Correction to the original gap audit (2027-01-03)**: the initial draft of this ADR also listed `0F A4/A5` `SHLD` and `0F AC/AD` `SHRD` (`tools/insns.dat` lines 2503–2506) as unsupported. That was a false negative: `case 0x0F:` in `src/exec.c` is not one switch but a series of `if (cc == ...)` branches spread over ~1100 lines, and the audit missed the existing arm at `src/exec.c:1961`. `SHLD`/`SHRD` were already implemented under `ADR-0289` §4 rule 4 (`exec_i_shld_shrd_flags` in `src/exec_alu.c:287`), with passing tests at `tests/unit/test_exec.c:6213`. Per owner decision "(a)" on 2027-01-03, §2 D1 now defers to `ADR-0289` and adds no implementation; Phase 24's net-new work is D2–D4.

Without `0x64`/`0x65` in segmented 16-bit real mode, a loaded `FS`/`GS` selector cannot affect memory addressing and `LFS`/`LGS` are write-only. `ExecCpu` already carries `seg_cache[6]` descriptor caches (slots 4/5 = FS/GS, `src/exec.h` line 158), `exec_i_pm_load_seg` already accepts slots 4/5 (`src/exec_pm.c` line 96), and `exec_i_step_core` snapshots `seg_cache[6]` (`src/exec.c` line 20); no `ExecCpu` or `TatumEmbedCpuState` field needs to change.

## 2. Decision

D2–D4 are L2 (new instruction semantics in the execution engine); D1 is a no-op deferral to `ADR-0289`. No new public API field, `ExecResult` code, `TatumEmbedCpuState` field, CLI option, or diagnostic code is added.

### D1 — `0F A4/A5` `SHLD` and `0F AC/AD` `SHRD`: deferred to `ADR-0289` (no implementation change)

- `SHLD`/`SHRD` are **already implemented** by `ADR-0289` §4 rule 4: `src/exec.c:1961` dispatches `0F A4/A5/AC/AD` with `GATE_FEAT(CPU_FEAT_I386)`, rejecting `LOCK`/`REP`; `src/exec_alu.c:287` `exec_i_shld_shrd_flags` implements the 2×width concatenation shift for `md.width` 2/4/8 (with `0x66` / `REX.W` width selection and the `0x1F`/`0x3F` count mask), updating `CF`/`SF`/`ZF`/`PF` and `OF` on `count == 1` while leaving `AF` unchanged; `count == 0` leaves destination and flags unchanged.
- **This ADR adopts `ADR-0289` §4 rule 4 as authoritative for `SHLD`/`SHRD` and introduces no helper, no code change, and no test change for D1.** In particular, the original draft's `exec_i_double_shift_flags` bit-by-bit helper is withdrawn, and the existing expectation at `tests/unit/test_exec.c:6213` (`CF = 0` for 16-bit `count = 17`) stands.

#### Intel SDM Vol. 2B on `SHLD`/`SHRD` `count > operand size` (recorded 2027-01-03)

Owner decision "(a)" was taken after checking the authoritative manual. Intel SDM Vol. 2B, `SHLD—Double Precision Shift Left` (pp. 4-611–4-612) and `SHRD—Double Precision Shift Right` (pp. 4-614–4-615), states:

- **Description**: the count is first masked (5 bits → 0..31 in non-64-bit modes and 64-bit default-operand-size mode; 6 bits → 0..63 with `REX.W`). *"If a count is greater than the operand size, the result is undefined."*
- **Operation** (`IF COUNT > SIZE` branch):
  ```
  DEST is undefined;
  CF, OF, SF, ZF, AF, PF are undefined;
  ```
- **Flags Affected**: *"If the count is 1 or greater, the CF flag is filled with the last bit shifted out of the destination operand ... For a 1-bit shift, the OF flag is set if a sign change occurred; otherwise, it is cleared. ... If the count operand is 0, the flags are not affected. If the count is greater than the operand size, the flags are undefined."*

| Masked count | Intel SDM Vol. 2B | Project behavior (`ADR-0289` §4 rule 4) |
| --- | --- | --- |
| `0` | Destination and flags unchanged | Unchanged |
| `1 .. SIZE` | 2×width concatenated shift; `CF` = last bit shifted out of destination; `SF`/`ZF`/`PF` from result; `OF` updated for `count == 1`; `AF`/`OF` for `count > 1` undefined | Deterministic convention: `AF` unchanged, `OF` unchanged for `count > 1` |
| `> SIZE` (16-bit operands only, count 17..31) | **DEST and all flags (`CF`, `OF`, `SF`, `ZF`, `AF`, `PF`) undefined** | Deterministic closed-form continuation: `SHLD` `result = (src << (count - 16)) & 0xFFFF`, `CF = 0`; `SHRD` `result = (src >> (count - 16)) & 0xFFFF`, `CF = 0` |

Thus `CF = 0` (`ADR-0289`) and `CF = 1` (the withdrawn bit-loop draft of this ADR) are **both project-specific deterministic conventions inside an SDM-undefined region**; neither is mandated by the SDM and neither violates it. For `AX = 0x1234`, `BX = 0xABCD`, 16-bit `SHLD` `count = 17`, both give `AX = 0x579A` and differ only in `CF`. Keeping the already-shipped `ADR-0289` rule avoids changing existing behavior, tests, and `src/exec_alu.c` (`INV-01`, `INV-08`).

### D2 — `0F B4` `LFS` and `0F B5` `LGS`

- `GATE_FEAT(CPU_FEAT_I386)`; segmented 16-bit real mode only (`c->segmented && md.bits == 16`), rejecting `md.lock`, `md.rep`, and `md.op66` (`EXEC_ERR_UNSUPPORTED`), matching the `LSS` contract in `ADR-0322` D4.
- Memory operand only (`rm.mod == 3` → `EXEC_ERR_UNSUPPORTED`); when `rm.addr_w == 4`, require `rm.addr <= 0xFFFCu` else `EXEC_ERR_MEM_RANGE`.
- Read `off16` and `sel16` as two consecutive 2-byte words via `exec_i_mem_get_seg`; on memory error propagate `c->step_err`.
- Write `off16` to `exec_i_reg_set(c, rm.reg, 2, off16)`, set `c->seg_cache[EXEC_SEG_FS/EXEC_SEG_GS].sel = sel16`, and set real-mode `c->fs_base`/`c->gs_base = (uint64_t)sel16 << 4`. Both `seg_cache[6]` and `fs_base`/`gs_base` are already covered by the step snapshot, so rollback on a failed step is atomic.

### D3 — `0F A0/A8` `PUSH FS/GS` and `0F A1/A9` `POP FS/GS`

- `GATE_FEAT(CPU_FEAT_I386)`; reject `LOCK`/`REP`. In 64-bit mode these opcodes are `#UD`; Phase 24 returns `EXEC_ERR_UNSUPPORTED` with zero state change (see non-goals).
- Selector source is `c->seg_cache[EXEC_SEG_FS/EXEC_SEG_GS].sel` (initial `0`).
- `PUSH`: `sp = exec_i_reg_get(c, EXEC_SP, sp_w) - md.stack_w`, then `exec_i_stack_put(c, &md, sp, md.stack_w, sel)` and update `SP`; the 16-bit selector is zero-extended when `md.stack_w == 4` (32-bit mode).
- `POP`: `sel = (uint16_t)exec_i_stack_get(c, &md, sp, md.stack_w)`, advance `SP`, then commit the selector:
  - When `exec_i_pm_active(c)`: call `exec_i_pm_load_seg(c, EXEC_SEG_FS/EXEC_SEG_GS, sel)`; map architectural exceptions via `exec_i_pm_raise_exc` (same pattern as `0x8E` at `src/exec.c` line 1512).
  - Otherwise: set `c->seg_cache[4/5].sel = sel`, and in segmented 16-bit real mode also set `c->fs_base`/`c->gs_base = (uint64_t)sel << 4`.
- Stack writes go through the existing `exec_i_stack_put` / `step_writes` journal, so rollback on a failed step is atomic.

### D4 — Segmented 16-bit `0x64`/`0x65` `FS:`/`GS:` prefix

- In the prefix loop at `src/exec.c` line 207, accept `0x64` → `md.seg_override = 4` and `0x65` → `md.seg_override = 5` when `cpu->segmented` is true (64-bit `fs_base`/`gs_base` overrides at line 161 stay unchanged; 32-bit flat mode is untouched).
- Extend `exec_i_seg_lin` (`src/exec_core.c` line 286) so that `seg_idx >= 4` uses `c->seg_cache[seg_idx].sel << 4` instead of `c->seg[seg_idx] << 4`; `seg_idx < 4` is byte-for-byte unchanged. `exec_i_mem_get_seg` already accepts arbitrary `seg_idx` and now works for FS/GS.

### Not in this batch (ADR-0325)

- 32-bit protected-mode `LFS`/`LGS` (`m16:32` form) and architectural `#UD` delivery for `LFS`/`LGS` / `PUSH`/`POP FS/GS` in 64-bit mode.
- `MOV r/m16, FS/GS` (`0x8C`) and `MOV FS/GS, r/m16` (`0x8E`) selector extensions; `LAR`/`LSL`, `CLTS`/`INVD`/`WBINVD`, `MOVDIRI`/`MOVDIR64B`, hint NOPs, CET shadow-stack instructions, and M6 floating-point/vector execution (`ADR-0324` §2).

## 3. Alternatives and reasons for rejection

1. **Bundle system-mode instructions (`LAR`/`LSL`/`CLTS`/`INVD`/`WBINVD`) into Phase 24**: rejected after owner selection of Option A — `LAR`/`LSL` require exposing `pm_fetch_raw_desc` from `src/exec_pm.c` and privilege/granularity checks, coupling a small integer gap batch to M2 descriptor-table internals. Keep for a separate ADR.
2. **Include `0F 19..1E` hint NOPs or CET shadow-stack instructions**: rejected — hint NOPs are pure decode-and-skip with low value, while CET requires new shadow-stack state (`SSP`) and MSRs, outside a Phase 24 integer gap batch.
3. **Replace `ADR-0289`'s `CF = 0` continuation with a bit-by-bit loop (`CF = 1`) for 16-bit `SHLD`/`SHRD` `count > 16`**: rejected (owner decision "(a)", 2027-01-03). Intel SDM Vol. 2B leaves `DEST` and all flags undefined there, so neither rule is more SDM-conformant than the other; changing `exec_i_shld_shrd_flags` and the existing passing test at `tests/unit/test_exec.c:6213` would be churn with no specification gain. Two further sub-options — rejecting that legal encoding with `EXEC_ERR_UNSUPPORTED`, or adding a duplicate `exec_i_double_shift_flags` helper — are likewise rejected. `ADR-0289` stays authoritative.
4. **Extend `ExecCpu.seg[4]` to `seg[6]` and add `fs_sel`/`gs_sel` fields**: rejected — `ExecCpu` is snapshotted every step and mirrored into the ABI-compatible `TatumEmbedCpuState` (`ADR-0281`); reusing `seg_cache[4/5].sel` avoids a struct-layout change and keeps `TatumEmbedCpuState.struct_size` compatibility untouched.

## 4. Complete examples (positive and negative)

Positive (opcodes accepted by `ExecCpu`; expected results hand-derived from Intel SDM Vol. 2B; `SHLD`/`SHRD` rows are already supported by `ADR-0289`, the rest are new in Phase 24):

```nasm
bits 16
shld ax, bx, 4          ; 0F A4 C3 04: already supported (ADR-0289)
shrd ax, bx, cl         ; 0F AD C3: already supported (ADR-0289), count CL & 0x1F
lfs bx, [0x0120]        ; 0F B4 1E 20 01: BX = off16, FS = sel16, fs_base = sel16 << 4
push fs                 ; 0F A0: push 2-byte FS selector
pop gs                  ; 0F A9: pop 2-byte GS selector
mov ax, [fs:0x0010]     ; 64 A1 10 00: linear = (FS << 4) + 0x10 (A20 applied)

bits 32
shld eax, ebx, 8        ; 0F A4 C3 08: already supported (ADR-0289)
push gs                 ; 0F A8: push 2-byte GS selector zero-extended to 4 bytes
```

Negative (deterministic rejections with zero state change):

```nasm
bits 16
cpu 8086
shld ax, bx, 1          ; EXEC_ERR_UD (no CPU_FEAT_I386)
push fs                 ; EXEC_ERR_UD (no CPU_FEAT_I386)

bits 64
lfs rbx, [rdi]          ; EXEC_ERR_UNSUPPORTED (64-bit LFS/#UD out of scope)
push fs                 ; EXEC_ERR_UNSUPPORTED (64-bit PUSH FS/#UD out of scope)
lock shld ax, bx, 1     ; EXEC_ERR_UNSUPPORTED (LOCK not allowed)
```

## 5. Compatibility and impact

- Additive: `0F B4/B5` `LFS`/`LGS`, `0F A0/A1/A8/A9` `PUSH`/`POP FS/GS`, and segmented 16-bit `0x64`/`0x65` prefixes now execute; `0x64`/`0x65` acceptance in segmented 16-bit mode is new (previously rejected as unknown prefix bytes), so no existing case or Golden file depends on the old rejection. `SHLD`/`SHRD` (D1) is unchanged from `ADR-0289` — no existing instruction path, helper, or test expectation is altered.
- No `ExecCpu`, `TatumEmbedCpuState`, `ExecResult`, CLI, or diagnostic-code changes; no generated artifacts affected. `docs/design-execution-engine.md` §1.1/§10 documents the new phase (INV-01).

## 6. Consequences

### Positive

- Completes the `LDS`/`LES`/`LSS`/`LFS`/`LGS` family and FS/GS selector stack save/restore for segmented real-mode and 32-bit flat kernels, with atomic rollback via existing snapshot and `step_writes`; `SHLD`/`SHRD` were already complete under `ADR-0289`.

### Negative

- `SHLD`/`SHRD` in the SDM-undefined 16-bit `count > 16` region keeps the project-specific `CF = 0` definition from `ADR-0289` §4 rule 4; a reference emulator may differ there without either side violating the SDM (see §2 D1 for the recorded SDM wording).
- 64-bit `#UD` delivery for `LFS`/`LGS` and `PUSH`/`POP FS/GS` remains deferred, so those encodings still return `EXEC_ERR_UNSUPPORTED` rather than raising `#UD` in PM/LM.

## 7. Review triggers

1. A downstream kernel/bootloader requires 32-bit protected-mode `LFS`/`LGS` or 64-bit architectural `#UD` delivery for these opcodes → open a new L2 ADR extending Phase 24.
2. A Bochs differential trace disagrees with `SHLD`/`SHRD` flags or results on `count <= operand size` → fix as a defect (`tracking/bug-log.md`) against SDM Vol. 2B and `ADR-0289` §4 rule 4. Do not file a defect for `count > operand size` flag differences (SDM-undefined).
3. A consumer requires `MOV FS/GS, r/m16` (`0x8E` extension) or `LAR`/`LSL` → open a separate system-instruction ADR.

## 8. Basis

- `tools/insns.dat` lines 2503–2506 (`shld`/`shrd`, already implemented), 2543–2544/2558–2559 (`push`/`pop fs`/`gs`), 2862–2863 (`lfs`/`lgs`).
- Intel SDM Vol. 2B `SHLD—Double Precision Shift Left` (pp. 4-611–4-612), `SHRD—Double Precision Shift Right` (pp. 4-614–4-615), `LFS`/`LGS`/`PUSH`/`POP` instruction pages; Vol. 3A Ch. 3/5 for protected-mode segment loading.
- `src/exec.c` `case 0x0F:` dispatch (lines 1656–2781; existing `SHLD`/`SHRD` arm at line 1961), prefix loop (lines 200–225), `0x8C`/`0x8E` and `0x06..0x1F` (lines 1493–1557), `LSS` (lines 1684–1710), `0xC0..0xD3` count mask (line 698).
- `src/exec_alu.c` `exec_i_shift_flags` (line 192), `exec_i_shld_shrd_flags` (line 287), `src/exec_core.c` `exec_i_seg_lin` (line 286), `src/exec_pm.c` `exec_i_pm_load_seg` (line 96), `src/exec.h` `ExecCpu.seg_cache[6]` (line 158); `tests/unit/test_exec.c` line 6213 (existing `SHLD` count 17 expectation).
- `ADR-0289` §4 rule 4 (authoritative for `SHLD`/`SHRD`), `ADR-0320` (Phase 20 `LDS`/`LES`), `ADR-0322` D4 (`LSS`), `ADR-0323` (Phase 23), `ADR-0324` M2 (descriptor caches); `AGENTS.md` §2.1, §5, §10, INV-01, INV-05, INV-08.
