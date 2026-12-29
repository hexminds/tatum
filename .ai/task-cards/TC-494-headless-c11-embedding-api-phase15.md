---
card_id: TC-494
title: Headless C11 embedding API Phase 15 (VEX3 GPR map 0F3A/pp extension and BMI2 BZHI/MULX/PDEP/PEXT/RORX/SARX/SHLX/SHRX)
status: Done
level: L2
zone: yellow
created: 2026-12-29
updated: 2026-12-29
owner: funnyddq
related_adr: [ADR-0297]
related_req: []
---

# TC-494 — Headless C11 embedding API Phase 15

## Goal

Implement `ADR-0297` (Phase 15 of the headless C11 embedding execution engine):
- Extend the `case 0xC4:` VEX 3-byte GPR prefix decoder in `src/exec.c` to support
  `mmmmm == 3` (`0F3A`) and `pp` values `1`/`2`/`3` (`66`/`F3`/`F2`).
- Add all eight `BMI2` instructions gated on `CPU_FEAT_BMI2`:
  - `BZHI` (`VEX.NDS3.L0.NP.0F38 F5 /r`)
  - `PEXT` (`VEX.NDS.L0.F3.0F38 F5 /r`)
  - `PDEP` (`VEX.NDS.L0.F2.0F38 F5 /r`)
  - `MULX` (`VEX.NDS.L0.F2.0F38 F6 /r`)
  - `SHLX` (`VEX.NDS3.L0.66.0F38 F7 /r`)
  - `SARX` (`VEX.NDS3.L0.F3.0F38 F7 /r`)
  - `SHRX` (`VEX.NDS3.L0.F2.0F38 F7 /r`)
  - `RORX` (`VEX.L0.F2.0F3A F0 /r ib`)

## Whitelist

- `docs/adr/0297-headless-c11-embedding-api-phase15.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-494-headless-c11-embedding-api-phase15.md`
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
   - `src/exec.c`: widen `case 0xC4:` guard to allow `mmmmm` in `{2, 3}` and enforce `pp`
     per opcode; implement `BZHI`/`PEXT`/`PDEP` (`0F38 F5`), `MULX` (`0F38 F6`),
     `SHLX`/`SARX`/`SHRX` (`0F38 F7` `pp=1..3`), and `RORX` (`0F3A F0` `pp=3`,
     `vvvv==1111b`, `imm8`) gated on `CPU_FEAT_BMI2`.
   - `tests/unit/test_exec.c`: add `phase15_bmi2_32`, `phase15_bmi2_64`,
     `phase15_bmi2_rejections`, and `phase15_profile_gating`.
   - `tests/unit/test_tatum_embed.c`: add `cpu_phase15_public_contract`.
   - `tests/test-cases.cmake` & `docs/test-cases.md`: note Phase 15 coverage.
   - `docs/design-execution-engine.md` (+ `zh-Hans` mirror) & `docs/high-level-design.md`
     (+ `zh-Hans` mirror): sync Phase 15 summary.
2. **Approach**:
   - Pure portable C11 with zero global state, zero intrinsics, and zero new public
     headers/fields/tables (INV-05/INV-08).
   - Reuse existing `GATE_FEAT`, `DECODE_RM`, `mul_u64`, `reg_get`, `reg_set`,
     `rm_get`, `width_mask`, and `set_flag`.
   - Portable loops for `PDEP`/`PEXT` and explicit unsigned sign-fill for `SARX` so all
     shifts stay strictly `< wbits` with zero UB or implementation-defined shifts.
   - `MULX` writes low half (`vvvv`) before high half (`rm.reg`) so when both name the
     same register, high half wins per SDM Vol.2.
   - For `RORX`, validate raw `vvvv == 1111b` before gating, and fetch `imm8` after
     `DECODE_RM()` and before `rm_get()` so truncation precedes memory bounds errors.
3. **Compatibility and impact**:
   - No public header, `TatumEmbedCpuState`, `ExecCpu` field, result code, CLI option,
     diagnostic code, or generated table changes.
   - All existing `BMI1` (`0F38` `pp=0` `F2`/`F3`/`F7`) forms and rejections stay exact.
4. **Rejected alternatives**:
   - Using host BMI2 intrinsics (violates INV-05/INV-08).
   - Bundling `C5` 2-byte VEX or `XOP`/`TBM` in the same card.
   - Changing `reg_set` 32-bit-in-64-bit upper-half semantics (would affect Phases 1–14).
5. **Verification**:
   - TDD red first, then green on `test_exec` and `test_tatum_embed`.
   - 32-bit and 64-bit register and memory forms for all 8 instructions, verifying
     results, `BZHI` flags (`OF`/`CF`/`SF`/`ZF`, unchanged `AF`/`PF`), and unchanged flags
     for the other 7 instructions.
   - Edge cases: `BZHI` `index=0`, `index=wbits-1`, `index>=wbits`; `PDEP`/`PEXT` mask 0
     and all-ones; `MULX` with `rm.reg == vvvv` and full 128-bit product; `SHLX`/`SARX`/
     `SHRX` count masking (`0`, `wbits`, `> wbits`) and negative `SARX`; `RORX` `imm8=0`,
     `imm8=64`, and non-zero rotate.
   - Rejections: `pp!=0` on `BMI1` `F2`/`F3`, `F5` with `pp=1`, `F6` with `pp!=3`,
     `0F3A` with `pp!=3` or `op!=F0`, `RORX` with `vvvv!=1111b`, truncated `RORX` `imm8`,
     and out-of-range memory operands with rollback.
   - Profile gating across `sandybridge` (no `bmi2` -> `EXEC_ERR_UD`) vs `haswell` /
     `excavator` / `profile == NULL` (pass).
   - Full T3 (`python tools/verify.py --force`) + `python tools/format.py --check`.

## Acceptance Criteria

- All Phase 15 unit tests pass in Debug and Release via `python tools/verify.py --force`.
- Existing tests and goldens remain green with zero regressions.
- `python tools/gen_test_docs.py --check` and `python tools/format.py --check` pass.
- Docs (`docs/design-execution-engine.md`, `zh-Hans` mirror, `docs/high-level-design.md`,
  `zh-Hans` mirror) synced.
