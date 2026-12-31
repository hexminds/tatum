---
card_id: TC-512
title: "Fix BUG-088: exec_reg_set() zeroes bits 16..63 on high-byte writes"
level: L0
status: Done
owner: funnyddq
created: 2026-12-31
updated: 2026-12-31
related_fr: [FR-020]
related_inv: [INV-01, INV-08]
related_adr: [ADR-0113]
related_bugs: [BUG-088]
whitelist:
  - src/exec.c
  - tests/unit/test_exec.c
  - .ai/bug-log.md
  - .ai/task-cards/TC-512-exec-reg-set-preserve-upper.md
  - .ai/sessions/SESSION-20261231-11.md
  - .ai/STATUS.md
  - .ai/task-cards/INDEX.md
  - .ai/sessions/INDEX.md
---

# TC-512 — Fix BUG-088: `exec_reg_set()` zeroes bits 16..63 on high-byte writes

## Goal

Align `exec_reg_set()`'s `high_byte` path (`AH`/`CH`/`DH`/`BH`) with real x86/x86-64 CPU
semantics (Intel SDM Vol. 1 §3.4.1.1) and `reg8_set()` (`BUG-081` / `TC-506`), preserving
bits 63:16 instead of clearing them.

## Design Plan

1. **Changes by file**:
   - `src/exec.c`: in `exec_reg_set()`, change the `high_byte` branch from
     `(cpu->gpr[index] & 0x00FFu) | ((uint16_t)(value & 0xFFu) << 8)` to
     `(cpu->gpr[index] & ~0xFF00ULL) | ((value & 0xFFULL) << 8)`.
   - `tests/unit/test_exec.c`: add an assertion in `register_accessors()` that writing `AH`
     with `exec_reg_set(&g_cpu, 0, 1, 0xAB)` preserves bits 63:16 of `gpr[0]`.
   - `.ai/bug-log.md`: log `BUG-088` and mark `Fixed` once verified.
   - `.ai/sessions/SESSION-20261231-11.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
     `.ai/sessions/INDEX.md`: session handoff and regenerated indexes.
2. **Approach**:
   - Single-line mask fix matching `reg8_set()` (`src/exec.c`).
3. **Compatibility and impact**:
   - In 16-bit mode, upper bits of `gpr[0..7]` are already zero, so behavior is unchanged.
   - In 32/64-bit debugger sessions (`tatum-dbg`), `exec_reg_set()` now preserves bits 63:16 on
     `AH`/`CH`/`DH`/`BH` writes, matching real hardware.
   - The non-`high_byte` branch (`value & 0xFFFFu`) is left unchanged as out of scope.
4. **Rejected alternatives**:
   - *Keep `& 0x00FFu`*: diverges from Intel SDM Vol. 1 §3.4.1.1 and `reg8_set()` (`BUG-081`).
5. **Verification**:
   - TDD red-then-green on `test_exec` (`register_accessors`).
   - Full Debug/Release CTest (`python tools/build.py -c both --test`) and gates
     (`python tools/verify.py --gates-only`).

## Actual Changes

- `src/exec.c`: changed `exec_reg_set()`'s `high_byte` mask from `& 0x00FFu` to `& ~0xFF00ULL`,
  preserving bits 63:16 per Intel SDM Vol. 1 §3.4.1.1 and matching `reg8_set()` (`BUG-081`).
- `tests/unit/test_exec.c`: added a high-byte upper-bit preservation check in
  `register_accessors()`.
- `.ai/bug-log.md`: logged `BUG-088` and marked `Fixed`.
- `.ai/sessions/SESSION-20261231-11.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
  `.ai/sessions/INDEX.md`: session handoff and regenerated indexes.

Verification:
- TDD red: `python tools/verify.py --only "^test_exec$"` failed 1/6391 checks in
  `register_accessors()`.
- `python tools/format.py src/exec.c tests/unit/test_exec.c`: 0 reformats.
- Debug CTest: 344/345 under `-j 16` (`unit_python` hit transient Windows `IO004` race on
  `test_pass_macro_imacro`), standalone `unit_python` passed 1/1 (3.68s).
- Release CTest: 345/345 (30.6s, 2 Windows skips).

## Deviations

*(None.)*
