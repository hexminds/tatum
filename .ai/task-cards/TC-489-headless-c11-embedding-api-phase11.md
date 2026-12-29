---
card_id: TC-489
title: Headless C11 embedding API Phase 11 (CLFLUSHOPT/CLWB, CRC32, ADCX/ADOX with per-instruction CPU profile gating)
status: Done
level: L2
zone: yellow
created: 2026-12-29
updated: 2026-12-29
owner: funnyddq
related_adr: [ADR-0293]
related_req: []
---

# TC-489 — Headless C11 embedding API Phase 11

## Goal

Implement `ADR-0293` (Phase 11 of the headless C11 embedding execution engine):
- **Slice A**: `CLFLUSHOPT` (`66 0F AE /7`) and `CLWB` (`66 0F AE /6`) as bounds-checked
  1-byte no-ops gated on `CPU_FEAT_SSE2`.
- **Slice B**: `CRC32` (`F2 0F 38 F0/F1`) using Castagnoli reflected polynomial `0x82F63B78`,
  gated on `CPU_FEAT_SSE42` (32/64-bit modes).
- **Slice C**: `ADCX` (`66 0F 38 F6 /r`, `CF` only) and `ADOX` (`F3 0F 38 F6 /r`, `OF` only),
  gated on `CPU_FEAT_ADX` (32/64-bit modes).

## Whitelist

- `docs/adr/0293-headless-c11-embedding-api-phase11.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-489-headless-c11-embedding-api-phase11.md`
- `src/exec.c`
- `tests/unit/test_exec.c`
- `tests/unit/test_tatum_embed.c`
- `tests/test-cases.cmake`
- `docs/test-cases.md` (regenerated via `gen_test_docs.py`)
- `docs/design-execution-engine.md`
- `docs/high-level-design.md`

## Design Plan (AGENTS.md §2.1)

1. **Files and changes**:
   - `src/exec.c`: add `exec_crc32c_byte` and `exec_add_carry` portable C11 helpers; relax
     top-level REP check for `op == 0x0F && (md.rep == 1 || md.rep == 2)` and `case 0x0F`
     check strictly for `0F 38` (`F2`/`F3`); extend `0F AE` for `CLWB` (`66 0F AE /6`,
     `sse2`) and `CLFLUSHOPT` (`66 0F AE /7`, `sse2`); extend `0F 38` for `CRC32`
     (`F2 0F 38 F0/F1`, `sse42`) and `ADCX`/`ADOX` (`66/F3 0F 38 F6`, `adx`).
   - `tests/unit/test_exec.c`: add `phase11_cache_hints`, `phase11_crc32`, `phase11_adx`,
     and `phase11_profile_gating`.
   - `tests/unit/test_tatum_embed.c`: add `cpu_phase11_public_contract`.
   - `tests/test-cases.cmake` & `docs/test-cases.md`: document Phase 11 coverage.
   - `docs/design-execution-engine.md` & `docs/high-level-design.md`: sync Phase 11 summary.
2. **Approach**:
   - Pure C11 helpers with zero global state and no `__int128` (INV-05/INV-08).
   - Reuse existing `GATE_FEAT`, `DECODE_RM`, `op_get`/`op_set`, `rm_get`, `mem_range_ok`.
   - Keep `0F AE` and `0F 38` ModRM/op3-first dispatch precedence.
3. **Compatibility and impact**:
   - No public header, `TatumEmbedCpuState`, `ExecCpu` field, result code, CLI option,
     diagnostic code, or generated table changes.
   - Existing `0F 38 F0/F1` `MOVBE` (no prefix) and `0F AE` Phase 9/10 behaviors are unchanged.
   - Any negative test asserting `F2 0F 38 F0/F1`, `F3 0F 38 F6`, or `66 0F AE /6` is
     unsupported will be updated only if it directly matches the newly supported form.
4. **Rejected alternatives**:
   - 256-entry CRC32C lookup table (unnecessary table bloat; 8-iteration loop is exact and tiny).
   - `__int128` for 64-bit `ADCX`/`ADOX` carry (violates strict C11 portability).
   - 16-bit mode `CRC32`/`ADCX`/`ADOX` (no 16-bit destination forms in `tools/insns.dat`).
5. **Verification**:
   - TDD red first, then green on `test_exec` and `test_tatum_embed`.
   - Known CRC32C test vectors (`"123456789"` -> `0xE3069283` per RFC 3720 / iSCSI / SDM).
   - `ADCX`/`ADOX` interleaved carry chains checking `CF`-only vs `OF`-only isolation.
   - Profile gating (`pentium`/no-SSE2 vs `sse2`; `nehalem`/`core2` for `sse42`;
     `haswell`/`broadwell` for `adx`) and segmented/flat bounds checks for `CLFLUSHOPT`/`CLWB`.
   - Full T3 (`python tools/verify.py --force`) + `python tools/format.py --check`.

## Acceptance Criteria

- All Phase 11 unit tests pass in Debug and Release via `python tools/verify.py --force`.
- Existing tests and goldens remain green with zero regressions.
- `python tools/gen_test_docs.py --check` and `python tools/format.py --check` pass.
- Docs (`docs/design-execution-engine.md`, `docs/high-level-design.md`) synced.

## Actual Changes / Deviations

- No deviations from `ADR-0293`.
- Minor test-fixture adjustments discovered during TDD green:
  - `EXEC_F_CF` / `EXEC_F_OF` are bit indices (`exec_flag_get(cpu, ...)` / `1u << EXEC_F_*`),
    not bitmasks.
  - In `phase11_cache_hints`, `clwb_reg` used `rm=1` (`0xF1`) because `0xF0` (`mod=3, reg=6, rm=0`)
    is `MFENCE`.
  - In `phase10_movbe`, replaced the old negative assertion for `F2 0F 38 F0 03` (`CRC32`, now
    supported) with `F2 0F 38 00 03` (truly unsupported).
