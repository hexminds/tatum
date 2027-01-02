---
card_id: TC-553
title: "Embedding API Phase 23: near Jcc rel16, MOVNTI, and UD0/UD1"
status: Done
level: L2
adr: [ADR-0323]
created: 2027-01-02
owner: funnyddq
whitelist:
  - docs/adr/0323-headless-c11-embedding-api-phase23-jcc16-movnti-ud.md
  - docs/adr/README.md
  - docs/design-execution-engine.md
  - docs/technology-selection.md
  - src/exec.c
  - tests/unit/test_exec.c
  - tests/unit/test_tatum_embed.c
  - tracking/task-cards/TC-553-headless-c11-embedding-api-phase23-jcc16-movnti-ud.md
---

# TC-553 — Embedding API Phase 23: Near `Jcc rel16`, `MOVNTI`, and `UD0`/`UD1`

- **Goal**: Implement `ADR-0323` — support `0F 80..8F` (`Jcc rel16` in 16-bit mode and
  `66`-prefixed 32-bit mode), `0F C3` (`MOVNTI m32/m64, r32/r64`, `sse2`-gated), and
  `0F B9`/`0F FF` (`UD1`/`UD0` via `raise_ud`) in `ExecCpu` (`src/exec.c`).
- **Related**: `ADR-0281`, `ADR-0286`, `ADR-0291`, `ADR-0322`, `ADR-0323`, INV-01, INV-05,
  INV-07, INV-08.

## Design Plan

1. **Changes per file**:
   - `src/exec.c`:
     - Move `0F 80..8F` (`Jcc`) above the `md.bits == 16` rejection; gate 16-bit mode with
       `GATE_FEAT(CPU_FEAT_I386)`; fetch `rel16` and mask target IP to `0xFFFF` when
       `md.bits != 64 && md.width == 2`; keep `rel32` for 32-bit default and all 64-bit cases.
     - Add `cc == 0xC3` (`MOVNTI`) inside `case 0x0F:`: reject `LOCK`/`REP`/`0x66`,
       `GATE_FEAT(CPU_FEAT_SSE2)`, memory-only ModRM, width `8` when `md.bits == 64 && md.rex_w`
       else `4`, bounds-check segmented 16-bit `addr_w == 4` against `0x10000 - w`, store via
       `mem_put_seg`/`mem_put`.
     - Add `cc == 0xB9 || cc == 0xFF` (`UD1`/`UD0`) inside `case 0x0F:`: reject `LOCK`/`REP`,
       `GATE_FEAT(CPU_FEAT_I80186)`, call `raise_ud(c, snap_ip, &nip)`.
   - `tests/unit/test_exec.c`: add `phase23_jcc_rel16`, `phase23_movnti`, and
     `phase23_ud0_ud1`.
   - `tests/unit/test_tatum_embed.c`: add `cpu_phase23_public_contract`.
   - `docs/design-execution-engine.md`: document Phase 23 in §1.1 and §10.
   - `docs/adr/README.md`: register `ADR-0323`.
   - `docs/technology-selection.md`: record selection entry once `ADR-0323` is accepted.
2. **Approach**: Reuse existing `GATE_FEAT`, `decode_modrm`, `mem_put_seg`/`mem_put`,
   `jcc_taken`, and `raise_ud` helpers inside `exec_step_core`; zero new public APIs, enums,
   structs, or CLI flags.
3. **Compatibility and impact**: No change to `ExecResult`, `TatumEmbedCpuState`, public
   headers, CLI, or existing Golden files. `66 0F 80..8F` in 32-bit mode switches from
   fetching `rel32` to SDM-compliant `rel16` masked to `0xFFFF`.
4. **Alternatives rejected**: Requiring ModRM byte fetch on `UD0`/`UD1` (breaks bare
   `FIXED.0FB9`/`FIXED.0FFF`); allowing `66` `rel16` on near `Jcc` in 64-bit mode; skipping
   `CPU_FEAT_SSE2` gate on `MOVNTI`.
5. **Verification**: TDD red-before-green in `test_exec` and `test_tatum_embed` against Intel
   SDM Vol. 2 and `tools/insns.dat`; then Debug/Release targeted tests + full verification +
   `python tools/verify.py --gates-only`.

## DoD

- [x] `ADR-0323` set to `Accepted` and `TC-553` set to `Confirmed` by owner before editing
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
