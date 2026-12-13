---
title: An explicit truncation construct for data directives
adr_id: ADR-0061
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0061 An explicit truncation construct for data directives

- **Status**: Accepted (funnyddq chose "change to the functional form" in the "how should ADR-0061 be handled" card on 2026-11-21; yellow zone — adds language-visible syntax, which per `process/change-control.md` §1 is L2 and needs an ADR + task card)
- **Date**: 2026-11-21
- **Scope**: `src/lang_asm.c` (operand-shell stripping in `asm_data`, the truncation flag in `emit_data_value`, the range branch in `emit_value`), `src/diag_codes_table.h` and `tests/gen_diag_codes.py` (one new diagnostic code, table 438 → 439), `docs/diagnostics.md`, `docs/syntax-v0.1.md` §9.7, `tests/unit/test_lang_asm.c`, `docs/03-requirements.md` (new FR), `docs/07-traceability.md`, `docs/development-{status,log}.md`
- **Prerequisites**: the `docs/syntax-v0.1.md` §9.7 section "an out-of-range data-directive value reports `AS023`; no NASM-style silent truncation" (landed 2026-11-21), ADR-0031 D7 (strings zero-fill to element width), the `strict` modifier precedent in `parse_operand()`

## 1. Background and problem

`db`/`dw`/`dd`/`dq` check numeric operands against the element width, reporting `AS023` and rejecting on overflow — after `%assign ch 'ab'` evaluates to `0x6261`, `db ch` is an error rather than `0x61`. This stance deliberately differs from NASM (which warns `number-overflow` and truncates); the reason is written in §9.7 and FR-72: silent truncation makes data wrong without a sound.

But "**I really do want only the low byte**" is a legitimate need, and today only the arithmetic spelling exists:

```asm
a: db ch & 0xFF          ; low 8 bits
b: dw ch & 0xFFFF        ; low 16 bits
c: dd ch & 0xFFFFFFFF    ; low 32 bits
```

Two problems:

1. **The mask width depends on the user counting digits.** The directive width is already declared by `db`/`dw`/`dd`, so making the user hand-write `0xFF`/`0xFFFF`/`0xFFFFFFFF` again is duplication, and **a wrong mask does not error**: `db ch & 0xFFFF` is still `0x6261` and is rejected by `AS023` as before; `db ch & 0x7F` silently changes the high bit and assembles into legal but wrong data.
2. **The intent is invisible.** `& 0xFF` reads as "bitwise and", not "truncate to the field width"; on `dq` it is even more absurd — `dq ch & 0xFFFFFFFFFFFFFFFF` is identically `dq ch`.

## 2. Decision

### D1 Syntax: an operand-level `trunc(...)` construct

**Each operand** of `db`/`dw`/`dd`/`dq` may be written as a whole as `trunc(<expr>)`:

```asm
ch  equ 0x6261
a: db trunc(ch)          ; 61
b: dw trunc(ch)          ; 61 62
c: dd trunc(ch)          ; 61 62 00 00
d: dq trunc(ch)          ; 61 62 00 00 00 00 00 00 (dq already fits it; equivalent no-op)
```

Three syntactic rules:

1. `trunc` must be the **first token** of the operand, immediately followed by `(`;
2. its matching `)` must be the **last token** of the operand — `trunc(...)` fills the entire operand;
3. each operand is independent: in `db trunc(a), b` only `a` is truncated.

To take part in an operation, put the operation **inside the parentheses**: `trunc(ch + 1)`, not `trunc(ch) + 1` (the latter reports an error per D3, with the message pointing to the former).

**Why it must fill the whole operand** (this is the entire reason for choosing a functional form over a prefix word): if `trunc(ch) + 1` were allowed, `trunc` would become an **expression-level function**, requiring changes to the expression parser and passing element width through the evaluator, and directly conflicting with `AS013`'s stance (no function calls in operands). Restricted to "operand shell", the implementation is just `asm_data()` stripping one shell after splitting operands and running the inner tokens through the **existing** expression parser, leaving `AS013`'s rejection of other `ident(...)` untouched.

### D2 Semantics: take the low bits by element width

The value of `trunc(e)` == `e & (2^(8*width) - 1)`, where `width` is the directive's element width (1/2/4/8). **Only the `AS023` range check is skipped; the number of written bytes does not change** — `db` still writes 1 byte, and fixed lengths across the two passes are unchanged. String operands are unaffected (strings have no "truncation" semantics).

### D3 Boundaries (six)

| Case | Handling | Reason |
| --- | --- | --- |
| `db trunc` (no parentheses) | parsed as an **ordinary symbol**, as today | lets a label/`equ` named `trunc` keep working (the `strict` precedent) |
| `db trunc(ch) + 1` (the matching `)` is not the last token) | error (`AS239`), message pointing to `trunc(ch + 1)` | preserves the boundary that "`trunc` is not an expression function" (D1) |
| `db trunc()` / `db trunc(a, b)` | error (`AS239`): exactly one operand required | truncation is a unary construct |
| `db trunc('ab')` | error (`AS239`) | strings are written by character; `trunc` is meaningless, and silently ignoring it would make readers think truncation happened |
| `db trunc(sym)` (object mode and `sym` needs relocation) | error (`AS239`) | truncation is a compile-time assertion and a symbol address's width is undetermined; under `bin` mode a symbol has a definite value and is truncated as usual |
| `db trunc(trunc(x))` | legal (truncated twice at the same width, equivalent to once) | nesting produces no new semantics, so no special rejection is needed |

**`db foo(1)` still reports `AS013`**: `trunc` is a minimal special case, not "function calls allowed". This needs a regression test, otherwise the special case will gradually spread into general function support.

### D4 Diagnostic code

One new code (`AS239`, continuing the existing code table), one class with three messages:

- `'trunc' requires exactly one operand` (D3 row 3)
- `'trunc(...)' must span the whole data operand; write trunc(expr + n)` (D3 row 2)
- `'trunc' requires a numeric operand` (D3 rows 4 and 5)

Message essentials: state "how to write it", not just "the type is wrong". The code table, `docs/diagnostics.md` and the generator self-test are updated in step (since TC-073…084 the diagnostic system requires every call site to carry a code).

### D5 Division of labor with `strict`

| Construct | Scope | Meaning | Form |
| --- | --- | --- | --- |
| `strict byte|word|dword|qword` | instruction **immediates** | force the encoding width (choose the 1/2/4-byte form); the range is still checked | prefix word (no arguments) |
| `trunc(...)` | data-directive **operands** | take the low bits by element width, skipping the range check | parenthesized construct (names what is truncated) |

Both sit before the operand and are context-sensitive (they do not occupy reserved words), but they **do not intersect**: `strict` only in `parse_operand()` (the instruction path), `trunc` only in `asm_data()` (the data path). Both appearing in one statement are invisible to each other and report no conflict (data directives have no immediate-encoding width to choose).

**The different forms are intentional**: `strict` modifies "encoding choice" and needs no named object; `trunc` must name which expression is truncated, and the prefix-word form cannot distinguish "truncate -1" from "symbol `trunc` minus 1" at `db trunc -1` — parentheses remove that ambiguity from the syntax at the cost of two extra characters.

### D6 Relationship to the arithmetic spelling

`trunc(...)` is **syntactic sugar, not new semantics**: `db trunc(x)` must emit exactly the same bytes as `db x & 0xFF`. Tests assert the two spellings side by side, preventing an implementation from computing the mask wrongly at some width.

## 3. Alternatives and rejection reasons

| Approach | Rejection reason |
| --- | --- |
| **Add no syntax, only document `& 0xFF`** | Already done (§9.7). But the mask width must be hand-written by the user, a wrong mask does not error (`db ch & 0x7F` is legal wrong data), and on `dq` it degrades to an identity. **This is the fallback when "not doing it", not a bad approach** — see the cost comparison in §4 |
| Prefix modifier `db trunc ch` | When `trunc` is followed by an expression starting with a unary operator, "truncate" and "symbol operation" cannot be distinguished (`db trunc -1`), requiring one more special rule "the next token must not be an operator"; the parenthesized form trades that rule for two characters |
| General expression function `trunc(v, 8)` | Requires changing the expression parser and passing element width through the evaluator, directly conflicting with `AS013`; the width is already given by the directive, so a second parameter is redundant |
| CLI switch `--data-wrap` | Changes semantics globally and cannot be controlled per operand; the same class of reason as ADR-0028 rejecting `--list-stats` (do not add a switch for something expressible by default behavior) |
| `db ch as byte` | Tatum has no type system, so `as` has nothing to attach to |
| Borrow `strict` and extend it (`db strict byte ch`) | `strict`'s semantics is "encoding width", not "truncation"; borrowing it would give one word different meanings in two places |

## 4. Cost and risk

- **New syntax surface**: one operand construct, six boundaries, one diagnostic code (three messages), plus regenerating the code-table generator and syncing docs. It is L2, so a task card is required.
- **Behavior change for same-named symbols is limited**: `db trunc` (no parentheses) is still treated as a symbol; only `db trunc(...)` changes meaning. With a prefix-word form, `db trunc 5` would already change meaning; the functional form narrows the conflict surface to "a symbol immediately followed by a left parenthesis".
- **The `AS013` boundary must hold**: once the special case is copied into "operands may contain function calls", an existing constraint is silently overturned. Therefore D3's last row must have a regression test.
- **Benefit**: turns "I really do want truncation" from an arithmetic trick into a language declaration; the mask is decided by the directive width and cannot be mis-written.

If §4's first item is judged not worth it, this ADR should become **Rejected**, with the fallback "only document `& 0xFF`" — that is already landed and needs no extra action.

## 5. Validation plan (at landing)

1. each of the four widths × `trunc(...)` vs `& 0xFF`/`& 0xFFFF`/`& 0xFFFFFFFF` produces identical bytes side by side;
2. positive and negative cases for D3's six boundaries (including `db trunc` as a symbol, `trunc(ch) + 1` erroring, argument count, strings, object-mode reloc, nesting);
3. **regression**: `db foo(1)` still reports `AS013` (`test_lang_asm.c` already has this assertion and it must not be relaxed);
4. `trunc` mixed with strings (`db trunc(1), 'ab'`) does not bleed;
5. golden: emitted bytes unchanged (`trunc` only affects whether an error is reported, not the length);
6. full ctest in both configurations + the seven gates (including the diagnostic-code `--check` and `--self-test`).
