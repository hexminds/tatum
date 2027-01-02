---
card_id: TC-547
title: "Embedding API Phase 17: indirect CALL/JMP, PUSH/POP r/m and MOVSXD"
status: Done
level: L2
adr: [ADR-0317]
created: 2027-01-02
owner: funnyddq
whitelist:
  - docs/adr/0317-headless-c11-embedding-api-phase17-indirect-stack-movsxd.md
  - docs/adr/README.md
  - docs/design-execution-engine.md
  - docs/technology-selection.md
  - src/exec.c
  - tests/unit/test_exec.c
  - tests/unit/test_tatum_embed.c
  - tracking/task-cards/TC-547-headless-c11-embedding-api-phase17-indirect-stack-movsxd.md
---

# TC-547 — Embedding API Phase 17: Indirect `CALL`/`JMP`, `PUSH`/`POP r/m` and `MOVSXD`

- **Goal**: Implement `ADR-0317` — extend `ExecCpu` (`src/exec.c`) with `FF /2` (`CALL r/m`),
  `FF /4` (`JMP r/m`), `FF /6` (`PUSH r/m`), `8F /0` (`POP r/m`), and 64-bit `0x63` (`MOVSXD`).
- **Related**: `ADR-0281`, `ADR-0288`, `ADR-0290`, `ADR-0316`, `ADR-0317`, INV-01, INV-05,
  INV-07, INV-08.

## Design Plan

1. **Changes per file**:
   - `src/exec.c`:
     - Extend `case 0xFF` (for `op == 0xFF` only; keep `FE` at `/0..1`) with `/2` (`CALL r/m`),
       `/4` (`JMP r/m`), and `/6` (`PUSH r/m`), rejecting `md.lock` on all three and reading
       source/target before modifying `SP`.
     - Add `case 0x8F` (`POP r/m`, `/0` only, rejecting `md.lock` and non-`/0` incl. `REX.R`),
       validating full ModRM length before `stack_get`, advancing `SP` before writeback, and
       re-decoding memory operands so `pop [rsp]` uses the post-increment `SP`.
     - Add `case 0x63` (`MOVSXD`, 64-bit mode only, rejecting `md.lock` and 16/32-bit `ARPL`),
       handling `REX.W=1` (`r64, r/m32` sign-extend), default (`r32, r/m32` zero-extend), and
       `66` (`r16, r/m16` upper-48 preserved).
   - `tests/unit/test_exec.c`: add `phase17_indirect_call_jmp`, `phase17_push_pop_rm`,
     `phase17_movsxd`, and `phase17_rejections`.
   - `tests/unit/test_tatum_embed.c`: add `cpu_phase17_public_contract` (end-to-end assemble +
     step).
   - `docs/design-execution-engine.md`: document Phase 17 in §1.1 and §10.
   - `docs/adr/README.md`: register `ADR-0317` once accepted.
   - `docs/technology-selection.md`: record §7.15 selection entry once `ADR-0317` is accepted.
2. **Approach**: Reuse existing `DECODE_RM`, `rm_get`, `rm_put`, `stack_get`, `stack_put`,
   `reg_get`, `reg_set`, `sign_extend`, and `width_mask` inside `exec_step_core`; zero new
   helpers outside `src/exec.c`, zero API/struct/CLI/diagnostic changes.
3. **Compatibility and impact**: No change to `TatumEmbedCpuState`, public headers, CLI, or
   existing Golden files. Previously unsupported opcodes (`FF /2 /4 /6`, `8F /0`, 64-bit `63`)
   now execute; `FF /3 /5 /7`, `8F /1..7`, `LOCK`, and 16/32-bit `63` stay rejected.
4. **Alternatives rejected**: Bundling far `CALL`/`JMP`/`RET` (separate ADR for segment/mode
   changes); single-decode `8F /0` before `SP` increment (violates SDM `pop [rsp]` semantics);
   bundling `0x67` address-size override (cross-cuts ModRM, strings, `LOOP*`, `XLAT`).
5. **Verification**: TDD red-before-green in `test_exec` and `test_tatum_embed` against Intel
   SDM Vol. 2 (`CALL`, `JMP`, `PUSH`, `POP`, `MOVSXD`); then full Debug/Release CTest and
   `python tools/verify.py --gates-only`.

## DoD

- [x] `ADR-0317` set to `Accepted` and `TC-547` set to `Confirmed` by owner before editing code.
- [x] `docs/adr/README.md` and `docs/technology-selection.md` updated in the acceptance batch.
- [x] Red-before-green unit tests added in `tests/unit/test_exec.c` and
  `tests/unit/test_tatum_embed.c`.
- [x] Implementation landed in `src/exec.c`.
- [x] `docs/design-execution-engine.md` updated and `python tools/format.py` run on modified C/H.
- [x] Targeted tests + Debug/Release verification + `python tools/verify.py --gates-only` green.
- [x] Handoff written and `.ai` indexes regenerated via `python tools/gen_ai_index.py`.

## Deviations

None.
