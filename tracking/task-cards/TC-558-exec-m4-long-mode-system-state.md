---
card_id: TC-558
title: "System-mode M4: 64-bit long-mode system state, MSRs, IDT/IST, SWAPGS, SYSCALL/SYSRET, SYSENTER/SYSEXIT, IRETQ, PUSHFQ/POPFQ"
status: Done
level: L1
adr: [ADR-0324]
created: 2027-01-02
owner: funnyddq
whitelist:
  - src/CMakeLists.txt
  - src/exec.h
  - src/exec_internal.h
  - src/exec_lm.c
  - src/exec_pm.c
  - src/exec_page.c
  - src/exec.c
  - tests/unit/test_exec.c
  - docs/high-level-design.md
  - docs/zh-Hans/high-level-design.md
  - tracking/task-cards/TC-558-exec-m4-long-mode-system-state.md
---

# TC-558 — System-Mode M4: 64-bit Long-Mode System State

- **Goal**: Implement `ADR-0324` M4 — add clean-room C11 64-bit long-mode system-state support in a dedicated `src/exec_lm.c` module covering `IA32_EFER` activation (`LME`/`LMA`/`SCE`/`NXE`), a core MSR table with `RDMSR`/`WRMSR` (`0F 32` / `0F 30`), 48-bit canonical address checks, 64-bit IDT interrupt/trap gates (16-byte descriptors) with `TSS64` `RSP0..2` and `IST1..7` stack switching, `SWAPGS` (`0F 01 F8`), `SYSCALL`/`SYSRET` (`0F 05` / `0F 07`), `SYSENTER`/`SYSEXIT` (`0F 34` / `0F 35`), `IRETQ` (`48 CF`), and full-width `PUSHFQ`/`POPFQ` (`9C` / `9D`).
- **Related**: `ADR-0324` (M4), `TC-555` (M2a), `TC-556` (M2b), `TC-557` (M3), INV-01, INV-05, INV-07, INV-08.

## Design Plan

1. **Changes per file**:
   - `src/exec.h`: append M4 MSR backing fields to `ExecCpu` (no public `TatumEmbedCpuState` ABI change): `kernel_gs_base`, `msr_star`, `msr_lstar`, `msr_cstar`, `msr_sfmask`, `msr_sysenter_cs`, `msr_sysenter_esp`, `msr_sysenter_eip`, `msr_pat`, `msr_apic_base` (and define `EXEC_EFER_*` / `EXEC_MSR_*` constants cleanly in `exec_internal.h` or `exec_lm.c`).
   - `src/exec_internal.h`: declare `exec_lm.c` helpers (`exec_i_lm_active`, `exec_i_lm_update_lma`, `exec_i_is_canonical`, `exec_i_lm_rdmsr`, `exec_i_lm_wrmsr`, `exec_i_lm_swapgs`, `exec_i_lm_syscall`, `exec_i_lm_sysret`, `exec_i_lm_sysenter`, `exec_i_lm_sysexit`, `exec_i_lm_deliver_vec`, `exec_i_lm_iretq`, `exec_i_lm_pushfq`, `exec_i_lm_popfq`).
   - `src/exec_lm.c` (new): clean-room C11 64-bit long-mode system-state module per Intel SDM Vol. 3A Ch. 2, 4, 5, 6 and Vol. 2B:
     - **EFER & LMA lifecycle**: `EFER.LMA` (bit 10) automatically tracks `CR0.PG && CR4.PAE && EFER.LME`; attempting to write `EFER.LME` while `CR0.PG == 1` raises `#GP(0)`; writing unsupported/reserved bits in `EFER` raises `#GP(0)`.
     - **Core MSR table (`RDMSR` / `WRMSR`)**: `CPL != 0` raises `#GP(0)`. Supported MSRs:
       - `0xC0000080` (`IA32_EFER`)
       - `0xC0000081` (`IA32_STAR`)
       - `0xC0000082` (`IA32_LSTAR`)
       - `0xC0000083` (`IA32_CSTAR`)
       - `0xC0000084` (`IA32_SFMASK`)
       - `0xC0000100` (`IA32_FS_BASE` -> `c->fs_base`)
       - `0xC0000101` (`IA32_GS_BASE` -> `c->gs_base`)
       - `0xC0000102` (`IA32_KERNEL_GS_BASE` -> `c->kernel_gs_base`)
       - `0x00000174` (`IA32_SYSENTER_CS`)
       - `0x00000175` (`IA32_SYSENTER_ESP`)
       - `0x00000176` (`IA32_SYSENTER_EIP`)
       - `0x00000277` (`IA32_PAT`)
       - `0x0000001B` (`IA32_APIC_BASE`, deterministic default `0xFEE00900` or 0 on init; no host hardware access)
       - Non-canonical writes to address MSRs (`LSTAR`, `CSTAR`, `FS_BASE`, `GS_BASE`, `KERNEL_GS_BASE`, `SYSENTER_ESP`, `SYSENTER_EIP`) raise `#GP(0)`; unknown MSRs raise `#GP(0)` (when `exec_i_pm_active(c)` or `exec_i_lm_active(c)`).
     - **Canonical address check**: 48-bit sign-extension check (`((int64_t)(addr << 16) >> 16) == (int64_t)addr`) applied on 64-bit linear addresses (page walk entry, MSR address writes, `SYSRET`/`SYSCALL`/`IRETQ` targets, and `LGDT`/`LIDT` 10-byte base in 64-bit mode).
     - **64-bit IDT gates & TSS64 `IST`/`RSPn`**: 16-byte interrupt (type `0xE`) and trap (type `0xF`) gates; `IST` field (bits 0..2 of byte 4) selects `TSS64.IST1..IST7` (offset `0x24 + (ist - 1) * 8`) when non-zero, otherwise ring-lowering (`target_cpl < old_cpl`) selects `TSS64.RSP0..RSP2` (offset `0x04 + target_cpl * 8`); 16-byte stack alignment (`rsp &= ~0xFULL`); pushes `SS`, `RSP`, `RFLAGS`, `CS`, `RIP` (and optional 64-bit error code); clears `IF` on interrupt gate, clears `TF`/`NT`/`RF` on delivery; checks `DPL` on software interrupts; escalates to `#DF` (vector 8) / triple fault on nested delivery failures using the same `fault_depth` discipline as M2b.
     - **`SWAPGS` (`0F 01 F8`)**: requires 64-bit mode and `CPL == 0` (else `#GP(0)` or `#UD` outside 64-bit mode); swaps `c->gs_base` and `c->kernel_gs_base`.
     - **`SYSCALL` (`0F 05`) / `SYSRET` (`0F 07`)**: keep existing `on_trap(EXEC_TRAP_SYSCALL)` host-override fast path first so all existing flat-mode embedding tests keep identical behavior; when not intercepted by `on_trap` and `exec_i_lm_active(c)` with `EFER.SCE == 1`:
       - `SYSCALL`: `RCX = next RIP`, `R11 = RFLAGS`, `RFLAGS &= ~IA32_SFMASK`, `RIP = IA32_LSTAR`, `CS = (STAR[47:32] & ~3)`, `SS = CS + 8`, `CPL = 0`, updates `seg_cache[CS/SS]` for 64-bit mode.
       - `SYSRET` (with `REX.W` for 64-bit `SYSRETQ`): requires `CPL == 0` (else `#GP(0)`), checks canonical `RCX` (else `#GP(0)`), `RIP = RCX`, `RFLAGS = (R11 & 0x3C7FD7ULL) | 2ULL`, `CS = (STAR[63:48] + 16) | 3`, `SS = (STAR[63:48] + 8) | 3`, `CPL = 3`, updates `seg_cache[CS/SS]`.
     - **`SYSENTER` (`0F 34`) / `SYSEXIT` (`0F 35`)**: keep existing `on_trap(EXEC_TRAP_SYSCALL)` host-override fast path first; when not intercepted and `exec_i_pm_active(c)` (or `exec_i_lm_active(c)`):
       - `SYSENTER`: validates `SYSENTER_CS != 0` (else `#GP(0)`), clears `VM`/`IF`/`RF`, sets `CS = SYSENTER_CS & ~3`, `SS = CS + 8`, `ESP/RSP = SYSENTER_ESP`, `EIP/RIP = SYSENTER_EIP`, `CPL = 0`.
       - `SYSEXIT`: requires `CPL == 0` and `SYSENTER_CS != 0` (else `#GP(0)`), sets `CS`/`SS` for ring 3 (`+16/+24` in 32-bit, `+32/+40` with `REX.W` in 64-bit), checks canonical `RDX`/`RCX` in 64-bit mode, sets `RIP = RDX`, `RSP = RCX`, `CPL = 3`.
     - **`IRETQ` (`48 CF`)**: in 64-bit long mode (`exec_i_lm_active(c)` and `REX.W`), pops `RIP`, `CS`, `RFLAGS`, `RSP`, `SS` (always 5 qwords in 64-bit mode per SDM), validates canonical `RIP` and target `CS`/`SS` privilege rules, updates `CPL`, `seg_cache[CS/SS]`, and `RFLAGS` (masking privileged bits when returning to `CPL > 0` or called from `CPL > 0`).
     - **`PUSHFQ` / `POPFQ` (`9C` / `9D`)**: preserve existing 16-bit behavior unchanged; in 32-bit mode push/pop full 32-bit `EFLAGS` (masking `VM`/`VIP`/`VIF` per SDM, gating `IF` on `CPL <= IOPL` and `IOPL` on `CPL == 0` when `CR0.PE == 1`); in 64-bit mode push/pop full 64-bit `RFLAGS` (upper 32 bits cleared/reserved, `RF`/`VM` cleared on push per SDM, `IF`/`IOPL` gated by `CPL`/`IOPL` when `exec_i_pm_active(c)`).
   - `src/exec_pm.c`:
     - Call `exec_i_lm_update_lma(c)` whenever `CR0.PG` or `CR4.PAE` is modified (and disallow disabling `CR4.PAE` while `EFER.LMA == 1` -> `#GP(0)`).
     - Delegate `exec_i_pm_deliver_vec` and `exec_i_pm_iret` to `exec_i_lm_deliver_vec` / `exec_i_lm_iretq` when `exec_i_lm_active(c)` is true.
     - Support 10-byte `LGDT`/`LIDT` base load when `md->bits == 64` (and `SGDT`/`SIDT` 10-byte store).
     - Allow 16-byte system TSS descriptor load (`LTR`) in 64-bit long mode (type `0x9` available -> mark busy `0xB`).
   - `src/exec_page.c`:
     - Check `exec_i_is_canonical(linear_addr)` at entry of 4-level 64-bit paging walk; non-canonical address returns `#GP(0)` (not `#PF`).
   - `src/exec.c`:
     - Dispatch `0F 30` (`WRMSR`), `0F 32` (`RDMSR`), and `0F 01 F8` (`SWAPGS`).
     - Wire `exec_i_lm_syscall` / `exec_i_lm_sysret` on `0F 05` / `0F 07` (after `on_trap` check for `SYSCALL`).
     - Wire `exec_i_lm_sysenter` / `exec_i_lm_sysexit` on `0F 34` / `0F 35` (after `on_trap` check).
     - Route `0x9C` / `0x9D` through `exec_i_lm_pushfq` / `exec_i_lm_popfq` (preserving 16-bit behavior byte-for-byte).
     - Route `0x48 0xCF` (`IRETQ`) through `exec_i_lm_iretq` when `exec_i_lm_active(c)`.
   - `src/CMakeLists.txt`: register `src/exec_lm.c` in `tatum_asm`.
   - `docs/high-level-design.md` & `docs/zh-Hans/high-level-design.md`: document `src/exec_lm.c` (bump `version` `0.99` -> `1.00` or `0.100`, matching doc versioning convention).
   - `tests/unit/test_exec.c`: TDD unit tests for:
     1. `m4_efer_lma_and_msr_rw` (`EFER.LME` + `CR4.PAE` + `CR0.PG` sets `LMA`; `RDMSR`/`WRMSR` for `EFER`, `STAR`/`LSTAR`/`CSTAR`/`SFMASK`, `FS_BASE`/`GS_BASE`/`KERNEL_GS_BASE`, `SYSENTER_*`; `CPL=3` `#GP`; non-canonical MSR write `#GP`; unknown MSR `#GP`).
     2. `m4_canonical_address_check` (non-canonical linear address in 4-level paging raises `#GP` instead of `#PF`).
     3. `m4_idt64_ist_and_iretq` (16-byte 64-bit IDT interrupt/trap gate delivery with `IST1` stack switch and ring-3 -> ring-0 `TSS64.RSP0` switch, 16-byte stack alignment, `IRETQ` full 5-qword restore).
     4. `m4_swapgs_syscall_sysret` (`SWAPGS` swaps `gs_base`/`kernel_gs_base`, `#GP` at `CPL=3`; `SYSCALL` saves `RCX`/`R11`, applies `SFMASK`, loads `LSTAR`/`STAR`; `SYSRETQ` restores ring-3 `RIP`/`RFLAGS`/`CS`/`SS`, `#GP` on non-canonical `RCX`).
     5. `m4_sysenter_sysexit` (protected/long-mode `SYSENTER`/`SYSEXIT` with `SYSENTER_CS=0` `#GP` check and `on_trap` override preservation).
     6. `m4_pushfq_popfq_cpl_masking` (64-bit `PUSHFQ`/`POPFQ` full flag width, `RF`/`VM` cleared on push, `IF`/`IOPL` masked at `CPL=3` and writable at `CPL=0`).
2. **Approach**: Isolate all 64-bit long-mode system-state logic in `src/exec_lm.c` (mirroring how M3 isolated paging into `src/exec_page.c`). Gate new behavior behind `exec_i_lm_active(c)` (`(c->efer & EFER_LMA_BIT) != 0`), preserving every existing flat-mode, `on_trap`, real-mode, M2a/M2b, and M3 test untouched. Zero global mutable state, zero dynamic allocation (`INV-05`, `INV-08`).
3. **Compatibility and impact**: Zero behavior change when `EFER.LMA == 0` and for `on_trap`-intercepted `SYSCALL`/`SYSENTER`/`SYSEXIT`. `PUSHF`/`POPF` in 16-bit mode remain unchanged; flat-mode `POPFD`/`POPFQ` (`CPL == 0`) keep arithmetic/direction flags intact. Public `include/tatum_embed.h` stays untouched.
4. **Alternatives rejected**:
   - Appending all M4 logic into `src/exec_pm.c` (rejected: `exec_pm.c` is already 877 lines; splitting into `src/exec_lm.c` keeps modules focused and easy to audit against the Intel SDM).
   - Removing `on_trap(EXEC_TRAP_SYSCALL)` from `SYSCALL`/`SYSENTER`/`SYSEXIT` (rejected: breaks existing `test_tatum_embed` / `ADR-0285` D3 host-trap embedding contract).
   - Deferring `IST` and 16-byte `TSS64` descriptors past M4 (rejected: `ADR-0324` §2.2 explicitly lists 64-bit IDT gates and `IST` in M4 scope).
5. **Verification**:
   - TDD red first in `tests/unit/test_exec.c` before implementation.
   - Windows Debug & Release builds (0 warnings).
   - `test_exec.exe` and `test_tatum_embed.exe` pass (Debug & Release).
   - `tests/compare_bochs/bochs_diff.py` passes (11/11).
   - Full Debug CTest and `python tools/verify.py --gates-only` green.

## DoD

- [x] Owner sets `TC-558` to `Confirmed` before implementation edits.
- [x] TDD red recorded before implementation.
- [x] `src/exec_lm.c` added and wired into `src/CMakeLists.txt`, `src/exec_pm.c`, `src/exec_page.c`, and `src/exec.c`.
- [x] `EFER`/MSR table, canonical checks, 64-bit IDT gates + `IST`/`RSP0`, `SWAPGS`, `SYSCALL`/`SYSRET`, `SYSENTER`/`SYSEXIT`, `IRETQ`, and `PUSHFQ`/`POPFQ` verified.
- [x] Zero regressions on existing flat/real/protected/paging tests and `bochs_diff.py`.
- [x] `docs/high-level-design.md` updated; handoff written and `.ai` indexes regenerated.

## Deviations

None yet.
