---
title: "Multi-line macro parameter specs aligned with NASM (`MIN+`/`MIN-*` greedy and unbounded, `%{A:B}` ranges, `%+N`/`%-N` condition codes, `%unimacro`, default-padding conventions)"
adr_id: ADR-0076
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0076 Multi-line macro parameter specs aligned with NASM

- **Status**: Accepted (funnyddq 2026-11-23 chose the `TC-112 multi-line macro parameters (recommended)` option; the criterion follows ADR-0074's "byte-identical with nasm 3.02". The **default-padding convention** changes the existing `%0` value and is a **breaking change**, recorded here per `process/change-control.md` without opening a separate proposal)
- **Date**: 2026-11-23 (TC-112)
- **Impact**: `src/preproc.c` (spec parsing and macro-body lexing in `handle_macro_def()`, `%N`/`%{A:B}`/`%+N`/`%-N` substitution in `body_substitute()`, argument padding and greedy merging in `invoke_multiline()`, the new `handle_unimacro()`, the condition-code table), `src/preproc.h` (`MacroFrame.nargs` convention), `src/macro.h` (`Macro.greedy`), `src/macro.c` (overload matching and overlap checks), `src/diag_codes.def` (`PP077`/`PP078` new)
- **Related**: ADR-0074 (NASM dialect and byte criterion), ADR-0075 (previous card, single-line macros; this card follows its "preprocessor layer does not fork" conclusion), ADR-0040 (multi-line macro redefinition and overloading), ADR-0056 (diagnostic-code system)

## 1. Background

Section 5.6 of `nasm_macro_matrix` has 19 cases, and after TC-111 closed, 8 `gap`s remain:

| Case | Gap |
| --- | --- |
| `greedy-param` | `%macro NAME 1+` greedy parameter not implemented |
| `param-range` / `param-range-rev` / `param-range-neg` | `%{1:2}` / `%{3:2}` / `%{-1:-1}` not implemented |
| `default-unbounded` | `1-*` unbounded range not implemented |
| `condcode-invert` | `%-1` condition-code inversion not implemented |
| `condcode-check` | `%+1` condition-code check not implemented (currently pasted by `%+` into `j1`) |
| `unimacro` | `%unimacro` not implemented |

Before implementing per the manual, each semantic was measured with nasm 3.02—which is how this card also found a **silent byte error not covered by the matrix**: for macros with default values, the `%0` convention differs from NASM (see D3).

## 2. Decision

### D1 Three parameter-range syntaxes

`<spec>` of `%macro NAME <spec>` accepts three forms, all landing on `(min_params, max_params, greedy)`:

| Spelling | min | max | greedy |
| --- | --- | --- | --- |
| `3` | 3 | 3 | no |
| `1-3` | 1 | 3 | no |
| `1-*` | 1 | `INT_MAX` | no |
| `1+` | 1 | `INT_MAX` | yes |

`INT_MAX` is reused by both overload matching (the `>=min && <=max` of `ms_find_multi_args`) and overlap checks, so no new field is needed to represent "unbounded". The only difference between `1-*` and `1+` is **whether the remaining arguments are merged into one** (D2).

### D2 Greedy parameter: the last parameter absorbs the remaining arguments

Calling `%macro g 1+` with `g 1,2,3` gives `%1` = `1,2,3` (one argument containing two commas) and `%0` = 1. Calling `%macro t 2+` with `t 1,2,3,4` gives `%1` = `1`, `%2` = `2,3,4`, `%0` = 2. That is, **the first `min-1` parameters each take one argument and the last takes all the rest**, merged with single commas and no spaces (the criterion is the expanded text of `nasm -E`, `db 1,2,3`).

So a greedy macro merges before the arguments enter the frame: `argc = min_params`, and after merging it follows exactly the same padding/substitution path as an ordinary macro.

- `0+` is a degenerate form in NASM (`g 4,5` gives `%0`=0 and `%1` empty); it is not implemented and reports `PP012` (`parameter range must be MIN-MAX`). Not covered by the matrix.

### D3 Default-padding convention: pad to `min + n_defaults`, and `%0` takes the padded count

**This is the only breaking change in this card.** NASM pads arguments only to `min_params + n_defaults` (truncated by `max_params`), and `%0`/`%{A:B}`/negative indices all see the padded count:

| Definition | Call | nasm `%0` | Tatum (before) |
| --- | --- | --- | --- |
| `%macro r 1-3 7` | `r 5` | **2** | 1 |
| `%macro r 1-3 7,8` | `r 5` | **3** | 1 |
| `%macro d 1-* 9` | `d 1` | **2** | (`1-*` not yet supported) |
| `%macro r 1-3` (no default) | `r 5` | 1 | 1 |

The implementation before the change was "always pad to `max_params`", which is equivalent for macros **without defaults**, and exposes the difference only with defaults; the existing `default-param` case in the matrix tests only `%1`/`%2`, so it could not catch it.

Side effect: the **referencable upper bound** of `%N` is still `max_params` (D4), so `MacroFrame.nargs` (used for out-of-range checks and negative indices during substitution) is split from the new field `padding` (the padded count)—the former governs "can it be written", the latter "what is fetched".

### D4 `%{A:B}`: forward/reverse, negative indices per the padded count, out of range errors

| Spelling | Semantics (`r 1,2,3`) | Result |
| --- | --- | --- |
| `%{1:2}` | the 1st..2nd, comma-joined | `1,2` |
| `%{2:3}` | the 2nd..3rd | `2,3` |
| `%{3:2}` | **reverse** (3 descending to 2) | `3,2` |
| `%{2:2}` | single value, no comma | `2` |
| `%{1}` | single-value shorthand | `1` |
| `%{-1:-1}` | negative index = from the end (`argc`+n+1) | `3` |
| `%{-2:-1}` | `2,3` | |
| `%{1:-1}` | `1,2,3` | |

- Out of range (either endpoint not in `[1, argc]` ∪ `[-argc, -1]`) reports the new code **`PP077`**, aligned with NASM's `macro parameters out of range`. Note the bound is by the **padded count** (D3), not `max_params`: with `%macro r 1-3` (no default) called as `r 5`, `%{1:3}` is an error in NASM.
- `%{-1}`, "single value + minus sign", is **not** a range in NASM: after `%{` fails to match it falls back to the `%-1` condition-code form and reports "not a condition code". This implementation reports `PP077` directly; both reject, with different diagnostic text (a diagnostic-granularity deviation, no bytes involved).

### D5 `%+N` / `%-N`: condition-code check and inversion

| Form | Semantics |
| --- | --- |
| `%+N` | the N-th argument **must be a condition code**; output its lowercase normalized form |
| `%-N` | as above, but output the **inverted** condition code |

- Criterion: `j%+1` yields `jz` (lowercase) when `%1`=`Z`, and `j%-1` yields `jz` for `nz` and `jne` for `e` (**not** `jnz`).
- 15 inversion pairs (measured one by one from `nasm -E`, not inferred as "add/remove the `n` prefix"):

  `o↔no`, `b↔nb`, `c↔nc`, `nae↔ae`, `e↔ne`, `z↔nz`, `be↔nbe`, `na↔a`, `s↔ns`, `p↔np`, `pe↔po`, `l↔nl`, `nge↔ge`, `le↔nle`, `ng↔g`

  Note `nae→ae`, `na→a` (removing `n` really is removing `n`), and `pe↔po` (not `np`)—implementing "add/remove n" would get three pairs wrong.
- A non-condition-code reports the new code **`PP078`**.
- Inside a macro body, `%-`+digit is **always the condition-code form**: `db 6 %-1` also reports "not a condition code" in NASM, not treated as mod-minus. So no context judgment is needed in the lexer.
- Takes effect **only in multi-line macro bodies** (consistent with NASM); `%+` in a `%define` body is still token pasting (the behavior before ADR-0075 is unchanged).

### D6 `%unimacro` and `%unmacro` are synonymous

Deletes a multi-line macro definition by name, **ignoring the count**: after `%imacro U 0`, `%unimacro u 0` can delete it (case-insensitive bucket); after `%macro d 1-2`, `%unimacro d 0` also silently succeeds (NASM measured: deleting a non-matching signature does not error). The namespace is the same as `%unmacro`, touching only `pp->mmacros`.

## 3. Verification

- `nasm_macro_matrix` section 5.6, 19 cases: 8 `gap`s turn `same`, plus 6 new cases pinning this card's conventions (`%0` under default padding, `%{A}` single value, the `e→ne` of `%-1`, the distribution of greedy `2+`, the padding of `1-*`, `%unimacro` case).
- `tests/unit/test_directives.c` gains a "1c multi-line macro parameter specs" section, with positives using `run_ok`'s equivalent-text assertions and negatives using `run_err` (`PP077`/`PP078`/`PP012`).
- Byte-by-byte comparison: `greedy`, `param-range` (forward/reverse/negative/single), `%+`/`%-` (all 15 pairs), `1-*`, `%unimacro`, totaling 30+ data points, all `SAME`.

## 4. Dialect scope: also no fork

The reason is the same as ADR-0075 §4—these semantics live in `src/preproc.c`, and the preprocessor is shared by both `--syntax` settings. The new capabilities all previously errored (`PA002`/`PP012`/`PP070`), so existing sources are unaffected; **the only breaking part is D3's `%0` convention**, visible only when "the macro has defaults and the arguments are insufficient".

## 5. Consequences

- Section 5.6 is 19/19 `same`, the matrix `same` 63 → 69 (plus 6 new cases).
- With `%0` consistent with NASM, spellings like `%rep %0`/`%rotate` ("loop by argument count") change behavior in macros with defaults: the loop count becomes the **padded** count. This is NASM's semantics, and it is exactly where docs §3.6 "count convention = call fact" needs rewriting.
- `1+`/`1-*` give the overload table unbounded intervals (`max_params = INT_MAX`), so the overlap check reports `PP024` for "a greedy macro + a same-name fixed-length overload", consistent with NASM.

## 6. Pitfalls hit (left for later cards)

1. **Deviations not covered by the matrix must be found by yourself**: the `%0` padding convention was discovered only by comparing `%macro r 1-3 7` + `r 5` while writing the card; the existing cases tested only `%1`/`%2`. Whenever "one concept has multiple observables", cases must cover each observable.
2. **`%{-1}` is not a range**: the range syntax only recognizes `<num>` and `<num>:<num>`; a minus-signed single value falls back to the condition-code form in NASM. Do not infer from the intuition that "negative indices are also legal".
3. **Condition-code inversion cannot be derived by rule**: `pe↔po`, `nae→ae`, `na→a` all go wrong with "add/remove `n`", so the constants must come from the measured table.

## 7. Not done

- `0+` (NASM's degenerate form, `%0`=0 and `%1` empty): reports `PP012`.
- **By-signature** deletion of `%unmacro`/`%unimacro`: Tatum still deletes all overloads by name (the existing behavior of `%unmacro`, not widened in this card). NASM locates a specific overload by `min-max`, so the two differ when "one name has multiple overloads"; not covered by the matrix, registered in `docs/comparison/nasm-macro-gap-2026-11.md` §6.4.
- The interaction of `%rotate` with a greedy parameter (under greed, `argc` is always `min_params`, so rotation is meaningless).
