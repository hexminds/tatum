---
title: "Single-line macros and expressions aligned with NASM (%[...], the %? family, %defalias, `%substr` semantics and `=`/`<>`)"
adr_id: ADR-0075
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0075 Single-line macros and expressions aligned with NASM

- **Status**: Accepted (funnyddq 2026-11-23 chose the `TC-111 single-line macros (recommended)` option; subsequently executed under ADR-0074's "byte-identical" criterion. The `%substr` semantics and the downgrade of three diagnostic codes are **breaking changes**, recorded here per `process/change-control.md` without opening a separate proposal)
- **Date**: 2026-11-23 (TC-111)
- **Impact**: `src/preproc.c` (`%[...]`, the `%?` family, `%,`, `%clear`, the `%defalias` family, `%idefstr`/`%ideftok`, `%strcat`, `%substr`, the expression path of `%assign`, single-line macro argument splitting), `src/preproc.h` (`PP.aliases_off`), `src/macro.{h,c}` (`MK_ALIAS`, `ms_clear_single`/`ms_clear_alias`), `src/expr.c` and `src/lang_parser.c` / `src/lang_eval.c` (`=`, `<>`), `src/lexer.c` / `src/lang_lexer.c` (merging the two-character operator `<>`), `src/diag_codes.def` (`PP076` new, `PP063`–`PP065` downgraded to warning), `tests/` (matrix cases, unit tests, golden)
- **Related**: ADR-0074 (NASM dialect and the "byte-identical" criterion), ADR-0056 (diagnostic-code system), ADR-0040 (single-line macro redefinition semantics), ADR-0069 (quotes and escapes), ADR-0070/0072 (frontend and pipeline and the default `asm`)

## 1. Background

`docs/comparison/nasm-macro-gap-2026-11.md` uses 130 probes to compare the macro/preprocessor features of chapters 5/6/7 of the NASM 3.02 manual item by item; the conclusion is that **17 of the 18 silent byte errors (`bytes_diff`) concentrate in single-line macros** (the `%?` family, `%[...]`, `%,`, etc.), with another 12 `gap`s in the `%defalias` family and string directives. Such deviations **report no error and differ in bytes** on the user side, which is more dangerous than an error, and must be cleared first.

TC-110 has already turned this table into a gate (`tests/compare_nasm/nasm_macro_matrix.py` + `EXPECT` anti-drift), so every decision in this ADR has an **executable criterion**, rather than being inferred from the manual's description.

## 2. Decision

### D1 `%[...]`: **fully expand** inside the brackets, then take the text as the macro name

NASM measured (with a `"abcdef"`-style baseline, see §3):

| Definition | Expression | nasm result |
| --- | --- | --- |
| `%define n bar`, `%define bar 7` | `%[n]` | `07` |
| `%define bar 7` | `%[bar]` | `07` |
| `%define name bar`, `%define foo_bar 22` | `%[foo_%[name]]` | `16` (=22) |
| `%define n bar`, `%define bar 7`, `%define name bar` | `%[foo_%[name]]` | `foo_7` (undefined symbol) |

Row 4 is the key: with "single-level substitution" the inner would yield `bar` and spell `foo_bar`; nasm yields `foo_7`, showing that the inside of the brackets is **fully expanded**. So the implementation is: slice → `pp_expand` → render text → if it points at a macro, expand one more level, otherwise the result is the content. Unclosed reports the new code `PP076`.

### D2 `%?`/`%??`/`%*?`/`%*??` unify as "call spelling / declaration spelling"

Since NASM 2.15.04, `%*?`/`%*??` and `%?`/`%??` are synonymous (the `*` form is the historical spelling). Single-line and multi-line macros share the rule: with `??` take the declaration spelling (`Macro.decl_name`), otherwise take the call spelling (the token text at the call site). The earlier record in `macro-system.md` §9 that "`%?` in single-line macros outputs verbatim is a design limitation" is **void**—it contradicts NASM 5.3.5.

Lexically `?` is not an identifier-start character, and `%*?` is loose pieces (`%` + `*` + `?`, and `%*??` is even two punctuations `?` `?`), so **when building the macro body** they are combined into one `TK_MREF`, with semantics handed to `substitute_args`; `%,` likewise combines into `TK_MREF ","`.

### D3 `%,`: produces a comma only when the immediately following parameter expands non-empty

`%define f(a,b) a%,b` + `f(1,2)` → `1,2`; `%define h(a) 1%,a` + `h()` → `1`.

### D4 The `%defalias` family: an alias does not copy the macro body; it expands per the target's **current** definition

`%define real 9` → `%defalias al real` → `%undef real` → `%define real 5`; thereafter `al` yields **5** (not 9). Storage uses one `MK_ALIAS` entry (`Macro.target` holds only the name), and expansion resolves the alias chain (cycle detection via the expansion stack + a step cap of 64).

Companion semantics: `%ifdefalias`/`%ifndefalias`/`%elif(defalias)` **only recognize aliases** (ordinary macros do not count); `%undefalias` removes only aliases; `%aliases on|off` is a global switch, and when off, aliases are treated as undefined (left verbatim in the output, no error).

### D5 `%clear` clears only single-line macros; `%clear defalias` clears only aliases

Multi-line macros (`MK_MULTI`) are untouched in either case—NASM's `%clear` scope is the single-line macro table.

### D6 `%idefstr` / `%ideftok`: case-insensitive variants of the string directives

In the same family as `%idefine`, producing `icase` `MK_LAZY` entries; `define_str_macro()` therefore gains an `icase` parameter.

### D7 `=` and `<>` enter expressions at the equality level

In NASM, `=` is "equal" (synonymous with `==`) and `<>` is "not equal" (synonymous with `!=`); neither is a parameter modifier—`%define V(a) a=1+2` + `V(3)` yields `1`, which is an expression. Measured `db 3=1+2` → `01`, `db 3<>4` → `01`, `db 3<4` → `01`, `db 8>4` → `01`.

Both expression paths must recognize them (the project has two evaluators):

| Path | Location | Entry |
| --- | --- | --- |
| preprocessor expression | `src/expr.c` | `%assign`/`%if`/`%strlen`/`%substr` etc. |
| lang expression | `src/lang_parser.c` + `src/lang_eval.c` | `db`/`times`/instruction operands |

On the lexer side `<>` was previously split into the two tokens `<` `>`, and must be added to the two-character operator merge table (`is_two_char_op`, `lang_lexer`'s `match_two_char`).

### D8 `f()` on a single-line macro **with parameters** is "one empty argument", not zero

`%define h(a) 1%,a` + `h()` yields `1` in NASM (one empty argument, so `%,a` produces no comma); whereas `%define f()` is a zero-parameter function-like macro, and only `f()` is 0 arguments. The criterion: nasm's error for `%define q(a,b)` + `q()` is "exists, but not taking 1 parameter"—it counts `()` as 1.

Therefore argument splitting gains an `empty_as_one` parameter, true only when `nparams > 0`.

### D9 `%strcat`'s comma is optional

`%strcat s "ab" "cd"` and `%strcat s "ab", "cd"` are equivalent. The implementation treats "each string token within each comma segment as one argument" (NASM only accepts string constants, so taking them one by one covers it).

### D10 `%substr` semantics changed to NASM (**breaking**)

Four conventions of the old implementation differ from NASM and are all changed:

| Item | Old (Tatum) | New (NASM measured) |
| --- | --- | --- |
| default length | to end of string | **1** |
| `start` ≤ 0 | 0 errors; negatives count from the end | **always treated as 1** |
| `start` past the end | errors | **empty string** |
| negative length | errors | end index = `len + n` (0-based), i.e. up to the `|n|-1`-th character from the end |
| comma | required | optional; but **length must follow the comma** (the `3` in `"abcdef" 2 3` is ignored) |

Data points (`"abcdef"`, `len=6`): `(1,-1)→abcdef`, `(2,-1)→bcdef`, `(1,-6)→a`, `(2,-6)→""`, `(3,-3)→cd`, `(2)`→`b`, `(2,-2)`→`bcde`, `(9)`→`""`.

### D11 Three diagnostic codes downgraded from error to warning (a strict-side deviation)

The three degenerate inputs of `%substr` are **silent** in NASM: `start==0`, `start` out of range, and a negative length making the result empty. Tatum no longer errors (otherwise it would conflict with the byte-identity criterion with NASM), but still gives a **warning**, because these three are almost certainly user typos:

| Code | New level | Trigger |
| --- | --- | --- |
| `PP063` | warning | `start == 0`, treated as 1 |
| `PP064` | warning | `start` past the end of the string, empty result |
| `PP065` | warning | negative length makes the result empty |

This is an **intentional deviation** (NASM silent, Tatum warns); it does not change product bytes, and can be turned off with something like `--suppress PP063`. Adds `PP076` (`%[...]` unclosed).

## 3. Verification

- **Criterion**: `tests/compare_nasm/nasm_macro_matrix.py` (CTest `nasm_macro_matrix`), counting as `same` only when byte-identical. Before and after TC-111: **130 cases 38 same / 18 diff / 73 gap / 1 nasm_err** → **136 cases 63 same / 13 diff / 59 gap / 1 nasm_err**; the `EXPECT` table drops 19 completed items in sync (the anti-drift mechanism requires "fixing it means deleting the registration").
- 5.3 single-line macros: **31 cases 29 same** (the only `gap` is `%define G(a+) %count(a)`, blocked on `%count`—a TC-113 preprocessor function, not the `a+` modifier itself); 5.4 string directives **7/7 same**; 5.7 conditional assembly 9 cases 5 same (the other 4 belong to TC-114).
- The remaining 13 `diff`s are all in 6.x standard macros (`__?FILE?__` time/version family), assigned to TC-116.
- Unit tests: `test_directives.c` gains section 1b with 14 `run_ok`/`run_err` checks (770 checks); goldens `str_substr`/`str_strcat` extended to cover the new conventions; 3 `fail_substr_*` deleted (they asserted exactly the removed errors).

## 4. Dialect scope: the preprocessor layer does not fork

Semantics like `%substr` live in `src/preproc.c`, and the preprocessor is **shared** by both `--syntax` settings (the dialect only affects lexing and `lang_asm`'s form selection). Therefore this card's alignment **also applies to the default `tatum` dialect**, and "fork by dialect" is not provided:

- the new capabilities (`%[...]`, the `%?` family, `%,`, the `%defalias` family, `%clear`, `%idefstr`/`%ideftok`, `=`/`<>`, `%strcat` space separation) all previously errored or output verbatim, so existing sources are unaffected;
- **the only breaking part is the five conventions of `%substr`** and the level of `PP063`–`PP065`;
- forking by dialect would require passing `syntax` all the way into `PP` and letting the same source produce different bytes under the two dialects—conflicting with the design that "preprocessor semantics are single", for zero payoff.

`syntax-v0.1.md` §9.5.3 originally wrote "the default dialect's behavior is unchanged by one word", now narrowed to "**language-layer** behavior unchanged" and pointing to this section.

## 5. Consequences

- **Breaking**: user sources relying on the old `%substr` conventions will change (default length from "to the end" to 1, negative start no longer counted from the end). The affected surface in-repo is only 1 golden case and 3 fail cases, already synced; externally it must be mentioned in the compatibility notes of `09-operations`.
- **The design limitation "`%?` in single-line macros outputs verbatim" is gone**, and that item in `macro-system.md` §9 needs an erratum.
- New fields like `PP.aliases_off` **must be explicitly initialized in `pp_init()`**—`PP` is allocated by `malloc` and assigned field by field, so a missed field reads as `0xCC` (MSVC Debug fill), manifesting as "`%aliases` is always off" (hit this time; see §6 item 3).
- Two more operators recognized in expressions; `=` on the lang side does not conflict with the statement-level assignment form `IDENT =` (the latter is consumed first at statement parsing).

## 6. Pitfalls hit (left for later cards)

1. **`%[...]` with "in-place modification + rescan" expands one level too many**: the same index expands `n → bar → 7` twice in a row, so `%[n]` becomes `7` while `%[bar]` cannot spell the name. It only works with a **construction-style** approach (clone into a new vector while scanning, with the replacement result no longer rescanned); the final target implementation is "directly `pp_expand` the slice inside the brackets", and those manual single-level substitution paths have been deleted.
2. **The fast path masks changes**: `exec_source` spits the original text directly when `!pp->line_changed` (byte-level identity). The "result is the content" branch of `%[...]` forgot to set `line_changed`, and the symptom was that `%[bar]` remained untouched in the output—looking like a miss, when in fact it was hit and then overwritten by rendering.
3. **Not initializing a new field = reading garbage**: see §5 item 3.
4. **Every new field of `PP` needs a line in `pp_init`**, otherwise debug printing shows 204.

## 7. Not done

- `a+` (greedy parameter) and `%count`: the former is TC-112's parameter spec, the latter TC-113.
- Ordinary `[` nesting inside `%[...]` (`%[a[b]]`): NASM only recognizes `%[` nesting, not extended here.
- The **function** form of `%substr` `%substr()` (default length -1): belongs to TC-113.
- The other 59 `gap`s: advanced in cards TC-112–TC-117 per roadmap §12 P16.
