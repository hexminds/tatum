---
card_id: TC-561
title: "Fix 16-bit IN/OUT (0xE4-0xE7, 0xEC-0xEF) 0x66 operand-size override width (BUG-097)"
status: Done
level: L0
adr: [ADR-0285, ADR-0324]
created: 2027-01-03
owner: funnyddq
whitelist:
  - src/exec.c
  - tests/unit/test_exec.c
  - tests/unit/test_emu_m5b.c
  - tracking/bug-log.md
  - tracking/task-cards/TC-561-fix-exec-in-out-op66-width.md
---

# TC-561 — Fix 16-bit `IN`/`OUT` `0x66` Operand-Size Override Width (`BUG-097`)

- **Goal**: Fix `BUG-097` so `IN`/`OUT` (`0xE4–0xE7` and `0xEC–0xEF`) properly honor the `0x66` operand-size override prefix in 16-bit mode (`width = 4` for `EAX`), matching Intel SDM Vol. 2A.
- **Related**: `BUG-097`, `ADR-0285` D2, `ADR-0324`, `TC-560`, `INV-01`.

## Design Plan

1. **Changes per file**:
   - `src/exec.c`: at lines 1298 (`0xE4–0xE7`) and 1327 (`0xEC–0xEF`), change
     `int w = width8 ? 1 : (md.bits == 16 || md.op66 ? 2 : 4);`
     to
     `int w = width8 ? 1 : (((md.bits == 16) != (md.op66 != 0)) ? 2 : 4);`
     so `0x66` toggles between 16-bit (`AX`) and 32-bit (`EAX`) in both 16-bit and 32/64-bit modes.
   - `tests/unit/test_exec.c`: add regression checks verifying `66 E5`/`66 E7` (`imm8`) and `66 ED`/`66 EF` (`DX`) pass `width = 4` in 16-bit mode, and keep existing 32/64-bit `0x66` (`width = 2`) checks passing.
   - `tests/unit/test_emu_m5b.c`: optionally verify 16-bit `0x66` PCI `0xCF8`/`0xCFC` access alongside the existing 32-bit `test_m5b_bus_integration` case.
   - `tracking/bug-log.md`: flip `BUG-097` from `Open` to `Fixed` with test evidence upon completion.
2. **Approach**:
   - Minimal 2-line fix directly at both `IN`/`OUT` switch arms in `src/exec.c` (no new helpers or ABI changes).
   - Preserves byte-for-byte behavior for 8-bit `IN`/`OUT`, unprefixed 16-bit/32-bit/64-bit `IN`/`OUT`, and 32/64-bit `0x66`-prefixed `IN`/`OUT`.
3. **Compatibility and impact**:
   - Only changes the previously broken case: 16-bit mode with `0x66` prefix on `0xE5`/`0xE7`/`0xED`/`0xEF` (`width` changes from `2` to `4`).
   - Zero impact on assembler encoding, CLI contracts, `tatum_emu`, or any existing golden test.
4. **Alternatives rejected**:
   - Fixing only `0xEC–0xEF` (`DX`) and leaving `0xE4–0xE7` (`imm8`) untouched (rejected: identical bug on the same switch block 29 lines earlier).
   - Re-encoding `IN`/`OUT` width through a new decoder table field (rejected: unnecessary scope creep for an L0 two-line fix).
5. **Verification**:
   - TDD red first in `tests/unit/test_exec.c` (16-bit `66 E5`/`66 E7`/`66 ED`/`66 EF` fail asserting `width == 4`).
   - Rebuild Debug & Release with 0 warnings (`/W4`).
   - Pass `test_exec.exe` and `test_emu_m5b.exe` (Debug & Release).
   - `python tools/format.py` clean and `python tools/verify.py --gates-only` green.

## DoD

- [x] Owner sets `TC-561` to `Confirmed` before editing `src/exec.c`.
- [x] TDD red recorded in `test_exec.c`.
- [x] Both `0xE4–0xE7` and `0xEC–0xEF` fixed in `src/exec.c`.
- [x] `test_exec` and `test_emu_m5b` pass (Debug & Release, 0 warnings).
- [x] `BUG-097` marked `Fixed` in `tracking/bug-log.md`; handoff written and `.ai` indexes regenerated.

## Deviations

- TDD red revealed the 16-bit prefix loop (`src/exec.c:177-218`) did not parse `0x66` at all, `md.stack_w` forced `2` whenever `md.op66` was set (`src/exec.c:219`), and `INS`/`OUTS` (`src/exec.c:1134`) had the same `md.bits == 16 || md.op66` width bug. All three were fixed cleanly alongside `0xE4–0xE7` and `0xEC–0xEF`.
- Per owner decision (Option B), `phase7_profile_gating` in `tests/unit/test_exec.c` updated `c_bswap66` (`66 0F C8` on `8086`) from `EXEC_ERR_UNSUPPORTED` to `EXEC_ERR_UD` because it now correctly decodes as 32-bit `BSWAP EAX` before hitting the i486 profile gate.
