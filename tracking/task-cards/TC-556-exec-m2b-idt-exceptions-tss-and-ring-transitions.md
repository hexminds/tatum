---
card_id: TC-556
title: "System-mode M2b: 32-bit IDT gates, unified exception delivery, TSS stack switching, and far transfers"
status: Done
level: L1
adr: [ADR-0324]
created: 2027-01-02
owner: funnyddq
whitelist:
  - src/exec.h
  - src/exec_internal.h
  - src/exec_core.c
  - src/exec_pm.c
  - src/exec.c
  - tests/unit/test_exec.c
  - tests/compare_bochs/bochs_diff.py
  - tracking/task-cards/TC-556-exec-m2b-idt-exceptions-tss-and-ring-transitions.md
---

# TC-556 — System-Mode M2b: 32-bit IDT Gates, Unified Exception Delivery, TSS Stack Switching, and Far Transfers

- **Goal**: Complete the second slice of `ADR-0324` M2 — add 32-bit protected-mode exception/interrupt delivery via IDT gates (`#DE`–`#AC`, error codes, `#DF` double fault, triple-fault halt), 32-bit `IRETD` (including ring-lowering `SS:ESP` pop), TSS `ESP0/SS0`–`ESP2/SS2` stack switching on inter-privilege interrupts/exceptions, and protected-mode far `CALL`/`JMP`/`RETF` (`9A`, `EA`, `CA`, `CB`) with `CPL`/`RPL`/`DPL` checks, plus optional Bochs 32-bit protected-mode differential cases.
- **Related**: `ADR-0324` (M2), `TC-555` (M2a), `ADR-0112`, `ADR-0286`, `ADR-0287`, INV-01, INV-05, INV-07, INV-08.

## Design Plan

1. **Changes per file**:
   - `src/exec.h`: add `bool triple_fault;` (or reuse `halted` + a `EXEC_ERR_TRIPLE_FAULT` result code — decide cleanly: add `EXEC_ERR_TRIPLE_FAULT = 15` and `uint8_t fault_depth;` / `uint32_t last_error_code;` on `ExecCpu` so double-fault and triple-fault state is explicit without altering public `include/tatum_embed.h`).
   - `src/exec_internal.h`: declare `exec_i_pm_deliver_vec`, `exec_i_pm_raise_exc`, `exec_i_pm_iret`, `exec_i_pm_far_jmp`, `exec_i_pm_far_call`, and `exec_i_pm_far_ret` implemented in `src/exec_pm.c`.
   - `src/exec_pm.c`:
     - Clean-room 32-bit protected-mode IDT gate lookup (`IDTR.base + vector * 8`, limit check against `IDTR.limit`, gate types `0x05`/`0x06`/`0x07`/`0x0E`/`0x0F`, `P=1` present check, `DPL` check for software `INT n` / `INT3` / `INTO`, interrupt gate clears `IF`, trap gate leaves `IF` intact).
     - Unified fault/trap/abort delivery for vectors `0..17` (`#DE`, `#DB`, `#BP`, `#OF`, `#BR`, `#UD`, `#NM`, `#DF`, `#TS`, `#NP`, `#SS`, `#GP`, `#PF`, `#AC`) with SDM-defined error-code push (`#DF`, `#TS`, `#NP`, `#SS`, `#GP`, `#PF`, `#AC`).
     - Inter-privilege TSS stack switch: read `SS{dpl}` and `ESP{dpl}` from the active 32-bit TSS (`TR.base + 4 + dpl * 8`), validate/load `SS` and `CS`, push `old_SS`, `old_ESP`, `old_EFLAGS`, `old_CS`, `old_EIP`, and optional `error_code` onto the new stack.
     - Double fault (`#DF`, vector 8, error code 0) when delivering a contributory exception faults during delivery; triple fault sets `c->halted = true` and returns `EXEC_ERR_TRIPLE_FAULT` when delivering `#DF` itself fails.
     - `exec_i_pm_iret` (32-bit `IRETD`, `CF` with `CR0.PE == 1`): pop `EIP`, `CS`, `EFLAGS`; if `target_rpl > cpl`, also pop `ESP` and `SS` and update `CPL`; mask privileged `EFLAGS` bits (`IOPL`, `IF`, `VM`, `VIF`, `VIP`) according to `CPL`/`IOPL`.
     - `exec_i_pm_far_jmp`, `exec_i_pm_far_call`, `exec_i_pm_far_ret`: validate GDT/LDT code descriptor, `CPL`/`RPL`/`DPL` and conforming rules; support same-privilege transfers in full and inter-privilege `RETF` (ring return) with `SS:ESP` restoration.
   - `src/exec_core.c`: route `exec_i_int_deliver` and `exec_i_raise_fault` through `exec_i_pm_deliver_vec` / `exec_i_pm_raise_exc` when `exec_i_pm_active(c)`. Preserve existing real-mode IVT and flat-mode behavior verbatim when `CR0.PE == 0`.
   - `src/exec.c`: when `exec_i_pm_active(c)` is true, route `0xCF` (`IRET`/`IRETD`), `0x9A` (`CALLF`), `0xEA` (`JMPF`), `0xCA` (`RETF imm16`), and `0xCB` (`RETF`) to the `exec_i_pm_*` helpers; also route `exec_i_pm_load_seg` / `exec_i_pm_translate` faults into `exec_i_pm_raise_exc` so `#GP`/`#SS`/`#NP`/`#TS` deliver through IDT when a valid gate is present.
   - `tests/unit/test_exec.c`: TDD unit tests covering:
     1. `m2b_idt_int_and_iretd_same_ring` (32-bit interrupt/trap gate `INT n` + `IRETD`, `IF` clearing vs preservation).
     2. `m2b_idt_exc_error_code_and_gp` (`#GP` with selector error code, `#DE` without error code, `#UD` fault IP points to faulting instruction).
     3. `m2b_tss_ring3_to_ring0_and_iretd` (ring 3 -> ring 0 `INT`/fault via TSS `SS0:ESP0`, pushes `SS/ESP/EFLAGS/CS/EIP`, `IRETD` returns to ring 3 and restores `SS:ESP` + `CPL=3`).
     4. `m2b_double_and_triple_fault` (missing/bad gate during `#GP` escalates to `#DF` with error code 0; failing `#DF` delivery triggers triple fault halt).
     5. `m2b_far_jmp_call_ret_privilege` (same-ring `CALLF`/`JMPF`/`RETF`, conforming/non-conforming DPL check, invalid selector raises `#GP`).
     6. `m2b_real_mode_regression` (confirm `CR0.PE == 0` flat/segmented paths are unchanged).
   - `tests/compare_bochs/bochs_diff.py`: add optional 32-bit protected-mode differential cases (skipped with exit code `77` when Bochs is absent).
2. **Approach**: Keep all protected-mode gate, TSS, exception, and far-transfer logic isolated in `src/exec_pm.c`, gated strictly behind `exec_i_pm_active(c)`. Every state mutation (frame pushes, TSS reads, accessed-bit writes, `CS`/`SS`/`ESP`/`EFLAGS` updates) uses `exec_i_mem_put` / `step_writes` so atomic rollback still holds on unrecoverable failures. Public `include/tatum_embed.h` stays untouched.
3. **Compatibility and impact**: Zero behavior change when `CR0.PE == 0` (all existing 16/32/64-bit flat and 16-bit segmented real-mode tests stay green). When `CR0.PE == 1`, `EXEC_ERR_GP`/`SS`/`NP`/`TS` now deliver through IDT if a valid gate exists instead of immediately aborting the step; if delivery triggers a triple fault, `halted = true` and `EXEC_ERR_TRIPLE_FAULT` is returned.
4. **Alternatives rejected**:
   - Delivering protected-mode faults via recursive `exec_i_pm_raise_exc` calls of unbounded depth (rejected: could overflow the C stack; use a bounded `depth` counter: primary -> `#DF` -> triple fault).
   - Deferring `SS0:ESP0` TSS stack switching to M4 (rejected: ring-3 -> ring-0 `INT` and `IRETD` are core to 32-bit protected-mode validation in M2 per `ADR-0324` §2.2).
   - Modifying `include/tatum_embed.h` in the same card (rejected: keep ABI expansion in its own L2 `struct_size` card).
5. **Verification**:
   - Write failing TDD tests in `tests/unit/test_exec.c` first and record red output.
   - Windows Debug & Release builds (0 warnings).
   - `test_exec.exe` and `test_tatum_embed.exe` pass (Debug & Release).
   - `tests/compare_bochs/bochs_diff.py` runs (SKIP 77 if Bochs unavailable).
   - Full `python tools/verify.py -c debug --force` green.

## DoD

- [x] Owner sets `TC-556` to `Confirmed` before implementation edits.
- [x] TDD red recorded before implementation.
- [x] 32-bit IDT gate lookup, `#DE`–`#AC` delivery with error codes, `#DF`, and triple fault implemented in `src/exec_pm.c`.
- [x] `IRETD`, TSS `SS0:ESP0` stack switching, and far `CALL`/`JMP`/`RETF` wired for `CR0.PE == 1`.
- [x] Zero regressions on existing flat/real-mode tests (`test_exec`, `test_tatum_embed`).
- [x] Optional Bochs 32-bit PM differential cases added (`tests/compare_bochs/bochs_diff.py`).
- [x] Debug & Release build with 0 warnings; `verify.py -c debug --force` green (Release `bin/tatum.exe` hit external lock `LNK1104`, PID 51396 untouched).
- [x] Handoff written and `.ai` indexes regenerated.

## Deviations

- Fixed pre-existing 16-bit GPR masking bug in `exec_reg_get`/`exec_reg_set` (`src/exec_core.c`) discovered by the new 32-bit Bochs differential cases (`pm32_alu_add_sub`, `pm32_flags_cf_of`, `pm32_logic_shift`).
- Release `bin/tatum.exe` link returned `LNK1104` due to an unrelated running `tatum.exe` process (PID 51396); Release `test_exec.exe` and `test_tatum_embed.exe` linked and passed cleanly.
- Kept M2a non-IDT fallback (`EXEC_ERR_GP`/`EXEC_ERR_NP`) when `IDTR` is still at its uninitialized default (`base=0`, `limit=0x03FF`) so `m2a_pm_rollback` remains valid.
