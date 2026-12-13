---
title: Expansion chain and empty-byte lines in listings (-l)
adr_id: ADR-0106
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0106 Expansion chain and empty-byte lines in listings (`-l`)

- **Status**: Accepted (reviewed 2026-11-27 before work started; 0.2 revised D2/D3, see §7)
- **Date**: 2026-11-27
- **Scope**: `src/preproc.c` (chain fields in the marker), `src/lang_ir.{c,h}` (`LangSrcMark` / `lang_srcmark_parse` / display-string assembly), `src/lang_asm.c` (listing rendering), `docs/syntax-v0.1.md` §9.7, `docs/reference/` (listing chapter), `tests/golden/` (cases with `%line`), new unit tests
- **Related**: ADR-0064 (expansion chain: name + iteration, 8-level truncation), ADR-0063 (macro-expansion origin marker), ADR-0062 (cross-references carry columns), ADR-0070 (per-statement listing records and `%line` dedup criterion), ADR-0098 (`#def` definition-site triple, whose form this ADR follows)

## 1. Problem

`docs/syntax-v0.1.md` §9.7 itself records three "current limitations", all listing readability gaps rather than correctness problems:

1. **The call site of each macro layer is not written**. The chain has only names (`%inner <- %outer`), and the location is only the outermost source line. Following the chain to find "which line called this `%outer`" requires manual searching—the most time-consuming part with multi-level nesting.
2. **`%rep` gives only "which iteration", not the total**. Seeing `@2` cannot tell whether a third iteration exists. (Version 0.1 also said "`%while`/`%for` have no index at all"; those two directives do not exist, see D3.)
3. **`res*` lines in a `nobits` section have no length**. That line's byte column is naturally empty (`nobits` writes nothing to the file), and nothing follows the source text, so "how many bytes does this occupy" requires going back to the count and element width in the source file—when the whole point of the listing is not having to go back.

## 2. Decisions

### D1 Per-layer call site: add a `#at` triple

The marker's trailing fields (`%line <line> "<file>" ...`) gain a new form:

```
"#at" "<file>" "<line>"
```

It appears in **macro-frame** order (inner → outer, skipping `%rep` loop frames), right after the chain field, alongside ADR-0098's `#def` triple. `LangSrcMark` gains an array `ats` isomorphic to `defs` (`LangMacroAt { const char *file; int line; }`).

**Alignment relies on order, not names**: the traversal condition for `#at` is **textually identical** to the macro-name branch of `marker_chain_text()` (skip when `iteration > 0 || !name`), so the k-th macro name in the chain corresponds strictly to the k-th `#at`. Rendering walks the chain, does not consume on `@n`, and consumes one on each macro name.

When rendering the listing, the location is appended after the corresponding macro name:

```
  ; <- %m (a.asm:12) <- %outer (main.asm:3)
```

Invariants: **the chain depth cap is still 8 levels**, and `"..."` is still written at the cap; `#at` and `#def` each truncate at their own cap without squeezing each other out.

Rejected form: gluing the name and location into one token (`"m@a.asm:12"`). Reason: `@` is already taken by iteration (`@2`), so it would require a different separator or splitting the string at parse time; and `lang_srcmark_parse` already has a mature branch for "keyword-led triples" (`#def`), which is the smallest change when copied.

### D2 `%rep` writes the total: `@<i>/<n>`

`%rep`'s iteration count is evaluated and fixed before expansion, so it is written directly.

The parser accepts two forms: `@<n>` (old form, total unknown) and `@<i>/<n>` (total known). The former displays as `@3`, the latter as `@3/5`—**never invent** an unknown total.

> Version 0.1 once proposed "display `@2/?` when the total is unknown". 0.2 voids it: `?` only makes sense when loops such as `%while` with "unknowable total" exist, and such directives do not exist in tatum at all (see D3); writing it in would be a dead form that never appears.

### D3 ~~`%for` / `%while` also get an index~~ (voided in 0.2)

Version 0.1 said "`%for`/`%while` currently do not enter the chain and the frame's `iteration` is 0", on a false premise: **tatum does not implement `%while` or `%for`**—`pp_directive_depth()` falls through to the trailing `PP070 unknown directive` for both names, and `src/preproc.c` has no code that builds frames by `while`/`for`. Searching the whole repository for `%while`/`%for` hits only that limitation sentence in `docs/syntax-v0.1.md` §9.7, which itself is outdated in treating "loops other than `%rep`" as an existing capability.

This decision is void as a whole: without these two loop types, there is no "give them an index" either. The only multi-iteration frame that can appear in the chain is `%rep`, whose total is known (D2).

**Remaining work**: that limitation sentence in §9.7 must be corrected along with this card to "`%rep` is the only multi-iteration construct". If `%while`/`%for` are ever implemented, add the form per D2's "total unknown" branch then (`@<i>` is already enough; no `?` needed).

### D4 `res*` and `align` lines in `nobits` show their footprint

When rendering a line that "has no bytes but occupies space" (`b_len == 0 && size > 0`), append after the source:

```
    resb 16        ; occupies 16 bytes
```

Criterion:

- Append only when `b_len == 0`—normal `db`/instruction lines have bytes, the byte column already states the length, and adding it again is noise.
- `size` comes from the **first-pass layout** (the `AsmStmt` `size` field, same source as the address column), not recomputed from the source count: expressions such as `resb 4 * N` and `align` padding are only known after layout.
- `align` in a `nobits` section likewise writes no bytes but still reserves space, and follows the same rule (it too "has size but no bytes").
- The unit is always "bytes" and does not vary with `bits`; numbers are decimal, consistent with the statistics appendix.

### D5 Compatibility and invariants

- The **old form** of `%line` markers (only names and `@n`) remains valid: all new fields are optional, and `lang_srcmark_parse` still treats unknown trailing fields as macro names (current behavior), so hand-written `%line` cases do not break.
- Without `%line`, the listing still **shows no chain** (ADR-0063's premise is unchanged).
- The chain's display string is still assembled in one place, `lang_ir.c`, and the listing only prints it.
- No change to `--show-config`, no effect on artifact bytes, no new diagnostic codes—all three are pure presentation enhancements, and error paths (malformed markers) still use the existing `PA`/`LX` codes.

## 3. Alternatives and rejections

- **Print the chain as a multi-line tree**: rejected. The listing is fixed-width text with one statement per line; multiple lines would break `grep`/`diff` and the readability of existing goldens; for a tree structure use `-M` or diagnostic notes.
- **Write only the line number, not the file, for call sites**: rejected. Cross-file is the norm after `%include`, and a line number alone would confuse same-numbered lines in two files.
- **Put the `res*` length into the byte column** (such as `?? 16`): rejected. The byte column is "bytes actually written out", and injecting a nonexistent value would make people think those 16 bytes are in the artifact.

## 4. Consequences

**Benefits**: listings of multi-level macro and loop expansion can prove their own origin; the footprint of a `nobits` section is visible at a glance.

**Costs**: `%line` markers get longer (one extra triple per layer, capped at 8); golden cases with `%line` must be regenerated; `LangSrcMark` gains one dynamic array (`defs` already sets the precedent, with the same lifetime handling); `lang_srcmark_parse` gains one branch.

**Unaffected**: artifact bytes, diagnostic codes, `--show-config`, `tatum-dbg`.

## 5. References

- `marker_chain_text()` / `marker_defs_text()` in `src/preproc.c`: the existing forms of the two trailing fields (`"@%d"` and `"#def" "%s" "%s" "%d"`).
- `lang_srcmark_parse()` in `src/lang_ir.c`: trailing fields are handled in two ways, the `#def` branch and "everything else is a macro name".
- Listing rendering in `src/lang_asm.c`: `b_len`/`size` are already in the line record (first-pass layout gives `sec/off/size`, second pass gives `b_off/b_len`).
- The three limitations recorded in `docs/syntax-v0.1.md` §9.7.

## 6. Revisit triggers

- The total chain-field length exceeds 512 bytes → the layer count or field design needs a new form (then consider moving the chain into its own column in the statistics appendix).
- If `%while`/`%for` are implemented in the future (currently absent, see D3), their totals are unknowable, so present them with D2's "old form" `@<i>`; no new `?` is needed.
- If the listing switches to structured output (JSON/HTML, see the report side in `docs/test-cases.md`) → these three should be redone as fields rather than text suffixes.

## 7. 0.2 implementation revision (2026-11-27, review before work started)

Two deviations from 0.1, both **narrowings**:

1. **D3 voided as a whole**: `%while`/`%for` do not exist in tatum. The evidence is that the `pp_directive_depth()` dispatch chain in `src/preproc.c` has neither name (falling through to `PP070 unknown directive`), and no frame-building code can be found in the repository. Version 0.1 treated them as existing capabilities, a false premise inherited from the old limitation sentence in §9.7.
2. **`@<i>/?` deleted accordingly**: without loops whose "total is unknowable", the question-mark form would never appear. The parser recognizes only `@<n>` and `@<i>/<n>`.

There is also one **implementation-criterion completion** (no decision change): `lang_srcmark_parse()` originally "assembled the display string while parsing trailing fields", but `#at` appears **after** the chain fields, so the location was not yet known when assembling. It now uses two passes: collect chain fields/`ats`/`defs` first, then assemble the display string in one go. The display string is still generated in one place, `lang_ir.c` (D5 unchanged), and the listing side needs no change.
