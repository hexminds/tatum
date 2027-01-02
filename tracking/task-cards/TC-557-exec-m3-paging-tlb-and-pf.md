---
card_id: TC-557
title: "System-mode M3: 32-bit, PAE, and 4-level 64-bit paging with CR2, A/D rollback, and INVLPG"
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
  - src/exec_pm.c
  - src/exec_page.c
  - src/exec.c
  - tests/unit/test_exec.c
  - docs/high-level-design.md
  - docs/zh-Hans/high-level-design.md
  - tracking/task-cards/TC-557-exec-m3-paging-tlb-and-pf.md
---

# TC-557 — System-Mode M3: Paging (32-bit 2-level + PSE, PAE, 64-bit 4-level), CR2, A/D Rollback, and INVLPG

- **Goal**: Implement `ADR-0324` M3 — add clean-room C11 page translation in a dedicated `src/exec_page.c` module covering 32-bit 2-level paging (4 KiB and PSE 4 MiB), PAE paging (4 KiB and 2 MiB), and 64-bit 4-level paging (4 KiB, 2 MiB, and 1 GiB), with `U/S`, `R/W`, `CR0.WP`, and `NX` (`EFER.NXE`) permission checks, `#PF` (vector 14) error-code generation and `CR2` faulting-linear-address update, transactional `A`/`D` bit updates participating in `step_writes` rollback, and `INVLPG` / `CR3`-write TLB flush hooks (deterministic, zero host state).
- **Related**: `ADR-0324` (M3), `TC-555` (M2a), `TC-556` (M2b), INV-01, INV-05, INV-07, INV-08.

## Design Plan

1. **Changes per file**:
   - `src/exec.h`: add `EXEC_ERR_PF = 16` result code, `uint64_t efer;` (minimal EFER field so `LME`/`LMA`/`NXE` gating is ready for M3/M4 without bloating `ExecCpu`), and `uint64_t invlpg_count;` / `uint64_t tlb_flush_count;` (optional deterministic counters or lightweight software TLB struct — keep it simple: zero-global-state direct walk + optional fixed-size per-`ExecCpu` flushable counter/hook).
   - `src/exec_internal.h`: declare `exec_i_page_active`, `exec_i_page_walk`, `exec_i_page_invlpg`, and `exec_i_page_flush_tlb` implemented in `src/exec_page.c`.
   - `src/exec_page.c` (new): clean-room C11 page walker per Intel SDM Vol. 3A Ch. 4:
     - Active when `(c->cr[0] & (1ULL << 31)) != 0` (`CR0.PG == 1`).
     - Mode selection:
       - `EFER.LMA != 0` (or `CR0.PG && CR4.PAE && EFER.LME`): 4-level 64-bit paging (`PML4` -> `PDPT` [1 GiB PS] -> `PD` [2 MiB PS] -> `PT` [4 KiB]).
       - `CR4.PAE != 0`: 32-bit PAE paging (`PDPT` -> `PD` [2 MiB PS] -> `PT` [4 KiB]).
       - Else: 32-bit 2-level paging (`PD` [4 MiB PSE when `CR4.PSE == 1`] -> `PT` [4 KiB]).
     - Permission checks: Present (`P`), `R/W` (enforced for supervisor writes when `CR0.WP == 1`), `U/S` (`CPL == 3`), `NX` (instruction fetch when `EFER.NXE == 1`).
     - On fault: set `c->cr[2] = linear_addr` (preserved across rollback!) and return `EXEC_ERR_PF` with SDM-defined `#PF` error code (`bit 0 = P`, `bit 1 = W/R`, `bit 2 = U/S`, `bit 3 = RSVD`, `bit 4 = I/D`).
     - Transactional `A`/`D` bit updates: write updated PTE/PDE via `exec_i_mem_put` so `step_writes` rolls them back cleanly if a later byte in the same instruction faults.
     - `INVLPG m` (`0F 01 /7`) and `CR3` writes invalidate any cached translation state deterministically.
   - `src/exec_core.c`: route linear-to-physical translation in `exec_i_mem_get`/`exec_i_mem_put` (and instruction fetches when `CR0.PG == 1`) through `exec_i_page_walk` when `exec_i_page_active(c)`.
   - `src/exec_pm.c`: handle `INVLPG` (`0F 01 /7`) and call `exec_i_page_flush_tlb` on `MOV CR3, r` (and `CR0.PG`/`CR4.PAE`/`CR4.PSE` toggles); route `EXEC_ERR_PF` -> vector 14 in `exec_i_pm_err_to_vec`; ensure `CR2` is **not** clobbered on rollback when `#PF` is raised.
   - `src/exec.c`: preserve `c->cr[2]` on `#PF` delivery and wire `EXEC_ERR_PF` into `exec_i_pm_raise_exc` with the `#PF` error code.
   - `src/CMakeLists.txt`: register `src/exec_page.c` in `tatum_asm`.
   - `docs/high-level-design.md` & `docs/zh-Hans/high-level-design.md`: document `src/exec_page.c` (bump `version` `0.98` -> `0.99`) for `check_arch_docs`.
   - `tests/unit/test_exec.c`: TDD unit tests for:
     1. `m3_page32_4k_and_pse_4m` (2-level 4 KiB and PSE 4 MiB mapping + `A`/`D` bit updates).
     2. `m3_page32_pae_2m_and_4k` (PAE 3-level walk for 2 MiB and 4 KiB pages + `NX` check with `EFER.NXE=1`).
     3. `m3_page64_4level_1g_2m_4k` (4-level walk for 1 GiB, 2 MiB, and 4 KiB pages).
     4. `m3_page_fault_cr2_and_err_code` (not-present, user write to RO, supervisor write with `CR0.WP=1`, `I/D` fetch fault -> verifies `CR2`, error code, and IDT vector 14 delivery).
     5. `m3_page_ad_rollback_and_invlpg` (multi-byte write crossing a valid page into a non-present page rolls back `A`/`D` bits on the first page while keeping `CR2` set; `INVLPG` and `CR3` write succeed).
     6. `m3_paging_disabled_regression` (`CR0.PG == 0` paths unchanged).
2. **Approach**: Isolate all page-table walking in `src/exec_page.c` gated strictly behind `exec_i_page_active(c)` (`(c->cr[0] & (1ULL << 31)) != 0`). Keep `A`/`D` writes transactional via `step_writes` so no partial page-table mutation leaks on instruction fault. Zero global mutable state, zero dynamic allocation (`INV-05`, `INV-08`).
3. **Compatibility and impact**: Zero behavior change when `CR0.PG == 0` (all existing flat, real-mode, and M2a/M2b tests remain identical). Public `include/tatum_embed.h` stays untouched.
4. **Alternatives rejected**:
   - Adding a large software TLB hash table in M3 (rejected: unnecessary complexity before benchmarking; `ADR-0324` §5 trigger 3 defers software TLB until post-M5 profiling requires it).
   - Putting page walking inside `src/exec_pm.c` (rejected: `exec_pm.c` is already 866 lines; splitting paging into `src/exec_page.c` keeps modules focused and maintainable).
   - Deferring 4-level 64-bit paging to M4 (rejected: `ADR-0324` §2.2 places 32-bit, PAE, and 64-bit 4-level paging together in M3).
5. **Verification**:
   - TDD red first in `tests/unit/test_exec.c` before implementation.
   - Windows Debug & Release builds (0 warnings).
   - `test_exec.exe` and `test_tatum_embed.exe` pass (Debug & Release).
   - `tests/compare_bochs/bochs_diff.py` passes (11/11).
   - Full Debug CTest (`354` tests) and `python tools/verify.py --gates-only` green.

## DoD

- [x] Owner sets `TC-557` to `Confirmed` before implementation edits.
- [x] TDD red recorded before implementation.
- [x] `src/exec_page.c` added and wired into `src/CMakeLists.txt`, `src/exec_core.c`, `src/exec_pm.c`, and `src/exec.c`.
- [x] 32-bit 2-level (+ PSE), PAE, and 64-bit 4-level (4K/2M/1G) paging, `U/S`/`R/W`/`WP`/`NX`, `CR2`, `#PF` error code, transactional `A`/`D` rollback, and `INVLPG`/`CR3` flush verified.
- [x] Zero regressions on existing flat/real/protected-mode tests and `bochs_diff.py`.
- [x] `docs/high-level-design.md` (`v0.99`) updated; handoff written and `.ai` indexes regenerated.

## Deviations

None yet.
