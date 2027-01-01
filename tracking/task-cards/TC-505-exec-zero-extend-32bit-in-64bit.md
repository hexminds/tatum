---
card_id: TC-505
title: "Zero-extend 32-bit GPR writes in 64-bit mode in exec.c (ADR-0300)"
level: L2
status: Done
owner: funnyddq
created: 2026-12-31
updated: 2026-12-31
related_fr: [FR-020]
related_inv: [INV-01, INV-08]
related_adr: [ADR-0300]
related_bugs: []
whitelist:
  - src/exec.c
  - tests/unit/test_exec.c
  - docs/adr/0300-exec-zero-extend-32bit-in-64bit.md
  - .ai/task-cards/TC-505-exec-zero-extend-32bit-in-64bit.md
  - .ai/sessions/SESSION-20261231-04.md
  - .ai/STATUS.md
  - .ai/task-cards/INDEX.md
  - .ai/sessions/INDEX.md
---

# TC-505 — Zero-extend 32-bit GPR writes in 64-bit mode (`ADR-0300`)

## Goal

Align `exec.c`'s 32-bit GPR write semantics in 64-bit mode with real x86-64 hardware
(Intel SDM Vol. 1 §3.4.1.1): writing a 32-bit GPR (`w == 4`) in 64-bit mode clears the upper
32 bits of the 64-bit register.

## Design Plan

1. **Changes by file**:
   - `docs/adr/0300-exec-zero-extend-32bit-in-64bit.md`: record L2 decision superseding the
     `ADR-0289`–`ADR-0297` upper-32-bit-preservation convention.
   - `src/exec.c`: in `reg_set()`, when `c->bits == 64 && w == 4`, set
     `c->gpr[r & 15] = v & 0xFFFFFFFFULL;`.
   - `tests/unit/test_exec.c`: update any assertions that expected preserved upper 32 bits after
     a 32-bit write in 64-bit mode (including `exec_moffs_a0_a3()`), and confirm 8-bit/16-bit
     writes still preserve upper bits.
   - `.ai/sessions/SESSION-20261231-04.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
     `.ai/sessions/INDEX.md`: handoff record and regenerated indexes.
2. **Approach**: single central fix in `reg_set()`. All 32-bit GPR writes in `src/exec.c` go
   through `reg_set()` (directly or via `op_set()`), except `CPUID` which already assigns
   `uint32_t` directly to `cpu->gpr[...]`.
3. **Compatibility and impact**:
   - Intentional behavior change in 64-bit mode for 32-bit GPR writes (authorized by `ADR-0300`).
   - 8-bit, 16-bit, and 64-bit writes, plus 16-bit and 32-bit modes, are unchanged.
   - No public API, CLI, diagnostic, or generated table changes.
4. **Rejected alternatives**:
   - *Per-instruction zero-extension*: inconsistent across opcodes.
   - *Preserve existing convention*: explicitly rejected by owner ("对齐真实CPU").
5. **Verification**:
   - `python tools/format.py src/exec.c tests/unit/test_exec.c`
   - `python tools/build.py -c both --test` (full Debug and Release CTest)
   - `python tools/gen_ai_index.py && python tools/verify.py --gates-only`

## Actual Changes

- `docs/adr/0300-exec-zero-extend-32bit-in-64bit.md`: added L2 ADR (`Accepted`) superseding
  the `ADR-0289`–`ADR-0297` upper-32-bit-preservation convention for 64-bit mode.
- `docs/adr/README.md`: registered `ADR-0300`.
- `src/exec.c`: updated `reg_set()` to write `v & 0xFFFFFFFFULL` when `c->bits == 64 && w == 4`.
- `tests/unit/test_exec.c`: updated the 16 assertions across CMOVcc, BSWAP, CMPXCHG8B,
  RDRAND, RDTSC, RDTSCP, XGETBV, POPCNT, CRC32, and `exec_moffs_a0_a3` that previously asserted
  preserved upper 32 bits.
- `.ai/sessions/SESSION-20261231-04.md`, `.ai/STATUS.md`, `.ai/task-cards/INDEX.md`,
  `.ai/sessions/INDEX.md`: session handoff and regenerated indexes.

Verification:
- `python tools/format.py src/exec.c tests/unit/test_exec.c`: 0 reformats.
- Full Debug and Release CTest (`python tools/build.py -c both --test`) + `gen_ai_index.py` +
  `verify.py --gates-only`.

## Deviations

None.
