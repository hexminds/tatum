---
card_id: TC-510
title: "Fix BUG-085: exec.c ROL/ROR missing modulo operand-width reduction"
level: L0
status: Done
owner: funnyddq
created: 2026-12-31
updated: 2026-12-31
related_fr: [FR-020]
related_inv: [INV-01, INV-08]
related_adr: [ADR-0287]
related_bugs: [BUG-085]
whitelist:
  - src/exec.c
  - tests/unit/test_exec.c
  - .ai/bug-log.md
  - .ai/task-cards/TC-510-exec-rol-ror-mod.md
  - .ai/sessions/SESSION-20261231-09.md
  - .ai/STATUS.md
  - .ai/task-cards/INDEX.md
  - .ai/sessions/INDEX.md
---

# TC-510 — Fix BUG-085: `exec.c` `ROL`/`ROR` missing modulo operand-width reduction

## Goal

Reduce `ROL`/`ROR` (`rm.reg <= 1`) rotate counts modulo `w * 8` (matching `RCL`/`RCR`'s existing
`w * 8 + 1` reduction and Intel SDM Vol. 2B `ROL`/`ROR`/`RCL`/`RCR`), so 8-bit and 16-bit
rotates with `count >= w * 8` leave flags unchanged when `count % (w * 8) == 0` and update `OF`
when `count % (w * 8) == 1`.

## Design Plan

1. **Changes by file**:
   - `src/exec.c`: in `if (rm.reg <= 3)` (`case 0xC0/C1/D0/D1/D2/D3`), replace
     `if (rm.reg >= 2) { count %= (w * 8 + 1); }` with
     `count %= (rm.reg >= 2) ? (w * 8 + 1) : (w * 8);`.
   - `tests/unit/test_exec.c`: add `exec_rol_ror_mod()` covering `rol al, 8`, `ror al, 8`,
     `rol al, 9` (`tempCOUNT == 1` updates `OF`), and `ror ax, 16`.
   - `.ai/bug-log.md`: log `BUG-085` and mark `Fixed` once verified.
   - `.ai/sessions/SESSION-20261231-09.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
     `.ai/sessions/INDEX.md`: session handoff and regenerated indexes.
2. **Approach**:
   - Single-line change aligning `ROL`/`ROR` with Intel SDM Vol. 2B:
     `tempCOUNT := (COUNT & countMASK) MOD size`.
   - For `w == 4` (`count & 0x1F`) and `w == 8` (`count & 0x3F`), modulo `w * 8` is a no-op;
     only `w == 1` and `w == 2` change.
3. **Compatibility and impact**:
   - No public API, CLI, diagnostic, or generated table changes.
   - Existing `test_exec` `ROL`/`ROR` cases all use counts `< w * 8` or `32` (already `0` after
     `& 0x1F`).
4. **Rejected alternatives**:
   - *Keep running full unreduced count in `rotate_flags()`*: corrupts `CF` on `rol al, 8` /
     `ror ax, 16` and misses `OF` on `rol al, 9` relative to Intel SDM Vol. 2B.
5. **Verification**:
   - TDD red-then-green on `test_exec` (`exec_rol_ror_mod`).
   - Full Debug/Release CTest (`python tools/build.py -c both --test`) and gates
     (`python tools/verify.py --gates-only`).

## Actual Changes

- `src/exec.c`: in `case 0xC0/C1/D0/D1/D2/D3`, replaced the `RCL`/`RCR`-only modulo with
  `count %= (rm.reg >= 2) ? (w * 8 + 1) : (w * 8);`, matching Intel SDM Vol. 2B `RCL/RCR/ROL/ROR`.
- `tests/unit/test_exec.c`: added `exec_rol_ror_mod()` covering `rol al, 8`, `ror al, 8`,
  `rol al, 9` (`OF` updated for `tempCOUNT == 1`), and `ror ax, 16`.
- `.ai/bug-log.md`: logged `BUG-085` and marked `Fixed`.
- `.ai/sessions/SESSION-20261231-09.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
  `.ai/sessions/INDEX.md`: session handoff and regenerated indexes.

Verification:
- TDD red: `test_exec` failed 1/6373 checks in `exec_rol_ror_mod()` (`rol al, 9`: `1 != 2049`,
  missing `OF`).
- `python tools/format.py src/exec.c tests/unit/test_exec.c`: 0 reformats.
- `python tools/build.py -c both --test`: Debug 345/345 (15.0s, 2 Windows skips), Release 345/345
  (13.9s, 2 Windows skips).

## Deviations

*(None.)*
