---
card_id: TC-490
title: Headless C11 embedding API Phase 12 (ENDBR32/64, SERIALIZE, RDPID and PREFETCH hints with per-instruction CPU profile gating)
status: Done
level: L2
zone: yellow
created: 2026-12-29
updated: 2026-12-29
owner: funnyddq
related_adr: [ADR-0294]
related_req: []
---

# TC-490 — Headless C11 embedding API Phase 12

## Goal

Implement `ADR-0294` (Phase 12 of the headless C11 embedding execution engine):
- **Slice A**: `ENDBR64` (`F3 0F 1E FA`), `ENDBR32` (`F3 0F 1E FB`) gated on `CPU_FEAT_CET`,
  and `SERIALIZE` (`0F 01 E8`) gated on `CPU_FEAT_SERIALIZE` as deterministic no-ops.
- **Slice B**: `RDPID r32/r64` (`F3 0F C7 /7`, `mod == 3`) returning deterministic `0`
  (matching `RDTSCP`'s `ECX = 0`), gated on `CPU_FEAT_RDPID` (32/64-bit modes).
- **Slice C**: `PREFETCHNTA`/`T0`/`T1`/`T2` (`0F 18 /0..3`, `CPU_FEAT_SSE`), `PREFETCHW`
  (`0F 0D /1`, `CPU_FEAT_PREFETCHW`), and `PREFETCHWT1` (`0F 0D /2`,
  `CPU_FEAT_PREFETCHWT1`) as bounds-checked 1-byte no-ops.

## Whitelist

- `docs/adr/0294-headless-c11-embedding-api-phase12.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-490-headless-c11-embedding-api-phase12.md`
- `src/exec.c`
- `tests/unit/test_exec.c`
- `tests/unit/test_tatum_embed.c`
- `tests/test-cases.cmake`
- `docs/test-cases.md` (regenerated via `gen_test_docs.py`)
- `docs/design-execution-engine.md`
- `docs/high-level-design.md`

## Design Plan (AGENTS.md §2.1)

1. **Files and changes**:
   - `src/exec.c`: relax `case 0x0F` `F3` check for `cc == 0x1E` and `cc == 0xC7`; add
     `0F 1E` (`ENDBR64`/`ENDBR32`, `cet`), `0F 01 E8` (`SERIALIZE`, `serialize`),
     `F3 0F C7 /7` (`RDPID`, `rdpid`), `0F 18 /0..3` (`PREFETCHNTA`/`T0`/`T1`/`T2`,
     `sse`), and `0F 0D /1..2` (`PREFETCHW`/`PREFETCHWT1`).
   - `tests/unit/test_exec.c`: add `phase12_hints`, `phase12_rdpid`, `phase12_prefetch`,
     and `phase12_profile_gating`.
   - `tests/unit/test_tatum_embed.c`: add `cpu_phase12_public_contract`.
   - `tests/test-cases.cmake` & `docs/test-cases.md`: document Phase 12 coverage.
   - `docs/design-execution-engine.md` & `docs/high-level-design.md`: sync Phase 12 summary.
2. **Approach**:
   - Pure C11 with zero global state, zero new public headers/fields/tables (INV-05/INV-08).
   - Reuse existing `GATE_FEAT`, `DECODE_RM`, `reg_set`, `mem_range_ok`, `seg_lin`, and
     ModRM-first dispatch precedence.
3. **Compatibility and impact**:
   - No public header, `TatumEmbedCpuState`, `ExecCpu` field, result code, CLI option,
     diagnostic code, or generated table changes.
   - Existing `0F C7 /1 /6 /7` (without `F3`), `0F 01 D0/D1/F9`, and `F3 0F B8/BC/BD/38`
     behaviors remain unchanged.
4. **Rejected alternatives**:
   - Introducing a VEX prefix parser for `BMI1`/`BMI2` inside this card (better as its own
     focused ADR/phase).
   - Unchecked no-ops for `PREFETCH*` (would diverge from `CLFLUSH`/`CLFLUSHOPT`/`CLWB`).
5. **Verification**:
   - TDD red first, then green on `test_exec` and `test_tatum_embed`.
   - Profile gating across `pentium`/`k5`/`broadwell`/`skylake`/`icelake`/`tigerlake`/
     `sapphirerapids`/`knl` (exact closures verified against `tools/cpus.dat`).
   - Segmented/flat bounds checks for `PREFETCH*`, negative checks for `LOCK`, `mod == 3`
     on `PREFETCH*`, `F3 0F C7 /1 /6`, and 16-bit `RDPID`.
   - Full T3 (`python tools/verify.py --force`) + `python tools/format.py --check`.

## Acceptance Criteria

- All Phase 12 unit tests pass in Debug and Release via `python tools/verify.py --force`.
- Existing tests and goldens remain green with zero regressions.
- `python tools/gen_test_docs.py --check` and `python tools/format.py --check` pass.
- Docs (`docs/design-execution-engine.md`, `docs/high-level-design.md`) synced.

## Actual Changes / Deviations

- No deviations from `ADR-0294`.
- Minor test-fixture notes:
  - In `phase12_rdpid`, 32-bit `reg_set(..., 4, 0)` preserves the upper 32 bits of the
    64-bit `gpr[]` slot (`0x1234567800000000ULL`), matching the engine-wide convention.
  - `cet`, `serialize`, and `rdpid` exist as `[isa]` keys in `tools/cpus.dat` and are not
    yet listed on named Intel/AMD model rows; `phase12_profile_gating` exercises them
    against `broadwell` (`EXEC_ERR_UD`) and `profile == NULL` (enabled). Updating
    `tools/cpus.dat` is left for a separate data card.
