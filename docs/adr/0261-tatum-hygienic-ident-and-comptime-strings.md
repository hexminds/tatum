---
title: "Strengthen native tatum hygienic expansion with #ident/#sym and compile-time strings (L2)"
adr_id: ADR-0261
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-31
category: decision
source_of_truth: false
---

# ADR-0261 Strengthen native `tatum` hygienic expansion with `#ident`/`#sym` and compile-time strings (L2)

- **Status**: Accepted (2026-12-27)
- **Date**: 2026-12-23
- **Scope**: Native `--syntax=tatum` expansion layer (`src/lang_parser.c`, `src/lang_exec_internal.h`, `src/lang_exec.c`, `src/lang_exec_expr.c`, `src/lang_exec_macro.c`, `src/diag_codes.def`, `docs/syntax-v0.1.md`, `docs/macro-system.md`, `docs/guide-user-manual.md`, tests). Does not change `--syntax=nasm`, `--syntax=masm`, `--syntax=asm86`, the instruction encoder, or object-file emitters.
- **Supersedes**: ADR-0244 (P27-M4 `#ident(...)` not included).
- **Related**: ADR-0260 (CLI dialect unification & native `-D`/`-E`), ADR-0049 (native macro boundaries), ADR-0241 (`#include`/`#import`), ADR-0243 (operand parameter categories), ADR-0250 / ADR-0256 (assembly-time introspection).

## 1. Background and problem

Under ADR-0260, native `--syntax=tatum` no longer chains through the `%`-prefixed NASM text preprocessor; instead, the `#` metaprogramming layer (`lang_exec`) serves as tatum's dedicated hygienic expansion stage (with `-D` defines and `-E` expanded-text output).

While `#include`, `#import`, `#const`/`#var`/`#expr`, `#if`/`#for`/`#while`, `#local`, and typed `#macro` parameters (`reg`/`mem`/`imm`) already surpass text preprocessing for most tasks, two real-world assembly patterns remain awkward without a text preprocessor:

1. **Per-iteration identifier synthesis**: `#local` generates one fresh name per macro expansion × declaration point, not per `#for` iteration. Writing jump tables, dispatch tables, or 256 interrupt service routine stubs (`isr_0` .. `isr_255`) in a `#for` loop is currently impossible without manual unrolling or external code generation.
2. **Compile-time string construction**: Compile-time values in `lang_exec` are currently restricted to `int64` (`LVAL_INT`). Building version banners (`"v1.2.3"`), build-tag strings, or formatted diagnostic tables from `#const` / `-D` values into `db` statements cannot be expressed natively.

This ADR closes both gaps cleanly inside the hygienic `#` expansion layer, without reintroducing unscoped `%+` token pasting or a second text preprocessor.

## 2. Decision

Extend native `--syntax=tatum` expansion in two orthogonal slices: **controlled identifier synthesis** (`#ident` for hygienic labels, `#sym` for explicit public symbols) and **typed compile-time string values** (`LVAL_STR` with explicit string operations).

### D1 Controlled identifier synthesis: `#ident(...)` and `#sym(...)`

Both forms appear only inside the token stream of a **normal assembly statement** (label position, operand position, or mnemonic position). Neither form is a compile-time expression value (cannot appear in `#const`, `#var`, `#if`, `#expr`, or `#for` headers).

#### D1.1 Hygienic `#ident(part1, part2, ...)` (reopening ADR-0244 Appendix A)

- **Scope**: allowed only inside a `#macro` body. Using `#ident(...)` at top level reports `EX072` ("`#ident` is only allowed inside `#macro`").
- **Part evaluation**: each comma-separated argument is substituted through the current scope (`#const`, `#var`, `#for` loop variables, macro parameters). After substitution, each part must be **one token**: either an ASCII identifier or a non-negative integer literal (normalized to base-10 digits). The first part must be an identifier. Empty argument lists, negative integers, floats, strings, or multi-token operands report `EX073`.
- **Result spelling**: `..@<expansion-serial>.<part1><part2>...`, sharing `#local`'s hygienic namespace. Two `#ident(...)` calls with equal parts inside the same macro expansion (e.g., across two `#for` loops in one macro) produce the exact same label; different expansions always produce distinct names.
- **Example**:

```text
#macro dispatch_table(n: value) {
    #for (i in 0 .. n) {
        dq #ident(entry, i)
    }
    #for (i in 0 .. n) {
        #ident(entry, i):
            mov eax, i
            ret
    }
}
```

#### D1.2 Explicit public symbol synthesis `#sym(part1, part2, ...)`

- **Scope**: allowed both inside `#macro` and at top level (e.g., inside a top-level `#for` loop).
- **Part evaluation**: identical validation rules to `#ident(...)` (`EX073` on invalid parts; first part must be an identifier, remaining parts identifier or non-negative integer).
- **Result spelling**: `<part1><part2>...` with **no** hygienic prefix — produces a normal user-visible identifier suitable for `global`, `extern`, or ABI-exported label tables.
- **Rationale**: keeping `#ident(...)` hygienic by default while providing an explicit `#sym(...)` form makes unhygienic symbol generation opt-in and visible at the call site, covering kernel/ABI patterns such as:

```text
#for (i in 0 .. 32) {
    global #sym(isr_, i)
    #sym(isr_, i):
        push i
        jmp isr_common
}
```

- **Length bound**: synthesized identifiers exceeding 255 bytes report `EX076`.
- **Lexical boundary of `..` (resolved at the lexer layer by TC-502, 2026-12-31)**: `..`-prefixed identifiers other than `..@` hygienic labels (`..start`, `wrt ..gotpc` / `..gotoff` / `..got` / `..plt` / `..sym` / `..tpoff`) are scoped to `--syntax=nasm`. In native `tatum` (lang), ordinary user identifiers match `[A-Za-z_][A-Za-z0-9_]*` and cannot start with `@`, so `..@` and range endpoints are strictly disjoint. The lexer (`src/lang_lexer.c`) dispatches `lx.nasm ? is_nasm_id_start(lx.p[2]) : lx.p[2] == '@'`: only `..@` is scanned as a single identifier in non-NASM dialects, and every other `..` lexes directly as the range operator. Consequently `0..n`, `n..m`, `(a+1)..n`, `0..(n)`, and `0 ..n` are all resolved purely at the **lexer layer** with zero changes to the parser (`src/lang_parser.c`).

### D2 Typed compile-time string values (`LVAL_STR`)

- Extend `LValKind` in `src/lang_exec_internal.h` with `LVAL_STR`, storing a `const char *str` (interned in `LangPool`) and `size_t str_len` (raw unquoted byte content, UTF-8 / binary-safe).
- `#const` and `#var` accept string literals (`"..."`) and string-valued compile-time expressions:

```text
#const MAJOR = 1
#const MINOR = 2
#const BANNER = "tatum v" + str(MAJOR) + "." + str(MINOR)
```

- `#expr` functions and `#macro` `value` parameters accept both `LVAL_INT` and `LVAL_STR` values.
- **No implicit int/string coercion**: arithmetic, bitwise, shift, unary `-`/`~`, and ordering operators (`<`, `<=`, `>`, `>=`) on strings — as well as mixing `LVAL_INT` and `LVAL_STR` in `+`, `==`, or `!=` — report `EX074` (compile-time type mismatch).
- **Statement substitution**: when an `LVAL_STR` binding is substituted into a normal assembly statement (e.g., `db BANNER, 0`), it emits one `LANG_TOK_STRING` token representing `"<content>"` (preserving quote delimiters so `lang_asm` data directives consume it identically to a literal string).
- **Optional `#ident` / `#sym` interaction**: `#ident` and `#sym` parts remain strictly identifiers and non-negative integers in this ADR (string parts are not implicitly spliced into identifiers, preserving clear separation between data strings and symbol names).
- **Hard length cap**: any synthesized `LVAL_STR` exceeding 65,536 bytes reports `EX076` (guards against exponential string doubling in `#for`/`#while` loops).

### D3 Compile-time string operators and built-in functions

Supported operators on `LVAL_STR`:

| Operator | Signature | Semantics |
| --- | --- | --- |
| `+` | `(str, str) -> str` | Byte-wise concatenation (bounded by 64 KiB cap, `EX076`) |
| `==`, `!=` | `(str, str) -> int` | Byte-wise equality, returning `1` or `0` (usable in `#if` / `#assert`) |

Supported pure built-in functions (zero external dependencies, pure C11):

| Built-in | Signature | Semantics |
| --- | --- | --- |
| `str(x)` | `(int) -> str` (or `(str) -> str` identity) | Formats `int64` in base-10 decimal (`str(42)` → `"42"`, `str(-1)` → `"-1"`) |
| `hex(n)` | `(int) -> str` | Formats `int64` as lowercase hexadecimal without `0x` prefix (`hex(255)` → `"ff"`, unsigned two's-complement for negative values) |
| `strlen(s)` | `(str) -> int` | Returns byte length of `s` as `int64` |
| `substr(s, start, len)` | `(str, int, int) -> str` | Returns byte slice `[start, start + len)`; reports `EX075` if `start < 0`, `len < 0`, or `start + len > strlen(s)` |

### D4 Rejudgment of ADR-0049 and ADR-0244

- **Supersedes ADR-0244**: P27-M4 is reopened and implemented as `#ident(...)` (hygienic) plus `#sym(...)` (explicit public symbol) now that ADR-0260 makes `#` expansion the sole macro layer for native `tatum`.
- **Rejudgment of ADR-0049 D2/D3/D4**:
  - `ADR-0049` D2 (`%00`) and D3 (`%?` / `%??`) remain **not included**: hygiene is handled automatically by `#ident(...)` and explicit names by `#sym(...)`, with no need for raw macro-name tokens.
  - `ADR-0049` D4 (NASM string directives `%defstr`/`%strcat`/`%substr`) is superseded for native `tatum` by typed `LVAL_STR` values and `+` / `str()` / `hex()` / `strlen()` / `substr()`.

### D5 Diagnostic code allocation (`src/diag_codes.def`)

Next available `EX` codes after `EX071`:

| Code | Level | Condition |
| --- | --- | --- |
| `EX072` | error | `#ident(...)` used outside a `#macro` body |
| `EX073` | error | Invalid `#ident(...)` / `#sym(...)` argument (empty list, non-identifier first part, or part is neither identifier nor non-negative integer) |
| `EX074` | error | Compile-time type mismatch (e.g., string in numeric operator, `int + str`, wrong argument type to `str`/`hex`/`strlen`/`substr`) |
| `EX075` | error | `substr(s, start, len)` start or length out of bounds |
| `EX076` | error | Synthesized identifier (> 255 bytes) or compile-time string (> 65,536 bytes) exceeds maximum length |

Regenerate `src/diag_codes_table.h` and `docs/diagnostics.md` via `tests/gen_diag_codes.py` and verify `--check`.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| General `%+` / `##` token-pasting operator | Breaks hygiene, allows pasting arbitrary punctuation/partial tokens across grammar boundaries, and reintroduces the worst fragility of text preprocessors |
| Only hygienic `#ident(...)` without `#sym(...)` | Leaves a glaring gap for real OS/firmware code (exporting `isr_0..isr_255` or `syscall_0..syscall_N` with `global`), pushing users back to external generator scripts |
| Only `#sym(...)` without hygienic `#ident(...)` | Loses hygiene for macro-internal loop labels, risking silent label collisions when a macro is invoked twice |
| Implicit `int` ↔ `str` coercion in `+` | Hides bugs when a numeric constant is accidentally concatenated with a string; explicit `str(n)` / `hex(n)` keeps expressions unambiguous |
| Allow `#ident`/`#sym` inside `#const` expressions | Blurs the boundary between values (`int`/`str`) and syntax-level identifiers; keeping identifier synthesis statement-scoped avoids needing an identifier value type |

## 4. Consequences

### Positive

- Native `--syntax=tatum` now covers every practical metaprogramming pattern (loop-generated internal labels, loop-generated exported symbol tables, and compile-time formatted string data) while remaining 100% hygienic by default and free of text-preprocessor fragility.
- All new features are strictly additive and scoped to `--syntax=tatum`; zero impact on existing `.ttm` programs or `nasm`/`masm`/`asm86` compatibility dialects.

### Negative

- `lang_exec_expr.c` transitions from pure `int64` evaluation to a two-type tagged value (`LVAL_INT` / `LVAL_STR`), adding type-check branches at expression operators and `#if`/`#for`/`#while` conditions (which must reject `LVAL_STR` with `EX074`).
- Five new diagnostic codes (`EX072`–`EX076`) require coverage in unit/black-box tests to maintain 100% diagnostic code coverage.

## 5. Review triggers

Re-evaluate this decision if:

- Real sources need `#ident` / `#sym` to accept `LVAL_STR` parts (e.g. `#sym(PREFIX_STR, i)`), which can be added cleanly as a backward-compatible extension.
- Compile-time string formatting needs additional pure helpers (e.g. `upper(s)`, `lower(s)`, `find(s, sub)`).
- `-D NAME="text"` string defines on the CLI are requested to bind `LVAL_STR` directly in native `tatum`.

## 6. Basis & Implementation Checklist

Recommended two-slice delivery (each slice independently testable):

### Slice 1 — `#ident(...)` and `#sym(...)`

1. `src/lang_parser.c` (`parse_meta_stmt`): when the directive name after `#` is `ident` or `sym`, rewind two tokens and parse via `parse_raw` so statement-leading `#ident(...):` / `#sym(...):` stay in raw statements.
2. `src/lang_exec_macro.c` (`subst_tokens`): recognize `#` + `ident`/`sym` + `(...)`, substitute parts, validate (`EX072` / `EX073` / `EX076`), intern the synthesized identifier in `LangPool`, and emit one `LANG_TOK_IDENT` token (prefixing `..@<serial>.` for `ident`, bare for `sym`).
3. `src/diag_codes.def`: add `EX072`, `EX073`, `EX076`; regenerate `src/diag_codes_table.h` and `docs/diagnostics.md`.
4. Tests: unit tests in `tests/unit/test_lang_exec.c` + end-to-end assembly tests (jump table with `#ident`, `global` ISR table with `#sym`, `-E` output, and all error paths).

### Slice 2 — Compile-time strings (`LVAL_STR`)

1. `src/lang_exec_internal.h` & `src/lang_exec_expr.c`: add `LVAL_STR` to `LValKind`, return tagged `LVal` from expression evaluation, implement `+`, `==`, `!=`, and `str`/`hex`/`strlen`/`substr` with strict type/bounds/length checks (`EX074`, `EX075`, `EX076`).
2. `src/lang_exec.c` & `src/lang_exec_macro.c`: support `LVAL_STR` in `#const`/`#var`/`#expr`/macro `value` parameters, reject `LVAL_STR` in numeric-only contexts (`#if` condition, `#for` range, `#repeat` count) with `EX074`, and emit `LANG_TOK_STRING` when substituting `LVAL_STR` into raw statements.
3. `src/diag_codes.def`: add `EX074`, `EX075`; regenerate `src/diag_codes_table.h` and `docs/diagnostics.md`.
4. Docs & tests: update `docs/syntax-v0.1.md`, `docs/macro-system.md`, `docs/guide-user-manual.md`, `docs/adr/README.md`, mark `ADR-0244` as `Superseded`, and run full Debug/Release `ctest` + doc gates.

- Delivery: both slices landed in commit `d57c5dd3`; the normative text is `docs/syntax-v0.1.md` §4.2.1 (compile-time string values), §4.8 (`#ident` / `#sym`) and §5.2.1 (the range spelling), with the user-facing text in `docs/guide-user-manual.md` §4.11 and §4.13.
