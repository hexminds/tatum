---
title: `db`/`dw` float rounding switches to round-half-even
adr_id: ADR-0088
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0088 `db`/`dw` float rounding switches to round-half-even

- **Status**: Accepted (2026-11-24; fulfills ADR-0087 §8's review trigger; the user explicitly requested NASM / IEEE 754 round-half-even)
- **Date**: 2026-11-24 (TC-124)
- **Impact**: `src/lang_asm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `tests/unit/test_lang_asm.c` and docs.
- **Related**: ADR-0087 (db/dw floats; D3 ties-down is superseded by this ADR), ADR-0074 (byte criterion), ADR-0054 (evidence levels)

## 1. Background

ADR-0087 D3 set `db`/`dw` float rounding to ties down (toward zero) and registered the midpoint differences from NASM as 2 `diff:`. The close-out §8 full-enumeration evidence (10240 binary midpoints) shows a wider difference surface (2932 points); the root cause is that NASM's `ieee_round()` uses round-half-even. The user asked to adopt round-half-even directly for compatibility with NASM and IEEE 754; this ADR supersedes ADR-0087 D3.

## 2. Measured facts

### 2.1 NASM rounding rules (source + byte-level)

- `asm/floats.c`'s `ieee_round()` under `rc == FLOAT_RC_NEAR` (default): if the discarded bits are not all zero then `ROUND_ABS_UP`; otherwise `test_bit(mant, bits-1)` checks the lowest kept bit—odd carries, even rounds down, i.e. standard round-half-even (ties-to-even).
- Two-stage flow: `ieee_flconvert()` converts the decimal into 112+ limbs of high-precision binary; `float_const()` shifts the exponent bits away and then does one `ieee_round()` over **the whole format width** (8/16 bits). For literals directly representable as a double, the effect equals one tie-even at 4/11 significant bits.
- Byte-level re-check: `dw 1.00341796875` → `0x3c04` (tie-even carries to an even mantissa), `dw 0.500732421875` → `0x3802`; under ties down they were `0x3c03`/`0x3801`.

### 2.2 Special handling at the overflow boundary (key)

- `dw 65520.0` is exactly the midpoint between the maximum finite value `65504` (`0x7bff`, mant all 1s) and Inf (`0x7c00`). Pure tie-even would carry the mantissa and raise the exponent to maxfield writing Inf, but NASM measured gives `0x7bff` (clamped to maxfinite).
- Upper-bound scan (with a decimal point, the float path): `65519.5`/`65520.0` → `0x7bff`, `65520.5`/`65521.0`/`65536.0` → `0x7c00`. That is, Inf is written only when the value is **strictly greater than** the midpoint; exactly at the midpoint it clamps to maxfinite.
- Reason: `float_const()`'s `FL_NORMAL` branch, after a rounding carry, checks `exponent >= (expmax << 1)-1` before switching to `FL_INFINITY`; a midpoint value after shifting is not yet out of range. In the implementation this corresponds to: when a tie-even carry makes `ef` reach maxfield, if `absd` is strictly less than the Inf threshold `2^(bias+1)`, write maxfinite (`maxfield << mbits` with the mantissa set to all 1s).

### 2.3 Impact surface (simulated evidence, 112 matrix db/dw samples + full enumeration)

- All matrix db/dw float cases: ties down gives 22 same / 2 diff; tie-even (including the upper-bound clamp) gives **24 same / 0 diff**, with no regression (65520 is saved by the clamp).
- ADR-0087 §8's full enumeration of 10240 binary midpoints: ties down differs at 2932; after tie-even the residual differences concentrate on the very few double-precision boundary points affected by NASM's two-stage rounding (not affecting the matrix or realistic decimal spellings). Realistic decimal spellings remain 190/190 identical.

## 3. Decision

- **D1 Rule**: both the normal and subnormal rounding in `nasm_small_float_bits()` change to ties-to-even: `rem > 0.5` carries; at `rem == 0.5` it carries only when the lowest kept bit is odd (even rounds down).
- **D2 Upper-bound clamp**: when a tie-even carry makes `lo == 1<<prec` and `e++` leaves `ef` at `maxfield` while `absd < ldexp(1.0, bias+1)`, write the maxfinite bit pattern `(sign | (maxfield << mbits) | ((1<<mbits)-1))` instead of Inf.
- **D3 Matrix**: change `dw-float-tie1` / `dw-float-tie2`'s `EXPECT` from `diff:` to `same`; add `dw-float-boundary` (with 65520.0 / 65520.5 / 65521.0) to pin the upper-bound clamp. The syntax matrix's diff count goes to zero.
- **D4 No expansion**: still effective only under `--syntax=nasm`, with the default dialect's `AS011` unchanged; `dd`/`dq`/`float`/`double` paths have zero changes; no arbitrary-precision converter port (ADR-0087 option B is still rejected—the benefit is already covered by D1/D2 for the matrix and all realistic spellings).
- **D5 Diagnostic codes**: no new code; `AS254` unchanged (484→485 was already done by ADR-0087).

## 4. Alternatives

- **A Keep ties down + register diff** (ADR-0087 D3/D4): rejected by the user, who requested round-half-even directly.
- **B Port NASM's arbitrary-precision converter** (ADR-0087 option B): about 300 lines of big-integer arithmetic, only for the very few double-precision boundary points; the matrix and realistic spellings are already cleared by D1/D2; rejected.
- **C Change only the normal path and keep subnormal ties down**: would make subnormal midpoints inconsistent; rejected—D1 explicitly changes both.

## 5. Negative consequences

- Rounding results change for literals that land exactly on a midpoint (that is the point); existing goldens that depend on the old bytes `0x3c03`/`0x3801` must be synced—the matrix and unit tests already cover and update them.
- ADR-0087 D3 is superseded; its §8's "requires its own ADR" is fulfilled by this ADR, and the two cards must cross-reference in the docs to avoid confusing readers.

## 6. Review triggers

- A new unregistered `diff:` appears in the matrix or corpus → gather evidence immediately.
- A real source file hits a residual tie-even difference point and produces wrong data → reopen option B.
- A later NASM changes `ieee_round()` or the upper-bound clamp → reopen D1/D2.

## 7. Risks and verification

- Write the matrix regression cases first (tie1/tie2 changed to same, new upper-bound case) and record the red stage; then implement; the green stage requires the syntax matrix diff count to be zero and `EXPECT` mismatches 0.
- Regression: Debug/Release CTest, `unit_tests.py`, the three NASM criterion scripts and the seven documentation gates all green; `dd`/`dq` and float/double goldens have zero regression.
