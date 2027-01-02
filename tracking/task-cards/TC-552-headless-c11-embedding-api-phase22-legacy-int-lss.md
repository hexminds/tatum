---
card_id: TC-552
title: "Embedding API Phase 22: legacy 16/32-bit integer completion and real-mode LSS"
status: Done
level: L2
adr: [ADR-0322]
created: 2027-01-02
owner: funnyddq
whitelist:
  - docs/adr/0322-headless-c11-embedding-api-phase22-legacy-int-lss.md
  - docs/adr/README.md
  - docs/design-execution-engine.md
  - docs/technology-selection.md
  - src/exec.c
  - tests/unit/test_exec.c
  - tests/unit/test_tatum_embed.c
  - tracking/task-cards/TC-552-headless-c11-embedding-api-phase22-legacy-int-lss.md
---

# TC-552 — Embedding API Phase 22: Legacy 16/32-Bit Integer Completion and Real-Mode `LSS`

- **Goal**: Implement `ADR-0322` — support `0x82` (group-1 `imm8` alias in 16/32-bit modes),
  `0x62` (`BOUND` in 16/32-bit modes, `i80186`-gated, `#BR` vector 5 in real mode), `0xF1`
  (`INT1`/`ICEBP` via `int_deliver` vector 1), and `0x0F B2` (`LSS` in segmented 16-bit real
  mode, `i386`-gated) in `ExecCpu` (`src/exec.c`).
- **Related**: `ADR-0281`, `ADR-0285`, `ADR-0286`, `ADR-0320`, `ADR-0321`, `ADR-0322`,
  INV-01, INV-05, INV-07, INV-08.

## Design Plan

1. **Changes per file**:
   - `src/exec.c`:
     - Add `case 0x82:` to `lock_opcode_allowed` and the `case 0x80:` arm, rejecting
       `md.bits == 64`.
     - Add `case 0x62:` (`BOUND`): 16/32-bit only, reject `LOCK`/`REP`, `GATE_FEAT(CPU_FEAT_I80186)`,
       memory-only ModRM, signed bounds check with `raise_fault(c, 5, snap_ip, &ip,
       EXEC_ERR_UNSUPPORTED)`.
     - Add `case 0xF1:` (`INT1`/`ICEBP`): reject `LOCK`/`REP`, call `int_deliver(c, 1, &ip)`.
     - Add `cc == 0xB2` (`LSS`) inside `case 0x0F:`: segmented 16-bit only, reject
       `LOCK`/`REP`/`0x66`, `GATE_FEAT(CPU_FEAT_I386)`, memory-only ModRM, load `off16` into
       `rm.reg` and `seg16` into `c->seg[3]` (`SS`).
   - `tests/unit/test_exec.c`: add `phase22_group1_82`, `phase22_bound`, `phase22_int1`, and
     `phase22_lss`.
   - `tests/unit/test_tatum_embed.c`: add `cpu_phase22_public_contract`.
   - `docs/design-execution-engine.md`: document Phase 22 in §1.1 and §10.
   - `docs/adr/README.md`: register `ADR-0322`.
   - `docs/technology-selection.md`: record selection entry once `ADR-0322` is accepted.
2. **Approach**: Reuse existing `case 0x80:`, `GATE_FEAT`, `decode_modrm`, `mem_get_seg`,
   `raise_fault`, and `int_deliver` helpers inside `exec_step_core`; zero new public APIs,
   enums, structs, or CLI flags.
3. **Compatibility and impact**: No change to `ExecResult`, `TatumEmbedCpuState`, public
   headers, CLI, or existing Golden files. 64-bit mode rejects `0x82`, `0x62`, and `0x0F B2`
   with `EXEC_ERR_UNSUPPORTED`.
4. **Alternatives rejected**: Adding `EXEC_ERR_BOUND = 10`; bundling `LFS`/`LGS` (no 16-bit
   `FS`/`GS` slots in `ExecCpu.seg[4]`); bundling undocumented `SALC` (`0xD6`).
5. **Verification**: TDD red-before-green in `test_exec` and `test_tatum_embed` against Intel
   SDM Vol. 2; then Debug/Release CTest and `python tools/verify.py --gates-only`.

## DoD

- [x] `ADR-0322` set to `Accepted` and `TC-552` set to `Confirmed` by owner before editing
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
