---
title: NASM `[warning]` assembler warning toggle supported under --syntax=nasm
adr_id: ADR-0211
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: false
---

# ADR-0211 NASM `[warning]` assembler warning toggle under `--syntax=nasm`

- **Status**: Accepted (2026-12-10, the user asked to close the `[warning]` gap)
- **Date**: 2026-12-10
- **Impact**: `src/lang_asm.c` (whitelist and dispatch),
  `src/lang_asm_internal.h` (`Asm.warn_overflow`),
  `src/lang_asm_data.c` and `src/lang_asm_eval.c` (overflow policy),
  `src/lang_asm_directive.c` (`asm_warning`),
  `tests/unit/test_lang_asm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`,
  `docs/adr/0074-nasm-syntax-mode.md` §4.2
- **Related**: ADR-0074 (NASM dialect), ADR-0068 (narrowing overflow policy),
  ADR-0208 (bracket pseudo-instructions), ADR-0210 (`[list]`), TC-299 (this card)

## 1. Background and problem

`[warning]` is the NASM assembler directive that adjusts warning classes from
inside the source; with `[map]` it is one of the last two bracket gaps in ADR-0074 §4.2.
tatum's assembler has a single adjustable warning: `AS241` (narrowing overflow,
`--number-overflow warn`, ADR-0068); by default `AS023` rejects and `wrap` truncates without a word.

NASM 3.02 measurement (2026-12-10):

| Spelling | NASM behaviour |
| --- | --- |
| `[warning -number-overflow]` + `db 300` | Accepted, truncated and emitted, no warning |
| `[warning +number-overflow]` | Warning restored, still truncated |
| `[warning error=number-overflow]` | Overflow becomes an error, `rc=1` |
| `[warning -all]` / `[warning +all]` / `[warning error=all]` | Applies to every class |
| `[warning]` / `[warning foo]` / `[warning -foo]` / `[warning error=foo]` | Accepted, unknown classes ignored |
| `[warning -ALL]` / `[warning error=NUMBER-OVERFLOW]` | Class names are case-insensitive |
| bare `warning -all` | Not a pseudo-instruction; reported as a label or statement |

## 2. Decision

### D1 Bracket form only, and only under `--syntax=nasm`

`warning` joins the ADR-0208 whitelist; the bare form gets no new dispatch (NASM does not accept it either).

### D2 Class mapping

Only `all` and `number-overflow` are recognised, and both drive the single overflow
policy behind `AS241` / `AS023`. Every other class and a missing argument are
**silently ignored** exactly as NASM does, with no diagnostic. Names ignore case. Argument forms:

- `+<class>`: restore "warn and truncate" for that class;
- `-<class>`: switch that class's notice off (truncated, no warning);
- `error=<class>`: that class's overflow becomes an error.

`error=` is tested before `+`/`-`; extra tokens are ignored.

### D3 Three-state override, global config untouched

`Asm.warn_overflow`: `-1` follows `--number-overflow` (the default), `0` truncates
silently, `1` warns and truncates, `2` errors. `emit_value` and `check_value` first
resolve the effective level: `2` → `AS023`; `1` → `AS241`; `0` → write the low byte
only. An explicit `wrap` (declared per site) still wins over this override.

### D4 Scope and both passes

Assembler warnings only, never the preprocessor; it takes effect after the directive,
runs in both passes, and resets to `-1` at the start of the second. Like `[list]`, it
is state sampling rather than a difference in output.

### D5 No new diagnostic code

Unknown classes and a missing argument take NASM's silent-ignore path; `AS281` is not
introduced, so "NASM accepts it" does not become a fresh rejection difference.

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Accept `[warning]` but make it a no-op | An explicit request to change overflow handling would be silently ignored, more insidious than rejecting |
| Error on unknown classes | NASM silently ignores them; erroring would create a new `gap` |
| Give each NASM class its own diagnostic code | tatum has only the `AS241` warning class, so the mapping table has no second landing point |
| Let `-all` also reach preprocessor warnings | `[warning]` is an assembler directive; the preprocessor has its own `%warning` semantics |

## 4. Consequences

**Positive**

- `[warning ±all]`, `[warning ±number-overflow]`, `[warning error=…]` assemble
  directly, and overflow behaviour follows the source's intent.
- The bracket gap is down to `[map]`.

**Negative**

- `[warning -number-overflow]` lowers tatum's default error to a silent truncation;
  the source asked for it, but the docs must state the gap from the default level.
- The class table holds two entries today; a new assembler warning has to extend it.

## 5. Review triggers

- a second adjustable assembler warning class appears;
- NASM changes the `[warning]` class names or `error=` semantics;
- preprocessor warnings have to join the in-source switch.

## 6. Grounds

- NASM 3.02 measurement (2026-12-10): see the table in §1.
- ADR-0068 (the existing `AS241` / `AS023` ranking).
- ADR-0208/0210 (precedents for the bracket whitelist and state-class directives).
