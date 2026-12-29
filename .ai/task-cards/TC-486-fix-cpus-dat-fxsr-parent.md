---
card_id: TC-486
title: "Fix tools/cpus.dat fxsr/sse parent direction"
level: L1
status: Done
owner: funnyddq
created: 2026-12-29
updated: 2026-12-29
related_fr: [FR-001, FR-020]
related_inv: [INV-01, INV-02, INV-03, INV-08]
related_adr: [ADR-0291]
related_bugs: []
whitelist:
  - tools/cpus.dat
  - src/lang_cpu_tables.h
  - src/lang_cpu_tables.c
  - tests/unit/test_exec.c
  - tests/unit/test_tatum_embed.c
  - tests/unit/test_lang_asm_reloc.c
  - .ai/task-cards/TC-486-fix-cpus-dat-fxsr-parent.md
  - .ai/sessions/SESSION-20261229-27.md
  - .ai/STATUS.md
  - .ai/task-cards/INDEX.md
  - .ai/sessions/INDEX.md
---

# TC-486 — Fix tools/cpus.dat fxsr/sse parent direction

## Goal

Fix the inverted ISA parent relationship between `fxsr` and `sse` in `tools/cpus.dat` (flagged in
`ADR-0291` D5 / §5):

- Currently `fxsr` has `parent = sse` (`tools/cpus.dat:100`) and `sse` has `parent = cx16`
  (`tools/cpus.dat:61`).
- That makes `pentium3`, `pentium4`, `core2`, `sandybridge`, `haswell`, `zen4`, `x86-64`, and
  `x64` **lack** `CPU_FEAT_FXSR` (causing assembler `AS083` and executor `#UD` on
  `FXSAVE`/`FXRSTOR`, and clearing `CPUID.01H:EDX[24]`).
- Simultaneously, it causes `pentium2` and `athlon` (which list `fxsr` without `sse`) to falsely
  inherit `CPU_FEAT_SSE` and `CPU_FEAT_CX16`.

## Design Plan

1. **Changes by file**:
   - `tools/cpus.dat`: change `sse` parent from `cx16` to `cx16,fxsr`, and change `fxsr` parent
     from `sse` to `cx8`.
   - `src/lang_cpu_tables.h`, `src/lang_cpu_tables.c`: regenerated via
     `python tools/gen_cpu_tables.py` (never hand-edited, INV-02). No `[isa]` entries added or
     reordered, so all existing feature bit indices stay unchanged.
   - `tests/unit/test_exec.c`: update the 5 `check_cpuid` leaf 1 EDX expectations (`pentium3`,
     `haswell`, `zen4`, `bulldozer`, `x64`) to include bit 24 (`0x01000000`, `FXSR`); update
     `phase9_fxsr` / `phase9_profile_gating` so `pentium4` executes `FXSAVE`/`FXRSTOR` and `pentium`
     (which lacks `fxsr`) raises `#UD`.
   - `tests/unit/test_lang_asm_reloc.c`: add assembler checks verifying `fxsave [eax]` succeeds
     under `cpu pentium4` and `fxsave [rbx]` succeeds under `cpu haswell` (and `pentium2` stays
     accepted while `k6-2` stays rejected with `FXSR`).
2. **Approach**: invert the edge in the `[isa]` DAG using the existing multi-parent syntax
   (already used by `vaes: avx,aes`). Keep `fxsr` at bit 50 and `sse` at bit 11 (zero bit-index
   reordering).
3. **Compatibility and impact**:
   - Every `sse+` profile (`pentium3+`, `athlon-xp+`, `x86-64`, `x64`) gains `CPU_FEAT_FXSR`:
     assembler accepts `fxsave`/`fxrstor`, executor executes them instead of `#UD`, and
     `CPUID.01H:EDX[24]` becomes `1`.
   - `pentium2` and `athlon` keep `CPU_FEAT_FXSR` and `CPU_FEAT_CX8`, and stop falsely inheriting
     `CPU_FEAT_SSE` and `CPU_FEAT_CX16`.
   - No public header, CLI option, or diagnostic code changes.
4. **Rejected alternatives**:
   - *Manually append `fxsr` to every CPU row from `pentium3` to `zen4`*: leaves the inverted
     `fxsr -> sse` edge in place (so `pentium2`/`athlon` still falsely inherit `sse` and `cx16`,
     and every future CPU row must remember to list `fxsr`).
5. **Verification**:
   - `python tools/gen_cpu_tables.py --check`.
   - `test_exec` (`check_cpuid`, `phase9_fxsr`, `phase9_profile_gating`) and `test_lang_asm_reloc`.
   - Full T3 (`python tools/verify.py --force`: docs gates + Debug/Release CTest).

## Actual Changes

- `tools/cpus.dat`: changed `sse` parent from `cx16` to `cx16,fxsr` and `fxsr` parent from `sse`
  to `cx8`.
- `src/lang_cpu_tables.h`, `src/lang_cpu_tables.c`: regenerated via
  `python tools/gen_cpu_tables.py` (115 features, 62 cpus, 276 registers; zero bit-index changes).
- `tests/unit/test_exec.c`: updated 5 `check_cpuid` leaf 1 EDX assertions (`pentium3`, `haswell`,
  `zen4`, `bulldozer`, `x64`) to set bit 24 (`0x01000000`, `FXSR`); updated `phase9_fxsr` and
  `phase9_profile_gating` so `pentium3`/`pentium4`/`sandybridge`/`icelake` accept
  `FXSAVE`/`FXRSTOR` and `pentium` raises `#UD`.
- `tests/unit/test_lang_asm_reloc.c`: added `fxsave [eax]` (`cpu pentium4`) and `fxsave [rbx]`
  (`cpu haswell`) checks.
- `tests/unit/test_tatum_embed.c`: updated `sandybridge` `FXSAVE` expectation from
  `TATUM_EMBED_EXEC_UD` (8 insns / 8 cycles) to `TATUM_EMBED_EXEC_OK` (9 insns / 521 cycles).
- `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`, `.ai/sessions/INDEX.md`: regenerated via
  `python tools/gen_ai_index.py`.

Verification: `gen_cpu_tables.py --check` OK; full T3 run via `python tools/verify.py --force`.

## Deviations

None.
