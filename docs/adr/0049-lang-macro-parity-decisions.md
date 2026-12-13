---
title: "P13 language-side alignment: `%rotate` / `%00` / `%?` not included in lang syntax"
adr_id: ADR-0049
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0049 P13: `%rotate` / `%00` / `%?` not included in lang syntax

- **Status**: Accepted (2026-11-20, confirmed by the user on the "B decision-only batch" option)
- **Date**: 2026-11-20
- **Scope**: `docs/syntax-v0.1.md` §10/§11, `docs/guide-user-manual.md` §4.1, `docs/plan/roadmap.md` §12, `docs/development-status.md`; **no code change, no syntax change, no generated-artifact change, no preproc frontend change**
- **Related**: P13 in `plan/roadmap.md` §12; the same batch of keywords on the preproc side see `macro-system.md` §4.3 (the `%00`/`%?`/`%??` in the substitution table) and §4.5 (`%rotate`), `keywords.md` §4.4 and §4.8 (**all remain unchanged**); the lang-side parameter categories `syntax-v0.1.md` §4.4, `#local` §4.5, `#for` §5.2, name substitution §8.2, compile-time value domain §8.3

## 1. Background and problem

P13 in `plan/roadmap.md` §12 is "language-side alignment items: `%rotate`/`%00`/`%?` equivalents", originating from the comparison table in `syntax-v0.1.md` §10 — that table maps `%macro`→`#macro`, `%if`→`#if`, `%rep`→`#repeat`, `%assign`→`#var` item by item, and writes "not included, TBD" only on these three plus the "string macro instructions".

The cost of TBD is decidable: it makes "the lang frontend lacks this item" look the same as "the lang frontend decided not to have this item". A later contributor either redoes the same argument or fills it in following NASM — yet these three cannot be filled into lang's semantic framework (reasons in §2).

This ADR's conclusion is **all three get no syntax**, fixing the reasons down so §10 no longer has a TBD.

## 2. Decision

### D1 `%rotate` not included: the main usage is already covered by `#for`

In NASM, `%rotate`'s real usage is "consume arguments while looping":

```nasm
%macro pushregs 1-*
%rep %0
    push %1
    %rotate 1
%endrep
%endmacro
```

lang expresses the same thing without rotation (`syntax` §5.2 "`tokens` parameter: split at top-level commas"):

```text
#macro pushregs(regs...) {
    #for (r in regs) { push r }
}
```

`regs...` binds to a `tokens` value; `#for (x in regs)` goes through the `LANG_SEQ_SOURCE` branch (`src/lang_exec.c:1762`) to split at top-level commas and bind item by item, and list literals and integer ranges work the same way. Traversal is already solved.

`#rotate`'s remaining increment is only "shifting the fixed formal-parameter slots as a whole" (e.g. shifting left by one each round). Its cost is not one or two functions, but turning "formal parameter = read-only binding written once at the call site" into "mutable slots", and it immediately runs into §4.4's category contract: see §3 rows 1 and 2.

One more conflict with the hygiene mechanism: `#local`'s fresh-name granularity is "each macro expansion × each declaration point" (§4.5), which has no defined relationship with "which round the slot has rotated to". Introducing mutable slots would require defining cross semantics for these two counters, yet the benefit only covers the small class of "all-`tokens` formal parameters" macros.

### D2 `%00` not included: it needs `%+`, and lang's substitution does not merge tokens

In NASM, `%00` only serves "name concatenation":

```nasm
%macro m 0
%%loop:                 ; the internal spelling is the ..@<index>. that %00 gives
    jmp %%loop
%endmacro
%define lbl %00 %+ done   ; concatenates ..@1.done
```

lang covers the same thing with `#local` (§4.5): after declaring `#local loop`, the `loop:` and `jmp loop` inside the macro body emit `..@<expansion index>.loop`, and it is **hygienic** — a declared name must not appear as an identifier outside that block, otherwise definition reports `local 'tmp' escapes its block`.

The non-portable point is the substitution model: lang's substitution is **token-sequence juxtaposition** (§8.2), so juxtaposing `a` and `b` is still two tokens and never merges into one identifier; lang has no `%+`, and no proposal to introduce it. So even exposing the prefix gives nothing to concatenate with — forcing a `local_prefix()` builtin would provide a value that "can only be generated, never concatenated".

### D3 `%?` / `%??` not included: the two are identical in lang

In NASM, `%?` (call-site spelling) and `%??` (declaration-site spelling) **may differ**, relying on `%imacro`'s case-insensitive matching; its other use is still `%+` for concatenating symbol names.

lang's macro names are **case-sensitive** (manual §3.4 "macro names and `#expr` names: sensitive"), and the call is the declaration name, so the two values are identical; an identical value that cannot participate in concatenation has no use point. Macro introspection needs ("is this name a macro", "is it defined") are already covered by `is_macro(name)` / `defined(name)` (§5.1).

### D4 The accompanying TBD: "string macro instructions" are likewise not included

§10 also has the row "string macro instructions | not included, TBD". It is not one of P13's three items, but the root cause is the same: `%strcat`/`%substr`-class instructions all produce **new strings or new identifiers**, while lang's compile-time values are only int64 (§8.3: string literals and `$` are not compile-time values). The same conclusion is recorded: **not included**.

### D5 Documentation wording

- `syntax-v0.1.md` §10: the two TBD rows change to "not included (ADR-0049)" with a parenthetical reason; §11 changes from "items marked TBD are not yet included" to "all settled; reopening requires a new proposal + new ADR".
- `guide-user-manual.md` §4.1's "**not present**" list gains one item (all three stated at once).
- `plan/roadmap.md` §12's P13 changes from "outlook" to "settled".
- **The preproc frontend is untouched**: `%rotate`/`%00`/`%?` keep their semantics and implementation exactly as they are in `macro-system.md`, `keywords.md`, `src/macro.c` and its unit tests. This ADR only constrains the lang frontend.

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Implement `#rotate (n)`, restricted to "all-`tokens` formal parameters" macros (validated at definition time) | The remaining increment is only "shifting fixed slots by a step", which is exactly the class of macros `#for` already handles; it also requires "mutable slots", which have no definable cross semantics with `#local`'s expansion-level fresh-name granularity |
| Implement `#rotate` and allow cross-category rotation | Would need rules for 4 value classes × 4 slot classes: after `LVAL_STMT` lands in a `tokens` slot, `subst_tokens()` has no defined behavior; `ident`/`value` error positions would drift from the call site into the macro body, violating §4.4 "category is a call-site contract" |
| Provide a `local_prefix()` builtin to replace `%00` | The language has no `%+`, so the return value cannot participate in name concatenation, only be printed; `#local` already produces the same spelling automatically and is more hygienic |
| Provide a `macro_name()` builtin to replace `%?` | The return value is always equal to the declaration name, giving no use point; and it would break the "compile-time values are only int64" boundary (§8.3) |
| Keep TBD unchanged, only record this round | TBD has sat for several rounds and is itself the source of repeated argumentation; the user already selected "decision batch" on the options |

## 4. Consequences

- **Zero code change**: `src/lang_*.c`, `src/macro.c`, `tools/insns.dat`, generated artifacts and the CTest case count (242) are all untouched; the lexical DFA and instruction-table checks are unaffected.
- **Spec tightened**: `syntax-v0.1.md` §10/§11 no longer has a TBD, and "not included" is now a decidable conclusion; reopening later requires a new proposal + new ADR (this ADR's number is not recycled).
- **Negative consequence**: when a "consume the same argument set by step or in pairs" pattern genuinely appears, the lang side will be more verbose than NASM — `#for` gives elements but not indices, so one can only reshape the data (splitting the list into several `#const`/formal parameters). If this workaround recurs in real sources, D1 was misjudged; reopen per §5 item 1.
- **Index**: `adr/README.md` table gains one row; ADR number continuity is maintained by `check_docs.py`.

## 5. Review triggers

1. When the corpus or user sources show "consuming the same argument set by step/in pairs" and the `#for` workaround exceeds three lines — **two occurrences trigger** rejudging D1.
2. When lang introduces token concatenation (a `%+` equivalent) — then the "`%00`/`%?` have nothing to concatenate with" premise lapses, and D2/D3 must be rejudged.
3. When lang introduces string-shaped compile-time values — rejudge D4 when a `%strcat`/`%substr`-class need genuinely appears.
4. When the preproc frontend is deprecated, or the two syntaxes merge — this ADR's "preproc untouched" premise disappears.
