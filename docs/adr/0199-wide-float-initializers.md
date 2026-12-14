---
title: "The 80/128-bit float initialisers of dt/do"
adr_id: ADR-0199
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: false
---

# ADR-0199 The 80/128-bit float initialisers of dt/do

- **Status**: Accepted (2026-12-03 the user asked to close the float gap registered by TC-279)
- **Date**: 2026-12-03
- **Impact**: `src/lang_wide_float.c` (new), `src/lang_asm_data.c`,
  `src/lang_asm_internal.h`, `src/CMakeLists.txt`, `src/diag_codes.def`,
  `docs/syntax-v0.1.md`, `docs/diagnostics.md` (generated), `tests/`, `docs/`
- **Related**: ADR-0198 D5 (the gap registration), ADR-0074 (NASM
  dialect criterion), ADR-0031 D6 (section alignment), INV-01/03/08

## 1. Background

ADR-0198 D5 registered the 80/128-bit float initialisers of `dt/do` as a gap, with `dt 1.0`
reporting `AS276`. The reason for the gap was that the existing `eval_float_bits` covers
only 1/2/4/8 bytes, while approximating with `strtod`/`long double` would produce silent
byte differences from NASM on Windows (`long double` has only 53 bits), violating INV-08.

The NASM 3.02 measurement (2026-12-03) gives a clear acceptance surface and bytes:

| Source | NASM bytes |
| --- | --- |
| `dt 0.1` | `cd cc cc cc cc cc cc cc fb 3f` |
| `dt 1e-3` | `3b df 4f 8d 97 6e 12 83 f5 3f` |
| `dt 1.0` | `00 … 00 80 ff 3f` |
| `dt 1e4933` | `00 … 00 80 ff 7f` (Inf) |
| `dt 1e-4950` | `03 00 … 00` (rounded to subnormal) |
| `do 0.1` | `9a 99 … 99 fb 3f` |
| `do 1e-3` | `62 10 58 39 b4 c8 76 be 9f 1a 2f dd 24 06 f5 3f` |
| `do 1e4933` | `00 … 00 ff 7f` (Inf) |
| `dt/do -0.0` | the sign bit is preserved |

Another finding is a NASM defect: for decimal literals above the largest finite value, which IEEE
would round to Inf (`dt 2e4932`, `do 2e4932`), NASM 3.02 writes a NaN shape with `exp=0x7FFF` plus a
non-canonical mantissa instead of Inf, while `dt 1e4933` happens to be written correctly. This repo
writes Inf per IEEE, registers the defect in `.ai/nasm-bugs.md` (BUG-052) and marks `diff:` in the matrix.

## 2. Decision

### D1 A separate module does the arbitrary-precision conversion

A new `src/lang_wide_float.c` is added, exporting:

```c
bool lang_wide_float_bits(const char *text, int width, bool neg,
                          uint64_t *lo, uint64_t *hi);
```

`width` accepts only 10/16; internally it uses arbitrary-precision integers on uint32 limbs (multiply
by small integers, ×5^E, left shift, shift-compare/subtract, digit-by-digit division) and depends only
on the C11 standard library. Decoding failure returns false and the caller reports the existing `AS254`.

The option "implement it in place inside `lang_asm_data.c`" was rejected: it mixes
responsibilities with the data directives and cannot test rounding boundaries independently.

### D2 Algorithm: exact integer conversion plus round-half-even

1. Parse as `M × 10^E` (decimal) or `M × 2^B` (hex).
  Decimal: `N = M·5^E, D = 1` (`E≥0`) or `N = M, D =
  5^-E` (`E<0`), with `B = E`; hex: `N = M, D = 1`.
2. `e = floor(log2(N/D)) + B` (bit length plus shift comparison).
3. `e > 16383` → Inf; when `e < -16382` set `e = -16382` (subnormal).
4. `p = 64` (80-bit) or `113` (128-bit); `k = B - e + p - 1`; when `k
  ≥ 0` use `num = N<<k, den = D`, otherwise `num = N, den = D<<(-k)`.
5. `Q,R = divmod(num, den)`; when `2R > den`, or `2R == den`
  and `Q` is odd, do `Q++` (round-half-even); when `Q ==
  2^p` do `Q >>= 1, e++` and then check `e > 16383` → Inf.
6. Encoding: for 80-bit, when `Q < 2^63` use exp=0, mant=Q, otherwise exp=e+16383, mant=Q
  (explicit integer bit); for 128-bit, when `Q < 2^112` use exp=0, mant=Q, otherwise
  exp=e+16383, mant=`Q & (2^112-1)` (implicit integer bit). The sign bit is always written.

### D3 Long-literal truncation and magnitude short-circuits

Only the first 8192 significant digits are kept and the rest are folded into a sticky bit (set when
non-zero); the truncation error is far below 1 ulp of the target format and only participates in
the tie test where `2R == den`. Magnitude short-circuits avoid pathological input: decimal exponent
`E + digits - 1 > 5000` → Inf and `< -5200` → 0; hex `e > 17000` → Inf and `e < -17000` → 0.

### D4 Diagnostic wording

- Text decoding failure: keep `AS254`
  (`floating-point constant ... cannot be parsed`).
- Floats of `dy/dz`: still `AS276`, with the description narrowed to "no 256/512-bit floating-point format".
- Integers of `dt/do/dy/dz`: still `AS275`, behaviour unchanged.

## 3. Consequences

- The float initialisers of `dt/do` are byte-identical to NASM 3.02;
  `tc279-dt-float` / `tc279-do-float` move from `gap` to `same`.
- One new compilation unit; the build only links additional C11 standard-library code (INV-05 unchanged).
- The wording change of `AS276` is a user-visible interface change; `docs/diagnostics.md` is regenerated.
- Risk: extremely long literals (> 8192 significant digits) may differ from the arbitrary-precision theoretical
  value by 1 ulp near a half unit because of truncation; sticky covers the tie and is registered here.
- Risk: overflow values such as `dt 2e4932` differ from NASM 3.02 bytes (NASM writes the
  non-canonical NaN shape, BUG-052); the matrix marks `diff:` and does not chase the defect.

## 4. Rejected options

| Option | Why rejected |
| --- | --- |
| `strtod` / `long double` approximation | Windows `long double` has only 53 bits, so the low bytes of `dt 0.1` differ from NASM, violating INV-08 |
| Support only values a double can represent exactly | The rejection surface would be too large; `dt 0.1` is an ordinary use |
| Imitate NASM's non-canonical overflow pattern for `dt 2e4932` | That is a NASM defect (BUG-052); write Inf per IEEE and register the deviation |
| Pull in a third-party bignum library | Violates INV-05 (only the C11 standard library) and INV-08 |
| Implement it in place inside `lang_asm_data.c` | Mixed responsibilities and hard to test independently |

## 5. Review triggers

- NASM 3.19+ fixes the non-canonical overflow pattern of `dt
  2e4932` (BUG-052), or changes the 80/128-bit rounding rule;
- A legal use needs more than 8192 significant digits (judged by new matrix cases);
- The target platform no longer provides 32-bit unsigned integers (the C11 minimum requirement).
