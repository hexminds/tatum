---
title: "Zero-extend 32-bit GPR writes in 64-bit mode in exec.c (L2)"
adr_id: ADR-0300
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-31
source_of_truth: false
---

# ADR-0300 Zero-extend 32-bit GPR writes in 64-bit mode in `exec.c` (L2)

- **Status**: Accepted (2026-12-31; owner approved in chat: "对齐真实CPU")
- **Date**: 2026-12-31
- **Scope**: Change `reg_set()` in `src/exec.c` so that when `c->bits == 64 && w == 4`, the
  entire 64-bit GPR slot is replaced with `v & 0xFFFFFFFFULL` (zero-extending the upper 32 bits),
  matching real x86-64 hardware. Update affected unit tests in `tests/unit/test_exec.c`.
- **Related**: Intel SDM Vol. 1 §3.4.1.1 ("General-Purpose Registers in 64-Bit Mode"),
  `ADR-0289` D2 rule 4 / §5, `ADR-0290`–`ADR-0297` §5 review triggers, `TC-505`, INV-01, INV-08.

## 1. Context and problem

Previously, `reg_set()` in `src/exec.c` masked all sub-64-bit widths the same way:

```c
uint64_t m = width_mask(w);
c->gpr[r & 15] = (c->gpr[r & 15] & ~m) | (v & m);
```

This preserved the upper 32 bits of a 64-bit GPR on 32-bit writes (`w == 4`) in 64-bit mode.
That simplified convention was documented in `ADR-0289` and carried through `ADR-0297`, each
noting that aligning with x86-64 hardware zero-extension requires an engine-wide ADR.

On real x86-64 CPUs (Intel SDM Vol. 1 §3.4.1.1), 8-bit and 16-bit writes preserve upper bits,
while **every 32-bit GPR write in 64-bit mode zero-extends into the full 64-bit register**.
Leaving upper 32 bits dirty breaks common 64-bit idioms such as `xor eax, eax` or
`mov eax, [addr]`.

## 2. Decision

1. In `reg_set()` (`src/exec.c`), handle `c->bits == 64 && w == 4` by writing
   `c->gpr[r & 15] = v & 0xFFFFFFFFULL;`.
2. Keep `w == 1` (`reg8_set()`) and `w == 2` unchanged (they preserve upper bits, matching SDM).
3. Keep `w == 8`, 16-bit mode, 32-bit mode, and legacy `exec_reg_set()` (`tatum-dbg`) unchanged.
4. `CPUID` already writes `uint32_t` values directly to `cpu->gpr[...]` (zero-extending to 64
   bits); all other 32-bit GPR writes in `src/exec.c` route through `reg_set()` (directly or via
   `op_set()`).

## 3. Rejected alternatives

1. **Per-instruction zero-extension (only in `0xA1` or new instructions)**: rejected — splits
   `exec.c` into contradictory 32-bit-write semantics across instructions.
2. **Keep preserving upper 32 bits**: rejected by owner ("对齐真实CPU") because it diverges from
   real x86-64 hardware.

## 4. Consequences

### Positive

- `exec.c` now matches Intel SDM Vol. 1 §3.4.1.1 across all 32-bit GPR writes in 64-bit mode
  (`MOV`, `ALU`, `XCHG`, `RDTSC`/`RDTSCP`, `XGETBV`, `RDRAND`/`RDSEED`, `BMI1`/`BMI2`, etc.).
- Single 4-line change in `reg_set()`; zero ABI, CLI, or table changes.

### Negative / Risks

- Supersedes the upper-32-bit-preservation convention noted in `ADR-0289`–`ADR-0297` for
  64-bit mode. Existing unit tests in `tests/unit/test_exec.c` that asserted preserved upper
  32 bits must be updated to expect `0` in the upper 32 bits.

## 5. Verification

- Audit and update any `tests/unit/test_exec.c` assertions checking upper 32 bits after a
  32-bit write in 64-bit mode (including `exec_moffs_a0_a3()`).
- Run `python tools/format.py`, `python tools/build.py -c both --test`, and
  `python tools/verify.py --gates-only`.
