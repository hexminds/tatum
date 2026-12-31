---
card_id: TC-504
title: "Fix BUG-080: exec.c missing MOV moffs opcodes A0-A3"
level: L0
status: Done
owner: funnyddq
created: 2026-12-31
updated: 2026-12-31
related_fr: [FR-020]
related_inv: [INV-01, INV-08]
related_adr: []
related_bugs: [BUG-080]
whitelist:
  - src/exec.c
  - tests/unit/test_exec.c
  - .ai/bug-log.md
  - .ai/task-cards/TC-504-exec-moffs-a0-a3.md
  - .ai/sessions/SESSION-20261231-03.md
  - .ai/STATUS.md
  - .ai/task-cards/INDEX.md
  - .ai/sessions/INDEX.md
  - .ai/inbox/2026-12-31-exec1-moffs-a0-8086.md
---

# TC-504 — Fix BUG-080: `exec.c` missing `MOV` `moffs` opcodes `A0`–`A3`

## Goal

Implement the missing primary opcode handlers for `0xA0`, `0xA1`, `0xA2`, and `0xA3`
(`MOV AL/rAX, moffs` and `MOV moffs, AL/rAX`) in `src/exec.c`, resolving the
`EXEC_ERR_UNSUPPORTED` (code 1) trap reported by `tatum-playground` in
`.ai/inbox/2026-12-31-exec1-moffs-a0-8086.md`.

## Design Plan

1. **Changes by file**:
   - `src/exec.c`: add `case 0xA0: case 0xA1: case 0xA2: case 0xA3:` in `exec_step()`'s main
     opcode switch.
   - `tests/unit/test_exec.c`: add `exec_moffs_a0_a3()` covering 16-bit segmented (default `DS`
     and `ES` override, plus the exact inbox repro `C6 06 81 10 42; A0 81 10; F4`), 16-bit flat,
     32-bit flat (`moffs32` + `0x66` operand-size override), 64-bit flat (`moffs64` with `AL`,
     `EAX`, and `REX.W` `RAX`), and error/prefix paths (truncated, out-of-range, `LOCK`, `REP`).
   - `.ai/bug-log.md`: log `BUG-080` and mark `Fixed` once verified.
   - `.ai/inbox/2026-12-31-exec1-moffs-a0-8086.md`: delete after verification (no sibling
     `../tatum-playground/.ai/inbox` directory exists on this host).
   - `.ai/sessions/SESSION-20261231-03.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
     `.ai/sessions/INDEX.md`: session handoff and regenerated indexes.
2. **Approach**:
   - Address width `aw = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8)` (prefix `0x67` is already
     rejected in 32/64-bit modes and absent in 16-bit mode).
   - Data width `w = (op == 0xA0 || op == 0xA2) ? 1 : md.width`.
   - Fetch offset with `NEED(aw); uint64_t addr = fetch_le(c, &ip, aw, md.bits);`.
   - In 16-bit segmented mode (`c->segmented && md.bits == 16`), use
     `seg_idx = md.seg_override >= 0 ? md.seg_override : 1` (`DS`) with `mem_get_seg` /
     `mem_put_seg`; otherwise use `mem_get` / `mem_put`.
   - Load/store accumulator register `0` via `reg_set(cpu, 0, w, ...)` / `reg_get(cpu, 0, w)` so
     `A0` preserves `AH` and `A1`/`A3` follow `md.width`.
   - `LOCK` and `REP` prefixes are already rejected before the switch (`lock_opcode_allowed()`
     and the `if (md.rep != 0)` guard), and `step_err` rollback handles `EXEC_ERR_MEM_RANGE`.
3. **Compatibility and impact**:
   - No public API, CLI, diagnostic, or generated table changes.
   - Fixes execution of `A0`–`A3` across 16-bit, 32-bit, and 64-bit modes; previously all four
     returned `EXEC_ERR_UNSUPPORTED` (code 1).
4. **Rejected alternatives**:
   - *Implement only `0xA0` in 16-bit mode*: leaves `A1`/`A2`/`A3` and 32/64-bit `moffs` broken
     with the same root cause; handling all four uniformly takes the same ~18 lines.
5. **Verification**:
   - TDD red-then-green on `test_exec` (`exec_moffs_a0_a3`).
   - Full Debug/Release CTest (`python tools/build.py -c both --test`) and gates
     (`python tools/verify.py --gates-only`).

## Actual Changes

- `src/exec.c`: added `case 0xA0: case 0xA1: case 0xA2: case 0xA3:` in `exec_step()`'s main
  opcode switch (`aw` 2/4/8 by `md.bits`, `w` 1 for `A0`/`A2` or `md.width` for `A1`/`A3`,
  `mem_get_seg`/`mem_put_seg` with `DS` default and `seg_override` in 16-bit segmented mode,
  `mem_get`/`mem_put` otherwise, accumulator `0` via `reg_get`/`reg_set`).
- `tests/unit/test_exec.c`: added `exec_moffs_a0_a3()` (16-bit segmented inbox repro + `DS`/`ES`
  override, 16-bit flat, 32-bit flat with `0x66`, 64-bit flat with `AL`/`EAX`/`REX.W RAX`, and
  truncated / out-of-range / `LOCK` / `REP` error paths).
- `.ai/bug-log.md`: logged `BUG-080` and marked `Fixed`.
- `.ai/inbox/2026-12-31-exec1-moffs-a0-8086.md`: removed after processing (no sibling
  `../tatum-playground/.ai/inbox` directory on this host).
- `.ai/sessions/SESSION-20261231-03.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
  `.ai/sessions/INDEX.md`: session handoff and regenerated indexes.

Verification:
- TDD red: `test_exec.exe` failed 50/6314 checks in `exec_moffs_a0_a3()`.
- `python tools/format.py src/exec.c tests/unit/test_exec.c`: 0 reformats.
- `test_exec.exe`: 6314/6314 checks passed.
- `python tools/build.py -c both --test`: Debug 345/345 (18.6s, 2 Windows skips), Release 345/345
  (16.6s, 2 Windows skips).

## Deviations

- Note (out of scope, pre-existing in `src/exec.c`): `reg_set(c, r, 4, v)` does not zero-extend
  32-bit writes to 64 bits in 64-bit mode; `A1` (`mov eax, moffs64`) matches `reg_set()`
  consistently with the rest of `src/exec.c` and the unit test asserts that existing behavior.
