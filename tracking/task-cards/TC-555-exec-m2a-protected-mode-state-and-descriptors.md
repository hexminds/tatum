---
card_id: TC-555
title: "System-mode M2a: 32-bit protected-mode state, CR0-CR4, GDTR/IDTR/LDTR/TR, and descriptor caches"
status: Done
level: L1
adr: [ADR-0324]
created: 2027-01-02
owner: funnyddq
whitelist:
  - src/CMakeLists.txt
  - src/exec.h
  - src/exec_internal.h
  - src/exec_core.c
  - src/exec_decode.c
  - src/exec_pm.c
  - src/exec.c
  - tests/unit/test_exec.c
  - docs/high-level-design.md
  - docs/zh-Hans/high-level-design.md
  - tracking/task-cards/TC-555-exec-m2a-protected-mode-state-and-descriptors.md
---

# TC-555 — System-Mode M2a: Protected-Mode State, Control Registers, and Descriptor Caches

- **Goal**: Implement the first clean slice of `ADR-0324` M2 — add 32-bit protected-mode architectural state (`RFLAGS`/`EFLAGS`, `CR0`/`CR2`/`CR3`/`CR4`, `GDTR`/`IDTR`/`LDTR`/`TR`, hidden segment descriptor caches, `CPL`) and the core system instructions (`LGDT`/`LIDT`/`SGDT`/`SIDT`/`LLDT`/`SLDT`/`LTR`/`STR`/`SMSW`/`LMSW`/`MOV CRn`) with zero behavior change to existing flat/real-mode execution.
- **Related**: `ADR-0324` (M2), `ADR-0112`, `ADR-0281`–`ADR-0323`, INV-01, INV-05, INV-07, INV-08.

## Design Plan

1. **Changes per file**:
   - `src/exec.h`: widen `ExecCpu.flags` from `uint16_t` to `uint64_t` (ready for 32-bit `EFLAGS` and M4 64-bit `RFLAGS`); add `ExecDescTable` (`base`, `limit`), `ExecSegCache` (`sel`, `base`, `limit`, `attr`, `valid`), `uint64_t cr[5]`, `gdtr`, `idtr`, `ldtr`, `tr`, `ExecSegCache seg_cache[6]` (`CS/DS/ES/SS/FS/GS`), `uint8_t cpl`, and `EXEC_ERR_GP` / `EXEC_ERR_SS` / `EXEC_ERR_NP` / `EXEC_ERR_TS` / `EXEC_ERR_DF` result codes for non-IDT fallback.
   - `src/exec_internal.h`: declare `exec_i_pm_*` helpers implemented in `src/exec_pm.c`.
   - `src/exec_pm.c` (new): clean-room C11 protected-mode helpers per Intel SDM Vol. 3A Ch. 2–5 — `exec_i_pm_active`, `exec_i_pm_load_desc`, `exec_i_pm_load_seg`, `exec_i_pm_translate` (base + offset, granularity/limit/present/R-W checks), `exec_i_pm_set_cr`, `exec_i_pm_get_cr`, and `0F 00` (`SLDT`/`STR`/`LLDT`/`LTR`) + `0F 01` (`SGDT`/`SIDT`/`LGDT`/`LIDT`/`SMSW`/`LMSW`) dispatchers.
   - `src/exec_core.c`: initialize default `CR0`/`seg_cache` in `exec_init_mem` (real-mode 0-based/64 KiB limit defaults so `CR0.PE == 0` matches existing behavior); route `mem_get_seg`/`mem_put_seg` through `exec_i_pm_translate` when `exec_i_pm_active(c)`.
   - `src/exec_decode.c`: expose any shared `0F 00`/`0F 01` ModRM helpers if needed.
   - `src/exec.c`: wire `0F 00`, `0F 01` (beyond existing `MFENCE`/`LFENCE`/`SFENCE`/`RDTSCP`/`SWAPGS`), `0F 20` (`MOV r32, CRn`), and `0F 22` (`MOV CRn, r32`); on segment-register loads (`MOV Sreg, r/m16`, `POP Sreg`) call `exec_i_pm_load_seg` when `exec_i_pm_active(c)`.
   - `src/CMakeLists.txt`: register `src/exec_pm.c` in `tatum_asm`.
   - `docs/high-level-design.md` & `docs/zh-Hans/high-level-design.md`: document `src/exec_pm.c` (bump `version` `0.97` -> `0.98`) to keep `check_arch_docs` green.
   - `tests/unit/test_exec.c`: TDD unit tests for `LGDT`/`SGDT`/`LIDT`/`SIDT`, `MOV CR0`/`CR3`/`CR4`, enabling `CR0.PE`, loading valid/invalid GDT descriptors (`DS`/`ES`/`SS`/`LDTR`/`TR`), limit violation rejection, and rollback on failed descriptor load.
2. **Approach**: Strictly isolate protected-mode logic in `src/exec_pm.c` and gate it behind `exec_i_pm_active(c)` (`(c->cr[0] & 1u) != 0`). Public `include/tatum_embed.h` stays untouched in M2a (ABI expansion deferred to a dedicated `struct_size` task). All failed steps roll back completely via the existing `ExecCpu` snapshot in `exec_step`.
3. **Compatibility and impact**: Zero behavior change when `CR0.PE == 0` (all existing 16/32/64-bit flat and 16-bit segmented real-mode tests stay green). `ExecCpu` internal struct grows modestly (internal header `src/exec.h`, not public `include/`).
4. **Alternatives rejected**:
   - Implementing M2a (state + descriptor tables) and M2b (unified IDT exception delivery + TSS stack switching + ring transitions) in one giant card (rejected: larger review surface and harder TDD isolation).
   - Keeping `uint16_t flags` and adding a separate `flags_hi` field (rejected: complicates flag read/write across M2–M4; widening to `uint64_t` prepares cleanly for both `EFLAGS` and `RFLAGS`).
5. **Verification**:
   - TDD red first in `tests/unit/test_exec.c` (`m2a_pm_cr_gdtr_idtr`, `m2a_pm_seg_cache_and_limits`, `m2a_pm_lldt_ltr_smsw_lmsw`, `m2a_pm_rollback`).
   - Windows Debug & Release builds (0 warnings).
   - `test_exec.exe` and `test_tatum_embed.exe` pass unchanged + new M2a tests.
   - Full `python tools/verify.py -c debug --force` (including `bochs_diff` and `check_arch_docs`).

## DoD

- [x] Owner sets `TC-555` to `Confirmed` before implementation edits.
- [x] TDD red recorded before implementation.
- [x] `src/exec_pm.c` added and wired into `src/CMakeLists.txt`, `src/exec_core.c`, `src/exec.c`.
- [x] Zero regressions on existing flat/real-mode tests (`test_exec`, `test_tatum_embed`, `bochs_diff`).
- [x] Debug & Release build with 0 warnings; `verify.py -c debug --force` green.
- [x] `docs/high-level-design.md` (`v0.98`) updated; handoff written and `.ai` indexes regenerated.

## Deviations

- Updated the legacy `0F 01 00` (`SGDT [eax]`) placeholder assertion in `tests/unit/test_exec.c` to `0F 01 C8` (`MONITOR`, unsupported) because `SGDT` is now implemented by M2a.
