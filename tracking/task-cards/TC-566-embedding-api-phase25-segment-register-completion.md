---
card_id: TC-566
title: "Embedding API Phase 25: FS/GS selector moves, PM32 LFS/LGS/LSS, and 64-bit segment-register stack semantics"
status: Done
level: L2
owner: funnyddq
created: 2027-01-03
related_adr: [ADR-0326]
related_task: [Embedding API Phase 25]
related_inv: [INV-01, INV-05, INV-08]
---

# TC-566 — Embedding API Phase 25: FS/GS selector moves, PM32 `LFS`/`LGS`/`LSS`, and 64-bit segment-register stack semantics

## Goal

Implement `ADR-0326` in `ExecCpu`: (D1) accept FS/GS reg fields in `0x8C`/`0x8E`, write `0x8C` register destinations at operand size (fixing `BUG-098`), and sync `fs_base`/`gs_base` on FS/GS loads; (D2) execute 32-bit protected-mode `LSS`/`LFS`/`LGS` (`0F B2/B4/B5`, `m16:32` and `66` `m16:16`); (D3) execute `PUSH`/`POP FS/GS` (`0F A0/A1/A8/A9`) in 64-bit mode and raise architectural `#UD` for the invalid 64-bit `06/07/0E/16/17/1E/1F` segment-stack opcodes. Owner approves `ADR-0326` (`Accepted`) and this card (`Confirmed`) before implementation code is written.

## Basis

- Specification clause: `docs/charter.md` §5; INV-01, INV-05, INV-08.
- Design section: `docs/design-execution-engine.md` §1.1, §2.7, §6.1, §6.5, §9, §10.
- ADR: `ADR-0326` (must be `Accepted` before coding); `ADR-0286` D3 rules 3–4 (partially superseded for `0x8C` register-destination width), `ADR-0018` §1.4 (`0x8C` hardware width rows), `ADR-0324` M2/M4, `ADR-0325` (Phase 24), `ADR-0322` (`LSS` real-mode form), `ADR-0300` (32-bit write zero-extension in 64-bit mode).
- Upstream plan item: `docs/plan/roadmap.md` §23; `tracking/bug-log.md` `BUG-098`.
- Technical selection sync: `docs/technology-selection.md` §7.24 (added in the same batch in which `ADR-0326` becomes `Accepted`; discussion recorded in `ADR-0326` §3).

## Change Level and Rationale

L2: adds new instruction semantics to the execution engine and changes language-visible behavior of existing encodings (`0x8C` width, 64-bit segment-stack `#UD`). No new public API field, `ExecResult` code, `TatumEmbedCpuState` field, CLI option, or diagnostic code; `ADR-0326` is required and drafted in this batch.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `src/exec.c` `case 0x8C` (lines 1497–1506): accept reg fields 0..5 (6/7 stay `UNSUPPORTED`); source `c->seg[exec_i_seg_slot[rm.reg]]` for 0..3 or `c->seg_cache[EXEC_SEG_FS/EXEC_SEG_GS].sel` for 4/5; register destination (`rm.mod == 3`) writes `md.width` via `exec_i_op_set(c, rm.rm, md.width, md.rex, sel)`, memory destination keeps 2-byte `exec_i_rm_put`.
   - `src/exec.c` `case 0x8E` (lines 1507–1524): accept reg fields 0, 2, 3, 4, 5 (1 = CS and 6/7 stay `UNSUPPORTED`); slot map extended to `{ES, CS, SS, DS, FS, GS}`; 16-bit source unchanged; PM path `exec_i_pm_load_seg` + `exec_i_pm_raise_exc`; after PM success in LM sync `fs_base`/`gs_base` from `seg_cache[4/5].base`; non-PM slots 4/5 set `seg_cache[slot].sel` and in segmented 16-bit also `fs_base`/`gs_base = sel << 4`.
   - `src/exec.c` `0x0F` `cc == 0xB2`/`0xB4`/`0xB5` (lines 1688–1745): allow `(c->segmented && md.bits == 16)` or `(exec_i_pm_active(c) && md.bits == 32)`; add PM32 branch (after `GATE_FEAT(CPU_FEAT_I386)` + `DECODE_RM()`, reject `rm.mod == 3`) reading `md.width` bytes offset + 2 bytes selector via `exec_i_mem_get`, `exec_i_pm_load_seg` for `EXEC_SEG_SS`/`FS`/`GS`, fault mapping through `exec_i_pm_err_to_vec` + `exec_i_pm_raise_exc` with `err_code = (uint16_t)sel`, then `exec_i_reg_set(c, rm.reg, md.width, offset)` only after success.
   - `src/exec.c` `0x06/0x07/0x0E/0x16/0x17/0x1E/0x1F` (lines 1531–1558): in 64-bit mode call `exec_i_raise_ud(c, snap_ip, &nip)` instead of `EXEC_ERR_UNSUPPORTED`.
   - `src/exec.c` `0x0F` `cc == 0xA0/A1/A8/A9` (lines 1747–1794): remove the 64-bit rejection; in 64-bit mode `PUSH` uses `sp_w = 8`, `step = md.stack_w`, value = selector zero-extended to `md.stack_w`; `POP` reads one `md.stack_w` slot, takes the low 16 bits, advances SP; commit path shared with D1 (PM/LM `exec_i_pm_load_seg` + `fs_base`/`gs_base` sync in LM; non-PM `seg_cache.sel` only).
   - `tests/unit/test_exec.c`: update existing expectations (lines 2621–2632, 2653–2660, 2699–2707, 2749–2754, 2792–2795, 13273–13279) and add `phase25_mov_sreg_fsgs_width`, `phase25_pm32_lss_lfs_lgs`, `phase25_seg_stack_64` (TDD red first).
   - `tests/unit/test_tatum_embed.c`: add `cpu_phase25_public_contract` (embedding API visibility + rollback).
   - `docs/adr/0326-...md`, `docs/adr/README.md`, `docs/technology-selection.md` §7.24, `docs/plan/roadmap.md` + `docs/zh-Hans/plan/roadmap.md` §23, `tracking/bug-log.md` (`BUG-098` → `Fixed`), `docs/design-execution-engine.md` + `docs/zh-Hans/design-execution-engine.md` version alignment, `tracking/development-log.md`, `.ai/handoff-practices.md`.
   - `tracking/task-cards/TC-566-...md`: this card.
2. **Approach**: reuse existing helpers only — `GATE_FEAT`, `DECODE_RM`, `exec_i_op_set`, `exec_i_rm_put`, `exec_i_rm_get`, `exec_i_mem_get`, `exec_i_reg_set`, `exec_i_pm_load_seg`, `exec_i_pm_err_to_vec`, `exec_i_pm_raise_exc`, `exec_i_raise_ud`, `exec_i_stack_put`/`exec_i_stack_get`, `exec_i_lm_active`, and the step snapshot; no `ExecCpu`/`TatumEmbedCpuState` layout change. FS/GS selectors stay in `c->seg_cache[4/5].sel` (`ADR-0325` D1), `fs_base`/`gs_base` stay separate words synced on LM loads.
3. **Compatibility and impact**: changes visible behavior of `0x8C` register-destination writes (3 modes), `0x8C`/`0x8E` reg fields 4/5 (previously `UNSUPPORTED`), PM32 `LSS`/`LFS`/`LGS`, 64-bit `PUSH`/`POP FS/GS`, and 64-bit `06/07/0E/16/17/1E/1F` (`UNSUPPORTED` → `#UD`). Existing tests to update are listed in `ADR-0326` §5; flat 32-bit non-PM `LSS`/`LFS` expectations (lines 11874–11878, 13181–13185) stay unchanged. No change to `ExecResult`, public API, CLI, diagnostics, or generated artifacts.
4. **Rejected alternatives and why**: (a) keep fixed 16-bit `0x8C` register write while adding FS/GS slots — contradicts SDM, `ADR-0018` §1.4, and the assembler widths (`INV-01`), leaves `BUG-098` open; (b) make 64-bit `0F A0/A1/A8/A9` raise `#UD` per `ADR-0325`'s erroneous note — `PUSH`/`POP FS/GS` are valid in 64-bit mode (SDM Vol. 2, NASM 3.02); (c) include 64-bit `LFS`/`LGS`/`LSS` — outside the owner-selected scope, needs `m16:64` rules; (d) route PM32 `LFS`/`LGS`/`LSS` memory through segment-cache translation — PM32 data path is flat by design, separate change. See `ADR-0326` §3.
5. **Verification method**: TDD red-before-green; expected values from Intel SDM Vol. 2 and `ADR-0018` §1.4 hardware table; bytes cross-checked with NASM 3.02 and `tatum` per `ADR-0326` §4. Full Debug + Release `ctest` and `python tools/verify.py`; `python tools/format.py` on modified C files.

## Files Allowed to Change (whitelist)

- `docs/adr/0326-headless-c11-embedding-api-phase25-segment-register-completion.md`
- `docs/adr/README.md`
- `docs/design-execution-engine.md`
- `docs/plan/roadmap.md`
- `docs/technology-selection.md`
- `docs/zh-Hans/design-execution-engine.md`
- `docs/zh-Hans/plan/roadmap.md`
- `src/exec.c`
- `tests/unit/test_exec.c`
- `tests/unit/test_tatum_embed.c`
- `tracking/bug-log.md`
- `tracking/task-cards/TC-566-embedding-api-phase25-segment-register-completion.md`

## Explicitly Forbidden

- No change outside the whitelist; no hand edits to generated artifacts (`AGENTS.md` §8, INV-02).
- No `ExecResult`, `TatumEmbedCpuState`, CLI, or diagnostic-code changes without a new ADR.
- No weakening of Golden expectations, test deletion, or warning suppression (`AGENTS.md` §8).
- No implementation code before `ADR-0326` is `Accepted` and `TC-566` is `Confirmed`.

## Test Plan (fill in before implementation)

- Tests added/modified: `tests/unit/test_exec.c` (`phase25_mov_sreg_fsgs_width`, `phase25_pm32_lss_lfs_lgs`, `phase25_seg_stack_64`); `tests/unit/test_tatum_embed.c` (`cpu_phase25_public_contract`).
- Red-phase command and expected failure: `cmake --build build/debug --target test_exec test_tatum_embed && ctest --test-dir build/debug -R '^(test_exec|test_tatum_embed)$' --output-on-failure`; the new phase25 cases fail because `0x8C`/`0x8E` reg 4/5, PM32 `LSS`/`LFS`/`LGS`, and 64-bit `PUSH`/`POP FS/GS` return `EXEC_ERR_UNSUPPORTED`, 64-bit `PUSH`/`POP ES/SS/DS` return `EXEC_ERR_UNSUPPORTED` instead of `EXEC_ERR_UD`, and `0x8C` register writes are 16-bit. Record exact failure count in the handoff.
- Failure paths: `#UD` (`EXEC_ERR_UD` in flat 64-bit, delivered vector-6 frame with IDT in PM/LM), `LOCK`/`REP` rejection on `LFS`/`LGS`/`LSS`/`PUSH`/`POP FS/GS`, PM32 `LFS`/`LGS`/`LSS` `#GP`/`#NP`/`#SS` (both default-IDT rollback and IDT-gate delivery, destination register unchanged), `rm.mod == 3` on `LFS`/`LGS`/`LSS`, `i386` profile gating, `0x8E` CS and reg 6/7 `UNSUPPORTED`, memory range errors, step rollback on fault.

## Acceptance

- [x] Red phase: tests written first and seen failing against the old `src/exec.c` (`test_exec` 98/7599, `test_tatum_embed` 12/1711); command: `cmake --build build/debug --target test_exec test_tatum_embed && ./build/debug/tests/unit/test_exec && ./build/debug/tests/unit/test_tatum_embed`
- [x] Green phase: `test_exec` 7599/7599, `test_tatum_embed` 1711/1711 checks pass
- [x] Full verification run per the matching row of `AGENTS.md` §2.2 (executor core code: failing test first + module tests + full Debug/Release ctest + `python tools/verify.py`): Debug/Release CTest 359 cases show only `version_e2e` `.dirty` on the uncommitted tree (6 expected host SKIPs)
- [x] Generated artifacts regenerated and passing their check scripts (none in this batch; `gen_ai_index` regenerated `.ai/STATUS.md` and both INDEX files)
- [x] Controlled documents bumped: `ADR-0326` 0.1 → 0.2 (approval), `docs/adr/README.md` 1.313 → 1.315, `docs/technology-selection.md` + zh-Hans 0.44 → 0.45, `docs/design-execution-engine.md` + zh-Hans 0.39 → 0.40, `docs/plan/roadmap.md` + zh-Hans 0.207 → 0.208
- [x] ADR approval synced to `docs/technology-selection.md` §7.24 in the same batch; close-out backfilled actual diagnostics and regression paths
- [x] `BUG-098` updated to `Fixed` with the card number at close-out
- [ ] Commit message contains a type prefix and a number anchor (pending owner commit authorization; `AGENTS.md` §9)
- [x] No new compiler warnings (two pre-existing `test_exec.c` warnings at lines 7032/12812 unchanged)

## Documents to Sync

- [ ] `docs/development-status.md` (snapshot — milestone-only, left to milestone transition per TC-565 precedent)
- [x] `tracking/development-log.md` (chronicle entry at close-out)
- [x] `docs/design-execution-engine.md` §1.1/§2.7/§6/§6.5/§9/§10, `docs/zh-Hans/design-execution-engine.md` version alignment, `docs/adr/README.md` index row, `docs/technology-selection.md` §7.24 + zh-Hans version, `docs/plan/roadmap.md` §23 + zh-Hans, `tracking/bug-log.md` `BUG-098`, `.ai/handoff-practices.md`

## Actual Changes / Deviations (fill in when done)

Owner approved `ADR-0326` (`Accepted`) and `TC-566` (`Confirmed`) on 2027-01-03 via "批准" (BUG-098 fixed in this batch).

**Implementation close-out (2027-01-03)**:
- `src/exec.c`: `0x8C` accepts reg 0..5 (source `seg[exec_i_seg_slot[reg]]` for 0..3, `seg_cache[4/5].sel` for FS/GS), writes register destinations at `md.width` via `exec_i_op_set` and keeps memory destinations at 2 bytes (`BUG-098` fixed); `0x8E` accepts reg 0,2,3,4,5 with the 6-entry `slot_map`, syncs `fs_base`/`gs_base` from `seg_cache[4/5].base` after a successful long-mode load, and in non-PM segmented 16-bit sets `fs_base`/`gs_base = sel << 4`; `LSS`/`LFS`/`LGS` add the PM32 branch (`exec_i_mem_get` offset+selector, `exec_i_pm_load_seg`, `exec_i_pm_raise_exc` with selector error code, destination written only after success), keeping segmented 16-bit behavior and rejecting flat32/64-bit; 64-bit `06/07/0E/16/17/1E/1F` call `exec_i_raise_ud`; `PUSH`/`POP FS/GS` execute in 64-bit mode (8-byte slot, `66` 2-byte slot, LM base sync on POP).
- `tests/unit/test_exec.c`: updated `ADR-0286`/`ADR-0325` expectations (`48 8C C0` → zero-extended, `0x8C`/`0x8E` bad arrays drop FS/GS fields, 64-bit `PUSH ES`/`POP DS` → `EXEC_ERR_UD`, 64-bit `PUSH FS`/`POP GS` now execute) and added `phase25_mov_sreg_fsgs_width`, `phase25_pm32_lss_lfs_lgs`, `phase25_seg_stack_64` (red 98/7599 → green 7599/7599).
- `tests/unit/test_tatum_embed.c`: added `cpu_phase25_public_contract` (red 12/1711 → green 1711/1711).
- `python tools/format.py` reflowed one line in `src/exec.c`; no new warnings.
- No deviation from `ADR-0326` D1–D3.

