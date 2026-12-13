---
title: NASM `db`/`dw` 8/16-bit float literals
adr_id: ADR-0087
version: 0.6
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0087 NASM `db`/`dw` 8/16-bit float literals

- **Status**: Accepted (2026-11-24; after TC-122 closed, `db`/`dw` floats followed per ADR-0074 §4.2's priority—the last scheduled compat gap in P16)
- **Date**: 2026-11-24 (TC-123)
- **Impact**: `src/lang_asm.c`, `src/diag_codes.def`, `tests/compare_nasm/nasm_syntax_matrix.py`, `tests/unit/test_lang_asm.c` and docs.
- **Related**: ADR-0074 (NASM dialect and byte criterion), ADR-0068 (value-range narrowing), ADR-0054 (evidence levels)

## 1. Background

The `db`/`dw` float gap registered in ADR-0074 §4.2: `dd`/`dq` already write bit patterns per IEEE binary32/binary64, while `db 1.5` and `dw 1.5` still report `AS011` in Tatum. NASM 3.02 writes them as 8-bit and 16-bit IEEE formats respectively.

## 2. Measured facts

### 2.1 Evidence criteria

- Reference implementation: NASM version 3.02 (`nasm-3.02-50-gfbdc88565`); `nasm -f bin` read back byte by byte.
- Source: `fp_formats[]`, `float_const()`, `ieee_shr()` and `ieee_round()` in `asm/floats.c`.
- `fp_formats[FLOAT_8] = {1 byte, 3 mantissa, 4 exponent}`, `FLOAT_16 = {2 bytes, 10 mantissa, 5 exponent}`; both use an implicit 1 and no offset. That is, 8-bit is exp4/mant3 (bias 7), 16-bit is standard binary16 (bias 15).

### 2.2 Byte-level samples (`-f bin`, little-endian)

| Source | NASM 3.02 | Note |
| --- | --- | --- |
| `db 1.5` / `db -1.5` | `3c` / `bc` | exp=7, mant=4 |
| `db 0.5` / `db 1.0` / `db 2.0` | `30` / `38` / `40` | |
| `db 0.1` | `1d` | 3-bit mantissa rounding |
| `db 480.0` | `7f` | exponent field all 1s + mant 7 (NASM-specific, not OCP E4M3FN's NaN criterion) |
| `db 1e38` / `db -1e38` | `78` / `f8` | overflow to exponent all 1s, mant 0 |
| `db 1e-4` / `db 1e-8` | `00` / `00` | below the smallest subnormal, flushes to zero |
| `db 0.001` | `01` | subnormal |
| `dw 1.5` / `dw -1.5` | `003e` / `00be` | standard half |
| `dw 0.1` | `662e` | |
| `dw 65504.0` / `dw 65520.0` | `ff7b` / `ff7b` | near the upper bound, truncated to the maximum finite value |
| `dw 65521.0` / `dw 65536.0` | `007c` / `007c` | overflow to Inf |
| `dw 1e38` | `007c` | Inf |

### 2.3 The peculiarity of NASM's rounding

`float_const()` first converts the decimal into a high-precision binary mantissa, **shifts the exponent-field bits away**, then does one `ieee_round()` over "the whole format width" (8/16 bits). With sufficient precision this step is equivalent to "one rounding at 4/11 significant bits", but its rounding decision is influenced by the binary representation of the first conversion, differing from a plain round-half-even at a few midpoint values. The local model (single rounding, ties down) matches all 54 db values and differs on 3 of 58 dw values: `1.00341796875`, `0.500732421875` and others. The matrix registers 2 of them as `diff:` (`dw-float-tie1` / `dw-float-tie2`) as anti-drift criteria.

## 3. Decision

- **D1 Scope**: write `db`/`dw` **float literals** as 1/2-byte bit patterns only under `--syntax=nasm`; the Tatum default dialect still reports `AS011` (ADR-0074 D3). The `dd`/`dq` path is completely untouched.
- **D2 Format**: `db` → exp4/mant3, bias 7; `dw` → exp5/mant10, bias 15. Both use an implicit 1; the mantissa is rounded from the double-precision `strtod()` result at 4/11 significant bits.
- **D3 Rounding and boundaries**: ties down (toward zero); when a normal-number rounding carries, the exponent increments, and exceeding the field maximum writes the Inf bit pattern (`db`'s `0x78`/`0xf8`, `dw`'s `0x7c00`/`0xfc00`); an exponent ≤ 0 takes the subnormal path, and a zero result after rounding writes 0.
- **D4 Known `diff:`**: the dw midpoint values in ADR-0087 §2.3, where Tatum's bit pattern differs from NASM by 1 LSB. The matrix registers 2 of them (`dw-float-tie1` / `dw-float-tie2`), **which must be explicitly registered as `diff:`**, never silently passing. §8 records the wider midpoint difference surface and why this card does not fix it.
- **D5 Diagnostics**: parse failures use the new code `AS254` (`db`/`dw` float literal cannot be parsed); `AS138`/`AS139` still serve only `dd`/`dq`. The new code is regenerated into the table by script.
- **D6 No new options needed**: `--number-overflow`'s A/B family criteria (ADR-0068) do not involve floats; overflow saturates to Inf as NASM does, without error.

## 4. Alternatives

- **A Support in both dialects**: changes the Tatum default dialect's existing `AS011` behavior and overturns ADR-0074 D3; rejected.
- **B Precisely port NASM's arbitrary-precision float converter**: `ieee_flconvert` has 6 limbs and decimal big-integer arithmetic, about 300 lines; the benefit covers only literals that happen to land on binary midpoints (see §8); rejected—registering `diff:` per D4 is more honest.
- **C Support only exactly representable values and error otherwise**: would turn common spellings like `db 0.1` from "silently 1 bit off" into "rejected", and NASM accepts them, a larger gap; rejected.
- **D Implement 8-bit as OCP E4M3FN**: NASM 3.02's `db 480.0` gives `7f` (NaN under the OCP criterion), so the two sides would silently differ; rejected, following NASM's measured behavior.

## 5. Negative consequences

- dw midpoint values still have a 1-LSB byte difference (D4, 2 matrix registrations); although registered, it is still a real compatibility gap; see §8 for the impact.
- Adding `AS254` takes diagnostic codes 484 → 485, and the coverage table needs regeneration.
- `eval_float_bits()`'s `width == 4 ? ... : ...` binary choice must become explicit branches, and the existing `dd`/`dq` code path must stay byte-identical.

## 6. Review triggers

- A real source file hits D4's midpoint values and produces wrong data → reopen D3 and consider option B's full port.
- A later NASM changes `fp_formats[FLOAT_8]` or the rounding method → reopen D2/D3.
- The matrix shows a new unregistered `diff:` → register it immediately or fix the conversion.

## 7. Risks and verification

- Write the matrix cases first and run the red stage, then implement; the goldens for `dd`/`dq` and `float`/`double` must have zero regression.
- Unit tests cover §2.2's samples byte by byte; dialect isolation asserts the Tatum dialect still gives `AS011`.
- Regression: Debug/Release CTest, `tests/unit_tests.py`, the three NASM criterion scripts and the seven documentation gates all green.

## 8. Known limitation: the midpoint difference surface is wider than §2.3's sampling (added during the TC-123 close-out)

§2.3's 58 dw samples are only sparse sampling. During the close-out, **full enumeration of exact midpoints** `(1 + (m+0.5)/1024) × 2^k` (k ∈ [-5,5), m ∈ [0,1024), 10240 binary-exactly-representable midpoint values in total) was compared against NASM and Tatum, measuring:

- Tatum differs from NASM by 1 LSB at **2932 / 10240** points; layered by the parity of NASM's result mantissa: when NASM's mantissa is odd, 2188/2188 all agree; when even, 2932/8052 disagree. The root cause is that NASM's `ieee_round()` under `FLOAT_RC_NEAR` is round-half-even (`test_bit(mant, bits-1)` decides parity), while this card's `nasm_small_float_bits()` uses ties down; the difference falls exactly on the midpoint subset where "the lower candidate is odd and the upper is even".
- But with **realistic decimal spellings** (1–4 decimal places, 190 samples: integer parts 0/1/2/… and decimals `.00`–`.99`) the comparison is **190/190 identical, 0 differences**. The difference surface covers only literals that land exactly on binary16 binary midpoints (e.g. `1.00341796875`); such values consist of 12 significant bits and are rare in hand-written source.
- The tie-to-even variant of the exact rational model still differs from NASM at 2196/10240, showing that NASM's two-stage "decimal → high-precision binary → shift exponent bits away → one rounding over the format width" flow cannot be fully reproduced by a single tie-even; complete alignment requires option B's arbitrary-precision port (about 300 lines).
- **Not fixed by this card**: TC-123 was Confirmed on D3 (ties down) + D4 (register diff); §2.3 and the matrix criteria are unchanged; expanding to option B is a new yellow-zone change requiring its own ADR and task card. If a later real source file hits such midpoints and causes wrong data, reopen per §6.
- **Later (2026-11-24 TC-124 / ADR-0088)**: the user explicitly requested round-half-even, and D3 was superseded by ADR-0088: ties down → ties-to-even, plus an "upper-bound midpoint does not carry" clamp for boundaries like 65520; the matrix's 2 `diff:` turn `same`, diff cleared. §8's "requires its own ADR" is thereby fulfilled.
