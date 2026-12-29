---
card_id: TC-492
title: Headless C11 embedding API Phase 13 (multi-byte NOP 0F 1F /0, CLDEMOTE, 3DNow! PREFETCH and WAIT/FWAIT with per-instruction CPU profile gating)
status: Done
level: L2
zone: yellow
created: 2026-12-29
updated: 2026-12-29
owner: funnyddq
related_adr: [ADR-0295]
related_req: []
---

# TC-492 — Headless C11 embedding API Phase 13

## Goal

Implement `ADR-0295` (Phase 13 of the headless C11 embedding execution engine):
- **Slice A**: Multi-byte `NOP r/m` (`0F 1F /0`, `mod` 0..3) gated on `CPU_FEAT_I686` as a
  decode-and-skip no-op with no memory access or bounds check.
- **Slice B**: `CLDEMOTE m8` (`0F 1C /0`, `CPU_FEAT_CLDEMOTE`) and 3DNow! `PREFETCH m8`
  (`0F 0D /0`, `CPU_FEAT_AMD3DNOW`) as ModRM-first bounds-checked 1-byte no-ops.
- **Slice C**: `WAIT`/`FWAIT` (`9B`) as a single-byte baseline no-op.

## Whitelist

- `docs/adr/0295-headless-c11-embedding-api-phase13.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-492-headless-c11-embedding-api-phase13.md`
- `src/exec.c`
- `tests/unit/test_exec.c`
- `tests/unit/test_tatum_embed.c`
- `tests/test-cases.cmake`
- `docs/test-cases.md` (regenerated via `gen_test_docs.py`)
- `docs/design-execution-engine.md`
- `docs/zh-Hans/design-execution-engine.md`
- `docs/high-level-design.md`

## Design Plan (AGENTS.md §2.1)

1. **Files and changes**:
   - `src/exec.c`: add `case 0x9B` (`WAIT`/`FWAIT`), add `0F 1F /0` (`NOP r/m`,
     `CPU_FEAT_I686`, decode-and-skip with no memory access), extend `0F 18 || 0F 0D`
     block to also handle `0F 1C /0` (`CLDEMOTE`, `CPU_FEAT_CLDEMOTE`) and `0F 0D /0`
     (`PREFETCH`, `CPU_FEAT_AMD3DNOW`).
   - `tests/unit/test_exec.c`: add `phase13_multibyte_nop`, `phase13_cldemote_prefetch`,
     `phase13_wait`, and `phase13_profile_gating`.
   - `tests/unit/test_tatum_embed.c`: add `cpu_phase13_public_contract`.
   - `tests/test-cases.cmake` & `docs/test-cases.md`: note Phase 13 coverage.
   - `docs/design-execution-engine.md` (+ `zh-Hans` mirror) & `docs/high-level-design.md`:
     sync Phase 13 summary.
2. **Approach**:
   - Pure C11 with zero global state, zero new public headers/fields/tables (INV-05/INV-08).
   - Reuse existing `GATE_FEAT`, `DECODE_RM`, `decode_modrm`, `mem_range_ok`, `seg_lin`,
     and ModRM-first dispatch precedence.
3. **Compatibility and impact**:
   - No public header, `TatumEmbedCpuState`, `ExecCpu` field, result code, CLI option,
     diagnostic code, or generated table changes.
   - Existing `0F 0D /1..2`, `0F 18 /0..3`, and `90` (`NOP`/`PAUSE`) behaviors stay
     unchanged.
4. **Rejected alternatives**:
   - Adding a VEX prefix parser for `BMI1`/`BMI2` inside this card (better as its own ADR).
   - Bounds-checking `0F 1F /0` memory operands (contradicts SDM Vol.2 `NOP` semantics for
     multi-byte alignment padding).
   - Adding `FSGSBASE` (would expand `ExecCpu` and `TatumEmbedCpuState` public ABI).
5. **Verification**:
   - TDD red first, then green on `test_exec` and `test_tatum_embed`.
   - Profile gating across `k5`/`i586`/`pentium`/`broadwell`/`zen2`/`profile == NULL`
     for `i686`, `cldemote`, and `amd3dnow`.
   - Multi-byte `NOP` forms: `0F 1F 00`, `0F 1F 40 00`, `0F 1F 84 00 00 00 00 00`
     (including unmapped base address verifying zero bounds check), `66 0F 1F 44 00 00`,
     truncated forms, `0F 1F /1..7` rejection, `LOCK` rejection.
   - Segmented/flat bounds checks for `CLDEMOTE` and `PREFETCH`, `mod == 3` rejection,
     `LOCK`/`F2`/`F3` rejection on `WAIT`/`FWAIT`.
   - Full T3 (`python tools/verify.py --force`) + `python tools/format.py --check`.

## Acceptance Criteria

- All Phase 13 unit tests pass in Debug and Release via `python tools/verify.py --force`.
- Existing tests and goldens remain green with zero regressions.
- `python tools/gen_test_docs.py --check` and `python tools/format.py --check` pass.
- Docs (`docs/design-execution-engine.md`, `zh-Hans` mirror, `docs/high-level-design.md`)
  synced.
