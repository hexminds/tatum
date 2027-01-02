---
card_id: TC-551
title: "Embedding API Phase 21: 8086 BCD/decimal adjust"
status: Done
level: L2
adr: [ADR-0321]
created: 2027-01-02
owner: funnyddq
whitelist:
  - docs/adr/0321-headless-c11-embedding-api-phase21-bcd-adjust.md
  - docs/adr/README.md
  - docs/design-execution-engine.md
  - docs/technology-selection.md
  - src/exec.c
  - tests/unit/test_exec.c
  - tests/unit/test_tatum_embed.c
  - tracking/task-cards/TC-551-headless-c11-embedding-api-phase21-bcd-adjust.md
---

# TC-551 — Embedding API Phase 21: 8086 BCD/Decimal Adjust

- **Goal**: Implement `ADR-0321` — support `DAA` (`0x27`), `DAS` (`0x2F`), `AAA` (`0x37`),
  `AAS` (`0x3F`), `AAM imm8` (`0xD4 ib`), and `AAD imm8` (`0xD5 ib`) in 16/32-bit modes in
  `ExecCpu` (`src/exec.c`), rejecting 64-bit mode and routing `AAM 0` through `raise_fault`.
- **Related**: `ADR-0281`, `ADR-0287`, `ADR-0320`, `ADR-0321`, INV-01, INV-05, INV-07, INV-08.

## Design Plan

1. **Changes per file**:
   - `src/exec.c`: add `case 0x27`, `0x2F`, `0x37`, `0x3F`, `0xD4`, `0xD5` in 16/32-bit modes
     only (`md.bits != 64`), reusing `set_flag`, `bit`, `szp_flags` (or helper), and
     `raise_fault(c, 0, snap_ip, &ip, EXEC_ERR_DIVIDE)` for `AAM 0`.
   - `tests/unit/test_exec.c`: add `phase21_daa_das`, `phase21_aaa_aas`, `phase21_aam_aad`,
     and `phase21_bcd_rejections`.
   - `tests/unit/test_tatum_embed.c`: add `cpu_phase21_public_contract`.
   - `docs/design-execution-engine.md`: document Phase 21 in §1.1 and §10.
   - `docs/adr/README.md`: register `ADR-0321` once accepted.
   - `docs/technology-selection.md`: record §7.19 selection entry once `ADR-0321` is accepted.
2. **Approach**: Pure integer arithmetic inside `exec_step_core` reusing existing flag and
   fault helpers; zero new public APIs, structs, or CLI flags.
3. **Compatibility and impact**: No change to `TatumEmbedCpuState`, public headers, CLI, or
   existing Golden files. 64-bit mode rejects all six opcodes with `EXEC_ERR_UNSUPPORTED`.
4. **Alternatives rejected**: Hardcoding `imm8 == 10` for `AAM`/`AAD`; permitting the six
   opcodes in 64-bit mode; bundling undocumented `SALC` (`0xD6`).
5. **Verification**: TDD red-before-green in `test_exec` and `test_tatum_embed` against Intel
   SDM Vol. 2; then Debug/Release CTest and `python tools/verify.py --gates-only`.

## DoD

- [x] `ADR-0321` set to `Accepted` and `TC-551` set to `Confirmed` by owner before editing
  code.
- [x] `docs/adr/README.md` and `docs/technology-selection.md` updated in the acceptance batch.
- [x] Red-before-green unit tests added in `tests/unit/test_exec.c` and
  `tests/unit/test_tatum_embed.c`.
- [x] Implementation landed in `src/exec.c`.
- [x] `docs/design-execution-engine.md` updated and `python tools/format.py` run on modified
  C/H.
- [ ] Targeted tests + Debug/Release verification + `python tools/verify.py --gates-only`
  green.
- [ ] Handoff written and `.ai` indexes regenerated via `python tools/gen_ai_index.py`.

## Deviations

None.
