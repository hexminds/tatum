---
card_id: TC-554
title: "System-mode M1: split src/exec.c into internal modules and add optional Bochs diff harness"
status: Done
level: L1
adr: [ADR-0324]
created: 2027-01-02
owner: funnyddq
whitelist:
  - src/CMakeLists.txt
  - src/exec.c
  - src/exec_internal.h
  - src/exec_core.c
  - src/exec_decode.c
  - src/exec_alu.c
  - src/exec_sys.c
  - src/exec_string.c
  - tests/CMakeLists.txt
  - tests/test-cases.cmake
  - tests/compare_bochs/bochs_diff.py
  - docs/test-cases.md
  - docs/high-level-design.md
  - docs/zh-Hans/high-level-design.md
  - tracking/task-cards/TC-554-exec-m1-modular-split-and-bochs-diff.md
---

# TC-554 — System-Mode M1: Split `src/exec.c` and Add Optional Bochs Differential Harness

- **Goal**: Execute M1 of `ADR-0324` — refactor the 4,984-line `src/exec.c` into clean internal C11 translation units with zero behavior change, and add an optional black-box Bochs differential script (`SKIP 77` when Bochs is absent).
- **Related**: `ADR-0324`, `ADR-0112`, `ADR-0281`–`ADR-0323`, INV-01, INV-05, INV-07, INV-08.

## Design Plan

1. **Changes per file**:
   - `src/exec_internal.h`: private shared structs (`StepMode`, `ModRM`), inline bit/width helpers, and internal declarations shared only among `exec_*.c` (never exposed in public headers).
   - `src/exec_core.c`: `exec_init*`, `exec_load_image`, callbacks, `step_writes` transaction log/commit/rollback, memory translation/access helpers, register/flag accessors, `exec_inject_irq`, `exec_step` top-level wrapper, and `exec_result_message`.
   - `src/exec_decode.c`: prefix scanning, `decode_modrm`, `decode_vex3`, immediate/displacement fetch helpers.
   - `src/exec_alu.c`: integer ALU, flags, shifts/rotates, multiply/divide, BCD, bit-manipulation, `CMOVcc`/`SETcc`, and `BMI1`/`BMI2` execution helpers.
   - `src/exec_string.c`: `MOVS`/`STOS`/`LODS`/`CMPS`/`SCAS`/`INS`/`OUTS` and `REP` helpers.
   - `src/exec_sys.c`: `CPUID`, `INT`/`IRET`/`SYSCALL`/`SYSENTER`/`FXSAVE`/`RDTSC`/timing/fence/cache/segment/control-flow helpers.
   - `src/exec.c`: slim dispatcher (or removed/replaced cleanly by `exec_step_core` in `src/exec.c` while helpers live in `exec_*.c` — keeping `src/exec.c` as the entry translation unit minimizes diff churn).
   - `src/CMakeLists.txt`: register new `exec_*.c` sources in `tatum_core`.
   - `tests/compare_bochs/bochs_diff.py`: standalone Python 3 stdlib black-box differential runner comparing `tatum_embed` vs local Bochs on tiny 16-bit/32-bit/64-bit snippets; returns exit code `77` (SKIP) when Bochs is absent.
   - `tests/CMakeLists.txt`, `tests/test-cases.cmake`, `docs/test-cases.md`: register optional `bochs_diff` CTest entry.
2. **Approach**: Strictly behavior-preserving decomposition inside `tatum_core`. Keep `src/exec.h` and `include/` public API completely untouched. All cross-file symbols use `exec_i_*` internal prefix (or non-static internal names declared only in `exec_internal.h`) to avoid global namespace collisions and keep zero warnings under `/W4` and `-Wall -Wextra -Wpedantic`.
3. **Compatibility and impact**: Zero change to `ExecCpu` layout, `ExecResult`, `TatumEmbedCpuState`, CLI contract, object output bytes, or existing Golden files.
4. **Alternatives rejected**:
   - Splitting straight into M2 protected-mode changes without first refactoring `src/exec.c` (rejected: 4,984-line monolithic file increases merge/review and rollback-bug risk).
   - Using `#include "exec_alu.c"` unity-build style (rejected: hurts incremental builds, IDE navigation, and strict per-TU warning checking).
5. **Verification**:
   - Windows Debug & Release builds (0 warnings).
   - `test_exec.exe` (6990 checks) and `test_tatum_embed.exe` (1634 checks) pass unchanged.
   - `bochs_diff.py` passes (or skips cleanly with 77 if Bochs binary is not on `PATH`).
   - Full `python tools/verify.py -c debug --force` and `python tools/verify.py --gates-only`.

## DoD

- [x] Owner sets `TC-554` to `Confirmed` before implementation edits.
- [x] `src/exec.c` split into internal `exec_*.c` + `exec_internal.h` with zero behavior change.
- [x] `src/CMakeLists.txt` updated; Debug & Release build with 0 warnings.
- [x] `tests/compare_bochs/bochs_diff.py` added and registered in CTest (`docs/test-cases.md` regenerated).
- [x] `test_exec`, `test_tatum_embed`, and `verify.py` green.
- [x] Handoff written and `.ai` indexes regenerated.

## Deviations

- Added `docs/high-level-design.md` (`v0.96` -> `v0.97`) and its `zh-Hans` version-header mirror to record the new `src/exec_*.c` translation units as required by `check_arch_docs`.
- `bochs_diff.py` uses a 9-instruction zeroing prologue and breaks directly at the trailing `hlt` (`0x0000:<end_addr>`) for portability across Bochs debugger versions instead of debugger `set` commands.
