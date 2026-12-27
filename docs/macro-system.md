---
title: Macro System Specification
doc_id: MACRO
version: 0.34
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-28
category: design
source_of_truth: true
---

# Macro System Specification

## 1. Scope

This document describes the data structures and expansion semantics of the three per-dialect macro systems — the `%`-prefixed macro preprocessor (`--syntax=nasm`, §2–§9), the MASM text preprocessor (`--syntax=masm` / `--syntax=asm86`, §11), and the native hygienic `#` macro system (`--syntax=tatum`, §12) — as the basis for implementation and testing. User-visible syntax, examples, and restrictions are documented in [`docs/keywords.md`](keywords.md); module layering and overall data flow are documented in [`docs/high-level-design.md`](high-level-design.md).

Sections 1–9 cover only the `%`-prefixed macro preprocessor; its behavior matches the implementation in `src/macro.c` and `src/preproc.c`. Since ADR-0260 each `--syntax` dialect owns one macro/expansion stage: the `%`-directive system — every `MK_*` kind in §2.1, including `MK_LAZY` from `%define`/`%idefine` — runs under `--syntax=nasm` (default: `%` preprocess → assemble in memory; `-E` expands only; `--no-preprocess` assembles pre-expanded text directly). `--syntax=masm` and `--syntax=asm86` run the MASM text preprocessor (`MACRO`/`REPT`/`IF`/`INCLUDE`). `--syntax=tatum` (the default) does not run the `%` preprocessor: it rejects `%` directives such as `%define` (`AS165`, pointing at `#` directives or `--syntax=nasm`), and instead has its own hygienic `#`-directive macro system (`#const`, `#var`, `#expr`, `#macro`, `#for`, `#while`, `#repeat`); its normative rules are in [`docs/syntax-v0.1.md`](syntax-v0.1.md), and §10 below is the design record behind it.

### 1.1 Macro Mechanisms by `--syntax` Dialect

Each dialect owns exactly one macro/expansion stage; the table below is a quick map. Sections 2–9 are the normative reference for the `%` dialect, [`syntax-v0.1.md`](syntax-v0.1.md) §4–§5 for the `#` dialect, and [`design-frontends.md`](design-frontends.md) §2.4 for the MASM text preprocessor; §11 and §12 below are this document's spec summaries for the MASM and `#` systems.

| `--syntax` | Macro definition | Call | Parameters | Repetition | Local labels | Text substitution |
| --- | --- | --- | --- | --- | --- | --- |
| `tatum` (default) | `#macro NAME(p) { … }` | `NAME(args)` | Named, with defaults and variadics | `#for` / `#while` / `#repeat` | `#local a, b` | `#const` / `#var` / `#expr` |
| `nasm` | `%macro NAME 1-2` … `%endmacro` | `NAME arg` | Positional `%1`, `%2`, … | `%rep` … `%endrep` | `%%label` / `%local` | `%define` / `%assign` / `%xdefine` |
| `masm` / `asm86` | `NAME MACRO p` … `ENDM` | `NAME arg` | Named, `:REQ` / `:=default` / `:VARARG` | `REPT` / `IRP` / `IRPC` / `WHILE` … `ENDM` | `LOCAL a, b` | `EQU` / `TEXTEQU` / `CATSTR` |

#### 1.1.1 `--syntax=tatum` (default) — hygienic `#` macros

Native `#` meta-statements expand in the executor; there is no separate text preprocessor. Parameter categories (`tokens` / `ident` / `value` / `stmt`, plus the operand checks `reg` / `mem` / `imm`) are validated at the call site, so a wrong argument shape fails at the macro call instead of surfacing as an obscure encoding error downstream.

**Scenario — constant/expression slots plus a per-operand-shape macro:**

```text
#const MAX = 8

#expr align_up(v: value, a: value) = ((v) + (a) - 1) & ~((a) - 1)

#macro push_all(regs: tokens) {
    #for (r in regs) { push r }
}

#macro load(dst: value, src: value) {
    #if is_reg(dst) && is_imm(src)
        mov dst, src
    #elif is_reg(dst) && is_mem(src)
        mov dst, src
    #endif
}

push_all([rax, rbx, rcx])   // push rax / push rbx / push rcx
load(rax, 1)                // mov rax, 1
load(rax, [rbp - 8])        // mov rax, [rbp - 8]
```

`#const`/`#var` bind values at expansion time, `#expr` evaluates at the call site, and `#macro` substitutes statements. Introspection builtins (`defined()`, `is_macro()`, `is_reg()` …) are listed in [`syntax-v0.1.md`](syntax-v0.1.md) §4.2.2; §12 below summarizes the spec and §10 is the design record.

#### 1.1.2 `--syntax=nasm` — `%` text preprocessor

The `%` preprocessor runs first, then the expanded text is assembled in memory (or emitted alone with `-E`). Sections 2–9 below are the full reference.

**Scenario — iterate a variable argument list with `%rep`/`%rotate`:**

```asm
%macro push_regs 1-*
    %rep %0
        push %1
        %rotate 1
    %endrep
%endmacro

push_regs rax, rbx, rcx   ; push rax / push rbx / push rcx
```

Single-line `%define`/`%xdefine`/`%assign` cover text and numeric substitution (§3); `%macro` covers multi-line bodies (§4); `%use <package>` loads the six built-in packages (§3.13).

#### 1.1.3 `--syntax=masm` / `--syntax=asm86` — MASM text preprocessor

Both dialects run the same MASM text preprocessor (`MACRO`/`REPT`/`IF`/`INCLUDE`). `asm86` is the frozen 16-bit subset for PC BIOS sources (ADR-0162); `masm` adds the full batch recorded in [`design-frontends.md`](design-frontends.md) §2.4.

**Scenario — a macro with defaults and a per-invocation local label:**

```asm
.model small
.code
load_pair MACRO a:=<7>, b:=<8>
    LOCAL skip
    mov ax, a
    mov bx, b
    jmp skip
    inc ax          ; never reached
skip:
ENDM

start:
    load_pair          ; mov ax, 7 / mov bx, 8
    load_pair 1, 2     ; mov ax, 1 / mov bx, 2
end start
```

`&` concatenates a formal with adjacent text (`mov &reg&x, v`), `!` escapes the next character, and `<>` takes text literally (commas inside do not split arguments). Textual equivalence uses `EQU`/`TEXTEQU`/`CATSTR`/`SUBSTR`/`SIZESTR`/`INSTR`; §11 below is the full spec.

## 2. Data Structures

### 2.1 `Macro`

| Field | Meaning |
| --- | --- |
| `name` | Storage key; the `i` variant has been lowercased |
| `decl_name` | Original spelling at declaration time, used by `%??` |
| `kind` | `MK_LAZY` / `MK_EAGER` / `MK_NUM` / `MK_MULTI` |
| `icase` | Whether matching is case-insensitive (`%idefine`, `%imacro`, etc.) |
| `recursive` | Whether recursion is allowed (`%rmacro`/`%irmacro`) |
| `nparams` | Number of formal parameters for a single-line macro; equals `max_params` for a multi-line macro |
| `paren_decl` | Whether `()` was written at definition time, determining zero-parameter function-like macros |
| `body` | Replacement tokens; empty for `MK_NUM` |
| `value` | Only for `MK_NUM`: the `int64` evaluated at definition time |
| `lines` / `n_lines` | Only for `MK_MULTI`: captured raw logical lines of the macro body |
| `min_params` / `max_params` | Only for `MK_MULTI`: actual-argument count range |
| `defaults` / `n_defaults` | Only for `MK_MULTI`: default values for optional arguments |

### 2.2 `MacroStore`

- Chained hash table with 1024 buckets and FNV-1a hashing.
- Keyed by `Macro.name`; case-sensitive and case-insensitive definitions share the storage key. For single-line macros and multi-line definitions with the same argument range, a later definition replaces an earlier one; multi-line macros may keep multiple overloads with non-overlapping argument ranges under one key.
- `ms_put` replaces an entry with the same key and reports whether replacement happened (used for single-line macro redefinition warnings).
- `ms_put_multi` handles multi-line macros: same key and same argument range replaces (`MS_PUT_REPLACED`); non-overlapping ranges append an overload (`MS_PUT_ADDED`); overlapping ranges return `MS_PUT_OVERLAP` with the conflicting existing range; a name (ignoring case) with inconsistent case sensitivity returns `MS_PUT_CASE_CONFLICT`.
- `ms_find_multi_args` selects a definition by actual argument count from the exact key and the `i` variant key, and returns the number of definitions with that name through `*n_defs` to distinguish "no matching overload" from "no definition".
- `ms_find` matches exactly; `ms_find_icase` hits only macros with `icase == true`.
- `n_icase` counts `i`-variant macros in the store; when it is 0, insensitive lookup is skipped to avoid a lowercasing comparison for every identifier. Removing or replacing the last `i` variant brings the count back to zero.
- `PP` holds two independent `MacroStore`s: `macros` for single-line macros and `mmacros` for multi-line macros. Their key spaces do not affect each other.
- Insensitive lowercasing prefers a 128-byte stack buffer and only allocates on the heap for very long names.
- `ms_remove` first tries an exact match, then an insensitive match; all overloads of the matched multi-line macro name are deleted.

### 2.3 Namespaces

- `%define`/`%xdefine`/`%assign` and string macro directives use the single-line store `macros`; `%macro`/`%imacro`/`%rmacro`/`%irmacro` use the multi-line store `mmacros`. Definitions with the same name may exist in both namespaces at once without overriding each other or producing redefinition warnings.
- Expansion and invocation select a namespace by position: single-line expansion only looks in `macros`; a leading identifier is first resolved as a multi-line macro call (look in `mmacros`), then falls back to single-line expansion if no match.
- `%ifdef`/`%ifndef` treat a hit in either namespace as defined; `%ifmacro`/`%ifnmacro` check only the multi-line namespace, where any overload counts as defined.
- `%undef` deletes same-name definitions in both namespaces (all overloads for multi-line macros) and warns when neither contains the macro. `%unmacro` and `%unimacro` delete only multi-line macro definitions (including all overloads) and warn when none is found; the two forms have identical semantics. **Argument count does not participate in locating the definition** — after `%macro d 1-2`, `%unimacro d 0` still removes it (NASM-measured, ADR-0076 D6).
- Within one namespace, single-line redefinitions report a warning and replace the old definition; multi-line macros overload by argument range, and only identical ranges count as redefinitions to be replaced (see §4.2).
- Directive names themselves are case-insensitive; macro names are case-sensitive except for `i` variants. `%pop NAME` is the notable exception, comparing context names case-insensitively (§3.12.1).

## 3. Single-Line Macros

### 3.1 Definition-Time Processing

- `MK_LAZY` (`%define`/`%idefine`): store the macro body as written.
- `MK_EAGER` (`%xdefine`/`%ixdefine`): expand the body at the definition point and store the result.
- `MK_NUM` (`%assign`/`%iassign`): expand and evaluate to an `int64` at the definition point, store only the value, and expand as a decimal literal when invoked. **No exceptions** — character constants are integers packed little-endian in 1..8 bytes (`'ab'` → 25185), so `%assign ch 'ab'` stores 25185 and expands to `db 25185` (ADR-0051 D1).
- When a character constant is folded, emit one warning **at the definition point**, pointing to the correct way to write a string macro (ADR-0051 D2):

  ```
  test.asm:1: warning: character constant 'ab' folded into 25185 in
               '%assign ch'; use %define for a string macro
  ```

  The criterion is: **the body is exactly one character-constant token, and its decoded length is ≥2 bytes**. An expression such as `'ab' + 0` is an evaluation intent and is not warned about; a single-byte constant (`'A'`) is also not warned about — folding it into a character code loses no information, and the advice to "use a string macro" would be wrong here (`%define K 'A'` followed by `db K` still emits `41`) (ADR-0068 D9). The warning does not stop the build. Escapes belong only to backticks (ADR-0069): `%assign NL` with a backquoted constant `` `\n` `` folds to 10 and `db NL` emits `0A`; whereas `%assign BS '\n'` is **two bytes** (`5C 6E` = 28252), triggers `PP027`, and the message points to backticks instead (single quotes do not process escapes).
- Therefore `%assign ch 'ab'` followed by `db ch` reports `value 25185 out of range for db` (ADR-0031 D2, non-silent code emission), while `dw`/`dd`/`dq ch` still emit the character bytes (`61 62`, zero-extended to the element width for the latter two), matching NASM. To emit the characters byte by byte, use `%define ch 'ab'` or `db 'ab'` directly. NASM's `%assign` path likewise folds to 25185 but warns and truncates at `db` — that is a pre-existing deviation of this project, not introduced here.
- This contract is pinned by **end-to-end** cases (`golden_assign_charconst_db`): the preprocessor first produces intermediate text containing `db 25185`, then lang is required to reject it with `AS023` and leave no artifact. The positive case `golden_assign` deliberately **does not contain a bare `db ch`** — that would pin an intermediate artifact that downstream must reject into the expected file and make the expectation itself unassemblable; only the legal `dw ch` form remains there (consistent with the element width, which can hold the folded value).
- "What bytes are actually emitted after folding to 25185" is asserted by another **real assembly** end-to-end case `golden_assign_charconst_bytes`: the `%assign` folded value written back via `dw`/`dd`/`dq`, the `db 'ab'` string path, and the `%define` string macro all yield the same character bytes (zero-extended when width > 1). The previous case only compares intermediate text; bytes can only be verified by running lang — hence it also **does not contain** `db ch & 0xFF`: that keeps only the low byte `61` and drops `'b'`, duplicating the `trunc`/mask unit tests and, as a positive sample, obscuring the equivalence that should actually be checked.
- Length checking is performed by expression evaluation: a character constant longer than 8 bytes (`'abcdefghi'`) reports `character constant too long (max 8 bytes)`; NASM only warns and keeps the first 8 bytes. Double-quoted strings in expressions are rejected as well.

Comments in the body and anything after `%dnl` are discarded at definition time; `%N` is converted into argument tokens at this stage and N is checked against the number of formal parameters. Names in the formal parameter list are also validated and substituted at this point: a `TK_IDENT` token in the body whose text exactly matches a formal parameter name (case-sensitive) is converted into an argument token; string constants and `%name` tokens do not participate in matching. Duplicate formal parameter names are an error. Formal parameter names are not retained when the body is stored.

### 3.2 Invocation Recognition

- Declared without parentheses (`%define NAME ...`): a bare occurrence of the macro name is an invocation.
- Declared with parentheses (`%define NAME(p1,...)` or `%define NAME()`): an invocation requires an immediately adjacent `(` with no whitespace; otherwise the occurrence is kept literally and no error is reported.
- The number of actual arguments must match the declaration, otherwise an error is reported.

### 3.3 Actual Argument Processing

- Actual arguments are split at top-level commas; commas inside parentheses are not split. Single-line macros do not track brackets `[]` (multi-line macro invocations track both `()` and `[]`).
- Braces `{...}` are used for grouping: internal commas are not split, and the braces themselves are stripped.
- Each actual argument is **recursively expanded independently before substitution** (m4-style pre-expansion). At this point the invoked macro has not yet been pushed onto the expansion stack, so an argument may invoke that macro again.
- `%0` is the number of actual arguments; `%1..%N` and formal parameter name references are token clones of the corresponding arguments, with the first token inheriting the whitespace and column number from the invocation site. Formal parameter names have already been converted into the same argument tokens as `%N` at definition time, so both forms behave identically.
- Explicit empty arguments count: `(a,)` has 2, `(a,,c)` has 3. **The meaning of `()` depends on the macro itself**: for `%define f()` it is a zero-parameter function-like macro and `f()` has 0 actual arguments; for a single-line macro with more than zero formal parameters, `f()` is **one empty argument** (NASM behavior; measured: `%define q(a,b)` plus `q()` reports "exists, but not taking 1 parameter"). Whether an argument is "non-empty" must be checked explicitly with `%ifempty`/`%ifnempty`; `%0` does not distinguish.

The concrete argument decomposition algorithm is implemented by `parse_args` (single-line macro invocations, `src/preproc.c`); multi-line macro invocations use `split_args` with the same rules. Decomposition is not simply "split on commas" but maintains two counters:

- `depth`: tracks nested parenthesis level. `parse_args` starts at `1` after entering the left parenthesis of the macro call; single-line macros track only `()`, while `split_args` for multi-line macros tracks both `()` and `[]`.
- `brace`: tracks nested `{...}` level.

Only a **top-level comma** with both `depth == 1 && brace == 0` is an argument separator (`split_args` operates on a token stream without the outer parentheses, so its condition is `depth == 0 && brace == 0`). The three bracket kinds differ as follows:

| Symbol | Retained inside argument | Effect |
| --- | --- | --- |
| `(` | Retained, `depth++` | Ordinary nested parentheses; commas inside are not split |
| `)` | Retained, `depth--` | Same as above |
| `{` | Stripped (not added to argument), `brace++` | Pure grouping: bundle comma-containing content into one argument |
| `}` | Stripped (not added to argument), `brace--` | Same as above |

> Note: single-line macro `parse_args` tracks only `()` and not `[]`; multi-line macro `split_args` additionally tracks `[]` (`[` and `]` are retained in the argument and affect `depth`).

Key code in `parse_args` for bracket and comma handling:

```c
if (t->kind == TK_PUNCT && strcmp(t->text, "{") == 0) {
    brace++;
    have_any = true;
    continue; /* braces stripped */
}
if (t->kind == TK_PUNCT && strcmp(t->text, "}") == 0 && brace > 0) {
    brace--;
    have_any = true;
    continue; /* braces stripped */
}
if (t->kind == TK_PUNCT && strcmp(t->text, ",") == 0 &&
    depth == 1 && brace == 0) {
    /* top-level comma: split arguments */
    ...
}
tv_push(&cur, tok_clone(t)); /* all other tokens, including commas inside braces, go into the current argument */
```

Step-by-step decomposition of `AREA(1 + 2, {3, 4})`:

| Step | Token read | State change | Current argument content |
| --- | --- | --- | --- |
| 1 | `(` | Enter macro call, `depth=1` | — |
| 2 | `1` `+` `2` | Ordinary tokens, pushed | `1 + 2` |
| 3 | `,` | `depth==1 && brace==0` → split | Argument 1 = `1 + 2`, start new argument |
| 4 | `{` | `brace=1`, stripped | (empty) |
| 5 | `3` `,` `4` | `brace==1`, comma not top-level → all pushed (comma retained) | `3 , 4` |
| 6 | `}` | `brace=0`, stripped | `3 , 4` |
| 7 | `)` | `depth=0`, done | — |

The result is two arguments: `1 + 2` and `3 , 4` (the braces are stripped and the internal comma is retained as an ordinary token inside the argument). Braces are useful for bundling comma-containing content into one argument: `AREA(1 + 2, 3, 4)` splits into three arguments, whereas the second argument of `AREA(1 + 2, {3, 4})` is the complete `3, 4`. Because braces are stripped (`continue` rather than `tv_push`), the macro body receives arguments without `{` `}`.

### 3.4 Expansion and Rescanning

The expansion engine works by **fixed-point rescanning**:

1. Clone the replacement body, push it onto the stack, and recursively expand the clone.
2. Replace the original invocation span with the expansion result.
3. Advance the scan position past the fully expanded replacement span to avoid infinite rescanning.

Special case: if the last token of the replacement body is a function-like macro and the original source has an immediately adjacent `(` with no whitespace, rescan from the start of the replacement to cover "macro alias followed by invocation parentheses".

After all replacements are complete, the output is rendered as text (see section 8 of [`docs/keywords.md`](keywords.md) for whitespace normalization).

### 3.5 Self-Recursion Protection

- During expansion the current macro is pushed onto `exp_stack`; if its name is hit again while rescanning its own result, expansion is skipped and the token is emitted literally. Thus `%define foo foo` does not loop forever.
- Single-line macro expansion and multi-line macro/`%rep` execution share a depth limit (built-in default `TATUM_DEFAULT_MAX_DEPTH = 256`, adjustable with config key `max-depth` or command-line option `--max-depth`); exceeding it is an error.

### 3.6 Rationale for `%0`

`%0` denotes the number of actual arguments rather than a separate built-in name such as `%argc`, for the following reasons:

- **Uniform indexing mechanism**: `%1..%N` reference the Nth argument and `%0` references "slot 0" — a slot whose content is fixed to the argument count. Inside a macro body the user only needs to remember one rule: "a number after `%` is an argument index." No reserved word or second counting syntax is introduced.
- **Cognitive compatibility with NASM**: NASM has the same `%0` semantics, so users familiar with NASM have zero learning cost. Tatum differs in that the whole digit string after `%` is one argument token (§3.1), so `%12` is the 12th argument with no need for NASM's `%{10}` disambiguation. The local-label-prefix meaning of `%00` only applies inside multi-line macro bodies (the substitution table in §4.3 matches before numeric indices); in a single-line macro body `%00` is parsed as a pure numeric index 0, identical to `%0`.
- **Counting basis = padded argument count** (ADR-0076 D3, NASM semantics): a multi-line macro first pads arguments to `min + number of defaults` (truncated to `max`), and `%0` takes the padded count — `%macro r 1-3 7` invoked as `r 5` gives `%0` = **2**, whereas `%macro r 1-3` (no defaults) invoked as `r 5` gives 1. Explicit empty arguments still count (§3.3); the greedy form (`1+`) is not padded and `%0` is always `min`. `%0` does not change with `%rotate` (§4.5). The argument count is a fact at invocation time and a constant of the macro frame; rotation only changes what `%1..%N` point to. If `%0` changed with rotation, the idiom of iterating arguments with `%rep` + `%rotate` + `%exitrep` would lose its termination basis.
- **Trade-off**: `%0` provides only the count; per-argument processing requires `%rep`/`%rotate` (§4.5, §5). GAS `.macro` and MASM macros have no equivalent built-in (GAS can only borrow the `\@` unique-sequence trick), showing this is an optional convenience rather than a necessity of macro languages.

### 3.7 Whitespace Handling for Empty Macros

When a macro body is empty (for example `%define EMPTY` in `tests/golden/cases/define_basic.asm`), expansion deletes the invocation token along with its text, but whitespace is not owned by the macro: every token carries its own leading whitespace (`sp_before`/`sp_count` and the original whitespace text `ws`), and only the token itself is removed. Leading whitespace of an empty macro is handled as follows:

- Default (`empty-ws=keep`): if the invocation token has leading whitespace and another token follows, the leading whitespace is merged into the next token — whitespace text is concatenated in original order and whitespace counts are summed ("no bytes lost by default").
- `empty-ws=drop`: only when the following token also carries whitespace, the following whitespace is deleted and only the invocation token's leading whitespace is kept; all other cases behave like `keep`.
- An empty macro at end of line has no following token, so its leading whitespace disappears with the macro.

Using `%define EMPTY` as an example, the outputs for various combinations are:

| Input | keep (default) | drop |
| --- | --- | --- |
| `db EMPTY 7` (one space before and after) | `db  7` (two segments combined) | `db 7` |
| `db  EMPTY 7` (two before, one after) | `db   7` | `db  7` |
| `db EMPTY  7` (one before, two after) | `db   7` | `db 7` |
| `db EMPTY,7` (leading whitespace only) | `db ,7` | `db ,7` |
| `db ,EMPTY 7` (following whitespace only) | `db , 7` | `db , 7` |
| `db EMPTY` (end of line, leading whitespace only) | `db` | `db` |
| `db<TAB>EMPTY<SP>7` (leading TAB, following space) | `db<TAB><SP>7` | `db<TAB>7` |

Design rationale:

- **keep as default** follows "no bytes lost by default": after empty-macro deletion the total amount of whitespace is unchanged and whitespace on both sides is concatenated in original order. The cost is a visual double space — `db  7` looks like a mistake but is actually a faithful preservation of two whitespace segments.
- **drop targets modifier-placeholder usage**: when a macro used as an optional modifier is deleted, adjacent tokens should return to single-space separation rather than leave a double space; configure `empty-ws=drop` explicitly in that case (covered by the `empty_ws_keep`/`empty_ws_drop` cases of `tests/golden/cases/empty_ws.asm`).
- The difference is only visible under `whitespace=preserve` (the default): under `normalize` rendering, whitespace between tokens is normalized to a single space, so keep and drop produce the same result (the option is still accepted so scripts can pin the configuration).

### 3.8 Self-Name, Conditional Comma, and Indirect Reference (NASM dialect)

The following four forms are byte-for-byte aligned with NASM 3.02 under `--syntax=nasm` (ADR-0075), with **the same behavior for single-line and multi-line macros**:

| Form | Semantics |
| --- | --- |
| `%?` / `%*?` | Name spelling at invocation (`%*?` is the historical spelling before 2.15.04, synonymous with `%?`) |
| `%??` / `%*??` | Name spelling at declaration (stored in `Macro.decl_name`) |
| `%,` | Emit a comma only if the immediately following formal argument expands to **non-empty** |
| `%[...]` | Macro indirect reference: the brackets are **fully expanded**, then the text is used as the macro name |

The `%?` family also works in single-line macros (earlier documentation saying it is "only meaningful in multi-line macro bodies" is obsolete). Lexically `?` is not an identifier start character, and `%*?` is emitted as separate pieces (`%` + `*` + `?`, with `%*??` further split into two `?` tokens), so they are combined into one `TK_MREF` **while building the macro body**, with semantics delegated to `substitute_args`; `%,` is likewise combined into `TK_MREF ","` while building the body.

The contents of `%[...]` are **fully expanded**, not substituted only once — evidence from measurements:

| Definition | Expression | NASM result |
| --- | --- | --- |
| `%define n bar`, `%define bar 7` | `%[n]` | `7` |
| `%define name bar`, `%define foo_bar 22` | `%[foo_%[name]]` | `22` |
| plus `%define n bar`, `%define bar 7` | `%[foo_%[name]]` | `foo_7` (undefined symbol) |

The third row is decisive: under "single-level substitution" the inner part would yield `bar` and produce `foo_bar`; NASM produces `foo_7`, showing the inner part is also fully expanded. If the expansion result is not a macro name, it is **used directly as content** (`%[bar]` with `bar` expanding to `7` yields `7`). An unclosed bracket reports `PP076`.

### 3.9 Aliases and Clearing (NASM dialect)

| Directive | Semantics |
| --- | --- |
| `%defalias NAME TARGET` / `%idefalias` | Record an alias, **without copying the macro body**: expansion redirects to TARGET's **current** definition |
| `%undefalias NAME` | Delete only the alias; ordinary macros and multi-line macros are unaffected |
| `%ifdefalias` / `%ifndefalias` (including `%elif…`) | Recognize aliases only (ordinary macros do not count) |
| `%aliases on` / `%aliases off` | Global switch; when off, aliases are treated as undefined and left verbatim in the output |
| `%clear` | Clear the **single-line macro** table (including aliases); multi-line macros are untouched |
| `%clear defalias` | Clear aliases only |
| `%defstr` / `%idefstr`, `%deftok` / `%ideftok` | Case-insensitive variants of the string macro directives |

Alias resolution goes through `macro_resolve()`: follow `Macro.target` to the entry that actually carries the body, and break cycles with the expansion stack (`exp_push`/`exp_pop`) plus a step limit of 64. Because the body is not copied, if TARGET is later `%undef`ined or redefined, the alias **changes with it**:

```
%define real 9
%defalias al real
%undef real
%define real 5
db al          ; NASM and tatum both emit 5
```

### 3.10 Preprocessor Functions (NASM dialect, ADR-0077)

The 26 functions in manual section 5.5 are essentially **built-in single-line macros**: they expand to strings from their actual arguments and can be used anywhere single-line macro expansion happens. They therefore share the same expansion loop as user single-line macros (the `%name` branch of `pp_expand()` plus a dispatch table) and do not go through the expression parser.

Invocation requires an immediately adjacent `(` with no whitespace; without `(` the form is passed through literally. Argument splitting reuses `parse_args()`: `{}` stripped, top-level comma splitting, balanced parentheses (exactly NASM's rules for function arguments). Function names are case-insensitive (`%EVAL` and `%eval` are equivalent).

| Group | Functions | Notes |
| --- | --- | --- |
| Numeric | `%abs` `%eval` `%hex` `%count` `%find` `%findi` `%strlen` `%ord` `%limit` | `%abs` uses unsigned magnitude (`INT64_MIN` has no sign); `%hex` emits lowercase `0x`; `%eval` joins multiple arguments with commas |
| String | `%str` `%substr` `%strcat` `%hs2b` `%b2hs` `%chr` `%num` `%tok` | `%chr` takes mod 256; `%b2hs` is lowercase; `%num` see below |
| Selection/empty | `%sel` `%cond` `%selbits` `%null` `%map` | Only the selected argument is expanded |
| Environment/file | `%env` `%realpath` `%pathsearch` `%depend` | see below |
| Predicates | `%is*()` (26 functions) | see §3.10.3 |

#### 3.10.1 Defaults and Laziness

- `%substr()` has a default length of **`-1`** (to the end of the string), while the **directive** `%substr` has a default length of `1` — the two conventions coexist and must not be unified.
- `%ord()` has a default length of **`1`** (opposite to `%substr`), with a 1-based index and `start ≤ 0` treated as 1.
- `%null()` arguments are **neither expanded nor emitted**; `%sel`/`%cond`/`%selbits` expand only the selected one; `%find`/`%findi` stop on the first match.
- **`%count` performs only `%[...]` indirect expansion**; it does not expand single-line macros or nested function calls:

  ```
  %define L a,b,46
  db %count(L)             ; 1
  db %count(%[L])          ; 3
  db %count(%count(1,2,3)) ; 1 (the inner call is not evaluated at all)
  db %count()              ; 1 (an empty argument list is one empty argument)
  ```

- **An empty expansion leaves no token** (`%sel` out of range, `%null`, `%!NAME` not found); the leading whitespace of the replaced token is handed to the following token: `db %sel(0,x), 3` → `db , 3` (not `db, 3`). The same applies to non-empty expansion, where the receiver is the first token of the new segment — missing this yields glued output like `db,` or `dbhi` (ADR-0077 D3.1).

#### 3.10.2 `%num` and `%limit`

`%num(value[, digits[, base]])`: the first argument is encoded as an **unsigned 64-bit** value. When `digits` is negative (including omitted and `0`), the natural length is used; when positive, shorter values are left-padded with `0` and longer values keep only the **last** `digits` digits (maximum 255). `base` is `2..64`; negative values recognize only `-2/-8/-10/-16` (prefixing `0b/0q/0d/0x` respectively). The 64-character alphabet is `0-9 a-z A-Z @ _`.

`%limit(name[, which])` follows Tatum's `--max-*` convention; only `rep` shares NASM's name, semantics, and default:

| Key | Corresponding option | Default |
| --- | --- | --- |
| `rep` | `--max-rep` | 1000000 |
| `macro-levels` | `--max-depth` | 256 |
| `include` | `--max-include` | 64 |

`which` is `current` (default), `reset`, `default`, or `maximum`; there is no `%pragma limit` yet, so `current == reset`. An unknown key returns `0` (`errors` is also unknown: `--max-errors` applies only to the lang stage).

#### 3.10.3 The `%is*()` Predicate Family

Every `%if` variant has a corresponding function (including the `%isn*` negative forms), expanding to `1`/`0` and usable anywhere in source. The forms implemented in Tatum are the ones whose `%if` conditions are already supported:

```
%is %isn %isdef %isndef %isdefalias %isndefalias
%isidn %isnidn %isidni %isnidni %isid %isnid
%isnum %isnnum %isstr %isnstr %istoken %isntoken
%isempty %isnempty %isctx %isnctx %isenv %isnenv
%ismacro %isnmacro
```

The implementation builds a token stream shaped as "directive + arguments" and feeds it to the **same** evaluator used by `%if`, so `%isidn(a,a)` and `%ifidn a,a` cannot drift. Both `%ifnum` and `%isnum` recognize integer constants with `+`/`-` signs (`%isnum(-12)` is 1).

`%isdef(%strlen)` is `1` and `%isdef(strlen)` is `0` — preprocessor functions live in the `%`-prefixed namespace and a bare identifier does not count.

Not implemented (pending upstream features): `%isdirective`/`%isndirective` (needs `%ifdirective`), `%isusable`/`%isusing` (needs `%use`), `%isfile`/`%isnfile` (needs `%iffile`).

#### 3.10.4 Environment and Files

| Function | Convention |
| --- | --- |
| `%env(name[, default...])` | Variable exists → quoted value; does not exist → extra arguments verbatim (possibly several); neither → empty string |
| `%!NAME` | Variable value lexed into tokens and inserted; variable missing → warning `PP085` + empty expansion |
| `%realpath(s)` | File exists → absolute path, otherwise verbatim (**does not** search include paths) |
| `%pathsearch(s)` | Searches **only include paths** (not the source file directory and not CWD), returns verbatim if not found |
| `%depend(s)` | Register in the dependency table and return verbatim |

#### 3.10.5 Formal Parameter Declaration Modifiers (`%define`)

The three modifiers in manual section 5.3.1 are implemented literally in Tatum (`Macro.param_mod` holds one byte per formal parameter in order):

| Form | Semantics |
| --- | --- |
| `%define f(&x)` | Actual argument is **expanded and then turned into a quoted string**; if the argument is already a string, quote it again |
| `%define f(&&x)` | Same as above, but do not requote when the argument is already a string |
| `%define f(!x)` | Do not strip whitespace and braces (Tatum always strips during argument collection; this bit is currently a placeholder) |
| `%define f(a+)` | Greedy: the last formal parameter absorbs remaining arguments (joined with commas) |

The `&` convention is easy to misread as "just require expansion"; measurements show it can silently emit wrong bytes:

```
%define p(x) x      db %map(p,1,2,3)   →  01 02 03 (numeric)
%define q(&x) x     db %map(q,1,2,3)   →  31 32 33 ('1','2','3')
```

### 3.11 Miscellaneous Directives (NASM dialect, ADR-0078)

#### 3.11.1 `%ifdirective` / `%iffile` and Their `%is*()`

| Directive | Test | Notes |
| --- | --- | --- |
| `%ifdirective <name>` | Whether the name is a preprocessor directive or assembler pseudo-opcode **supported by this implementation** | Preprocessor directives require `%`, pseudo-opcodes use the bare name; only the first token is inspected |
| `%iffile "<path>"` | Path exists and is a regular file | Argument **must** be a quoted string; **does not search** include paths (wrap with `%pathsearch()` to search) |

Both can be written as `%is*()` functions (`%isdirective(name)`, `%isfile("p")`) and negative forms (`%ifndirective`, `%isnfile`, etc.), and both have `%elif…` variants. Quoted strings are decoded before testing, so `%ifdirective "%ifndef"` is equivalent to the unquoted form.

`%ifdirective` answers **Tatum's capability**, not a copied NASM table:

```
%ifdirective %define     ; 1
%ifdirective db          ; 1 (assembler pseudo-opcode, bare name)
%ifdirective mov         ; 0 (an instruction, not a pseudo-opcode)
%ifdirective %use        ; 1 (%use has been implemented since TC-117)
%ifdirective align       ; 1 (tatum treats it as a pseudo-opcode; NASM says 0 because it is a stdmac macro)
%ifdirective default     ; 1 (default rel|abs has been implemented since TC-119)
```

#### 3.11.2 `%note`, `%pragma`, `%line`

- `%note <message>`: writes one line **only to the listing** (neither console nor error output). Unquoted messages have single-line macros expanded; with no `-l` it is a pure no-op. Tatum renders it only in the **preprocessor listing** (`-E` with `-l` under `--syntax=nasm|masm|asm86`), not in the assembler listing (ADR-0078 D4).
- `%pragma <namespace> <directive> [args…]`: **an unknown pragma is not an error** and is silently ignored. Implemented: `ignore` (always ignore), `preproc sane_empty_expansion` (accounting only), `limit <key> <value>` (`rep`/`macro-levels`/`include`; the value must be decimal, with 0 meaning unlimited).
- `%line n[+m] [file]`: changes the line number and file name used for reporting, **without affecting bytes**. `n` is the line number corresponding to this line; each subsequent line adds `m` (default 1; `+0` keeps the same number); `n` may be 0. Scope is the current file (restored when `%include` enters a new file). The assembler listing and line markers follow it, but **diagnostics from the text-preprocessor pipeline still use intermediate line numbers** (BUG-025, unfixed).

### 3.12 Context-Local Names and Stack Frames (NASM dialect, ADR-0079)

#### 3.12.1 `%$name` / `%$$name`

Every context pushed by `%push` has its own **local namespace**:

| Form | Meaning |
| --- | --- |
| `%$name` | Local name of the top context (first level up) |
| `%$$name` | One more level up (second level), and so on — the number of `$` characters is the level count |

A local name has two identities, resolved by "look for a local macro first":

```
%push c
%define %$loc 4      ; define a local single-line macro on this level (case-sensitive)
db %$loc            ; → db 4
%$val equ 7         ; no local macro %$val defined: treated as an identifier
db %$val            ; → db ..@1.val
%pop
```

- When no local macro matches, the name degrades to the identifier `..@<context-number>.<name>`. The number is a **creation sequence** (globally monotonically increasing, incremented once per `%push`, never reused on pop), distinct from the macro invocation sequence used by `%%label`/`%local`.
- Local macro names are **case-sensitive** (`%$Loc` and `%$loc` are unrelated), while `%pop NAME` compares context names **case-insensitively**, and a name mismatch **does not pop the stack** (only an error is reported); otherwise subsequent `%$name` references would be shifted.
- `%push` / `%repl` may omit the name (anonymous context), and `%pop` may also omit it; when omitted, `%ifctx a` is always false.
- Using `%$name` with no `%push` reports `PP090`; more `$` characters than the stack depth reports `PP091`.

#### 3.12.2 `%stacksize` / `%arg` / `%local NAME:SIZE`

These three are TASM-style stack-frame helpers: **they only define names and emit no code**, and are independent of `bits` (the state is global and remains valid after `%pop`):

| Model | Alignment granularity | Base register | First argument |
| --- | --- | --- | --- |
| `flat` | 4 | `ebp` | `ebp+8` |
| `flat64` | 8 | `rbp` | `rbp+16` |
| `small` | 2 | `bp` | `bp+6` |
| `large` | 2 | `bp` | `bp+4` |

```
%stacksize flat
%arg a:word, b:dword      ; a ≡ (ebp+8), b ≡ (ebp+12): aligned to 4-byte stack slots
%arg c:oword              ; c ≡ (ebp+16), step 16
mov eax, [a]              ; → mov eax, [(ebp+8)]
```

- Each name is defined as a **global** single-line macro (still visible after `%pop`) whose expansion is `(register±offset)`, so brackets must be supplied by the user.
- `%local NAME:SIZE` uses a **negative** offset and **accumulates** `%$localsize` at the end of the directive (`%$localsize = current total + old value`), so `%$localsize` must first be initialized to 0 in the current context:

```
%push f
%assign %$localsize 0
%stacksize flat
%local t:dword            ; t ≡ (ebp-4), %$localsize becomes 4
%local u:word             ; u ≡ (ebp-8)
%pop
```

- `%local` has two meanings, distinguished by **whether a colon follows the first name**: with a colon it is the TASM local variable described here; without one (`%local a, b`) it is a **macro-local label** from §4.9. NASM 3.02 reports a syntax error for the latter (it only accepts `%%foo`); Tatum keeps the older form, an intentional deviation (ADR-0079 D5).
- Size names accept only `byte`/`word`/`dword`/`qword`/`tword`/`oword`/`yword`/`zword`; other names report `PP096`; a missing structure (missing name/colon/type) reports `PP095`; an invalid `%stacksize` model reports `PP094`; `%local` without `%$localsize` reports `PP097`.

### 3.13 Standard Macros (NASM dialect, ADR-0080)

The `__?…?__` family consists of **parameterless built-in macros** (alongside `__FILE__`), is case-sensitive, and works with `%ifdef`/`%undef` automatically. Common value shapes among the 27 names:

| Shape | Macros | Notes |
| --- | --- | --- |
| Numeric | `LINE` / `BITS` / `PASS` | `PASS`: 3 during preprocessing, 2 during the final assembly pass |
| Quoted string | `FILE` / `DATE` / `TIME` / `NASM_VER` | Tatum's `FILE` uses backticks (same `db` bytes, different `%defstr` text) |
| Bare identifier | `PTR` / `OUTPUT_FORMAT` / `NASM_MAJOR` etc. | `db __?OUTPUT_FORMAT?__` is therefore not a data string |
| Token sequence | `SECT` / `DEFAULT` / `NASM_LIMITS` | `SECT` defaults to `[section .text]` |

- `__?LINE?__` takes the line of the **token**: inside a multi-line macro body it is the definition-site line, unlike `__LINE__` (the invocation site).
- `__?SECT?__` is updated only by a **bare** `section NAME`, not by `[section NAME]`; Tatum has no `segment`/`absolute` directives.
- The version family reports the **dialect compatibility level 3.02** (`__?NASM_VER?__` = `"3.02"`, MAJOR 3, MINOR 2, `VERSION_ID` = `0x03020000`), not Tatum's own version; `__?NASM_LIMITS?__` uses the same source as `%limit` and reports Tatum's own limit names.
- Known deviations: under `-E`, `BITS`/`PTR` reflect `[bits]` (NASM always says 16); Tatum does not support `[default]`, so `DEFAULT` always reports the default string; `SOURCE_DATE_EPOCH` has no effect.

Three assembler-side standard macros (recognized only under `--syntax=nasm`):

```
struc pt, -40        ; pt = pt.x = -40, pt_size = 4; the comma-less form is still rejected
 .x resd 1
endstruc
db 1
alignb 4             ; pad with 0 → 01 00 00 00; inside struc only the absolute offset advances
sectalign 16         ; monotonically raise section alignment, emit no bytes; on/off only toggles the flag
```

`alignb` reuses `align`'s argument checks (`AS132`–`AS136`); a missing, non-constant, or non-positive-power-of-two alignment value for `sectalign` reports `AS248`.

### 3.13 Standard Macro Packages `%use` (ADR-0081, TC-117)

`%use <package>` loads NASM 3.02's six built-in macro packages; package names are case-insensitive and may be bare or quoted. **Package source is compiled into the binary**; pointing `-I` at a directory will not switch to file-based loading, which intentionally distinguishes it from `%include`. Repeated loading has no side effects; an unknown package reports `PP099`.

| Package | Typical use | Additional notes |
| --- | --- | --- |
| `altreg` | `mov r0l, r3h` | Numeric register aliases |
| `smartalign` | `align 16` | Overrides built-in `align`, emits multi-byte NOPs by mode |
| `fp` | `dd float32(1.5), float32(Inf)` | `floatize` emits the integer bit pattern; `bf16` is a multi-line macro |
| `ifunc` | `dd ilog2(8)` | Four non-power-of-two conventions in `ilog2e/w/f/c` |
| `masm` | `mov eax, dword ptr foo` | Swallows `flat:`; the package's internal `default rel` is swallowed only at load time, while user-side support came with TC-119 |
| `vtern` | `vpternlogd xmm1,xmm2,xmm3,0xaa` | `%?` self-name calls a real instruction of the same name without recursion |

Capability predicates are decided by the **package table** and **this file's load state**, not by whether a macro is defined:

```
%ifusable fp        ; 1 (this version has the fp package)
%ifusing  fp        ; 0 (this file has not used it yet)
%use fp
%ifusing  fp        ; 1
db %isusable(fp), %isusable(nope), %isusing(fp), %isnusing(fp)   ; 1,0,1,0
```

Negative/elif forms `%ifnusable`/`%ifnusing`/`%elifusable`/`%elifnusing` and function forms `%isnusable()`/`%isnusing()` come from the same source. Non-definition lines in package source do not enter `-E` output or the listing; `%unmacro`/`%unimacro` are silent for undefined macros during loading.

The `__USE_<PKG>__` alias target injected by `macros.pl` has one fewer underscore; this is NASM's own typo. Follow it: after `%use fp`, `%ifdef __?USE_FP?__` is true and `__USE_FP__` is false. Do not "fix it casually" or user branches will change silently.

`%[...]` in `smartalign` glued directly to an identifier (such as `__?ALIGN_%[__?BITS?__]BIT_GROUP?__`) is handled by "glue the complete name first, then expand"; `%assign` can read `$`/`$$` before assembly, where `$$` is 0 under the flat `bin` model. The `..@N.name` local labels produced by the preprocessor are scanned as whole tokens in both dialects and cannot stall the lexer loop on zero-length tokens.

## 4. Multi-Line Macros

### 4.1 Definition Capture

- `%macro`/`%imacro`/`%rmacro`/`%irmacro` all end with `%endmacro`.
- At definition time, all logical lines between the two directive lines are captured as a lexical block; same-name nesting is paired by level, and all four forms count toward the level.
- The directive lines at both ends are not part of the body and produce no output.

### 4.2 Invocation and Parameters

- An invocation is at the start of a line with the macro name as the first token; a leading label chain is also allowed (consecutive `label:` or `label::`), with each label emitted on its own line at the invocation site, followed by expansion of the macro body, matching NASM's "labels on macro calls" semantics. If no multi-line macro matches after the label chain, the whole line is processed as an ordinary line. Actual arguments are separated by top-level commas; commas inside `()` and `[]` are not split, and braces are used for grouping.
- The formal parameter specification accepts four shapes (ADR-0076 D1): `3` (exact), `1-3` (range), `1-*` (no upper bound), and `1+` (**greedy**, no upper bound with the last formal parameter absorbing remaining arguments). With `1+`, calling `g 1,2,3` makes `%1` = `1,2,3` (one argument) and `%0` = 1; with `2+`, calling `t 1,2,3,4` makes `%1` = `1`, `%2` = `2,3,4`, `%0` = 2. Greedy forms do not participate in default padding. `0+` is NASM's degenerate form and reports `PP012`.
- Definitions with the same name are overloaded by argument range: identical ranges are treated as redefinitions and replaced; non-overlapping ranges coexist; overlapping ranges are an error at definition time (`overlaps existing definition`), so at most one definition can match at invocation. Overloads of the same name must agree on case sensitivity.
- Invocation selects the overload by actual argument count: with no match, a single definition uses the `expects ... argument(s)` diagnostic and multiple definitions report `no overload of macro ... accepts ... argument(s)`.
- At invocation the argument list is padded to `min + number of defaults` (then truncated to `max`): the kth default argument is `defaults[k - min_params]`, and is empty when no default exists. The padded count is the basis of `%0` (§3.6) and the valid range of `%{A:B}` endpoints. Larger indices within the formal range (such as `%3` for `1-3` invoked as `r 5`) may be written and expand to nothing.
- Defaults are resolved one by one after the macro frame is established, so `%N`, `%0`, `%%`, `%00`, `%?`, and `%??` inside them can refer to arguments already in place and to earlier defaults.
- Arguments are substituted into the macro body as text and only expanded further when the body line executes (unlike pre-expansion for single-line macros).

### 4.3 Macro Body Substitution

Before each body line executes, a substituted token sequence is created:

| Token | Replaced with |
| --- | --- |
| `%0` | Actual number of arguments passed (basis and rationale in §3.6) |
| `%1..%N` | Tokens of the Nth argument (empty beyond the padded count) |
| `%{A}` / `%{A:B}` | Arguments A..B joined with commas; A>B reverses; negative indices count from the end (`-1` is the last); out-of-range endpoints report `PP077` |
| `%+N` / `%-N` | The Nth argument must be a condition code: `%+N` emits its lowercase canonical form, `%-N` emits the **inverse** condition code (`e→ne`, `z→nz`, `pe→po`); non-condition codes report `PP078` |
| `%%name` | Unique local label `..@<number>.<name>` |
| `%00` | Local label prefix `..@<number>.` |
| Name declared by `%local` | Unique local identifier `..@<number>.<name>` |
| `%?` / `%*?` | Name spelling at invocation (the `*` form is a synonymous historical spelling) |
| `%??` / `%*??` | Name spelling at declaration |

- The number increases per macro invocation (starting from 1) and is shared within one invocation.
- Line numbers of generated tokens uniformly point to the invocation line, so diagnostics locate the call site.
- `%local` is stored as a declaration list in the macro frame and only affects body lines executed after the declaration; the `%local` directive line itself is exempt from substitution (its arguments are declaration names, not code).

### 4.4 Execution Model

- Execution uses a "line source" abstraction: file sources are read by logical line; macro bodies and `%rep` bodies are in-memory line sources.
- Macro calls and `%rep` execute line sources recursively for depth-first execution, sharing the built-in default depth limit `TATUM_DEFAULT_MAX_DEPTH` with single-line macros (configurable).
- A macro frame holds a copy of the body, the argument list, a name copy, the local-label number, and an exit flag, avoiding dangling references if `%undef`/redefinition occurs during execution.
- Macro body lines are always rendered from tokens; there is no byte-identity fast path for file lines.

### 4.5 `%rotate`

- Usable only inside a multi-line macro body.
- Rotates the padded argument list left by the number given in the expression; a negative number is equivalent to a right rotation, with the count taken modulo the list length.
- Affects `%1..%N` on subsequent lines in the same macro context; `%0` is unchanged (rationale in §3.6).

### 4.6 `%exitmacro` and `%exitrep`

- `%exitmacro` sets the exit flag of the current macro frame, skips the remaining lines of that macro (including unfinished inner `%rep` iterations), and returns to the caller.
- `%exitrep` sets the exit flag of the `%rep` frame and immediately ends the innermost loop.
- Both affect only the innermost enclosing structure and report an error when used outside one.
- Both are active terminations: conditional frames still open inside the structure at exit are silently discarded and no `unterminated conditional block` is reported.

### 4.7 Recursion Protection

- An ordinary multi-line macro that calls itself directly or indirectly during expansion reports `recursive invocation of macro`.
- `%rmacro`/`%irmacro` allow recursion, still subject to the depth limit.
- Recursion detection compares storage keys and argument ranges along the macro-frame chain: overloads with different argument ranges count as different definitions and may call each other.

### 4.8 Conditional Block Boundaries

- Conditional blocks may not cross file, macro call, or `%rep` boundaries.
- When a file, macro call, or `%rep` ends with conditional frames still open, `unterminated conditional block` is reported and the frames are popped.
- `%exitmacro` and `%exitrep` are active terminations: open conditional blocks inside their structures are silently discarded.

### 4.9 `%local`

- A macro frame maintains a `locals` name array (owned via `strdup`), created and freed with the invocation.
- `%local a, b` appends each name to the current frame after identifier and duplicate checks; duplicate declarations in one invocation are errors, as are missing names and non-identifiers.
- During substitution, identifiers matching the declaration list are replaced with `..@<number>.<name>`; the declaration line itself is exempt, so duplicate checking sees the original name.
- Declarations take effect in execution order: a name used before being declared in the same macro body is not replaced.

## 5. `%rep`

- A syntax block pairs `%rep <expr>` with `%endrep`; the body is captured as a lexical block and same-name nesting is paired by level.
- The count is macro-expanded first and then evaluated, and must be non-negative; otherwise an error is reported.
- The built-in default for the per-iteration limit is `TATUM_DEFAULT_MAX_REP = 1000000`; exceeding it is an error, preventing long silent runs from mistyped input. It is adjustable with config key `max-rep` or command-line option `--max-rep`.
- Each iteration executes the body from an in-memory line source; the loop body creates no new macro context, so it can iterate over arguments together with `%rotate`.
- The in-memory line source of the body records the original line number captured for each line, so diagnostics and `--line-markers` point to the actual line of the body; a `%rep` inside a macro body still points to the call site because macro body lines are uniformly located at the invocation line.
- `%rep` may appear inside a macro body, in which case the loop body remains in that macro's parameter context.

## 6. Conditions and Contexts

- Conditional directives are managed by the condition stack in `preproc.c`; see section 6 of [`docs/keywords.md`](keywords.md) for semantics.
- A false branch only recognizes conditional directives with `lex_line_quiet`; it does not parse, expand, or report errors.
- The context stack `%push`/`%pop`/`%repl` is shared across files, `%include`, and macro calls, and names are case-sensitive.

## 7. Diagnostics and Error Handling

- All macro-system errors are reported through `diag_error` with file name and line number; errors in a macro body are located at the invocation line.
- Reported errors accumulate in a counter and ultimately determine the return value of `tatum_run_*`.
- Memory allocation failures always call `diag_oom()`: report `out of memory` through the current diagnostic context and terminate with exit code 2 (no return).
- Duplicate definitions report a warning and replace the old definition without stopping processing.

## 8. Constants and Limits

| Constant | Value | Notes |
| --- | --- | --- |
| `MS_BUCKETS` | 1024 | Number of macro-store hash buckets |
| `TATUM_DEFAULT_MAX_DEPTH` | 256 | Default macro expansion and line-source recursion depth limit |
| `TATUM_DEFAULT_MAX_INCLUDE` | 64 | Default `%include` nesting limit |
| `TATUM_DEFAULT_MAX_REP` | 1000000 | Default per-invocation `%rep` iteration limit |

All three are built-in defaults and can be overridden with config keys `max-depth`/`max-include`/`max-rep` or command-line options `--max-depth`/`--max-include`/`--max-rep` (precedence: command line > config file > built-in default).

## 9. Known Limitations

- Defaults are supported only with the "min-max" parameter form.
- `%00` has special meaning only inside multi-line macro bodies (including defaults); at file top level it is processed as an ordinary in-line `%name`. `%?`/`%??` (and synonymous `%*?`/`%*??`) **also work inside single-line macro bodies** (§3.8); the earlier note saying "not included for single-line macros" has been superseded by TC-111 / ADR-0075.
- Macro bodies produced by `%deftok` do not recognize parameter references (the macro itself has no parameters).
- String macro directives operate on bytes and are not encoding-aware.

## 10. New-Language (`lang`) Design Record

> This section is a design record. Sections 1–9 describe the `%`-prefixed macro preprocessor (`--syntax=nasm`); this section records the decisions behind the native `tatum` dialect's macro language, made on the former `exp/modern-macro` branch before it was merged and became the default dialect (`--syntax=tatum`). The lexer, parser, executor, assembler (including instruction encoding for a common x86-64 integer subset), and CLI integration have been implemented. Finalized rules are documented in [`docs/syntax-v0.1.md`](syntax-v0.1.md).
>
> Decisions left open below were later finalized by follow-up ADRs: ADR-0241 (`#include` / `#import`), ADR-0242 (macro expansion chain), ADR-0243 (operand parameter categories `reg` / `mem` / `imm`), ADR-0244 (identifier synthesis — later superseded by ADR-0261), ADR-0250 / ADR-0255 / ADR-0256 (three-tier assembly-time introspection), and ADR-0253 (documentation comments). Those ADRs are normative in `syntax-v0.1.md`; this section is a historical snapshot of the design process. ADR-0261 (Accepted) supersedes ADR-0244, reopening identifier synthesis as hygienic `#ident(...)` / public `#sym(...)` and adding compile-time string values (`LVAL_STR`); it is implemented and specified in `syntax-v0.1.md` §4.2.1 and §4.8.

### 10.1 Design Method

- Advance one decision point at a time: at each step, list candidate options with concrete examples, then choose; move to the next item only after the previous one is settled.
- Principles: explicit semantics over implicit behavior; correctness over implementation convenience; no requirement to preserve compatibility with the existing `%` syntax.
- Recording method: keep candidates and rejected rationales for later review.

### 10.2 Early Decisions (Decisions 1–8)

#### Decision 1: Fully Parsed Statement Model

Candidates:

- A Line pass-through: recognize only meta-statements and emit other lines verbatim, preserving byte identity.
- B Full parsing: lex and parse the whole source file, then execute.
- C Hybrid: parse lines that can be parsed and pass through lines that cannot.

Comparison: A cannot validate operands and statement structure at the parsing layer, so errors are deferred downstream; C gives one file two behaviors and blurs the syntax boundary.

Conclusion: **B**. Give up line pass-through and byte identity; statements become structured objects.

#### Decision 2: Meta-Statement Prefix

Candidates:

- A Keep `%`.
- B Switch to `#`.
- C No prefix, distinguished by keywords.

Conclusion: **B**, with a configurable prefix defaulting to `#`; macro calls are bare identifiers and do not use this prefix.

#### Decision 3: Statement Termination and Comments

Candidates:

- A `;` terminates a statement and also starts a comment.
- B A newline terminates a statement; `;` only separates multiple statements on the same line, and comments use `//` and `/* */`.

```text
mov rax, 1; mov rbx, 2    // two statements
// this is a comment
```

Conclusion: **B**. `;` is no longer a comment, avoiding the ambiguity of one character both ending a statement and starting a comment.

#### Decision 4: Line Continuation

Candidates:

- A Newlines inside all parentheses and all blocks do not end a statement.
- B Only newlines inside `()` and `[]` do not end a statement.
- C Explicit continuation with a backslash.

Conclusion: **B**. `{}` denotes a statement block, where newlines still end statements; newlines inside parentheses are expression layout and do not split statements.

#### Decision 5: Construct Categories

Candidates:

- A Keep the two kinds `%define` and `%macro`.
- B Split into `#const`, `#expr`, and `#macro`.
- C Use a single `#macro` only.

```text
#const MAX = 0x100
#expr  align_up(v: value, a: value) = ((v) + (a) - 1) & ~((a) - 1)
#macro push_all(regs: tokens) { ... }
```

Conclusion: **B**. Values, expression slots, and statement slots are evaluated at different times; three categories let the construct itself determine "when to evaluate" instead of relying on extra modifiers.

#### Decision 6: Block Structure

Candidates:

- A Braces `{}` are mandatory.
- B Use an `#end`-style terminator.
- C Rely on indentation.

Conclusion: **A**. Block boundaries are explicit; there is no dangling `#else`, and `#else` binds to the nearest unmatched `#if`.

#### Decision 7: Control-Flow Set

Candidates:

- A Minimal set: `#if`, `#else`, `#while`.
- B Full set: `#if` / `#elseif` / `#else`, `#while`, `#repeat`, `#for`, `#break`, `#continue`, `#return`; replace the `#ifdef` family with `defined()` / `is_macro()`.

Conclusion: **B**. Full control flow avoids simulating simple loops with macro recursion and makes `defined()` part of ordinary expressions.

#### Decision 8: Conditional Syntax

Candidates:

- A `#if cond`.
- B `#if (cond)`, with parentheses mandatory.

Conclusion: **B**. Parentheses also solve the problem of newlines inside parentheses not ending a statement; `#else if` is not used, and `#elseif` is used uniformly.

### 10.3 Decisions Made This Round (Decisions 9–21)

#### Decision 9: Parameter Model

Question: Are macro arguments bare token sequences or categorized?

Candidates:

- A Uniform bare token sequences:

```text
#macro save(reg) {
    push reg
    mov  reg, 0
}
#macro emit(stmt) { stmt }
```

  `save(rbx)` works, but `save([rbp - 8])` also passes silently and generates an invalid instruction, with the error surfacing only at downstream encoding; what a macro accepts can only be described in comments.

- B Categorize each parameter:

```text
#macro save(r: register) { ... }
#macro emit(s: statement) { ... }
#expr  align_up(v: value, a: value) = ...
#macro twice(body: tokens) { body
    body }
```

  The invocation site can validate and the signature is self-documenting; the cost is heavier syntax and a closed category set.

- C Optional categories: unannotated = bare token sequence, annotated = invocation-site contract:

```text
#macro save(reg) { ... }                 // no contract, equivalent to tokens
#macro save_checked(r: register) { ... } // contract, checked at invocation
```

Conclusion: **C**. Splicing instruction text is common in macro assembly, so keep it lightweight; macros that need safety can add annotations.

#### Decision 10: Closed Category Set

Candidates:

- A Four categories: `tokens` / `ident` / `value` / `stmt`.
- B Three categories: `tokens` / `ident` / `value`, with statement slots expressed as `tokens`.
- C Four categories plus operand categories (`register` / `mem` / `imm`, etc.).

| Category | Invocation-site check | Substitution semantics |
| --- | --- | --- |
| `tokens` (default) | None | Any token sequence substituted verbatim |
| `ident` | Exactly one identifier | Use the name passed at the invocation, without idempotent renaming |
| `value` | One expression | Evaluate at the invocation site, use by value in the body |
| `stmt` | Exactly one statement | Substitute by statement structure |

```text
#macro counter(name: ident, init: value) {
    name: .word init
}
#macro emit(s: stmt) { s }
#expr  align_up(v: value, a: value) = ((v) + (a) - 1) & ~((a) - 1)

counter(my_ctr, 0)      // → my_ctr: .word 0
counter([rbp - 8], 0)   // invocation error: expected ident
emit(mov rax, 1)        // → mov rax, 1
emit(mov rax; mov rbx)  // invocation error: expected stmt
```

Conclusion: **A** (four categories). Operand categories depend on the instruction semantic layer, so defer them until the encoder is in place.

> **P27-M3 follow-up (ADR-0243)**: with the encoder in place, the deferred operand
> categories were added as **macro-only** shape checks `reg`/`mem`/`imm` (rejected on
> `#expr` parameters with `PA026`), plus the reserved predicates `is_reg`/`is_mem`/`is_imm`
> that reuse the same read-only `lang_cpu_tables`-backed classifier. See
> [`syntax-v0.1.md`](syntax-v0.1.md) §4.2.1/§4.4 and [`adr/0243-lang-operand-parameter-categories.md`](adr/0243-lang-operand-parameter-categories.md).

#### Decision 11: Mutable State

Question: the condition of `#while (cond)` must be able to change, but the language has no mutable state, so conditions are constant.

Candidates:

- A Separate `#var` from `#const`, with only `#var` assignable:

```text
#const LIMIT = 8
#var n = LIMIT
#while (n > 0) {
    db n
    n = n - 1
}
```

- B Allow reassigning `#const` itself (like `%assign`):

```text
#const n = 8
#while (n > 0) { db n; n = n - 1 }
```

- C No mutable state; remove `#while` and use only `#for` / `#repeat`.

Conclusion: **A**. Mutability is explicit; assigning to `#const` is a compile-time error; each expansion frame owns an independent `#var` instance.

#### Decision 12: `#for` Form

Candidates:

- A Sequence iteration:

```text
#for (r in [rax, rbx, rcx]) { push r }
#for (i in 0..8)            { db i }
#for (op in ops)            { op }
```

- B Ranges only; list traversal via `#repeat` with indices or recursive macros.
- C C-style three-part form:

```text
#for (i = 0, i < n, i = i + 1) { ... }
```

  The header needs a different separator (`;` already separates statements) and is more verbose than `0..n`.

Conclusion: **A**. Sequences exist only as a syntactic form in the `#for` header and parameters, not as first-class values; the loop variable gets a fresh binding each iteration.

#### Decision 13: Range Semantics

Candidates:

- Option 1: inclusive `a..b`, default step `+1`, optional `step`.
- Option 2: half-open `a..<b`, default step `+1`, optional `step`.
- Option 3: inclusive with no `step`.

Process: option 2 was chosen first; while writing a descending example it became clear that including 0 requires `8..<-1 step -1`, shifting the off-by-one burden to the reverse direction, so the choice was revisited. Final decision: **left-closed, right-open, default step 1, optional `step n`**.

```text
#for (i in 0..8)          { db i }   // 0..7
#for (i in 8..0 step -1)  { db i }   // 8..1
#for (i in 8..-1 step -1) { db i }   // 8..0
#for (i in 0..8 step 2)   { db i }   // 0,2,4,6
```

Rule: start at `a` and advance by `step`; ascending requires `i < b`, descending requires `i > b`; `step 0` is an error; zero iterations if the start does not satisfy the condition.

#### Decision 14: Range Token

Candidates:

- A `a..b` means left-closed, right-open; no `..<`:

```text
#for (i in 0..8) { db i }    // 0..7
```

- B Keep only `a..<b`:

```text
#for (i in 0..<8) { db i }   // 0..7
```

Conclusion: **A**. Shorter token, consistent with Rust's `0..len`; the cost is that `0..7` means 0 through 6, so 8 elements require `0..8`.

#### Decision 15: `#expr` Definition Body

Candidates:

- A Use `{}`:

```text
#expr align_up(v: value, a: value) {
    ((v) + (a) - 1) & ~((a) - 1)
}
```

- B Use `=`:

```text
#expr align_up(v: value, a: value) = ((v) + (a) - 1) & ~((a) - 1)
```

Process: this item was halfway through when it was asked to go back and re-scope, then was raised again.

Conclusion: **B**. `=` is dedicated to values and `{}` is strictly reserved for statement blocks; long expressions use newlines inside `()` for layout; the expansion result participates in the outer expression as a whole.

#### Decision 16: `#local` Mechanism

Candidates:

- A Explicit `#local`, declared at the start of the macro body.
- B Explicit `#local`, allowed anywhere and effective in order.
- C Automatic hygiene, with all in-macro definitions made unique automatically and a `#global` escape hatch.

The discussion asked whether declarations could be moved away from the start while still guaranteeing declare-before-use.

Conclusion: yes. Adopt **explicit declaration + declare before use**. The following are naturally isolated and need no `#local`:

- Formal parameters;
- `#for` loop variables;
- `#var` bindings.

`#local` handles only labels or symbols emitted as text inside the macro body.

#### Decision 17: `#local` Position and Scope

Candidates:

- 1 Only at the top level of the body, never inside a `{}` block.
- 2 Anywhere, with scope to the end of the body.
- 3 Anywhere, with scope to the end of the enclosing `{}` block.

Conclusion: **3**. To avoid a split where "the definition is a fresh name but references are literal names," add:

- Declare before use;
- A declared name may not appear as an identifier outside that block, otherwise definition reports `local 'tmp' escapes its block`;
- Fresh-name granularity = per macro expansion × per declaration point;
- When the same block runs multiple times in a `#for`, the name stays the same, and defining a label with the same name inside the loop reports an ordinary duplicate definition.

```text
#macro gen(flag: value) {
    #if (flag) {
        #local tmp
        tmp: nop
        jmp tmp
    }
    // tmp cannot appear here
}
```

#### Decision 18: Free-Name Resolution

Candidates:

- 1 Resolve at execution time (dynamic): when the body executes, resolve other macros, `#const`, and `#expr` in the current global environment.

```text
#macro call_helper() { helper() }
#macro helper() { db 1 }
call_helper()          // helper exists at execution time, expansion succeeds
```

- 2 Resolve at definition time (lexical): capture bindings at the definition point; later redefinitions have no effect; strict define-before-use and no mutual recursion.
- 3 Hybrid: macro names resolved dynamically, value names captured at definition time.

Conclusion: **1**. Assembly sources are naturally written in define-before-use order, macros usually live in an `include` with call sites after them; dynamic resolution lets macro libraries call each other without extra mechanisms, while formal parameters and `#local` already isolate capturable names. Assembly symbols still go to the symbol table and are resolved globally at assembly time.

#### Decision 19: Recursion Policy

Candidates:

- 1 Allow recursion by default, with the depth limit as backstop:

```text
#macro gen_table(n: value) {
    #if (n > 0) {
        db n
        gen_table(n - 1)
    }
}
```

- 2 Forbid by default, with a `recursive` modifier after the signature:

```text
#macro gen_table(n: value) recursive { ... }
```

- 3 Use a separate `#rmacro` definition header.

Conclusion: **1**. One less modifier; accidental recursion fails at the depth limit, and the error must include the call chain (such as `gen_table -> gen_table -> ...`) for diagnosis.

#### Decision 20: Limit Exposure

Candidates:

- 1 Configurable defaults: `max-depth` 256, `max-include` 64, `max-iter` 1,000,000.
- 2 All limits built in and fixed.
- 3 Only depth configurable.

Conclusion: **1**. Keep the three keys aligned with the existing tool; iteration limits are adjustable to support large lookup-table generation. `max-iter` constrains the `n` of `#repeat (n)`, the iteration count of `#while`, and the element count of `#for`.

#### Decision 21: Output Model

Candidates:

- 1 Statement IR, passed directly to the encoder; `--emit-asm` is only a diagnostic dump.
- 2 Emit normalized assembly text only, to be parsed again by a downstream assembler.
- 3 Emit object code only, with no text form.

Conclusion: **1**. IR nodes carry source positions and are consumed directly by the encoder; `--emit-asm` prints one statement per line for manual inspection, is not on the compilation path, and makes no byte-identity promise.

#### Decision 22: Lexical Foundation

Candidates:

- Keep the conventions of the existing `%` preprocessor: identifiers may contain `.`/`@`/`#`/`$`/`?`/`~`, numbers support `$hex` and `_` separators, strings keep their raw text, backquoted strings support escapes (this division matches ADR-0069's final semantics), and `\` continues a line at end of line.
- Tighten to a modern subset: identifiers only `[A-Za-z_][A-Za-z0-9_]*`; numbers only decimal and `0x`/`0b`/`0o`; strings uniformly backslash-escaped; remove `\` continuation.
- Hybrid: keep identifier, number, and string conventions, but remove `\` continuation.

Conclusion: **tighten to a modern subset**. The new language does not need compatibility with the existing `%` syntax, and a tighter token set is less ambiguous; line continuation is handled by newlines inside `()`/`[]`, so two mechanisms are unnecessary. The lexer and parser are implemented in `src/lang_lexer.c`, `src/lang_ast.c`, and `src/lang_parser.c` (with unit tests); the executor is implemented in `src/lang_exec.c`, `src/lang_ir.c`, and `src/lang_run.c` (with unit tests and golden cases); instruction encoding is not implemented yet.

#### Decision 23: Zero-Argument Calls, Defaults, Variadics, `#return`, and Operators

Candidates:

- Keep zero-argument calls as bare `NAME`, indistinguishable from ordinary identifiers.
- Write zero-argument calls uniformly as `NAME()` and define them with `()` as well.
- Allow `#return` with a value.
- Whether to include formal-parameter defaults and variadics in v0.1.

Conclusion: zero-argument `#expr` and `#macro` calls are written uniformly as `NAME()` and defined as `NAME()` as well; `#return` permits only the valueless form, and `#return expr` is a syntax error. v0.1 supports formal-parameter defaults (`name[: class] = <tokens>`, which must be contiguous at the tail of the parameter list) and variadics (`name...`, which must be the last item and may carry neither a category nor a default). Expressions use C-style precedence, unary `+ - ~ !`, and no ternary or comma operator. The lexer additionally recognizes the variadic suffix `...` (with priority over the range operator `..`).

### 10.4 Decision Table Summary

| Topic | Decision |
| --- | --- |
| Processing model | Full parsing; no line pass-through or byte identity |
| Meta-statement prefix | Configurable, default `#`; macro calls are bare identifiers |
| Statement boundary | Newline terminates; `;` separates statements on one line (except inside `()`/`[]`); comments `//`, `/* */` |
| Continuation | Only newlines inside `()` and `[]` do not end a statement; `{}` is a block |
| Lexing | Identifiers `[A-Za-z_][A-Za-z0-9_]*`; numbers 0x/0b/0o; only backquoted strings process escapes (ADR-0069, overriding "strings uniformly backslash-escaped" in this row); no `\` continuation |
| Blocks | Braces mandatory; no dangling `#else` |
| Conditionals | `#if (cond)`, `#elseif (cond)`, `#else`; parentheses mandatory |
| Loops | `#repeat (n)`, `#for (x in seq)`, `#break`, `#continue` |
| Ranges | `a..b` left-closed, right-open; default `step 1`; `step 0` is an error |
| Sequences | Lists `[a, b]`, ranges, and `tokens` parameters; not first-class values |
| Constructs | `#const` / `#expr` (`=`) / `#macro` (`{}`) |
| Parameter categories | Optional annotations; unannotated = `tokens`; closed set of four, checked only at invocation |
| Parameter defaults | `name[: class] = <tokens>`, contiguous at the tail of the list |
| Variadics | `name...`, must be last, with no category annotation or default |
| Zero-argument calls | `NAME()`; definitions also use `()` |
| Operators | C-style precedence; unary `+ - ~ !`; no ternary or comma operator |
| `#return` | No value; `#return expr` is a syntax error |
| Mutable state | `#var` + `name = expr`; `#const` cannot be assigned; frame-isolated |
| Hygiene | Formal parameters, `#for`, and `#var` are naturally isolated; textual symbols use block-scoped `#local` |
| Free names | Resolved at execution time; assembly symbols go to the symbol table |
| Recursion | Allowed by default; depth limit as backstop, error carries call chain |
| Limits | `max-depth` 256, `max-include` 64, `max-rep` 1,000,000 |
| Output | Statement IR with source positions → encoder; `--emit-asm` diagnostic only |

### 10.5 Open Questions

- Concrete semantics of escape sequences (which byte each escape maps to) and the definition of character constants.
- Label syntax (ordinary/local labels), symbol scope, and redefinition rules.
- Statement forms for instructions and pseudo-opcodes (`db`, section switching, etc.).

### 10.6 Differences from the Current Implementation

| Current implementation | New design |
| --- | --- |
| `%` directive prefix | `#`, configurable |
| Line pass-through and byte identity | Full parsing + statement IR |
| `%macro` / `%endmacro` | `#macro { }` |
| `%if` / `%else` / `%endif` | `#if (cond) { }` / `#elseif` / `#else` |
| `%ifdef` family | `defined()` / `is_macro()` |
| `%rep` / `%endrep` | `#repeat (n)` / `#for` |
| `%assign` | `#var` + assignment |
| `%%name`, `%local` | Explicit `#local` (block scope) |
| `%rotate`, `%00`, `%?` etc. | Not included, TBD (`%?` family is already implemented for the `%` dialect per §3.8) |
| String macro directives | Not included, TBD |

## 11. MASM Text Preprocessor (`--syntax=masm` / `--syntax=asm86`)

`--syntax=masm` and `--syntax=asm86` share one text preprocessor (ADR-0260 D5). It performs **textual substitution** on whole source lines before lexing and parsing: a formal is substituted by name (case-insensitive), `&` is a concatenation operator when adjacent to a formal, `!` escapes the next character, and `<>` takes text literally (commas inside do not split arguments). Because `&` is ambiguous with `AND` at the token level, this module consumes **line text**, substitutes, then hands the result back to the normal lexical/render path; macro and repeat bodies are stored as raw line arrays, exactly like the NASM side.

### 11.1 Data Structures

The MASM preprocessor state is independent of the NASM `%` preprocessor state (they are not unified: the formal-parameter model, default syntax, `LOCAL` semantics, and `&` concatenation all differ — ADR-0231 §3 rejected "rewrite to `%macro` and feed the NASM preprocessor").

| Structure | Fields | Purpose |
| --- | --- | --- |
| `MasmParam` | `name`, `def`, `req`, `vararg` | One formal: declaration spelling, default text (`<>` stripped), `:REQ`, `:VARARG` |
| `MasmDef` | `name` (lowercase key), `decl`, `params`, `lines`, `ln`, `n_lines`, `def_file`, `def_line` | One macro: the body as raw lines with per-line source positions |
| `MasmBind` | `name`, `val` | One binding: a formal, loop variable, or `LOCAL` name → substitution text |
| `MasmFrame` | `prev`, `kind` (`MF_MACRO`/`MF_LOOP`), `binds`, `id`, `exiting` | One expansion frame; `exiting` is set by `EXITM` |
| `MasmNum` | `name`, `v`, `known` | Numeric constant from `EQU`/`=`/`SIZESTR`/`INSTR`; `known` = evaluable at this layer |
| `MasmState` | `defs`, `nums`, `conds`, `frame`, `serial` | The whole state; `serial` sequences `LOCAL` unique names |

Textual equivalences (`name EQU <text>`, `name TEXTEQU <text>`) deliberately reuse the NASM `pp->macros` `MK_LAZY` entries, so ordinary lines auto-expand them through the existing `pp_expand()` path. The conditional stack (`conds`) has the same shape as the NASM side but is stored separately.

### 11.2 Macro Definition and Call

```asm
name MACRO [p1[:REQ][:=<default>]], ... ENDM
```

- `name MACRO ...` ... `ENDM` defines a macro; the name key is stored lowercase (case-insensitive).
- A formal may carry `:REQ` (argument required) or `:=<default>` (used when the argument is omitted). `p:VARARG` is allowed only as the **last** formal and absorbs all remaining arguments.
- Invocation is `name arg1, arg2, ...` in statement position; a label may precede the call (`lbl: name args`) and is preserved.

```asm
.model small
.code
sum MACRO a:=<7>, b:=<8>
    mov ax, a
    add ax, b
ENDM

start:
    sum          ; mov ax, 7 / add ax, 8
    sum 1, 2     ; mov ax, 1 / add ax, 2
end start
```

### 11.3 Formal Substitution

- Substitution is **by name** and case-insensitive: every occurrence of a formal identifier in the body is replaced by its argument text.
- `&` adjacent to a formal concatenates: `mov &reg&x, v` with `reg` = `a` becomes `mov ax, v`.
- `!` escapes the next character, suppressing its special meaning.
- Text in `<>` is taken literally: commas inside do not split arguments, and the text is not recursively expanded as a textual equivalence.

### 11.4 `LOCAL` and `EXITM`

```asm
load_pair MACRO a:=<7>, b:=<8>
    LOCAL skip
    mov ax, a
    mov bx, b
    jmp skip
    inc ax          ; never reached
skip:
ENDM
```

- `LOCAL a, b` generates a unique label `@@L<number>_<name>` per invocation (`?` is a numeric prefix in Tatum lexing and cannot be a local name). The number advances with `MasmState.serial`, so two calls of the same macro get distinct labels.
- `EXITM` immediately ends the owning macro or repeat block (sets the frame's `exiting` flag).

### 11.5 Repeat Blocks

```asm
REPT n          ; or REPEAT n
IRP var,<a,b>
IRPC var,<abc>
WHILE expr
ENDM
```

- `REPT n`/`REPEAT n` executes the body `n` times.
- `IRP var,<a,b>` iterates `var` over the comma-separated literal list; `IRPC var,<abc>` iterates `var` over each character.
- `WHILE expr` reevaluates the condition each round; its iteration limit is shared with `--max-rep`.

```asm
start:
    REPT 3
    nop                 ; nop x3
    ENDM
    IRP r,<ax,bx>
    inc r               ; inc ax / inc bx
    ENDM
    IRPC c,<12>
    push c              ; push 1 / push 2
    ENDM
end start
```

### 11.6 Conditional Assembly

```asm
IF expr / IFE expr / IFDEF name / IFNDEF name / IFB arg / IFNB arg / IFIDN a,b / IFIDNI a,b
ELSE / ELSEIF ... / ENDIF
```

- `IF`/`IFE` take constant expressions (`IFE` is true when the expression is zero); `IFDEF`/`IFNDEF` test whether a symbol (`EQU`/`=`/textual equivalence/macro) is recorded at this layer; `IFB`/`IFNB` test blank/non-blank arguments; `IFIDN`/`IFIDNI` compare two texts (case-sensitive / case-insensitive).
- The `ELSEIF` family and `ENDIF` nest arbitrarily; a conditional block may not span files.

Conditional expressions support `+ - * / MOD SHL SHR`, relations `EQ NE LT LE GT GE` (true = `-1`), and `NOT AND OR XOR`; literals support `0FFh`/`1010b`/`777o`/`10d` and the `0x` prefix.

```asm
VER = 2
start:
    IF VER GE 2
    mov ax, 1
    ELSE
    mov ax, 2
    ENDIF
    IFDEF VER
    mov bx, 3
    ENDIF
    IFE VER - 2
    mov cx, 4
    ENDIF
end start
```

### 11.7 Textual Equivalence

- `name EQU <text>` and `name TEXTEQU <text>` record textual substitutions; bare arguments expand textual equivalences first, those in `<>` do not.
- `CATSTR a, b` concatenates the text of its arguments; `SUBSTR`, `SIZESTR`, and `INSTR` derive a substring, the byte length, and the 1-based position (0 when absent).

```asm
a TEXTEQU <1>
b TEXTEQU <2>
c CATSTR a, b        ; c -> "12"
n SIZESTR <abcd>     ; n -> 4
```

### 11.8 Inclusion and Utilities

- `INCLUDE file`, `INCLUDE <file>`, `INCLUDE "file"` — same search order as `%include`.
- `PURGE name[, ...]` deletes macros and equivalences.
- The `.ERR` family — `.ERR`/`.ERRE`/`.ERRNZ`/`.ERRDEF`/`.ERRNDEF`/`.ERRB`/`.ERRNB`/`.ERRIDN`/`.ERRIDNI`/`.ERR1`/`.ERR2` — reports `AS286` conditionally, with the message taken from source.

### 11.9 Diagnostics and Known Gaps

- `AS287` covers `MACRO`/`ENDM`/`REPT`/`IF` pairing, signature, and position errors (missing required argument, too many arguments, unterminated macro/repeat/conditional, orphan `ENDM`).
- `AS288` reports a conditional expression that is not constant.
- `AS286` is raised by the `.ERR` family.

Known gaps: the `%` expansion operator, `IFDEF` cannot see code labels (MASM only knows labels in the assembly pass), `OPTION` semantics, and HLL items (`.IF`/`.WHILE`/`.REPEAT` sugar) — the last two still report `AS282`.

## 12. Native `tatum` `#` Macro System (`--syntax=tatum`)

The `--syntax=tatum` (default) dialect runs **no text preprocessor**: it has its own hygienic `#`-directive macro system that lexes and parses the whole file, executes meta-statements, and emits **statement IR** consumed directly by the assembler — there is no textual intermediate layer. The normative syntax reference is [`syntax-v0.1.md`](syntax-v0.1.md); §10 is the design record. This section summarizes the expansion semantics in the same shape as the `%` and MASM sections.

### 12.1 Definitions

- `#const NAME = expr` — evaluated at definition time, stored as an int64, not assignable.
- `#expr NAME(p: value, ...) = expr` — evaluated at every call site; the body uses `=` (not `{}`); the result participates in the surrounding macro-layer expression as a whole.
- `#macro NAME(p, ...) { ... }` — the `{}` contains a statement sequence; invocation is `NAME(args)`; recursion is allowed by default.
- `#var NAME = expr` — a mutable binding, assigned with `name = expr`; each expansion frame owns an independent instance.
- `#local a, b` — a static declaration inside a macro body, processed at definition time; produces a fresh name `..@<expansion-number>.<name>` per expansion (for labels emitted as text).
- `#import "lib.ttm" as alias` — loads another file as an isolated compile-time module; its top-scope `#const`/`#expr`/`#macro` are exported under `alias::NAME`.
- `#ident(part, ...)` — statement-scoped identifier synthesis; allowed only inside a `#macro` body; the result is hygienic (`..@<expansion-number>.<parts>`).
- `#sym(part, ...)` — statement-scoped public identifier synthesis; allowed inside a macro body and at top level; the result is the bare `<parts>` spelling.

### 12.2 Parameter Categories

Formals are written `name` or `name: class`; unannotated = `tokens`. The annotation is an **invocation-site contract**, checked at the call site and substituted per category:

| Category | Invocation-site check | Substitution |
| --- | --- | --- |
| `tokens` (default) | none | verbatim token sequence |
| `ident` | exactly one identifier | the passed name, no renaming |
| `value` | one expression | evaluated at the call site, used by value |
| `stmt` | exactly one statement | substituted by statement structure |
| `reg` / `mem` / `imm` | shape check (register / bracketed memory / non-bracketed, non-comma) | verbatim, like `tokens` after the check |

Defaults are written `name[: class] = <tokens>`, contiguous at the end and followed only by a variadic `name...` (which may carry neither a category nor a default). The operand categories `reg`/`mem`/`imm` are macro-only (rejected on `#expr` parameters with `PA026`); wrong shapes report `EX064`/`EX065`/`EX066`.

### 12.3 Control Flow

- `#if (cond) { ... } #elseif (cond) { ... } #else { ... }` — conditions must be parenthesized and are `value` expressions; `defined()`/`is_macro()` replace the `#ifdef`/`#ifndef` family.
- `#while (cond) { ... }`, `#repeat (n) { ... }`, `#for (x in seq) { ... }` — `seq` is a list literal `[a, b, c]`, a range `a..b` (left-closed, right-open, optional `step n`), or a `tokens` parameter split at top-level commas.
- `#break`/`#continue` end or advance the innermost loop; `#return` returns from the current macro with no value.

### 12.4 Hygiene and Name Resolution

- Formal parameters are hygienic: body references do not capture same-name symbols at the call site.
- The parent scope of a macro expansion frame is the global scope: the body reads global `#const`/`#var`/`#expr`/macros but cannot see the call site's local block bindings.
- Compile-time names (macros, `#const`, `#expr`) resolve **at execution time** against the current global environment — later definitions are visible, and mutual recursion works.
- Undeclared identifiers stay literal and may intentionally define global labels.
- `#ident(...)` and `#sym(...)` are statement-scoped forms, not compile-time values: the first synthesizes a hygienic name in the `#local` namespace, the second an explicit public name. Parts must each be one identifier or one non-negative integer, and the first part must be an identifier (`EX073` otherwise); `#ident` outside a macro body reports `EX072` and a name longer than 255 bytes reports `EX076`. See §12.6.

### 12.5 Limits and Diagnostics

| Item | Default | Config key |
| --- | --- | --- |
| Macro expansion depth | 256 | `max-depth` |
| `#include` / `#import` nesting | 64 | `max-include` |
| Iterations per loop | 1,000,000 | `max-rep` |

- Diagnostics carry stable codes (rendered `file:line:column: error[EX015]: ...`) with the macro expansion chain as notes; the error-count limit is `--max-errors` (default 20).
- Exceeding `max-depth` reports an error whose message includes the call chain (`gen_table -> gen_table -> ...`).

### 12.6 Compile-Time Values and Strings

- A compile-time value is tagged: `LVAL_INT` (signed 64-bit) or `LVAL_STR` (the raw bytes of a double-quoted string literal). `#const` / `#var` bind either kind, and `#expr` functions and macro `value` parameters return either kind.
- `+` concatenates two `LVAL_STR` values; `==` / `!=` compare them byte-wise and yield `1` or `0`. There is no implicit int/string coercion: arithmetic, bitwise, shift, unary `-` / `~` and the ordering operators reject a string, and mixing an integer with a string in `+`, `==` or `!=` reports `EX074`. A string in a numeric-only context (`#if` condition, `#for` range, `#repeat` count) reports `EX074` as well; a single-quoted or backquoted string is not a compile-time value at all and reports `EX020`.
- The pure string builtins are `str(x)` (base-10 decimal), `hex(n)` (lowercase hexadecimal without a `0x` prefix), `strlen(s)` (byte length) and `substr(s, start, len)` (byte slice). An out-of-range `substr` reports `EX075`; a synthesized string longer than 65,536 bytes reports `EX076`.
- A `LVAL_STR` binding substituted into a normal statement emits one quoted string token, so `db BANNER, 0` consumes it exactly like a literal string.

