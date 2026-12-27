---
title: "P27-M4: hygienic identifier synthesis (`#ident(...)`) not included, design frozen"
adr_id: ADR-0244
version: 0.3
status: Superseded
owner: funnyddq
last_reviewed: 2026-12-28
category: decision
source_of_truth: true
---

# ADR-0244 P27-M4: `#ident(...)` hygienic identifier synthesis not included

- **Status**: **Superseded** (2026-12-27; ADR-0261 reopens P27-M4 and delivers `#ident(...)` / `#sym(...)`, so D1 below no longer holds)
- **Superseded by**: ADR-0261
- **Date**: 2026-12-17
- **Scope**: `docs/syntax-v0.1.md` §10/§11 wording, `docs/plan/roadmap.md` §17 M4, `docs/development-status.md`, `docs/development-log.md`, `docs/adr/README.md`. **No code, no syntax change, no generated-artifact change, no preproc or `lang` implementation change.**
- **Related**: ADR-0049 (§2 D2/D3 and §5 review trigger 2), `docs/plan/roadmap.md` §17 P27-M4, `docs/syntax-v0.1.md` §4.4 (`ident` parameters), §4.5 (`#local`), §5.2 (`#for` ranges), §6 (hygiene), §8.2 (substitution), §8.3 (int64-only compile-time values), §10/§11.

> **Superseded (2026-12-27)**: ADR-0261 reopens P27-M4 and implements identifier synthesis as
> `#ident(...)` (hygienic) plus `#sym(...)` (explicit public symbol), together with compile-time
> string values (`LVAL_STR`). The decision recorded in D1 below is kept as history; the frozen
> design in Appendix A became the implemented design, and the "not included" rows in
> `docs/syntax-v0.1.md` §10 / §11 were replaced accordingly.

## 1. Background and problem

P27-M4 in `docs/plan/roadmap.md` §17 is the optional item "controlled hygienic identifier synthesis (`#ident(...)`, triggering `ADR-0049` §5 review)". The idea: a macro body can synthesize a fresh identifier from parts, e.g. `#ident(entry, i)` producing a hygienically prefixed name that differs per evaluation. That would close the one gap `#local` leaves open.

`#local` (§4.5) has a fixed granularity: **one fresh name per macro expansion × per declaration point**, and the name does not change when the same expansion loops multiple times. Therefore a `#for` body cannot declare per-iteration labels through `#local`; a second iteration that defines the same label reports an ordinary duplicate definition. That behavior is deterministic and documented, not a defect.

The proposed `#ident(...)` would be a narrowly scoped splicing form: parts restricted to identifiers and non-negative integers, the result always prefixed with the expansion number (`..@<n>.<parts>`), usable only inside a `#macro` body. That is exactly a "token concatenation" capability, which `ADR-0049` §5 review trigger 2 says must cause D2/D3 to be rejudged.

## 2. Decision

### D1 Not included

`#ident(...)` is **not introduced**. `#local` plus `#for` covers the common case (per-expansion fresh labels); the remaining case (per-iteration distinct names with a dynamic count) has no consumer and is served by explicit unrolling or fixed names. The language keeps the property that compile-time values are only int64 (§8.3) and that substitution is token-sequence juxtaposition (§8.2) with no general pasting operator.

### D2 Evidence: no consumer

- The downstream corpus was inspected read-only (`C:\Users\marcv\src\hexminds\matum`, all `.asm` sources): zero occurrences of NASM `%+` / `%%name`, MASM `&` concatenation, or `LOCAL` declarations. The pattern this feature would serve does not appear in the project's main assembly corpus.
- `--frontend=lang` has no external user corpus beyond the test suite; adding syntax ahead of a consumer would be speculative and would enlarge the specification and diagnostic surface (`EX069`/`EX070`, `syntax-v0.1.md` §4.8, manual updates, ADR-0049 addendum).

### D3 Design frozen, not deleted

The full `#ident(...)` design is preserved in Appendix A so that a future decision does not repeat the argumentation. Reopening still requires a new ADR; Appendix A is the starting point, not an authorization.

### D4 Rejudgment of ADR-0049 D2/D3 (review trigger 2 consumed)

`ADR-0049` §5 item 2 ("when lang introduces token concatenation, rejudge D2/D3") is answered here. Because `#ident(...)` is **not** introduced, the premise of D2/D3 does not lapse: there is still no `%+` equivalent. Even under the frozen Appendix A design the conclusions would not change:

- D2 (`%00`): `#ident` would supply the hygienic prefix automatically, which is `%00`'s only legitimate use; there would still be no user-visible pasting operator to combine the prefix with arbitrary text.
- D3 (`%?` / `%??`): lang macro names are case-sensitive and an identifier can be passed to `#ident(...)` literally, so a "macro name value" still has no use point.
- D4 (string macro directives): unchanged; `#ident` produces an identifier, never a string value.

ADR-0049 text is not edited; this ADR is the recorded rejudgment.

### D5 Documentation wording

- `syntax-v0.1.md` §10 gains one row: NASM `%+`-class token pasting is **not included** (ADR-0049 / ADR-0244; the hygienic alternative is designed but deferred, Appendix A).
- `syntax-v0.1.md` §11 records that P27-M4 is settled (not included) and that reopening needs a new proposal and a new ADR.
- `plan/roadmap.md` §17 marks M4 closed by this ADR.
- `development-status.md` moves P27-M4 out of "Not started" into the completed/closed summary; `development-log.md` gains one entry.

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Implement `#ident(...)` now per Appendix A | No consumer in the repo, matum corpus, or user code; the cost is a new syntax form, two diagnostics, a spec section, and an ADR-0049 addendum, all for an unexercised pattern |
| Keep the roadmap item as "Optional / Not started" without a decision | That is the TBD state ADR-0049 was written to eliminate; it invites the same argument every planning round |
| Introduce general `%+`-style token pasting | Violates the hygiene goal (results could become user-visible symbols), contradicts ADR-0049, and is strictly more powerful than what any consumer needs |
| Non-hygienic synthesis with collision checks | The macro layer has no symbol table; collisions can only be detected at assembly time, after names have been emitted, so the check would be late, partial, and inconsistent with `#local`'s definition-time checks |
| Rely on `#local` alone and document nothing | The per-iteration gap is real and would keep resurfacing as an undocumented limitation; Appendix A plus review triggers make it a decidable non-goal |

## 4. Consequences

**Positive**

- P27 (and the roadmap's last optional item) closes without speculative syntax or diagnostic codes.
- The design and its rationale are preserved; a future reopen starts from Appendix A instead of re-deriving the semantics and the rejection reasons.
- Zero code, test, generated-artifact, or gate change beyond documentation.

**Negative**

- Macros that genuinely need per-iteration distinct names must be unrolled explicitly or use fixed names, which is more verbose; this is the accepted trade-off.
- If the pattern later appears twice in real sources, this decision must be overturned by a new ADR (see §5), not patched ad hoc.

**Neutral**

- No existing program changes behavior; `#local`, `#for`, parameter categories, `%`-preproc directives, and `--syntax=nasm`/`masm` are untouched.

## 5. Review triggers

1. Real sources (this repo, `matum`, or user code) contain **two occurrences** of a loop that needs per-iteration distinct symbol names where the workaround exceeds three lines.
2. A code generator or downstream tool needs synthesized `lang` symbol names as an output contract (e.g. `matum` emitting `lang` sources).
3. `#local`'s granularity changes to per-iteration, which would remove the gap this item was meant to fill.
4. lang gains string-valued compile-time values or a general splicing operator for unrelated reasons, making a narrow `#ident(...)` redundant or newly affordable.

## 6. Appendix A — frozen `#ident(...)` design (not implemented)

### A.1 Semantics

1. Form: `#ident(part1, part2, ...)`, only inside the token stream of a **normal statement** (label position, operand position, or mnemonic position).
2. Allowed only inside a `#macro` body; at top level there is no expansion number, and the form reports `EX069` ("`#ident` is only allowed inside `#macro`").
3. Each part is first substituted with the same name-substitution pass as normal statements (`#const`, `#var`, formal parameters, `#for` variables expand), then must be exactly one token: an identifier (used verbatim) or a non-negative integer literal (normalized to decimal text). Anything else — string, float, negative integer, bracketed operand, or an empty part — reports `EX070` ("`#ident` argument must be a non-negative identifier or integer literal").
4. The first part must be an identifier so the result starts with a letter or underscore.
5. The result is spelled `..@<expansion-number>.<part1><part2>...`, sharing the `#local` hygienic namespace. Same expansion + same parts = same name; different expansion or different integer parts = different name.
6. It is not a value: it cannot appear in `#const`, `#var`, `#if`, `#expr`, or a `#for` header; those positions reject it at parse time.
7. The spelling cannot be written directly in source (`..@N.x` is output-only), so it cannot create a user-visible symbol and cannot escape the hygiene boundary.
8. Determinism: evaluation is inline; two references with equal parts in one expansion denote the same symbol.

### A.2 Examples

Loop-distinct labels (the gap `#local` cannot fill):

```text
#macro dispatch_table(n: value) {
    #for (i in 0..n) {
        dq #ident(entry, i)
    }
    #for (i in 0..n) {
        #ident(entry, i):
            mov eax, i
            ret
    }
}
dispatch_table(3)
```

In expansion 1 this emits `dq ..@1.entry0` … `dq ..@1.entry2` and matching `..@1.entry0:` …
`..@1.entry2:` labels. The two `#for` loops share the expansion number, so the table resolves.

Same-name reuse within one expansion:

```text
#macro guarded(mask: value) {
    test eax, mask
    jz #ident(skip, mask)
    add eax, 1
    #ident(skip, mask):
}
```

`guarded(4)` then `guarded(8)` yield `..@1.skip4` and `..@2.skip8`; identical masks in different
calls still differ by expansion number.

Rejected forms:

```text
#ident()                // EX070: at least one part
#ident(1, x)            // EX070: first part must be an identifier
#ident(buf, 1.5)        // EX070: float is not a part
#ident(buf, [rax])      // EX070: operand is not a part
#ident(buf, "x")        // EX070: string is not a part
#ident(buf, -1)         // EX070: negative integers are not identifier characters
#ident(buf)             // at top level: EX069
#const x = #ident(a, 1) // parse error: not an expression
```

### A.3 Implementation sketch (for the future ADR)

- `src/lang_parser.c` (`parse_meta_stmt`): when the directive name is `ident`, rewind two tokens and
  call `parse_raw`, so a statement-leading `#ident(...)` stays inside a raw statement.
- `src/lang_exec_macro.c` (`subst_tokens`): recognize the `#` + `ident` + `( ... )` group, substitute
  the parts, validate, and emit one `IDENT` token; guard on `ex->mctx` (`EX069`) and use
  `ex->serial` for the expansion number.
- `src/diag_codes.def`: `EX069` / `EX070`; regenerate `src/diag_codes_table.h` and
  `docs/diagnostics.md`.
- Tests: `tests/unit/test_lang_exec.c` (red phase first) plus a `TestLangIdentSynthesis` black-box
  class (bytes, diagnostics, expansion-chain notes, determinism).
- Gates: full Debug/Release `ctest`, `gen_diag_codes.py --check`, and the documentation/gate suite.

## 7. Basis

- `docs/plan/roadmap.md` §17 P27-M4 row ("Optional controlled hygienic identifier synthesis
  (`#ident(...)`, triggering `ADR-0049` §5 review)").
- ADR-0049 §2 D2/D3 and §5 review trigger 2; `docs/syntax-v0.1.md` §4.4 (`ident` does not gensym),
  §4.5 (`#local` fresh-name granularity), §8.2 (juxtaposition substitution), §8.3 (int64-only
  compile-time values), §10/§11 (alignment table and open questions).
- Implementation evidence: `src/lang_exec_macro.c` (`call_macro` builds `..@<serial>.<name>` fresh
  names; `subst_tokens` performs identifier substitution), `src/lang_exec.c` (`exec_local` binds
  `LVAL_LOCAL` names from `mctx->fresh`), `src/lang_lexer.h` (`LANG_TOK_META` for `#`),
  `src/lang_parser.c` (`parse_meta_stmt`, `parse_raw`).
- Corpus evidence: read-only greps over `matum/**/*.asm` returned zero matches for `%+`, `%%name`,
  `&`-concatenation, and `LOCAL`.
