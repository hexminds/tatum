---
card_id: TC-565
title: "Embedding API Phase 24: SHLD/SHRD, LFS/LGS, and PUSH/POP FS/GS"
status: Done
level: L2
owner: funnyddq
created: 2027-01-03
related_adr: [ADR-0325]
related_task: [Embedding API Phase 24]
related_inv: [INV-01, INV-05, INV-08]
---

# TC-565 — Embedding API Phase 24: `SHLD`/`SHRD`, `LFS`/`LGS`, and `PUSH`/`POP FS/GS`

## Goal

Implement `ADR-0325` (Option A of the Phase 24 gap audit) in `ExecCpu`: execute `0F A4/A5` `SHLD`, `0F AC/AD` `SHRD`, `0F B4/B5` `LFS`/`LGS`, `0F A0/A8` `PUSH FS/GS`, `0F A1/A9` `POP FS/GS`, and accept segmented 16-bit `0x64`/`0x65` `FS:`/`GS:` prefixes so that loaded selectors affect linear addresses. Owner approves `ADR-0325` (`Accepted`) and this card (`Confirmed`) before implementation code is written.

## Basis

- Specification clause: `docs/charter.md` §5; INV-01, INV-05, INV-08.
- Design section: `docs/design-execution-engine.md` §1.1, §2.2, §4, §6, §10.
- ADR: `ADR-0325` (must be `Accepted` before coding); `ADR-0320` (Phase 20 `LDS`/`LES`), `ADR-0322` D4 (`LSS`), `ADR-0323` (Phase 23), `ADR-0324` M2 (segment descriptor caches).
- Upstream plan item: `docs/development-status.md` §Next Steps (Embedding API follow-ons, each needs an L2 ADR).
- Technical selection sync: `docs/technology-selection.md` §7.23 (-added when `ADR-0325` is accepted; discussed in `ADR-0325` §3).

## Change Level and Rationale

L2: adds new instruction semantics to the execution engine (`change-control.md` §1: language-visible behavior). No new public API field, `ExecResult` code, CLI option, or diagnostic code; `ADR-0325` is required and drafted in this batch.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `src/exec_alu.c`, `src/exec_internal.h`: **no change** (D1 defers to `ADR-0289`; `exec_i_shld_shrd_flags` already implements `SHLD`/`SHRD`).
   - `src/exec_core.c`: extend `exec_i_seg_lin` so `seg_idx >= 4` reads `c->seg_cache[seg_idx].sel << 4`; `seg_idx < 4` unchanged.
   - `src/exec.c`: in the prefix loop accept `0x64`/`0x65` when `cpu->segmented`; inside `case 0x0F:` add `cc == 0xB4/0xB5` (`LFS`/`LGS`) and `cc == 0xA0/0xA1/0xA8/0xA9` (`PUSH`/`POP FS/GS`).
   - `tests/unit/test_exec.c`: add `phase24_shld_shrd` (regression covering `ADR-0289` behavior), `phase24_lfs_lgs`, `phase24_push_pop_fs_gs`, `phase24_fs_gs_prefix` (TDD red first).
   - `tests/unit/test_tatum_embed.c`: add `cpu_phase24_public_contract` (embedding API visibility + rollback).
   - `docs/design-execution-engine.md`: document Phase 24 in §1.1 and §10 (`version` +0.1).
   - `docs/zh-Hans/design-execution-engine.md`: version alignment only.
   - `docs/adr/0325-...md`, `docs/adr/README.md`, `docs/technology-selection.md`: ADR (D1 amended to defer to `ADR-0289` and record the SDM undefined-region facts), index registration, §7.23 selection entry.
   - `tracking/task-cards/TC-565-...md`: this card.
2. **Approach**: reuse existing `GATE_FEAT`, `DECODE_RM`, `exec_i_mem_get_seg`, `exec_i_stack_put`/`exec_i_stack_get`, `exec_i_pm_load_seg`/`exec_i_pm_raise_exc`, and the step snapshot (`gpr`, `seg`, `fs_base`/`gs_base`, `seg_cache[6]`, `step_writes`). FS/GS selectors live in `c->seg_cache[4/5].sel` (already snapshotted, already used by `exec_i_pm_load_seg`); no `ExecCpu` or `TatumEmbedCpuState` struct change. `SHLD`/`SHRD` are already implemented under `ADR-0289` §4 rule 4 (`exec_i_shld_shrd_flags` in `src/exec_alu.c:287`, `src/exec.c:1961`), including its deterministic `CF = 0` continuation for 16-bit `count > 16` (Intel SDM Vol. 2B leaves DEST and all flags undefined there).
3. **Compatibility and impact**: purely additive on previously unsupported/UD encodings; `0x64`/`0x65` in segmented 16-bit mode is newly accepted (no existing Golden or unit case relies on rejecting those bytes). `SHLD`/`SHRD` behavior, helper, and existing test expectations are unchanged. No change to `ExecResult`, `TatumEmbedCpuState.struct_size`, CLI, diagnostics, or generated artifacts. `docs/design-execution-engine.md` §1.1/§10 synced (INV-01).
4. **Rejected alternatives and why**: (a) bundle `LAR`/`LSL`/`CLTS`/`INVD`/`WBINVD` (owner chose Option A; `LAR`/`LSL` couple to M2 descriptor internals); (b) hint NOPs/CET (low value / new SSP state); (c) replace `ADR-0289`'s `CF = 0` with a bit-loop `CF = 1` for 16-bit `count > 16` (owner decision "(a)": SDM leaves DEST and all flags undefined, so neither value is SDM-mandated; changing shipped behavior/tests is churn); (d) extend `ExecCpu.seg[4]` → `seg[6]` and add `fs_sel`/`gs_sel` (ABI churn and snapshot risk). See `ADR-0325` §2 D1 / §3.
5. **Verification method**: TDD red-before-green; expected values hand-derived from Intel SDM Vol. 2B (`LFS`/`LGS`/`PUSH`/`POP`) and Vol. 3A Ch. 3/5, cross-checked against `tools/insns.dat` lines 2543–2544, 2558–2559, 2862–2863 (`SHLD`/`SHRD` lines 2503–2506 confirmed already implemented under `ADR-0289`). Full Debug + Release `ctest` and `python tools/verify.py`; `python tools/format.py` on modified C/H.

## Files Allowed to Change (whitelist)

- `docs/adr/0325-headless-c11-embedding-api-phase24-shld-shrd-fsgs.md`
- `docs/adr/README.md`
- `docs/design-execution-engine.md`
- `docs/technology-selection.md`
- `docs/zh-Hans/design-execution-engine.md`
- `src/exec.c`
- `src/exec_alu.c`
- `src/exec_core.c`
- `src/exec_internal.h`
- `tests/unit/test_exec.c`
- `tests/unit/test_tatum_embed.c`
- `tracking/task-cards/TC-565-embedding-api-phase24-shld-shrd-fsgs.md`

## Explicitly Forbidden

- No change outside the whitelist; no hand edits to generated artifacts (`AGENTS.md` §8, INV-02).
- No `ExecResult`, `TatumEmbedCpuState`, CLI, or diagnostic-code changes without a new ADR.
- No weakening of Golden expectations, test deletion, or warning suppression (`AGENTS.md` §8).
- No implementation code before `ADR-0325` is `Accepted` and `TC-565` is `Confirmed`.

## Test Plan (fill in before implementation)

- Tests added/modified: `tests/unit/test_exec.c` (`phase24_shld_shrd`, `phase24_lfs_lgs`, `phase24_push_pop_fs_gs`, `phase24_fs_gs_prefix`); `tests/unit/test_tatum_embed.c` (`cpu_phase24_public_contract`).
- Red-phase command and expected failure: `cmake --build build/debug --target test_exec test_tatum_embed && ctest --test-dir build/debug -R '^(test_exec|test_tatum_embed)$' --output-on-failure`; the new phase24 cases fail because `0F B4/B5`, `0F A0/A1/A8/A9`, and `0x64`/`0x65` in segmented 16-bit mode return `EXEC_ERR_UNSUPPORTED` (`phase24_shld_shrd` is a regression check on `ADR-0289` behavior). Record exact failure count in the handoff.
- Failure paths: `i8086` profile `#UD` (`GATE_FEAT(CPU_FEAT_I386)`), `LOCK`/`REP` rejection, `SHLD`/`SHRD` `count == 0` no-flag-change and 16-bit `count > 16` `CF = 0` convention (`ADR-0289`), `rm.mod == 3` and `rm.addr > 0xFFFCu` on `LFS`/`LGS`, 64-bit rejection of `LFS`/`LGS`/`PUSH`/`POP FS/GS`, PM32 `POP FS/GS` privilege check and `#GP` delivery, memory-out-of-range and step rollback on failed `PUSH`/`POP`.

## Acceptance

- [x] Red phase: tests written first and seen failing (`test_exec` 51/7427, `test_tatum_embed` 12/1670 after approval; `test_exec` 50/7427 after aligning the D1 `CF` expectation to `ADR-0289`). Command: `cmake --build build/debug --target test_exec test_tatum_embed && ctest --test-dir build/debug -R '^(test_exec|test_tatum_embed)$' --output-on-failure`
- [x] Green phase: `test_exec` 7431/7431 checks, `test_tatum_embed` 1670/1670 checks pass.
- [x] Full verification run per the matching row of `AGENTS.md` §2.2 (executor core code: failing test first + module tests + full Debug/Release ctest + `python tools/verify.py`): 4 pre-existing host NASM 2.15.05 failures (TC-531) + `version_e2e` `.dirty` on uncommitted tree; zero new failures.
- [x] Generated artifacts regenerated and passing their check scripts (none in this batch)
- [x] Controlled documents bumped (`ADR-0325` 0.1 → 0.2 for the owner-directed D1 amendment, then close-out; each substantive edit +0.1 per `document-versioning.md`)
- [x] ADR approval synced to `docs/technology-selection.md` in the same batch; close-out backfilled actual diagnostics and regression paths
- [ ] Commit message contains a type prefix and a number anchor (pending owner commit authorization; `AGENTS.md` §9)
- [x] No new compiler warnings (two pre-existing `test_exec.c` warnings at lines 7032/12812 unchanged)

## Documents to Sync

- [ ] `docs/development-status.md` (snapshot — milestone-only, leave to milestone transition per TC-564 precedent)
- [x] `tracking/development-log.md` (chronicle entry at close-out)
- [x] `docs/design-execution-engine.md` §1.1/§9/§10, `docs/zh-Hans/design-execution-engine.md` version alignment, `docs/adr/README.md` index row, `docs/technology-selection.md` §7.23, `.ai/handoff-practices.md` (two new pitfalls added)

## Actual Changes / Deviations (fill in when done)

Owner approved `ADR-0325` (`Accepted`) and `TC-565` (`Confirmed`) on 2027-01-03 via "批准".
Red-first tests added (`phase24_shld_shrd`, `phase24_lfs_lgs`, `phase24_push_pop_fs_gs`,
`phase24_fs_gs_prefix`, `cpu_phase24_public_contract`) and seen failing
(`test_exec` 51/7427 checks, `test_tatum_embed` 12/1670 checks).

**Deviation resolved by owner decision "(a)" on 2027-01-03 (`AGENTS.md` §10)**:
- The original `ADR-0325` §1 / §2 D1 falsely claimed `SHLD`/`SHRD` (`0F A4/A5/AC/AD`)
  were unsupported and specified a new bit-by-bit helper `exec_i_double_shift_flags`.
  They were already implemented under `ADR-0289` §4 rule 4 (`exec_i_shld_shrd_flags`
  in `src/exec_alu.c:287`, dispatched at `src/exec.c:1961`), with an existing unit test
  at `tests/unit/test_exec.c:6213` asserting `CF = 0` for 16-bit `SHLD` count 17
  (`AX=0x1234, BX=0xABCD -> 0x579A`). The original D1 draft's bit loop gave `CF = 1`.
- Intel SDM Vol. 2B (`SHLD` pp. 4-611–4-612, `SHRD` pp. 4-614–4-615) states that when
  `count > operand size`, `DEST` and `CF, OF, SF, ZF, AF, PF` are **undefined**; so
  `CF = 0` and `CF = 1` are both project-specific deterministic conventions inside an
  SDM-undefined region, neither mandated by the SDM. This fact is recorded in
  `ADR-0325` §2 D1 and `docs/technology-selection.md` §7.23.
- Owner chose (a): `ADR-0325` D1 now defers to `ADR-0289`; no `src/exec_alu.c`,
  `src/exec_internal.h`, or existing-test change; `phase24_shld_shrd` expectation
  aligned to `CF = 0` (regression only). Implementation proceeds on D2–D4.

**Implementation close-out (2027-01-03)**:
- `src/exec.c`: `0x64`/`0x65` accepted in the segmented 16-bit prefix loop; `0F B4/B5`
  `LFS`/`LGS` load `seg_cache[4/5].sel` + `fs_base`/`gs_base`; `0F A0/A1/A8/A9`
  `PUSH`/`POP FS/GS` reuse `exec_i_stack_put`/`exec_i_stack_get`, `exec_i_pm_load_seg`
  and `exec_i_pm_raise_exc`.
- `src/exec_core.c`: `exec_i_seg_lin` uses `seg_cache[seg_idx].sel << 4` for
  `seg_idx >= 4`, leaving CS/DS/ES/SS unchanged.
- `tests/unit/test_exec.c`: four `phase24_*` functions; updated the ADR-0286 D1
  `PUSH FS` rejection expectation to `EXEC_OK` (ADR-0325 D3 supersedes it).
- `tests/unit/test_tatum_embed.c`: `cpu_phase24_public_contract` (SHLD regression,
  LFS, PUSH FS, `0x64` prefix, POP GS, LOCK failure rollback).
- Verification: `python tools/format.py` clean on all four modified C files;
  Debug and Release `ctest` (359 cases) show only the 4 documented NASM 2.15.05
  host failures plus `version_e2e` `.dirty` on the uncommitted tree; `python
  tools/verify.py` docs-only gates all OK.
