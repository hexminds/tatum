---
title: "Preprocessor functions aligned with NASM (25 functions + the `%is*()` predicate family)"
adr_id: ADR-0077
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0077 Preprocessor functions aligned with NASM

- **Status**: Accepted (funnyddq 2026-11-23 chose the `TC-113 preprocessor functions (recommended)` option; the criterion follows ADR-0074's "byte-identical with nasm 3.02". **No breaking changes**: all changes add functions, and the existing `%str()` moves from a special case to one table entry with unchanged behavior)
- **Date**: 2026-11-23 (TC-113)
- **Impact**: `src/preproc.c` (new function dispatch table and 25 handlers, the `%is*()` family, `pp->bits` tracking, `cond_expr` gaining a `negate` parameter), `src/preproc.h` (`PP.bits`), `src/diag_codes.def` (`PP079`–`PP085`)
- **Related**: ADR-0074 (NASM dialect and byte criterion), ADR-0075/0076 (previous two cards, single-line macros and multi-line macro parameters), ADR-0056 (diagnostic-code system), ADR-0069 (three quote kinds and `string_encode`), ADR-0054 (evidence-criterion hierarchy)

## 1. Background

Manual 5.5 lists 26 preprocessor functions (introduced in NASM 2.16, extended through 3.x). Of the 26 cases in section 5.5 of `nasm_macro_matrix`, Tatum **passes only 1** (`%str()`), and the other 25 all fall on the expression parser's `PA002` / `EX008`.

Manual 5.5 states outright: preprocessor functions are **essentially built-in single-line macros**—expanded by argument into a string, usable anywhere single-line macro expansion happens. This property determines the implementation shape: no need to touch the expression parser, just add a dispatch table to the `%name` branch of `pp_expand`.

## 2. Decision

### D1 The dispatch point is `pp_expand`'s `TK_MREF` branch, table-driven

```c
typedef struct {
    const char *name;   /* without '%', compared with strcasecmp (measured: both %EVAL/%Eval work) */
    int         kind;   /* PFK_NUM / PFK_STR / PFK_SEL / PFK_COND ... */
    CondArg     cond;   /* only %is*(): reuse the existing condition evaluator */
    bool        negate;
} PpFunc;
```

`%str()` was originally a `strcasecmp(t->text, "str")` special case in `pp_expand`; moving it into the table leaves behavior unchanged (the same `expand_str_op` logic sinks into the generic path).

The call form only recognizes a **`(` immediately with no space**; without `(`, pass through as a literal (consistent with the existing behavior of `%str` and the handling of leftover `%1` tokens).

**`nasm -E` cannot serve as the criterion for `%selbits`** (measured): `-E` runs only a single preprocessing pass, and the BITS context differs from a real assembly—after `[bits 32]`, `-E` still prints `db 1`, while `nasm -f bin`'s bytes are `02`. Any data point involving `%selbits` must use **bytes** as the criterion.

### D2 Argument splitting reuses `parse_args()`

`{}` stripping, top-level comma splitting, and parenthesis balancing all reuse the existing implementation—exactly NASM's rule for function arguments (manual 5.5.12: "arguments must be parenthesis-balanced, escaping with `{}` where necessary"). `empty_as_one` is passed `true`: `%count()` is **one empty argument** (measured to return `1`, not 0).

### D3 Lazy conventions (measured, consistent with the manual)

| Function | Unselected/unused arguments |
| --- | --- |
| `%cond` / `%sel` / `%selbits` | **not expanded** (only the selected one is) |
| `%null` | all unexpanded, result empty |
| `%find` / `%findi` | stop on a hit; arguments after it are not expanded |
| `%map` | only the grouped arguments are expanded |
| `%count` | **only `%[...]` indirect expansion**, nothing else is expanded |

The `%count` case is the easiest to misjudge; three data points pin it (measured with `nasm -E`):

```
%define L a,b,46      %count(L)            → 1
                      %count(%[L])         → 3
                      %count(%count(1,2,3)) → 1   ← the inner one was never evaluated
                      %count(%map(m,1,2))  → 1
```

That is: neither single-line macros nor function calls are pre-expanded inside `%count`'s arguments; only `%[...]` counts (it is resolved first by the token-layer indirect-reference mechanism). This convention is exactly why the matrix case `fn-map` is always 1—it does not actually test `%map`, and this card adds direct cases.

### D3.1 Whitespace ownership of empty expansions

When the expansion result is empty (`%sel` out of range, `%null`, `%!NAME` not found), the position originally occupied by `%name(...)` leaves no token; the leading whitespace of the following token must **take over** the whitespace of the replaced token, otherwise `db %sel(0,x), 3` renders as `db, 3`—nasm gives `db , 3` (measured in three forms: adjacent `db 6%sel(0,w), 7` → `db 6, 7`; one space apart → one space; several spaces apart → **still one** space, since nasm's output collapses whitespace anyway).

The same holds for non-empty expansions, except the taker is the **first token of the new segment** (`pf_fix_lead()`): missing it produces sticking like `db20`/`dbhi`. The two rules together are "the leading whitespace of the replaced range equals the leading whitespace of the replaced token (truth-valued)".

### D4 Numeric-result conventions

| Function | Output |
| --- | --- |
| `%abs` | a decimal **single** token; `INT64_MIN` outputs `9223372036854775808` (as unsigned magnitude, no minus sign) |
| `%eval` | evaluates each of several arguments, **comma-separated** (`%eval(2+3,2*3)` → `5,6`) |
| `%hex` | `0x` + **lowercase** hex, as unsigned 64-bit (`%hex(-1)` → `0xffffffffffffffff`, 18 chars) |
| `%count` | number of top-level arguments (`()`→1, `(a,)`→2, `(,)`→2) |
| `%find` / `%findi` | 0- or 1-based position (**not counting** the first argument being searched for: `%find(a,b,a,c)`→2) |
| `%strlen` | decoded byte count; non-string arguments are first stringified by token text (`%strlen(12)`→2) |
| `%ord` | comma-separated byte values (**not** a string) |
| `%limit` | see D6 |

### D5 String-result conventions

All go through `string_encode()` (ADR-0069: automatically switch to backquotes and escapes when needed).

| Function | Convention (measured) |
| --- | --- |
| `%chr` | each argument evaluated then **mod 256** to one byte (`%chr(65,66,300)` → `'AB,'`) |
| `%b2hs` | two **lowercase** hex digits per byte, with an optional separator inserted between bytes (`%b2hs('AB',':')` → `'41:42'`) |
| `%hs2b` | multi-digit arguments **concatenated in order** then decoded; any non-hex character terminates the current byte (`%hs2b('41 42')`→`'AB'`; a single nibble is also a byte: `'4 05'`→`0x04,0x05`) |
| `%num` | see D5.1 |
| `%substr` | the function version's **default length is `-1`** (to end of string), the directive version's default is `1`—the two conventions coexist, do not unify |
| `%ord`'s index | 1-based like `%substr`, `start ≤ 0` treated as 1; **default length 1** (opposite to `%substr`) |
| `%env` | variable exists → quoted value; not exists → extra arguments (may be several, comma-separated verbatim); neither → empty string |
| `%realpath` | host supports it and file exists → absolute path, otherwise **return verbatim** (no include search) |
| `%pathsearch` | search only in the include paths; found → the spelled path, otherwise verbatim |
| `%depend` | register into the dependency table and return **verbatim** (pass-through) |

#### D5.1 `%num(value[, digits[, base]])`

- The first argument is evaluated then encoded as **unsigned 64-bit** (`%num(-5)` → `'18446744073709551611'`).
- `digits`: negative (incl. `-1`, default) → natural length; `0` treated as `-1`; positive → **left-pad with `0`** when short, **keep only the last `digits` digits** when long (`%num(255,4)`→`'0255'`, `%num(255,2)`→`'55'`). Upper bound 255.
- `base`: `2..64`; negative accepts only `-2`/`-8`/`-10`/`-16`, prefixing `0b`/`0q`/`0d`/`0x` respectively (`%num(255,0,-16)`→`'0xff'`). The 64-digit character set follows the manual: `0-9 a-z A-Z @ _`.
- Value `0` outputs `'0'` (**the manual's "0 always generates an empty string" disagrees with 3.02 measurement**; measurement wins: `%num(0)` has length 1, `%num(0,4)` is `'0000'`).

### D6 `%limit()` uses Tatum's own key names

`%limit(name[, which])`. **Key names follow Tatum's `--max-*` convention**, without pretending to recognize NASM's limit names:

| Key | Corresponds to | Default |
| --- | --- | --- |
| `rep` | `--max-rep` | 1000000 |
| `macro-levels` | `--max-depth` | 256 |
| `include` | `--max-include` | 64 |
| everything else (NASM's `passes`/`stalled-passes`/`macro-tokens`/`mmacros`/`eval`/`lines`/`params`, plus `errors`) | unrecognized | → `0` |

`--max-errors` is not in the preprocessor's view (since ADR-0072 it only hangs on the second pass of the lang stage), so `errors` reports `0` rather than pretending to have a value.

`which`: `current` (default) / `reset` / `default` / `maximum`. Tatum has no `%pragma limit` yet (TC-114), so `current == reset`; `default` takes `TATUM_DEFAULT_*`; `maximum` takes `INT64_MAX`.

Only `rep` has the **same name, meaning and default** as NASM (both 1000000; measured `%limit('rep')` matches on both sides); the other two defaults differ anyway—an honest difference, not a bug.

### D7 `%selbits()` requires the preprocessor to track BITS

`%selbits(a16[,a32[,a64]])` selects an argument by the current mode, with **the last one repeated** when fewer than three are given. Tatum's preprocessor did not interpret `bits` before; this card adds `PP.bits`: before emitting a statement, if its normalized form is `bits N` or `[bits N]` (`N ∈ {16,32,64}`), the preprocessor updates this state (`bits` inside a macro body also counts—NASM also processes in a line-by-line stream).

Measured: both `bits 16/32/64` and `[bits 16/32/64]` update it; `%selbits` results are the 1st/2nd/3rd argument respectively, and `%selbits(1,2)` gives 2 under 64-bit.

### D8 The `%is*()` family

The table is in manual 5.5.12: each `%if` variant has a corresponding function, including the `%isn*` negative forms. This card's implemented **range = Tatum's existing `%if` conditions**:

```
%is %isn %isdef %isndef %isdefalias %isndefalias
%isidn %isnidn %isidni %isnidni %isid %isnid
%isnum %isnnum %isstr %isnstr %istoken %isntoken
%isempty %isnempty %isctx %isnctx %isenv %isnenv
%ismacro %isnmacro
```

The implementation builds a `TokVec` of the shape `[placeholder token, arguments…]`, feeds it to the existing `cond_defined()` / `cond_idn()` / `cond_kind()` / `cond_ctx()` / `cond_env()` / `cond_macro()` / `cond_alias()`, and lands the boolean as `1`/`0`. Thus `%isidn(a,a)` and `%ifidn a,a` go through the **same** evaluation code and cannot drift.

- `cond_expr()` gains a `negate` parameter to support `%isn()` (the other negative forms are handled by the existing `CA_NIDN`/`CA_NNUM`/…).
- `%isdef(%strlen)` is measured as 1 and `%isdef(strlen)` as 0—preprocessor functions live in the **`%`-prefix namespace**, and a bare identifier does not count. So `cond_defined()` must judge by token type, not just compare text.

**Not done** (depends on unimplemented upstream features, assigned to other cards): `%isdirective`/`%isndirective` (needs `%ifdirective`, TC-114), `%isusable`/`%isusing` (needs `%use`, TC-117), `%isfile`/`%isnfile` (needs `%iffile`, TC-114).

### D9 `%map()`'s spec syntax

`%map(macroname[:paramlist[:groupsize]], args...)`:

- The spec is split into three segments at **top-level** `:`; the first segment is the macro name (`TK_IDENT` user single-line macro / `TK_MREF` preprocessor function; measured `%map(%sel,...)` is legal).
- Omitting the second segment = **no fixed parameters**; writing `()` = **one empty parameter** (the manual states these differ).
- The third segment is the group size, default 1.
- The remaining arguments are called in groups of groupsize, with results **comma-separated**; with no extra arguments or an empty group, the whole function expands to **empty**.
- Implementation: spell a temporary token stream `name(fixed params…, group args…)`, recursively `pp_expand()` one generation, and take the result. This is isomorphic to NASM's model that "a function is a built-in single-line macro".

**A prerequisite discovered only during implementation**: the `%map` example in manual 5.5.14 writes `%define alpha(&x) x`, and `&` in a **parameter declaration** is not "expand before substitution"—manual 5.3.1 says clearly: `&` = "expand the argument, then **turn it into a quoted string**", `&&` = "if it is already a string, do not add quotes again", `!` = "do not strip whitespace or braces". Measurement pins this down:

```
%define p(x) x   →  db %map(p,1,2,3)  →  01 02 03   (numeric)
%define q(&x) x  →  db %map(q,1,2,3)  →  31 32 33   ('1','2','3')
```

Implementing "`&` merely requires expansion" would produce the former, a silent byte error. So this card also implements the parameter-declaration modifiers of `%define` (`Macro.param_mod`, one byte per parameter in order). The `+` of `%define G(a+)` (greedy, the last parameter absorbs the remaining arguments) is likewise in manual 5.3.1 and lands together; after `%count` lands, the last `gap` in section 5.3 turns `same`.

### D10 New diagnostic codes

| Code | Level | Meaning |
| --- | --- | --- |
| `PP079` | error | wrong number of arguments to a preprocessor function |
| `PP080` | error | the function requires a string argument |
| `PP081` | error | `%num()`'s digit count or radix out of range |
| `PP082` | error | `%map()`'s spec is illegal (macro missing / argument count mismatches params / group does not divide evenly) |
| `PP083` | error | `%limit()`'s `which` value is not `current\|reset\|default\|maximum` |
| `PP084` | warning | `%sel()`/`%cond()`/`%selbits()`'s selection value out of range, expansion empty |
| `PP085` | warning | the environment variable referenced by `%!NAME` does not exist, expansion empty |

`%sel` out-of-range is a warning in NASM (`-w+pp-sel-range`) + empty expansion, so the warning level is used; it can be suppressed by `--suppress PP084`, consistent with ADR-0056's level conventions.

### D11 `%ifnum` recognizes a sign

Manual 5.7.7: `%ifnum` tests "an integer constant that may carry a `+`/`-` sign, **not an expression**". Measured `%isnum(-12)` and `%isnum(+12)` are both 1, while Tatum's `CA_NUM` previously required "exactly one `TK_NUMBER` token"—`-12` is `-` + `12` at the token level, so `%ifnum -12` was judged false. This card peels one sign in `cond_kind()` before judging, benefiting `%if`/`%elif`/`%isnum` all at once (previously a **silent** behavior difference not covered by the matrix).

### D12 `%!NAME` (5.14.2) lands along the way

Without it, `%strlen(%!PROBE_ENV)` would degrade from "reports `PA002`" to "counts `%!PROBE_ENV` as 11 characters"—turning a **loud failure into silent wrong bytes**, exactly the direction ADR-0074 forbids. So this card implements the basic form: `%!NAME` takes the environment variable value and lexes it into tokens inserted in place; if the variable does not exist, warn `PP085` and expand to empty (measured: NASM also warns + empty).

Forms with quotes/escapes such as `%!{...}` are left to TC-114.

## 3. Consequences

- Section 5.5 **39 cases 39 `same`** (originally 26 cases 1 same / 25 gap; this card adds 13 cases pinning conventions and boundaries). `%limit` tests only `rep` (same name, meaning and default), so no deviation is registered.
- Section 5.3 **31 cases 31 `same`** (`a+` and parameter-declaration modifiers land with this card); section 5.14 `%!ENV` turns `same`.
- Macro matrix 142 cases 77 same → **155 cases 117 same / 13 diff / 24 gap / 1 nasm_err**, `EXPECT` drops 27 registrations (25 in 5.5 + `a+` + `%!ENV`).
- `%selbits` introduces preprocessor-level `bits` state, reusable directly by TC-116's `__?BITS?__`.
- Risk: if `%count`'s "only `%[...]`" convention is written wrongly, common spellings like `%define X %count(a,b)` break—but that spelling is 1 in NASM anyway, and the matrix has pinned it.
- The remaining 13 `diff`s are all in 6.x standard macros (the `__?…?__` family), and the 24 `gap`s are distributed across 5.10–5.13 context stacks/stack frames/`%note`/`%pragma` and 7.x macro packages, all assigned to TC-114/116/117.
