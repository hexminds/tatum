---
card_id: TC-507
title: "Fix BUG-082: exec.c POP SP/ESP/RSP (0x5C) overwrites popped value with sp + step"
level: L0
status: Done
owner: funnyddq
created: 2026-12-31
updated: 2026-12-31
related_fr: [FR-020]
related_inv: [INV-01, INV-08]
related_adr: []
related_bugs: [BUG-082]
whitelist:
  - src/exec.c
  - tests/unit/test_exec.c
  - .ai/bug-log.md
  - .ai/task-cards/TC-507-exec-pop-sp.md
  - .ai/sessions/SESSION-20261231-06.md
  - .ai/STATUS.md
  - .ai/task-cards/INDEX.md
  - .ai/sessions/INDEX.md
---

# TC-507 — Fix BUG-082: `exec.c` `POP SP`/`ESP`/`RSP` (`0x5C`) overwrites popped value with `sp + step`

## Goal

Fix `POP r16/r32/r64` (`0x58`–`0x5F`) in `src/exec.c` so `SP`/`ESP`/`RSP` is incremented
**before** writing the popped value into the destination register, matching Intel SDM Vol. 2B
`POP` and preventing `POP SP`/`ESP`/`RSP` (`0x5C`) from discarding the popped value.

## Design Plan

1. **Changes by file**:
   - `src/exec.c`: in `case 0x58..0x5F`, load `val = stack_get(...)`, call
     `reg_set(cpu, EXEC_SP, sp_w, sp + step)` first, then call
     `reg_set(cpu, dst, dst_w, val)`.
   - `tests/unit/test_exec.c`: add `exec_pop_sp()` covering 16-bit `pop sp`, 32-bit `pop esp`,
     64-bit `pop rsp`, 64-bit `66 5C` (`pop sp`), and 64-bit `41 5C` (`pop r12`).
   - `.ai/bug-log.md`: log `BUG-082` and mark `Fixed` once verified.
   - `.ai/sessions/SESSION-20261231-06.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
     `.ai/sessions/INDEX.md`: session handoff and regenerated indexes.
2. **Approach**:
   - Two-line reorder matching the Intel SDM `POP` pseudocode (load from old `SP`, advance `SP`,
     write `dst`).
   - When `dst != EXEC_SP` (including `pop r12` with `REX.B`), behavior is unchanged.
   - When `dst == EXEC_SP`, `SP`/`ESP`/`RSP` receives the popped value instead of `sp + step`.
   - When `dst == EXEC_SP` with `0x66` operand-size override (`pop sp` in 32/64-bit mode),
     `SP` advances by 2 before bits 15:0 are replaced with the popped value.
   - Fault rollback in `exec_step()` restores the full `ExecCpu` if `stack_get()` fails.
3. **Compatibility and impact**:
   - No public API, CLI, diagnostic, or generated table changes.
   - Fixes `0x5C` (`pop sp`/`esp`/`rsp`) across 16/32/64-bit modes.
4. **Rejected alternatives**:
   - *Guard `reg_set(EXEC_SP)` with `if (dst != EXEC_SP)`*: for `66 5C` (`pop sp` in 64-bit mode),
     skipping the increment would differ from SDM when `RSP + 2` carries out of bit 15. Reordering
     the two lines is both shorter and exact.
5. **Verification**:
   - TDD red-then-green on `test_exec` (`exec_pop_sp`).
   - Full Debug/Release CTest (`python tools/build.py -c both --test`) and gates
     (`python tools/verify.py --gates-only`).

## Actual Changes

- `src/exec.c`: in `case 0x58..0x5F` (`POP r16/r32/r64`), reordered `reg_set(cpu, EXEC_SP, sp_w, sp + step)`
  before `reg_set(cpu, dst, dst_w, val)` so `POP SP`/`ESP`/`RSP` (`0x5C`) retains the popped value
  per Intel SDM Vol. 2B `POP`.
- `tests/unit/test_exec.c`: added `exec_pop_sp()` covering 16-bit `pop sp`, 32-bit `pop esp`,
  64-bit `pop rsp`, 64-bit `pop r12` (`41 5C`), and 64-bit `66 5C` (`pop sp`).
- `.ai/bug-log.md`: logged `BUG-082` and marked `Fixed`.
- `.ai/sessions/SESSION-20261231-06.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
  `.ai/sessions/INDEX.md`: session handoff and regenerated indexes.

Verification:
- TDD red: `test_exec` failed 6/6343 checks in `exec_pop_sp()`.
- `python tools/format.py src/exec.c tests/unit/test_exec.c`: 0 reformats.
- `python tools/build.py -c both --test` (Debug) & `-c release --test`: 344/345 passed on first
  parallel `-j 16` pass (`test_exec` passed in both; `unit_python` hit a transient Windows
  `IO004` temp-file race in `tests/golden/` on `test_pass_comment_keep_line` /
  `test_pass_comment_nesting_default`), then `unit_python` passed standalone in both Debug (3.35s)
  and Release (3.70s).

## Deviations

*(None.)*
