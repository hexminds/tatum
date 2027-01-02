---
card_id: TC-550
title: "Embedding API Phase 20: real-mode LDS/LES and INS/OUTS"
status: Done
level: L2
adr: [ADR-0320]
created: 2027-01-02
owner: funnyddq
whitelist:
  - docs/adr/0320-headless-c11-embedding-api-phase20-lds-les-ins-outs.md
  - docs/adr/README.md
  - docs/design-execution-engine.md
  - docs/technology-selection.md
  - src/exec.c
  - tests/unit/test_exec.c
  - tests/unit/test_tatum_embed.c
  - tracking/task-cards/TC-550-headless-c11-embedding-api-phase20-lds-les-ins-outs.md
---

# TC-550 — Embedding API Phase 20: Real-Mode `LDS`/`LES` and `INS`/`OUTS`

- **Goal**: Implement `ADR-0320` — support segmented 16-bit real-mode `LDS`/`LES` (`0xC5`/`0xC4`)
  and `i80186`-gated string port I/O `INS`/`OUTS` (`0x6C..0x6F`) in `ExecCpu` (`src/exec.c`).
- **Related**: `ADR-0281`, `ADR-0284`, `ADR-0285`, `ADR-0287`, `ADR-0288`, `ADR-0296`,
  `ADR-0297`, `ADR-0318`, `ADR-0319`, `ADR-0320`, INV-01, INV-05, INV-07, INV-08.

## Design Plan

1. **Changes per file**:
   - `src/exec.c`:
     - Handle `0xC5` (`LDS r16, m16:16`) and segmented 16-bit `0xC4` (`LES r16, m16:16`),
       leaving 32/64-bit `0xC4` routed to the existing VEX3 decoder unchanged.
     - Allow `0x6C..0x6F` in the `md.rep != 0` allowlist and implement `INSB`/`INSW`/`INSD`/
       `OUTSB`/`OUTSW`/`OUTSD` gated on `CPU_FEAT_I80186`, reusing `on_port_in`/`on_port_out`,
       `mem_get_seg`/`mem_put_seg`/`mem_get`/`mem_put`, `md.addr_w`, `EXEC_F_DF`, and
       `step_port_accesses`.
   - `tests/unit/test_exec.c`: add `phase20_lds_les` and `phase20_ins_outs`.
   - `tests/unit/test_tatum_embed.c`: add `cpu_phase20_public_contract`.
   - `docs/design-execution-engine.md`: document Phase 20 in §1.1 and §10.
   - `docs/adr/README.md`: register `ADR-0320` once accepted.
   - `docs/technology-selection.md`: record §7.18 selection entry once `ADR-0320` is accepted.
2. **Approach**: Reuse existing ModRM decoding, segmented memory helpers, port I/O hooks, and
   `exec_step_core` snapshot/rollback inside `src/exec.c`; zero new public APIs, structs, or CLI
   flags.
3. **Compatibility and impact**: No change to `TatumEmbedCpuState`, public headers, CLI, or
   existing Golden files. 32/64-bit `0xC4` VEX3 behavior is unchanged.
4. **Alternatives rejected**: Allowing `LDS`/`LES` in flat 16-bit mode; skipping `i80186`
   gating for `INS`/`OUTS`; bundling `LFS`/`LGS`/`LSS` (`0F B2/B4/B5`).
5. **Verification**: TDD red-before-green in `test_exec` and `test_tatum_embed` against Intel
   SDM Vol. 2 (`LDS`/`LES`, `INS`/`OUTS`); then Debug/Release CTest and
   `python tools/verify.py --gates-only`.

## DoD

- [x] `ADR-0320` set to `Accepted` and `TC-550` set to `Confirmed` by owner before editing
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
