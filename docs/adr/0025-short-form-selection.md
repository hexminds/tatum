---
title: Short forms and immediate-width selection
adr_id: ADR-0025
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0025 Short forms and immediate-width selection

- **Status**: Accepted (the user chose to implement it from the "next step" card on 2026-11-18; TC-026 under way)
- **Date**: 2026-11-18
- **Impact**: `tools/insns.dat` (11 data rows), `tools/gen_insn_tables.py` (docs and checks for `ibs`/`n1`), `src/lang_asm.c` (new `imm8_ext_fits()`, the `IBS` branch of `insn_imm_selectable()`, `iz`'s signedness), `src/lang_insn_tables.h` (generated), `tests/unit/test_lang_asm.c`, `tests/compare_nasm/`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, `docs/development-{status,log}.md`
- **Prerequisite**: ADR-0020 §7 (rolled back `push imm32`, deferred to "immediate-width selection"), ADR-0024 §7.4 (the short-form gap list); the `B32` flag and `want_size_prefix()` are already in place from S5a/S5b

## 1. Context and problem

ADR-0020 §7.4 and ADR-0024 §7.4 each registered a batch of spellings that are "semantically correct but one byte longer than NASM". They have **three** different root causes that were previously lumped together:

1. **Short forms over-qualified by `B16`**. The accumulator immediates (`04`/`05`/`3C`/`3D`), `test`'s `A8`/`A9`, `inc/dec`'s `40+r`, `xchg`'s `90+r` and the shift `D0`/`D1` forms are equally available in `bits 32`/`bits 64`, but every data row carries `B16` (`GPR.B16.NONE`), so non-16-bit modes fall back to the `80`/`F6`/`FF`/`87`/ `C0` forms. Measured under `bits 32`: `add al, 1` gives `80 C0 01` where NASM gives `04 01`, and `shl eax, 1` gives `C1 E0 01` where NASM gives `D1 E0`.
2. **The imm8 "sign-extended" value range was not treated as a spelling**. `ibs`'s predicate is `value_fits(v, 8, true)`, which accepts only `-128..127`. But `6A`/`83` mean "imm8 **sign-extended** to the operand width", so two's-complement spellings written at the target width - `0xFFFF` (= -1), `0xFF80` (= -128) - fit in the byte too. Measured under `bits 16`: `push 0xFFFF` gives `68 FF FF` where NASM gives `6A FF`, and `add ax, 0xFFFF` gives `05 FF FF` where NASM gives `83 C0 FF`.
3. **`push imm`'s `68` relies on three mutually exclusive mode flags and cannot express "width follows the mode"**. The `B16`/`B32`/`B64` rows pair with `iw`/`id`/`is`, at the cost that 64-bit mode's `is` means "signed 32-bit", so `push 0x80000000` (NASM `68 00 00 00 80`) errors in Tatum. This is the same class of problem S5b already solved for moffs and far pointers (ADR-0024 §8).

## 2. Decision

### D1 Short forms drop `B16` and split the work between the type word and the mode width

| Data row | Old flag | New flag | Reason |
| --- | --- | --- | --- |
| `$arith al,imm` (`{p+4}`) | `B16` | none | `al` is fixed 8-bit, independent of the mode |
| `$arith ax,imm` (`{p+5}`) | `B16` | none | the width comes from `ax`, `66` from `want_size_prefix` |
| `test al,imm` (`A8`) | `B16` | none | same as `$arith al,imm` |
| `test ax,imm` (`A9`) | `B16` | none | same as `$arith ax,imm` |
| `$incdec gpr16` (`40+r`) | `B16` | `N64` | `40` is a REX prefix in long mode, not `inc` |
| `xchg gpr16,ax` / `xchg ax,gpr16` (`90+r`) | `B16` | none | `66 91` is legal in 32/64-bit mode |
| `$shift4 gprm8,imm` (`D0`) | `B16` | none | 8-bit width is independent of the mode |
| `$shift4 gprmW,imm` (`D1`) | `B16` | none | width follows the mode; `66`/REX.W come from the existing predicates |
| the two `$rot` rows (`D0`/`D1`) | `B16` | none | same |
| the two `sal` rows (`D0/4`, `D1/4`) | `B16` | none | same (same encoding as `shl`, but separate rows) |

**`B16`'s meaning therefore narrows to "genuinely optional only in 16-bit mode"** and no longer doubles as "fall back to the long form outside 16-bit". `n1` no longer requires `B16` either (`D0`/`D1` are its only users), and the header comment in `insns.dat` plus the generator documentation lose that restriction too.

### D2 `ibs`'s value range becomes "imm8 sign extension reproduces the value"

New `imm8_ext_fits(v, width)`, where `width` is the target operand width (**in bytes**, i.e. `gw`) - `6A`/`83`'s imm8 is sign-extended to that width:

```
W'   = min(width, 4)                     /* 68 can carry at most a 32-bit immediate */
mask = (1 << (W' * 8)) - 1
t    = (uint64_t)v & mask
ext  = ((t & 0xFF) ^ 0x80) - 0x80        /* the value after 8-bit sign extension */
t == ((uint64_t)ext & mask)
```

`W'` is `min(width, 4)` rather than `width`: long mode's `68` carries an imm32 (`iz` is 4 bytes in 64-bit mode), `push 0xFFFFFFFF`'s 32-bit two's complement is -1, and NASM encodes it as `6A FF` under `bits 64` as well.

**The criterion is "both hold at once"**, neither dispensable:

1. `disp_fits(v, W' * 8)` - the original value must fall within the target width (`0xFFFF` and `-1` are both legal 16-bit spellings; `0x7FFFFFFF` is not under 16-bit mode);
2. `imm8_ext_fits(v, W')` - it must be obtainable by sign-extending an imm8.

Item 1 guarantees **over-wide immediates still error** (`push 0x10000` under `bits 16`, `push 0x12345678` under `bits 32`), so NASM's silent truncation is not imported. The `ibs` branches of `insn_imm_selectable()` and `emit_insn_form()` share one decision function and one `width`, so the two passes agree (when `gw == 0` they fall back to the old `value_fits(v, 8, true)`).

### D3 `push imm`'s `68` collapses into a single `iz` row

```
push imm GPR.NONE:68/n+iz  i80186
```

`iz`'s width already means "follows the operand width, 2/4", which is exactly "width follows the mode", so the three `B16`/`B32`/`B64` rows go away. At the same time `iz`'s signedness changes from `sgn = (width == 8)` to `sgn = false`: `68`'s imm32 is written as a **bit pattern**, `0x80000000` and `-2147483648` are the same field and both should be accepted (`value_fits` admits both negative and unsigned high-bit spellings, while `0x100000000` is still rejected).

`B32` therefore **has no data row using it**. Its only purpose when ADR-0024 D3 introduced it was the mutual exclusion of those three rows, and this ADR shows `iz` expresses the same thing better. The reason to **keep the definition** (not delete it): it is a contract set by an already-Accepted ADR, the generator's mutual-exclusion check reuses it directly, and deleting it would drag `ENC_GPR_RE`/`InsnForm`/the generated structures through another round of changes; the `insns.dat` header already notes "no user yet, reserved for forms that exist only under `bits 32`". Should a genuinely 32-bit-only encoding ever appear, it is a ready mounting point.

### D4 Acceptance criterion

Byte-for-byte agreement with NASM 3.02 in all three modes `bits 16`/`bits 32`/`bits 64`, with the **single exception** of "over-wide immediates": Tatum errors where NASM truncates (a deliberate divergence, ADR-0010's existing principle).

## 3. Alternatives and why they were rejected

| Alternative | Why rejected |
| --- | --- |
| Register the short forms as three separate `B16`+`B32`+`B64` rows | rows with the same signature + the same immediate code are judged ambiguous by the generator's duplicate check (ADR-0024 §8 ran into this twice) |
| Only relax `push`'s `6A` and leave `83` alone | `add ax, 0xFFFF` would still give `05 FF FF` where NASM gives `83 C0 FF`, leaving one of two same-root gaps in place |
| Switch `68` to `io` (operand width) | `io` emits an 8-byte immediate in 64-bit mode (whereas `68` only has imm32), a wrong encoding |
| Widen `ibs`'s range so that over-wide immediates match after truncation | that imports NASM's silent truncation and conflicts with ADR-0010's existing criterion |

## 4. Consequences

**Positive**

- 12 classes of spellings under `bits 32`/`bits 64` become the same length as NASM (measured: one byte shorter per case);
- two's-complement immediates such as `push 0xFFFF` and `add ax, 0xFFFF` under `bits 16` are caught by the imm8 short form for the first time, which is also NASM's result;
- `B16` now has a single meaning, so later forms need no guessing about what else it did;
- `push imm`'s data rows drop from 4 to 2, and 64-bit mode no longer rejects `0x80000000`.

**Negative**

- **`bits 16` bytes change** (`push 0xFFFF`: `68 FF FF` → `6A FF`; `add ax, 0xFFFF`: `05 FF FF` → `83 C0 FF`). The comparison matrix (306 cases) and the existing `test_lang_asm` assertions must be checked together;
- `ibs`'s criterion goes from "one numeric range" to "two criteria", so readers must first look at `imm8_ext_fits()`'s comment;
- `imm8_ext_fits`'s dependence on `W' = min(width, 4)` is **implicit**: should an instruction ever have a non-32-bit immediate field, this criterion needs review (today `6A`/`68`/ `83`/`6B`/`69` are all within it).

## 5. Not covered (deliberately left outside this ADR)

- The encoding choice for `xchg al, bl`: Tatum `86 D8`, NASM `86 C3`; both are legal `86 /s`//`/r` spellings with identical semantics (the matrix already registers `EXPECT = "bytes"`). `/s`'s selection is not changed just to match NASM byte for byte.
- `les`/`lds` with an explicit `dword`, and moffs in long mode: the items deferred in ADR-0024 §8.4.
- `imul`'s `6B`/`69` selection: `6B` is already `ibs`, so D2 makes it accept two's-complement spellings automatically, with no extra work on "three-operand immediate-width selection".
