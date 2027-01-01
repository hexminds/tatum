---
card_id: TC-509
title: "Fix BUG-084: exec.c XADD writeback order loses sum when src and dst alias"
level: L0
status: Done
owner: funnyddq
created: 2026-12-31
updated: 2026-12-31
related_fr: [FR-020]
related_inv: [INV-01, INV-08]
related_adr: []
related_bugs: [BUG-084]
whitelist:
  - src/exec.c
  - tests/unit/test_exec.c
  - .ai/bug-log.md
  - .ai/task-cards/TC-509-exec-xadd-alias-order.md
  - .ai/sessions/SESSION-20261231-08.md
  - .ai/STATUS.md
  - .ai/task-cards/INDEX.md
  - .ai/sessions/INDEX.md
---

# TC-509 — Fix BUG-084: `exec.c` `XADD` writeback order loses sum when `src` and `dst` alias

## Goal

Fix `XADD` (`0F C0`/`C1`) in `src/exec.c` so `SRC := old_DEST` is written **before**
`DEST := TEMP`, matching Intel SDM Vol. 2C `XADD` and ensuring self-aliasing forms such as
`xadd eax, eax` leave `2 * old` in the register instead of `old`.

## Design Plan

1. **Changes by file**:
   - `src/exec.c`: in `if (cc == 0xC0 || cc == 0xC1)`, swap `rm_put(cpu, &rm, w, md.rex, sum);`
     and `op_set(cpu, rm.reg, w, md.rex, dst);` so `op_set` runs first.
   - `tests/unit/test_exec.c`: add `exec_xadd_self_alias()` covering `xadd al, al`, `xadd ax, ax`,
     `xadd eax, eax` (32-bit and 64-bit), and `xadd rax, rax`.
   - `.ai/bug-log.md`: log `BUG-084` and mark `Fixed` once verified.
   - `.ai/sessions/SESSION-20261231-08.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
     `.ai/sessions/INDEX.md`: session handoff and regenerated indexes.
2. **Approach**:
   - Two-line reorder matching Intel SDM Vol. 2C `XADD` pseudocode:
     `TEMP := SRC + DEST; SRC := DEST; DEST := TEMP;`.
   - Memory-destination `XADD` cannot alias a GPR, so its observable behavior is identical.
3. **Compatibility and impact**:
   - No public API, CLI, diagnostic, or generated table changes.
   - Fixes `XADD r, r` when both operands refer to the same register.
4. **Rejected alternatives**:
   - *Special-case `if (rm.mod == 3 && rm.rm == rm.reg)`*: unnecessary when swapping two lines
     matches the SDM pseudocode directly.
5. **Verification**:
   - TDD red-then-green on `test_exec` (`exec_xadd_self_alias`).
   - Full Debug/Release CTest (`python tools/build.py -c both --test`) and gates
     (`python tools/verify.py --gates-only`).

## Actual Changes

- `src/exec.c`: in `if (cc == 0xC0 || cc == 0xC1)` (`XADD`), reordered `op_set(cpu, rm.reg, w, md.rex, dst);`
  before `rm_put(cpu, &rm, w, md.rex, sum);`, matching Intel SDM Vol. 2C `XADD`.
- `tests/unit/test_exec.c`: added `exec_xadd_self_alias()` covering `xadd al, al`, `xadd ax, ax`,
  `xadd eax, eax` (32-bit and 64-bit), and `xadd rax, rax`.
- `.ai/bug-log.md`: logged `BUG-084` and marked `Fixed`.
- `.ai/sessions/SESSION-20261231-08.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
  `.ai/sessions/INDEX.md`: session handoff and regenerated indexes.

Verification:
- TDD red: `test_exec` failed 5/6361 checks in `exec_xadd_self_alias()`.
- `python tools/format.py src/exec.c tests/unit/test_exec.c`: 0 reformats.
- `python tools/build.py -c both --test`: Debug 345/345 (23.0s, 2 Windows skips), Release 345/345
  (21.3s, 2 Windows skips).

## Deviations

*(None.)*
