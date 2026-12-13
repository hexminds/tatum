---
title: `%assign` returns to pure numeric semantics and warns when folding a character constant
adr_id: ADR-0051
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0051 `%assign` returns to pure numeric semantics and warns when folding a character constant

- **Status**: Accepted (2026-11-20; the user confirmed "return to pure numbers + warn at the definition site + error at the use site")
- **Date**: 2026-11-20
- **Supersedes**: ADR-0050 D1 (keep a bare character constant as text)
- **Scope**: `src/preproc.c` (`handle_define`, the `MK_NUM` branch), `tests/golden/cases/assign.tasm` and its expected files, `tests/unit_tests.py`, `tests/unit/test_directives.c`, `docs/macro-system.md` §3.1, `docs/keywords.md` §3.5
- **Related**: ADR-0031 D2 (no silent output), ADR-0050 (whose D1 this document supersedes)

## 1. Background and problem

ADR-0050 D1 made `%assign` keep the text when the macro body was exactly one character-constant token. The measured consequences led the user to call it "unreasonable": the contract of `%assign` is a **number**, and it should not change what kind of macro it is based on operand shape.

Three pieces of measured evidence (with `%assign ch 'ab'` in front; Tatum Debug unless noted):

| Statement | After ADR-0050 | NASM 3.02 |
| --- | --- | --- |
| `db ch` | `61 62` (**2 bytes**) | warns `byte exceeds bounds`, writes `61` (1 byte) |
| `dw` / `dd` / `dq ch` | byte-identical to NASM | same as the left |
| `%if ch > 0` / `%if ch` | true (as 25185) | same |
| `%rep ch` | repeats **25185** times | same |
| `%assign ch 'ab' + 0` | `db 25185` (numeric path) | same |

This yields two conclusions:

1. **It is not "supporting strings" but text leaking into data directives**. Except for the four data directives `db/dw/dd/dq`, every other numeric context re-evaluates it as a character constant on reference (`%if`, `%rep` and arithmetic all see 25185). What is stored is really a literal, and the semantics depend on who references it.
2. **Silently emitting different bytes is worse than an error**. ADR-0050 D3 recorded "`db ch` writes 2 bytes" as a deliberate deviation; but an error is an explicit deviation, while silently producing bytes different from NASM is an implicit one — byte-for-byte parity breaks and nobody notices.

Incidental finding: `%assign ch 'abcdefgh'` + `db ch` now writes 8 bytes end to end (`61 62 63 64 65 66 67 68`) because the operand is already a string token, so `db`'s width check never triggers.

It also fixes an incorrect record in ADR-0050 §4: the original text said "`%rep ch` reports an argument type error"; the measurement is **repeating 25185 times**, with no error.

## 2. Decision

### D1 `%assign` / `%iassign` always evaluate to `int64`

Delete the exception branch "keep the text if it is a single `TK_STRING` token". After the macro body expands, `expr_eval` runs uniformly, only the number is stored, and expansion prints a decimal literal. Character constants are packed little-endian over 1..8 bytes in expressions (`'ab'` → 25185); that is the existing expression-layer rule and does not change.

### D2 Warn at the definition site when folding a character constant

If the body before folding is exactly one character-constant token, `diag_warn` once:

```
test.tasm:5: warning: character constant 'ab' folded into 25185 in '%assign ch';
             use %define for a string macro
```

Key points:

- **The position is the definition site**, because "you dropped the string semantics" happens on the `%assign` line, not on the downstream `db` line that reports the overflow.
- The message gives the macro name, the text and the number, so the user does not have to work out where 25185 comes from.
- The criterion is still "a single token": forms such as `'ab' + 0` that participate in arithmetic are excluded; they were meant to be evaluated anyway.
- The warning does not block the build and `diag.warnings` counts it normally; fully legal uses such as `dw/dd/dq ch` also see it, which is acceptable noise (see §4).

### D3 `db ch` keeps failing; no truncation is introduced

The range check follows ADR-0031 D2's "no silent output": `db ch` (`ch` = 25185) reports `value 25185 out of range for db` and produces nothing. It is **not** changed to NASM's "warn then truncate", which would also open up every overflow case such as `db 256` and `dw 70000`.

### D4 Disposition of ADR-0050

- D1 is void and replaced by D1 here;
- D2 (isomorphic with `%define`) lapses with it: the two no longer give the same result for the same character constant;
- D3 (deliberate deviation from NASM's truncation) is kept, but the deviation changes from "writes 2 bytes" to "reports an error".

## 3. Alternatives and rejection reasons

| Alternative | Rejection reason |
| --- | --- |
| Keep ADR-0050 (`%assign` keeps the text) | Semantics drift with operand shape; `db ch` silently writes bytes different from NASM; an 8-byte constant bypasses `db`'s width check |
| Change the `db` overflow to "warn + truncate" (match NASM) | Overturns ADR-0031 D2's global strictness; erroneous sources such as `db 256` would silently produce truncated bytes |
| `%assign` rejects a bare character constant and asks for `%define` | Legal NASM `%assign ch 'ab'` + `dw ch` would not build; the 25185 that `dw/dd/dq` get is correct |
| Only add "if this comes from a character constant, use `db 'ab'`" to the `db` error | The hint appears for every overflow and amounts to guessing intent; and it is at the use site, not the definition site |

## 4. Consequences

- **Positive**: `%assign` has only one kind of value — an integer; `dw/dd/dq ch` bytes match NASM exactly; `db ch` failure is an explicit error rather than silent wrong bytes; `db`'s width check can no longer be bypassed by a string shape.
- **Negative (known and accepted)**: `dw/dd/dq ch` after `%assign ch 'ab'` is legal but still shows a warning; `%assign` can no longer carry a string into data directives, and that capability now requires `%define`.
- **Parity stance**: the `%assign` + character constant + `db` combination returns to "this side errors, NASM truncates", an existing difference under ADR-0031 D2 that **does not** need a `nasm_diff.py` `EXPECT` exception; `dw/dd/dq` bytes match on both sides and can be compared normally.

## 5. Verification

| Item | Result |
| --- | --- |
| `golden_assign` | the four lines `db/dw/dd/dq ch` expect `25185` again |
| Unit tests | folding to a number at four widths, `'ab' + 0` → 25185, the 8-byte limit, plus 9-byte and double-quote negatives |
| Warning | `%assign ch 'ab'` produces one warning on stderr containing the text and the number; exit code stays 0 |
| `db` outcome | `db ch` reports `value 25185 out of range for db`, no output (same class as `lang_asm_range`) |
| Regression | full Debug ctest 242/242; all five gates green |

## 6. Review triggers

- If a `%xdefine`-like directive appears that "keeps text but uses it as a number", revisit D1;
- If upstream NASM changes how `%assign` treats character constants (for example by rejecting them);
- If the strict `db` range policy is adjusted as a whole (ADR-0031 D2 review), D3 is reviewed with it.
