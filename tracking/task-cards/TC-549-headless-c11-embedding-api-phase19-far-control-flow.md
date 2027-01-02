---
card_id: TC-549
title: "Embedding API Phase 19: real-mode far CALL/JMP/RET"
status: Done
level: L2
adr: [ADR-0319]
created: 2027-01-02
owner: funnyddq
whitelist:
  - docs/adr/0319-headless-c11-embedding-api-phase19-far-control-flow.md
  - docs/adr/README.md
  - docs/design-execution-engine.md
  - docs/technology-selection.md
  - src/exec.c
  - tests/unit/test_exec.c
  - tests/unit/test_tatum_embed.c
  - tracking/task-cards/TC-549-headless-c11-embedding-api-phase19-far-control-flow.md
---

# TC-549 — Embedding API Phase 19: Real-Mode Far `CALL`/`JMP`/`RET`

- **Goal**: Implement `ADR-0319` — support segmented 16-bit real-mode far control flow
  (`9A`, `EA`, `FF /3`, `FF /5`, `CB`, `CA`) in `ExecCpu` (`src/exec.c`).
- **Related**: `ADR-0281`, `ADR-0284`, `ADR-0285`, `ADR-0317`, `ADR-0318`, `ADR-0319`,
  INV-01, INV-05, INV-07, INV-08.

## Design Plan

1. **Changes per file**:
   - `src/exec.c`:
     - Add `case 0x9A` (`CALL ptr16:16`) and `case 0xEA` (`JMP ptr16:16`), segmented 16-bit
       only; push old `CS` then return `IP` on `SS` stack for `9A`.
     - Extend `case 0xFF` (`op == 0xFF`, `!md.lock`) with `/3` (`CALL m16:16`) and `/5`
       (`JMP m16:16`), segmented 16-bit only, rejecting `rm.mod == 3` and enforcing the 64 KiB
       segment limit when `rm.addr_w == 4`.
     - Add `case 0xCB` (`RETF`) and `case 0xCA` (`RETF imm16`), segmented 16-bit only.
   - `tests/unit/test_exec.c`: add `phase19_far_direct`, `phase19_far_indirect`,
     `phase19_far_ret`, and `phase19_far_rejections`.
   - `tests/unit/test_tatum_embed.c`: add `cpu_phase19_public_contract`.
   - `docs/design-execution-engine.md`: document Phase 19 in §1.1 and §10.
   - `docs/adr/README.md`: register `ADR-0319` once accepted.
   - `docs/technology-selection.md`: record §7.17 selection entry once `ADR-0319` is accepted.
2. **Approach**: Reuse existing `mem_get_seg`, `stack_get`, `stack_put`, `reg_get`, `reg_set`,
   and `c->seg[0]` (`CS`) inside `exec_step_core`; zero new public APIs, structs, or CLI flags.
3. **Compatibility and impact**: No change to `TatumEmbedCpuState`, public headers, CLI, or
   existing Golden files. Flat 16-bit, 32-bit, and 64-bit modes continue to reject all six
   opcodes with `EXEC_ERR_UNSUPPORTED`.
4. **Alternatives rejected**: Allowing far ops in flat 16-bit mode (breaks fetch address
   semantics); modeling protected-mode descriptors/call gates (non-goal in §1.2); bundling
   `0x66` `m16:32` far ops (deferred).
5. **Verification**: TDD red-before-green in `test_exec` and `test_tatum_embed` against Intel
   SDM Vol. 2 (`CALL`, `JMP`, `RET`); then Debug/Release CTest and
   `python tools/verify.py --gates-only`.

## DoD

- [x] `ADR-0319` set to `Accepted` and `TC-549` set to `Confirmed` by owner before editing
  code.
- [x] `docs/adr/README.md` and `docs/technology-selection.md` updated in the acceptance batch.
- [x] Red-before-green unit tests added in `tests/unit/test_exec.c` and
  `tests/unit/test_tatum_embed.c`.
- [x] Implementation landed in `src/exec.c`.
- [x] `docs/design-execution-engine.md` updated and `python tools/format.py` run on modified
  C/H.
- [x] Targeted tests + Debug/Release verification + `python tools/verify.py --gates-only`
  green.
- [x] Handoff written and `.ai` indexes regenerated via `python tools/gen_ai_index.py`.

## Deviations

None.
