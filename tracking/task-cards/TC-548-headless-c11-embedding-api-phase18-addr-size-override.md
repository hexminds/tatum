---
card_id: TC-548
title: "Embedding API Phase 18: 0x67 address-size override prefix"
status: Done
level: L2
adr: [ADR-0318]
created: 2027-01-02
owner: funnyddq
whitelist:
  - docs/adr/0318-headless-c11-embedding-api-phase18-addr-size-override.md
  - docs/adr/README.md
  - docs/design-execution-engine.md
  - docs/technology-selection.md
  - src/exec.c
  - tests/unit/test_exec.c
  - tests/unit/test_tatum_embed.c
  - tracking/task-cards/TC-548-headless-c11-embedding-api-phase18-addr-size-override.md
---

# TC-548 — Embedding API Phase 18: `0x67` Address-Size Override Prefix

- **Goal**: Implement `ADR-0318` — support the `0x67` address-size override prefix across
  16/32/64-bit modes in `ExecCpu` (`src/exec.c`).
- **Related**: `ADR-0281`, `ADR-0284`, `ADR-0287`, `ADR-0288`, `ADR-0316`, `ADR-0317`,
  `ADR-0318`, INV-01, INV-05, INV-07, INV-08.

## Design Plan

1. **Changes per file**:
   - `src/exec.c`:
     - Add `int addr_w;` and `int op67;` to `StepMode`; initialize `addr_w` from `md.bits`
       (`2`/`4`/`8`) and apply idempotent `0x67` override (`16->4`, `32->2`, `64->4`) in both
       prefix loops; gate 16-bit `op67` on `CPU_FEAT_I386` via `raise_ud`.
     - Update `decode_modrm` to dispatch on `md->addr_w == 2` vs 32/64-bit SIB decoding, use
       `md->addr_w` for base/index register reads, keep EIP-relative addressing in 64-bit mode
       with `addr_w == 4`, and apply `fs_base`/`gs_base` after 32-bit truncation.
     - Update `rm_get`/`rm_put` (segmented 16-bit `addr_w == 4` segment limit check against
       `0xFFFF`), `moffs` (`A0..A3`), `exec_string` (`A4..A7`/`AA..AF`), `XLAT` (`D7`),
       `LOOPcc` (`E0..E2`), and `JCXZ`/`JECXZ`/`JRCXZ` (`E3`) to use `addr_w`.
   - `tests/unit/test_exec.c`: add `phase18_addr67_modrm`, `phase18_addr67_non_modrm`, and
     `phase18_addr67_cpu_gate`.
   - `tests/unit/test_tatum_embed.c`: add `cpu_phase18_public_contract`.
   - `docs/design-execution-engine.md`: document Phase 18 in §1.1 and §10.
   - `docs/adr/README.md`: register `ADR-0318` once accepted.
   - `docs/technology-selection.md`: record §7.16 selection entry once `ADR-0318` is accepted.
2. **Approach**: Thread `StepMode.addr_w` through the existing `decode_modrm`, `exec_string`,
   and inline `A0..A3`/`D7`/`E0..E3` handlers; zero new public APIs, structs, or CLI flags.
3. **Compatibility and impact**: No change to `TatumEmbedCpuState`, public headers, CLI, or
   existing Golden files. Instructions previously failing with `EXEC_ERR_UNSUPPORTED` due to
   `0x67` now execute (or raise `#UD` in 16-bit mode when profile lacks `i386`).
4. **Alternatives rejected**: Supporting `0x67` only in 64-bit mode (misses `a16`/`a32` with
   almost no code savings); unreal-mode >64 KiB offsets in segmented 16-bit mode (violates
   real-mode segment limits); toggling `addr_w` on repeated `0x67` (violates SDM §2.1.1).
5. **Verification**: TDD red-before-green in `test_exec` and `test_tatum_embed` against Intel
   SDM Vol. 2 §2.1.1 / §2.1.5 / §2.2.1.6; then Debug/Release CTest and
   `python tools/verify.py --gates-only`.

## DoD

- [x] `ADR-0318` set to `Accepted` and `TC-548` set to `Confirmed` by owner before editing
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
