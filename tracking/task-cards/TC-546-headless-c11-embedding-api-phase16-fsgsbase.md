---
card_id: TC-546
title: "Embedding API Phase 16: FSGSBASE and 64-bit FS/GS segment bases"
status: Done
level: L2
adr: [ADR-0316]
created: 2027-01-02
owner: funnyddq
whitelist:
  - docs/adr/0316-headless-c11-embedding-api-phase16-fsgsbase.md
  - docs/adr/README.md
  - docs/design-execution-engine.md
  - include/tatum/tatum_embed.h
  - src/exec.h
  - src/exec.c
  - src/tatum_embed.c
  - tests/unit/test_exec.c
  - tests/unit/test_tatum_embed.c
  - tracking/task-cards/TC-546-headless-c11-embedding-api-phase16-fsgsbase.md
---

# TC-546 — Embedding API Phase 16: `FSGSBASE` and 64-Bit `FS`/`GS` Segment Bases

- **Goal**: Implement `ADR-0316` — add 64-bit `fs_base`/`gs_base` registers to `ExecCpu` and
  `TatumEmbedCpuState`, execute `RDFSBASE`/`RDGSBASE`/`WRFSBASE`/`WRGSBASE` (`F3 0F AE /0..3`,
  64-bit only, gated on `CPU_FEAT_FSGSBASE`), and support `64`/`65` (`FS:`/`GS:`) segment
  overrides in 64-bit mode.
- **Related**: `ADR-0281`, `ADR-0285`, `ADR-0298`, `ADR-0316`, INV-01, INV-05, INV-07, INV-08.

## Design Plan

1. **Changes per file**:
   - `include/tatum/tatum_embed.h`: append `uint64_t fs_base; uint64_t gs_base;` to
     `TatumEmbedCpuState` and note the `struct_size`-versioned fields in its comment.
   - `src/exec.h`: add `uint64_t fs_base; uint64_t gs_base;` to `ExecCpu`.
   - `src/exec.c`:
     - Snapshot/restore `fs_base`/`gs_base` in `exec_step` (zeroed automatically by
       `exec_init_mem`).
     - In the 64-bit prefix loop, accept `0x64` (`md.seg_override = 4`) and `0x65`
       (`md.seg_override = 5`); apply `fs_base`/`gs_base` in `decode_modrm` and `A0..A3` `moffs`
       when `md.bits == 64`.
     - In the `0F AE` handler (before `FXSAVE`/`FXRSTOR`), dispatch
       `md.rep == 1 && mod == 3 && raw_reg in 0..3` for `RDFSBASE`/`RDGSBASE`/`WRFSBASE`/
       `WRGSBASE`, rejecting non-64-bit modes with `EXEC_ERR_UNSUPPORTED` and gating on
       `CPU_FEAT_FSGSBASE` (`w = md.rex_w ? 8 : 4`, `REX.B` extended `rm_idx`, flags unchanged).
   - `src/tatum_embed.c`: copy `fs_base`/`gs_base` in `tatum_embed_cpu_get_state` and
     `tatum_embed_cpu_set_state`.
   - `tests/unit/test_exec.c`: add unit tests for all four `FSGSBASE` forms (`r32`/`r64`,
     `REX.B`, flags, gating, non-64-bit rejection, truncation) and 64-bit `FS:`/`GS:` overrides
     (memory read/write, `moffs`, bounds rollback).
   - `tests/unit/test_tatum_embed.c`: add tests for `TatumEmbedCpuState` `fs_base`/`gs_base`
     round-trip, smaller `struct_size` prefix compatibility, reset zeroing, and end-to-end
     `wrfsbase` + `mov [fs:off]`.
   - `docs/design-execution-engine.md`: document Phase 16 in §1.1 and §10.
   - `docs/adr/README.md`: register `ADR-0316` (once accepted / indexed).
2. **Approach**: Extend the existing `0F AE` ModRM-first dispatch and `struct_size`-versioned
   `TatumEmbedCpuState` directly; reuse `GATE_FEAT`, `reg_get`, `reg_set`, and `mem_range_ok`
   with zero new public functions, CLI options, or diagnostic codes.
3. **Compatibility and impact**: Existing `TatumEmbedCpuState` callers using a smaller
   `struct_size` remain binary-compatible via prefix copying. All 16-bit and 32-bit execution
   semantics and existing Golden files are unchanged.
4. **Alternatives rejected**: Internal-only `fs_base`/`gs_base` (blocks `tatum-playground`
   time-travel/TLS inspection), separate `get/set_fs_base` API (duplicates atomic snapshot), and
   32-bit `FS:`/`GS:` overrides (no descriptor bases in `ExecCpu`).
5. **Verification**: TDD red-before-green in `test_exec` and `test_tatum_embed` against Intel
   SDM Vol.2 (`RDFSBASE`/`RDGSBASE`/`WRFSBASE`/`WRGSBASE`) and `tools/insns.dat` lines
   2667–2674; then full Debug/Release `ctest` and `python tools/verify.py --gates-only`.

## DoD

- [x] `ADR-0316` set to `Accepted` and `TC-546` set to `Confirmed` by owner before editing code.
- [x] Red-before-green unit tests added in `tests/unit/test_exec.c` and
  `tests/unit/test_tatum_embed.c`.
- [x] Implementation landed in `include/tatum/tatum_embed.h`, `src/exec.h`, `src/exec.c`,
  `src/tatum_embed.c`.
- [x] `docs/design-execution-engine.md` updated and `python tools/format.py` run on modified C/H.
- [x] Targeted tests + Debug/Release verification + `python tools/verify.py --gates-only` green.
- [x] Handoff written and `.ai` indexes regenerated via `python tools/gen_ai_index.py`.

## Deviations

None.
