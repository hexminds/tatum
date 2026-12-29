---
card_id: TC-488
title: Headless C11 embedding API Phase 10 (0F AE fences/cache/MXCSR and POPCNT/TZCNT/LZCNT/MOVBE with per-instruction CPU profile gating)
level: L2
status: Done
owner: funnyddq
created: 2026-12-29
confirmed: 2026-12-29
related_adr: [ADR-0292]
related_task: []
related_inv: [INV-01, INV-02, INV-05, INV-06, INV-07, INV-08]
---

# TC-488 Headless C11 Embedding API Phase 10 (`tatum_embed`)

## Goal

Extend the headless C11 execution engine (`src/exec.c`, linked via `tatum_embed`) with the two
cohesive instruction slices specified in `ADR-0292`:

1. **Slice A (`0F AE` group)**: `LFENCE` (`0F AE E8`), `MFENCE` (`0F AE F0`), `SFENCE`
   (`0F AE F8`), `CLFLUSH m` (`0F AE /7`), `LDMXCSR m32` (`0F AE /2`) and `STMXCSR m32`
   (`0F AE /3`), gated on `sse2` (fences/`clflush`) and `sse` (`ldmxcsr`/`stmxcsr`).
2. **Slice B (`F3 0F` bit-manipulation + `0F 38` byte-swap)**: `POPCNT` (`F3 0F B8 /r`,
   `popcnt`), `TZCNT` (`F3 0F BC /r`, `bmi1`), `LZCNT` (`F3 0F BD /r`, `abm`), and `MOVBE`
   (`0F 38 F0 /r`, `0F 38 F1 /r`, `movbe`).

No public header, `TatumEmbedCpuState` layout, `ExecCpu` field, result code, CLI option,
diagnostic code, or generated table changes.

## Basis

- `ADR-0292` (`Accepted` 2026-12-29, version 0.2; this card `Confirmed`).
- `ADR-0291` §5 review triggers and D4 (`0F AE` ModRM-first dispatch).
- `src/exec.c` lines 1618-1639 (REP check), 2814-2843 (`BSF`/`BSR`), 3145-3222 (`0F AE`).
- `src/lang_cpu_tables.h` (`CPU_FEAT_SSE`, `CPU_FEAT_SSE2`, `CPU_FEAT_POPCNT`,
  `CPU_FEAT_MOVBE`, `CPU_FEAT_ABM`, `CPU_FEAT_BMI1`).
- `tools/insns.dat` entries for `lfence`, `mfence`, `sfence`, `clflush`, `ldmxcsr`, `stmxcsr`,
  `popcnt`, `tzcnt`, `lzcnt`, `movbe`.

## Change Level and Rationale

`L2`: new execution-engine whitelist opcodes, relaxed `F3 0F` prefix handling for `B8`/`BC`/
`BD`, and per-instruction CPU profile gating. Requires `ADR-0292` (`Accepted`) and this card
(`Confirmed`) before writing implementation code.

## Design Plan

1. **Files & changes**:
   - `src/exec.c`: allow `F3 0F` through the top-level REP check and restrict it to `B8`/`BC`/
     `BD` inside `case 0x0F`; extend `cc == 0xAE` for `LFENCE`/`MFENCE`/`SFENCE`/`CLFLUSH`/
     `LDMXCSR`/`STMXCSR`; add `POPCNT` (`F3 0F B8`), `TZCNT` (`F3 0F BC`), `LZCNT` (`F3 0F BD`)
     and `MOVBE` (`0F 38 F0/F1`) arms.
   - `tests/unit/test_exec.c`: add `phase10_0fae`, `phase10_bitmanip`, `phase10_movbe`, and
     `phase10_profile_gating` covering 16/32/64-bit modes, segmented 16-bit bounds/wrapping,
     flags, error/rejection paths (`F2`, missing `F3`, `mod == 3` on `MOVBE`/`CLFLUSH`/MXCSR,
     `LOCK`), and profile gating (`#UD`).
   - `tests/unit/test_tatum_embed.c`: add `cpu_phase10_public_contract` verifying end-to-end
     embedding API execution and profile gating.
   - `tests/test-cases.cmake` & `docs/test-cases.md` (regenerated via `gen_test_docs.py`):
     note Phase 10 coverage.
   - `docs/design-execution-engine.md`: document Phase 10 semantics, flags, whitelist rows, and
     verification entry.
   - `docs/high-level-design.md`: bump `tatum_embed` phase summary to Phases 1–10.
2. **Approach**:
   - Reuse `GATE_FEAT(...)`, `DECODE_RM()`, `rm_get`/`rm_put`, `op_set`, `mem_get`/`mem_put`,
     `mem_get_seg`/`mem_put_seg`, and `mem_range_ok`.
   - `0F AE` keeps ModRM-first dispatch (`ADR-0291` D4); `0F 38` fetches `op3` first and only
     accepts `0xF0`/`0xF1`.
   - `POPCNT`/`TZCNT`/`LZCNT` compute bit counts in a deterministic C11 loop (no compiler
     builtins, preserving `INV-05` and `INV-08`).
   - `MOVBE` byte-swaps 16/32/64-bit values with an explicit shift-and-mask helper.
3. **Compatibility & impact**:
   - Existing Phase 1–9 behavior, emitted assembler bytes, CLIs, and public ABI remain
     unchanged.
   - Any negative test expecting `0F AE E8`/`F0`/`F8`, `F3 0F B8`/`BC`/`BD`, or `0F 38 F0`/`F1`
     to return `EXEC_ERR_UNSUPPORTED` will be updated in TDD if present.
4. **Rejected alternatives**:
   - Adding an `mxcsr` field to `ExecCpu`/`TatumEmbedCpuState` (breaks ABI for no integer
     execution benefit; canonical `0x00001F80` matches `FXSAVE`).
   - Including `CRC32` (`F2 0F 38 F0/F1`) in the same card (requires `F2 0F` relaxation and
     mixed 8/16/32/64-bit operand paths; deferred to a future ADR).
5. **Verification**:
   - Red-before-green TDD: write failing tests in `tests/unit/test_exec.c` and
     `tests/unit/test_tatum_embed.c`, confirm red via `python tools/verify.py --only "test_exec|test_tatum_embed"`.
   - Implement `src/exec.c`, verify green.
   - Run full T3 (`python tools/verify.py --force`), `python tools/format.py --check`, and
     `python tools/gen_ai_index.py` + `python tools/verify.py --gates-only`.
   - Cross-check encodings with `tools/insns.dat` and Intel SDM Vol.2.

## Whitelist

- `src/exec.c`
- `tests/unit/test_exec.c`
- `tests/unit/test_tatum_embed.c`
- `tests/test-cases.cmake`
- `docs/test-cases.md` (generated)
- `docs/design-execution-engine.md`
- `docs/high-level-design.md`
- `docs/adr/0292-headless-c11-embedding-api-phase10.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-488-headless-c11-embedding-api-phase10.md`

## Actual Changes / Deviations

- Implemented `ADR-0292` Slices A & B in `src/exec.c` (`exec_bswap`, `F3 0F` relaxation restricted
  to `B8`/`BC`/`BD`, `POPCNT`/`TZCNT`/`LZCNT`, `MOVBE` `0F 38 F0/F1`, and extended `0F AE`
  `LFENCE`/`MFENCE`/`SFENCE`/`CLFLUSH`/`LDMXCSR`/`STMXCSR`).
- Added `phase10_0fae`, `phase10_bitmanip`, `phase10_movbe`, `phase10_profile_gating` to
  `tests/unit/test_exec.c` (and replaced the old `other_ae` negative list with truly
  unsupported `0F AE` forms), and added `cpu_phase10_public_contract` to
  `tests/unit/test_tatum_embed.c`.
- Synced `docs/design-execution-engine.md` (`0.18 -> 0.19`), `docs/high-level-design.md`
  (`0.75 -> 0.76`), `tests/test-cases.cmake`, and regenerated `docs/test-cases.md`.
- No deviations from `ADR-0292`.
