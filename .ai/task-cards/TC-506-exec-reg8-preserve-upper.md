---
card_id: TC-506
title: "Fix BUG-081: exec.c reg8_set() zeroes bits 16..63 on AH/CH/DH/BH writes"
level: L0
status: Done
owner: funnyddq
created: 2026-12-31
updated: 2026-12-31
related_fr: [FR-020]
related_inv: [INV-01, INV-08]
related_adr: [ADR-0300]
related_bugs: [BUG-081]
whitelist:
  - src/exec.c
  - tests/unit/test_exec.c
  - .ai/bug-log.md
  - .ai/task-cards/TC-506-exec-reg8-preserve-upper.md
  - .ai/sessions/SESSION-20261231-05.md
  - .ai/STATUS.md
  - .ai/task-cards/INDEX.md
  - .ai/sessions/INDEX.md
---

# TC-506 — Fix BUG-081: `exec.c` `reg8_set()` zeroes bits 16..63 on `AH`/`CH`/`DH`/`BH` writes

## Goal

Fix `reg8_set()` in `src/exec.c` so writes to `AH`/`CH`/`DH`/`BH` preserve bits 0..7 **and**
bits 16..63 (matching Intel SDM Vol. 1 §3.4.1.1 and `LAHF` in `src/exec.c:2544`), instead of
masking with `0x00FFULL` and silently wiping bits 16..63.

## Design Plan

1. **Changes by file**:
   - `src/exec.c`: change `& 0x00FFULL` to `& ~0xFF00ULL` in `reg8_set()`.
   - `tests/unit/test_exec.c`: add `exec_reg8_preserve_upper()` covering `AH`/`CH`/`DH`/`BH`
     writes (`mov`, `add`, `xchg`, `setnz`) in both 32-bit and 64-bit modes with non-zero bits
     16..63, and verifying `AL` (bits 0..7) and bits 16..63 remain untouched.
   - `.ai/bug-log.md`: log `BUG-081` and mark `Fixed` once verified.
   - `.ai/sessions/SESSION-20261231-05.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
     `.ai/sessions/INDEX.md`: session handoff and regenerated indexes.
2. **Approach**:
   - One-line mask fix in `reg8_set()`:
     `c->gpr[r - 4] = (c->gpr[r - 4] & ~0xFF00ULL) | ((v & 0xFFULL) << 8);`
   - Matches `LAHF` (`src/exec.c:2544`), which already uses `~0xFF00ULL`.
   - Leave legacy 16-bit `exec_reg_set()` (`tatum-dbg`, `src/exec.c:4360`) untouched since it
     operates on 16-bit registers only.
3. **Compatibility and impact**:
   - No public API, CLI, diagnostic, or generated table changes.
   - Fixes every 8-bit high-byte write routed through `reg8_set()`/`op_set()` in 32-bit and
     64-bit modes (`MOV`, `ALU`, `SETcc`, `XCHG`, shifts/rotates, `INC`/`DEC`/`NOT`/`NEG`).
   - Existing 16-bit tests have bits 16..63 == 0 and are unaffected.
4. **Rejected alternatives**:
   - *Change only `mov ah, imm8` (`0xB4`)*: leaves every other high-byte instruction (`ADD`,
     `SETcc`, `XCHG`, shifts) wiping bits 16..63 with the exact same root cause.
   - *Zero-extend high-byte writes in 64-bit mode*: violates Intel SDM Vol. 1 §3.4.1.1 (only
     32-bit GPR writes zero-extend; 8-bit and 16-bit writes preserve upper bits).
5. **Verification**:
   - TDD red-then-green on `test_exec` (`exec_reg8_preserve_upper`).
   - Full Debug/Release CTest (`python tools/build.py -c both --test`) and gates
     (`python tools/verify.py --gates-only`).

## Actual Changes

- `src/exec.c`: changed `reg8_set()` high-byte write mask from `& 0x00FFULL` to `& ~0xFF00ULL` so
  writes to `AH`/`CH`/`DH`/`BH` preserve bits 0..7 and bits 16..63 per Intel SDM Vol. 1 §3.4.1.1.
- `tests/unit/test_exec.c`: added `exec_reg8_preserve_upper()` covering `mov`, `add`, `setnz`, and
  `xchg` on `AH`/`CH`/`DH`/`BH` in both 32-bit and 64-bit modes with non-zero bits 16..63.
- `.ai/bug-log.md`: logged `BUG-081` and marked `Fixed`.
- `.ai/sessions/SESSION-20261231-05.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
  `.ai/sessions/INDEX.md`: session handoff and regenerated indexes.

Verification:
- TDD red: `test_exec` failed 10/6332 checks in `exec_reg8_preserve_upper()`.
- `python tools/format.py src/exec.c tests/unit/test_exec.c`: 0 reformats.
- `python tools/build.py -c both --test`: Debug 345/345 (19.1s, 2 Windows skips), Release 345/345
  (18.9s, 2 Windows skips).

## Deviations

*(None.)*
