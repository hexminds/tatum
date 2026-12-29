---
card_id: TC-493
title: Headless C11 embedding API Phase 14 (VEX 3-byte GPR prefix decoder and BMI1 ANDN/BEXTR/BLSI/BLSMSK/BLSR)
status: Done
level: L2
zone: yellow
created: 2026-12-29
updated: 2026-12-29
owner: funnyddq
related_adr: [ADR-0296]
related_req: []
---

# TC-493 — Headless C11 embedding API Phase 14

## Goal

Implement `ADR-0296` (Phase 14 of the headless C11 embedding execution engine):
- Minimal VEX 3-byte (`C4`) prefix decoder for non-vector GPR instructions (32/64-bit
  modes only, map `0F38`, `L == 0`, `pp == 0`, rejecting legacy prefixes combined with
  VEX and rejecting `LES` in 32-bit mode).
- `BMI1` instructions gated on `CPU_FEAT_BMI1`:
  - `ANDN` (`VEX.NDS.L0.NP.0F38 F2 /r`)
  - `BEXTR` (`VEX.NDS3.L0.NP.0F38 F7 /r`)
  - `BLSR` (`VEX.NDD.L0.NP.0F38 F3 /1`)
  - `BLSMSK` (`VEX.NDD.L0.NP.0F38 F3 /2`)
  - `BLSI` (`VEX.NDD.L0.NP.0F38 F3 /3`)

## Whitelist

- `docs/adr/0296-headless-c11-embedding-api-phase14.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-493-headless-c11-embedding-api-phase14.md`
- `src/exec.c`
- `tests/unit/test_exec.c`
- `tests/unit/test_tatum_embed.c`
- `tests/test-cases.cmake`
- `docs/test-cases.md` (regenerated via `gen_test_docs.py`)
- `docs/design-execution-engine.md`
- `docs/zh-Hans/design-execution-engine.md`
- `docs/high-level-design.md`
- `docs/zh-Hans/high-level-design.md`

## Design Plan (AGENTS.md §2.1)

1. **Files and changes**:
   - `src/exec.c`: add `case 0xC4:` in `exec_step_core` decoding VEX3 fields (`mmmmm`,
     `vex_w`, `vvvv`, `vex_l`, `pp`, `rex_r/x/b`), enforcing mode/prefix/field guards, and
     dispatching `F2` (`ANDN`), `F7` (`BEXTR`), and ModRM-first `F3 /1..3` (`BLSR`,
     `BLSMSK`, `BLSI`) with `GATE_FEAT(CPU_FEAT_BMI1)`.
   - `tests/unit/test_exec.c`: add `phase14_vex3_bmi1_32`, `phase14_vex3_bmi1_64`,
     `phase14_vex3_rejections`, and `phase14_profile_gating`.
   - `tests/unit/test_tatum_embed.c`: add `cpu_phase14_public_contract`.
   - `tests/test-cases.cmake` & `docs/test-cases.md`: note Phase 14 coverage.
   - `docs/design-execution-engine.md` (+ `zh-Hans` mirror) & `docs/high-level-design.md`
     (+ `zh-Hans` mirror): sync Phase 14 summary (and fix duplicate `15.` numbering in
     `design-execution-engine.md` §10).
2. **Approach**:
   - Pure C11 with zero global state, zero new public headers/fields/tables (INV-05/INV-08).
   - Reuse existing `GATE_FEAT`, `DECODE_RM`, `decode_modrm`, `mem_read_w`, `reg_get`,
     `reg_set`, `set_flag`, and ModRM-first dispatch precedence.
   - Avoid undefined C shifts in `BEXTR` by checking `start >= wbits || len == 0` and
     `len >= wbits - start` before shifting.
3. **Compatibility and impact**:
   - No public header, `TatumEmbedCpuState`, `ExecCpu` field, result code, CLI option,
     diagnostic code, or generated table changes.
   - `0xC4` was previously unhandled in `src/exec.c`, so no existing valid test changes.
4. **Rejected alternatives**:
   - Bundling `BMI2` in the same card (owner selected `BMI1` only for Phase 14).
   - Adding a `C5` 2-byte VEX decoder now (unused by `BMI1`/`BMI2`).
   - Changing `reg_set` 32-bit-in-64-bit upper-half semantics (would affect Phases 1–13).
5. **Verification**:
   - TDD red first, then green on `test_exec` and `test_tatum_embed`.
   - 32-bit and 64-bit register and memory operand forms for all 5 instructions, verifying
     every defined flag (`OF`/`CF`/`SF`/`ZF`) and unchanged undefined flags (`AF`/`PF`,
     plus `SF` on `BEXTR`).
   - Extended registers `R8`–`R15` via inverted `~R`/`~X`/`~B`/`~vvvv` in 64-bit mode.
   - Rejections: 16-bit mode, legacy prefix + `C4` (`66`/`F2`/`F3`/`REX`/`LOCK`), 32-bit
     `LES` (`(b1 & 0xC0) != 0xC0`), `VEX.W=1` in 32-bit, `L=1`, `pp!=0`, `mmmmm!=2`,
     unknown opcode under `0F38`, `F3 /0` & `F3 /4..7`, `REX.R` on `F3`, truncated VEX/opcode/
     ModRM bytes, and out-of-range memory operands with rollback.
   - Profile gating across `sandybridge` (no `bmi1` -> `EXEC_ERR_UD`) vs `haswell` /
     `piledriver` / `profile == NULL` (pass), plus ModRM-first `F3 /0` rejection on
     `sandybridge`.
   - Full T3 (`python tools/verify.py --force`) + `python tools/format.py --check`.

## Acceptance Criteria

- All Phase 14 unit tests pass in Debug and Release via `python tools/verify.py --force`.
- Existing tests and goldens remain green with zero regressions.
- `python tools/gen_test_docs.py --check` and `python tools/format.py --check` pass.
- Docs (`docs/design-execution-engine.md`, `zh-Hans` mirror, `docs/high-level-design.md`,
  `zh-Hans` mirror) synced.
