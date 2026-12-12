---
title: Macro arguments split by depth/brace rules, done before the syntax layer
adr_id: ADR-0004
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0004 Macro arguments split by depth/brace rules, done before the syntax layer

- **Status**: Accepted
- **Date**: 2026-11-15 (recorded retrospectively)
- **Scope**: `src/preproc.c` (`parse_args` / `split_args`), macro semantics
- **Related**: `docs/macro-system.md` §3.3, `docs/keywords.md`

## 1. Background and problem

Arguments of a macro call must be split on commas, but a comma can appear inside nested parentheses (`%foo(a, (b, c))`) or be protected by braces (`%foo({a, b}, c)`). Splitting wrongly shifts every argument boundary, and the error usually surfaces only after expansion, in a strange form.

The other question was **which layer splits**: on the token stream (before the syntax layer), or after parsing the macro call into a syntax tree.

## 2. Decision

Arguments are split at the **token-stream layer**, before parsing, tracking two counters:

- `depth`: nesting level of parentheses, incremented after a left parenthesis and decremented after a right one; commas while `depth > 0` do not split.
- Braces `{...}`: commas inside do not split, and the braces themselves are stripped before passing.

Single-line macros track only `()`; multi-line macro calls track `()` and `[]` together (see `macro-system.md` §3.3). Each argument is recursively expanded before substitution (m4-style pre-expansion); the called macro is not yet on the stack at that point, so an argument may call it again.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Parse a syntax tree first, then split by AST | Macro arguments are arbitrary token sequences and need not form a legal expression; being forced to parse first moves syntax errors to places that should not report them |
| Split on commas without nesting tracking | `%foo(a, (b, c))` would split into three arguments, a silent semantic error |
| Use one rule for braces and parentheses | Braces must be stripped, parentheses must be kept (they are part of the argument); different semantics cannot be merged |

## 4. Consequences

**Positive**

- Argument boundaries match the shape of the source text, so users need no mental model of internal layers.
- Splitting happens before expansion, so error positions point at the exact column of the call site.

**Negative**

- Single-line macros do not track `[]` while multi-line macros do, so the argument rules of the two calls are not identical; a user writing `%foo([a, b])` gets a different result from the multi-line case, which the documentation must state.
- Stripping braces means literal braces cannot be passed directly in an argument.
- The `depth`/`brace` dual-counter implementation has edge cases (unclosed brackets, escapes) and needs targeted tests.

## 5. Review triggers

- A user report about argument boundaries appears that the current rules cannot explain.
- The new language front end (`--frontend lang`) also needs macro argument splitting, and the rules start to fork.
- The `[]` difference between single-line and multi-line macros causes real misuse (≥2 times).

## 6. Basis

- `docs/macro-system.md` §3.3 argument handling (top-level commas, `depth` counter, brace grouping, recursive expansion).
- The `parse_args` and `split_args` implementations in `src/preproc.c`.
- Commit `ab24573` (documentation of the algorithm).
