---
card_id: TC-508
title: "Fix BUG-083: exec.c CMOVcc does not zero-extend 32-bit dest when false in 64-bit mode"
level: L0
status: Done
owner: funnyddq
created: 2026-12-31
updated: 2026-12-31
related_fr: [FR-020]
related_inv: [INV-01, INV-08]
related_adr: [ADR-0300]
related_bugs: [BUG-083]
whitelist:
  - src/exec.c
  - tests/unit/test_exec.c
  - .ai/bug-log.md
  - .ai/task-cards/TC-508-exec-cmovcc-false-zero-extend.md
  - .ai/sessions/SESSION-20261231-07.md
  - .ai/STATUS.md
  - .ai/task-cards/INDEX.md
  - .ai/sessions/INDEX.md
---

# TC-508 — Fix BUG-083: `exec.c` `CMOVcc` does not zero-extend 32-bit dest when false in 64-bit mode

## Goal

Finish aligning `CMOVcc` (`0F 40..4F`) with `ADR-0300` and Intel SDM Vol. 2A `CMOVcc`: in
64-bit mode with 32-bit operand size (`md.bits == 64 && md.width == 4`), clear bits 63:32 of
the destination GPR even when the condition evaluates to false.

## Design Plan

1. **Changes by file**:
   - `src/exec.c`: add `else if (md.bits == 64 && md.width == 4) { reg_set(cpu, rm.reg, 4, reg_get(cpu, rm.reg, 4)); }`
     in the `CMOVcc` handler (`cc >= 0x40 && cc <= 0x4F`).
   - `tests/unit/test_exec.c`: add `exec_cmovcc_false_zero_extend()` covering 64-bit mode false
     `cmovnz eax, dword [rbx]` (upper 32 bits zeroed, lower 32 preserved), false `cmovz r8d, r9d`
     (REX.R/B), false `cmovz rax, rbx` (64-bit unchanged), and false `66 0F 44 C3` (`cmovz ax, bx`
     upper bits unchanged).
   - `.ai/bug-log.md`: log `BUG-083` and mark `Fixed` once verified.
   - `.ai/sessions/SESSION-20261231-07.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
     `.ai/sessions/INDEX.md`: session handoff and regenerated indexes.
2. **Approach**:
   - Route through `reg_set(cpu, rm.reg, 4, reg_get(cpu, rm.reg, 4))` so it reuses the single
     `ADR-0300` zero-extension rule.
   - Only applies when `md.bits == 64 && md.width == 4`. 16-bit (`0x66`), 64-bit (`REX.W`),
     and 16/32-bit modes are unchanged.
3. **Compatibility and impact**:
   - No public API, CLI, diagnostic, or generated table changes.
   - Completes `ADR-0300` for `CMOVcc` false-condition execution.
4. **Rejected alternatives**:
   - *Leave `CMOVcc` false branch as a no-op*: contradicts Intel SDM Vol. 2A `CMOVcc` ("Operation")
     and `ADR-0300` ("对齐真实CPU").
5. **Verification**:
   - TDD red-then-green on `test_exec` (`exec_cmovcc_false_zero_extend`).
   - Full Debug/Release CTest (`python tools/build.py -c both --test`) and gates
     (`python tools/verify.py --gates-only`).

## Actual Changes

- `src/exec.c`: added `else if (md.bits == 64 && md.width == 4) { reg_set(cpu, rm.reg, 4, reg_get(cpu, rm.reg, 4)); }`
  to the `CMOVcc` handler (`0F 40..4F`) so bits 63:32 are cleared even when the condition is false,
  matching Intel SDM Vol. 2A `CMOVcc` and `ADR-0300`.
- `tests/unit/test_exec.c`: added `exec_cmovcc_false_zero_extend()` covering 64-bit mode false
  `cmovnz eax, dword [rbx]`, `cmovz r8d, r9d`, `cmovz rax, rbx`, and `66 0F 44 C3` (`cmovz ax, bx`).
- `.ai/bug-log.md`: logged `BUG-083` and marked `Fixed`.
- `.ai/sessions/SESSION-20261231-07.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
  `.ai/sessions/INDEX.md`: session handoff and regenerated indexes.

Verification:
- TDD red: `test_exec` failed 2/6351 checks in `exec_cmovcc_false_zero_extend()`.
- `python tools/format.py src/exec.c tests/unit/test_exec.c`: 0 reformats.
- `python tools/build.py -c both --test`: Debug 345/345 (17.0s, 2 Windows skips), Release 345/345
  (17.8s, 2 Windows skips).

## Deviations

*(None.)*
