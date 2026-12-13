---
title: `%assign` keeps character constants as text
adr_id: ADR-0050
version: 0.5
status: Superseded
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0050 `%assign` keeps character constants as text

- **Status**: **Superseded** (2026-11-20; ADR-0051 replaces its D1: `%assign` returns to pure numeric semantics and warns at the definition site when folding)
- **Date**: 2026-11-20
- **Superseded by**: ADR-0051
- **Scope**: `src/preproc.c` (`handle_define`, the `MK_NUM` branch), `tests/golden/cases/assign.tasm` and its expected files, `tests/unit_tests.py`, `docs/macro-system.md` §3.1, the `%assign` entry in `docs/keywords.md`
- **Related**: ADR-0031 D2 (no silent output), the `MK_NUM` semantics in `macro-system.md` §3.1; `tests/golden/fail_cases/lang_asm_range.tasm` (the `db 300` negative)

## 1. Background and problem

User probe (the tail of `tests/golden/cases/assign.tasm`):

```asm
%assign ch 'ab'
    db ch
```

Three paths measured (the same source under NASM 3.02 and Tatum):

| Path | preproc output | bytes of `db` |
| --- | --- | --- |
| NASM `%assign` | `db 25185` | warns `byte exceeds bounds`, then writes `61` |
| Tatum `%assign` (before the change) | `db 25185` | the lang frontend reports `value 25185 out of range for db`, no output |
| NASM / Tatum `%define` | `db 'ab'` | writes `61 62` |

The root cause is `MK_NUM`: evaluation packs a character constant little-endian over 1..8 bytes into an `int64`, and expansion writes only a decimal literal. So `db ch` degrades from "write the string byte by byte" to "truncate the number", and the same source has different semantics across the four data widths (`db` necessarily overflows, while `dw`/`dd`/`dq` happen to fit). The `%define` path has no such problem because the macro body keeps the original tokens.

## 2. Decision

### D1 Keep a bare character constant as text

After `%assign` / `%iassign` expansion, if the macro body is **exactly one character-constant token** (`body.n == 1 && body.v[0].kind == TK_STRING`), the macro is stored with `MK_LAZY` semantics and expands verbatim as `'ab'`; all other cases still evaluate to `int64` and print decimal.

The criterion deliberately looks only at "a single token":

- `%assign x 'ab' + 1` must still be numeric (NASM measures 25186);
- `%assign x ''` still goes through the empty-character-constant error;
- multiple tokens (`'ab' 'cd'`) still take the evaluation path and report `unexpected token`.

### D2 Isomorphic with `%define`

After the change, `%assign ch 'ab'` and `%define ch 'ab'` produce the same bytes at all four widths:

| Directive | Bytes |
| --- | --- |
| `db ch` | `61 62` |
| `dw ch` | `61 62` |
| `dd ch` | `61 62 00 00` |
| `dq ch` | `61 62` + 6×`00` |

### D3 Deliberate deviation from NASM

NASM folds to a number on the same path and `db ch` writes only 1 byte. This project keeps the string because "`db` writes a string byte by byte" is closer to the source intent than "numeric truncation", and `%assign` and `%define` should not give two different results for the same character constant. This is the same orientation as ADR-0031 D2 (no silent output): rather remove the overflow upstream than paper over it with downstream truncation.

## 3. Alternatives and rejection reasons

| Alternative | Rejection reason |
| --- | --- |
| `%assign` rejects a bare character constant and asks for `%define` | Valid NASM source would not build, and the error site is too far from the real intent of "storing a string" |
| Keep numeric folding and turn the lang `db` overflow into a warning plus truncation | Overturns ADR-0031 D2's "no silent output"; erroneous sources such as `db 25185` would silently produce 1 byte |
| Let the downstream width decide whether to keep the string | preproc does not parse data widths and cannot do it; it would turn "output depends on downstream" into an implicit contract |

## 4. Consequences

- **Positive**: `%assign` and `%define` are isomorphic for character constants; `db ch` no longer necessarily overflows; the bytes at all four widths match the `%define` path.
- **Negative (known and accepted)**: code that uses a character-constant macro as a number changes behaviour. For example `%rep ch` and `%assign n ch` now receive the `'ab'` token — in expressions it still evaluates to 25185, but `%rep`'s argument parser does not accept a string token and reports an error; NASM gets 25185 in both forms.

> **Correction 2026-11-20 (measured while reviewing ADR-0051)**: the second half of the previous bullet is wrong. `%rep ch` does not error; it **repeats 25185 times**, and `%if ch` still evaluates true. So "keep the text" actually affects only the four data directives `db/dw/dd/dq`; any other numeric context re-evaluates it as a character constant on reference. This measurement is the direct basis for ADR-0051's finding that the semantics drift with operand shape.
- **Parity stance**: the `%assign` + character constant + `db` combination is judged **intentionally different** and is not added to `nasm_diff.py`'s `EXPECT` list.

## 5. Verification

| Item | Result |
| --- | --- |
| `golden_assign` | the four lines `db/dw/dd/dq ch` all output `'ab'`, expected files updated |
| `test_assign_charconst_*` | four widths fold to text, `'ab' + 1` stays 25186, the 8-byte limit, plus 9-byte and double-quote negatives |
| lang end to end | `db ch` → `61 62`, byte-identical to `%define ch 'ab'` |
| Regression | full Debug ctest 242/242; all five gates green |

## 6. Review triggers

- If a string macro directive or a `%strcat`-like capability needs "a character constant that is both text and a number", revisit D1's criterion (single token only);
- If upstream NASM changes how `%assign` treats character constants.
