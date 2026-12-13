---
title: The listing's expansion chain and `%rep` iteration number
adr_id: ADR-0064
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0064 The listing's expansion chain and `%rep` iteration number

- **Status**: Accepted (funnyddq chose "listing expansion chain + iteration number" in the "next step" card on 2026-11-21, then "one chain at line end" and "cap at 8 levels" in the format card; yellow zone — changes the `%line` output contract and the `-l` generated-artifact contract, which per `process/change-control.md` §1 is L2 and needs an ADR + task card)
- **Date**: 2026-11-21
- **Scope**: `src/preproc.c` (`mark_output_line`'s chain assembly and dedup key), `src/lang_ir.{c,h}` (`LangSrcMark` becomes `chain` + `in_macro`), `src/lang_exec.c` (parsing multiple chain fields), `src/lang_asm.c` (line-end rendering, xref sorting), `tests/golden/expected/{line_markers,rep_line_markers}.asm`, `tests/unit/test_lang_asm.c`, `docs/syntax-v0.1.md` §9.5.1/§9.7, `docs/keywords.md`, `docs/05-high-level-design.md`, `docs/language-spec.md`, `docs/guide-user-manual.md` and the `.tex`, `docs/03-requirements.md`, `docs/07-traceability.md`
- **Prerequisites**: ADR-0063 (`%line`'s third field, `LangSrcMap`, listing source coordinates), ADR-0028 (the listing appendix), ADR-0062 (`line:column`)

## 1. Background and problem

ADR-0063 lets the listing say "this statement comes from `%two`", but only down to **the innermost level**, and `%rep` rounds do not appear at all. Two concrete gaps:

**① Nested macros lose the intermediate levels.** Measured, `outer`'s body calls `m`:

```
%line 9 "n.asm" "m"        ; db 7 comes from m
%line 9 "n.asm" "outer"    ; db 8 comes from outer
```

`db 7` is expanded from `m` inside `outer` (called on line 9), but the listing says only `m` — the reader cannot tell whether this `m` was called inside `outer` or elsewhere. The reverse is the same: `db 8` says `outer`, but the fact that it was called on line 9 is only indirectly expressed by the line number.

**② `%rep` rounds are entirely lost.** Two rounds of `%rep 2` produce two **textually identical** statements with the same line number and no annotation, so the reader cannot tell whether it is two rounds or a duplicate:

```
%line 3 "rep_line_markers.tasm"
    db 2
    db 2
```

The data is all in `TraceFrame`: the chain is `trace`'s `prev` chain, and a `%rep` frame's `iteration` increments each round (`name` is NULL only for `%rep` frames; ordinary macro frames have `iteration` always 0). What is missing is writing them out.

## 2. Decision

### D1 The chain is written as **trailing quoted fields** on `%line`, from inside out

```
%line <line> "<file>"                       ; top-level statement
%line <line> "<file>" "<innermost>"             ; single level (ADR-0063's shape, unchanged)
%line <line> "<file>" "<innermost>" "<outer>" ... ; multiple levels
%line <line> "<file>" "@2"                   ; round 2 of a top-level %rep
%line <line> "<file>" "%m" "@2" "<outer>"    ; m called in round 2 of outer
```

A `%rep` frame is written `"@<n>"`: `@` is not an identifier character and **cannot collide with macro names**, so no extra field type or separator syntax is needed — one quoted field is one frame. The order is fixed "inside out"; the first field is always ADR-0063's macro name, so old readers that read only the first field do not misread.

### D2 Chain depth cap is 8; beyond it write `"..."`

Recursive macros are allowed up to 256 levels (`--max-depth`), and without a cap the marker lines and listing lines would grow linearly with depth (worst case nearly 2 KB per line). 8 levels is enough to cover real macro libraries' nesting; the truncation marker is `"..."`, which is not a legal identifier and cannot be confused with a macro name.

### D3 The dedup key becomes **the whole chain**

ADR-0063's key is `(file, line, macro)`. With iteration numbers, two rounds of the same `%rep` are identical in file, line and macro name, differing only in the chain's `@1`/`@2` — the key must expand to `(file, line, whole chain)`, otherwise the two rounds share one marker and the second round is counted as the first. Implementation-wise, compare the assembled chain text (`last_marker_chain`) directly, which is simpler than comparing field by field.

### D4 Lang side: `LangSrcMark` uses `chain` + `in_macro`

- `chain`: a **display string** assembled once at parse time (`%m <- @2 <- %outer`), interned in the pool; keeping a structured chain is unnecessary — the listing only prints it.
- `in_macro`: **whether the chain contains a macro frame**. This bit cannot be inferred from "chain non-empty": a top-level `%rep`'s chain has only `@n`, and its column number is meaningful in the source, so columns cannot be dropped as they are for macro bodies (ADR-0063 D6).
- The number of trailing fields is unlimited; each segment must be either `@<decimal>` or an ordinary macro name, otherwise `AS240` (reusing ADR-0063's code, message changed to `[<macro>...]`).

### D5 Listing line end: `  ; <- <chain>`

```
    9  0000  01                       db 7  ; <- %m <- @2 <- %outer
```

Appears only when the chain is non-empty. Top-level statements are not annotated (consistent with ADR-0063).

### D6 xref references sort by the **mapped source position**

Left over from ADR-0063: `refs` still sorts by `.pp` position, so macro-internal line 9 may sort before macro-external line 5. This ADR pays it off along the way: each group of references is first mapped to source coordinates, then sorted by `(line, column)`, where **no column (inside a macro body) is treated as column 0** — on the same line, "one place inside a macro" sorts before "outside a macro with a column", consistent with the listing's top-down reading order.

### D7 Still not covered

- **Call-site position of each level**: only the outermost line number is given; intermediate levels' `file:line:col` are not written (otherwise each field would carry two more numbers, tripling marker line length). To inspect intermediate levels, look at the macro definition.
- **Total number of `%rep` rounds**: only which round this is (`<n>` has no `/total`). The total would require storing `count` in `TraceFrame`, and "total" is meaningless when `%exitrep` exits early.
- **Sequence numbers of `%while`/`%for`-style loops**: they do not produce a `TraceFrame`.
- **A style switch for the chain**: not added (following ADR-0028 D1 / ADR-0060 / ADR-0062 / ADR-0063).

## 3. Alternatives and rejection reasons

| Alternative | Rejection reason |
| --- | --- |
| **Independent paired `%trace` markers** | The same problem: the macro body's end must add a clear marker, and the two same-line-macro and nesting cases both need extra state; `%line` has built-in boundary semantics |
| **Assemble into one field `"m<-outer"`** | Escaping rules for macro names and separators must be defined (what if a macro name contains `<-`), and `@n` cannot be expressed; multiple quoted fields have no escaping problem and are consistent with ADR-0063's "append fields" |
| **Path-style `"outer/2/m"`** | Order is the reverse of D1 (outside in), conflicting with ADR-0063's already-shipped "first field = innermost" |
| **Give only the innermost level + a depth count** | The listing is shorter, but the names on the chain remain invisible — exactly what this ADR is solving |
| **Put the chain in a separate `; macros` appendix section** | One more lookup jump, and the appendix and the inline annotation would need two key schemes; one chain inline reads as "who generated this" |
| **No chain depth cap** | Recursive macros can reach 256 levels, and marker lines and listing lines grow linearly with depth, at a depth no human reads |

## 4. Consequences

**Positive**

- Every level of a nested macro is visible, and `%rep` rounds are visible (including top-level `%rep`, independent of macros);
- Old readers that "read only the first quoted field" still get the innermost macro name — the extension is purely additive;
- xref order matches reading order, paying off ADR-0063's leftover tail.

**Negative**

- `.pp` grows: each marker gains several fields by depth (worst case about 100 B per marker at 8 levels);
- `rep_line_markers`'s expected file must change (one `%line 3` becomes two, with `"@1"`/`"@2"`) — the only existing golden this ADR touches;
- Line-end comments grow longer, and long macro names plus long chains push lines very wide (the listing does not wrap, consistent with existing trade-offs).

## 5. Evidence

- `src/preproc.c`: `TraceFrame` (`name` NULL and `iteration > 0` means a `%rep` frame), the `%rep` expansion loop (`tf.iteration = i + 1`), `mark_output_line`.
- `src/lang_ir.h`: `LangSrcMark` (the `{pp_line, src_line, file,
  macro}` introduced by ADR-0063).
- `src/lang_asm.c`: `src_line_of` / `src_in_macro` / xref rendering.
- Measured: nested output of `%macro m 1` + `%macro outer 0`, and `%rep 2` output (see §1).

## 6. Validation plan (at landing)

1. `line_markers` expected file: the nested-macro line changes from `"m2"` to `"m2" "outer"`;
2. `rep_line_markers` expected file: one marker becomes two (`"@1"`/`"@2"`);
3. unit tests: a three-level nested chain, `@n` of a top-level `%rep`, truncation at the cap of 8, `AS240` for a non-digit after `@`, the difference between `in_macro` and "chain non-empty" (top-level `%rep` references **keep their column**), xref sorted by source position (macro-internal 9 after macro-external 5);
4. Debug/Release ctest 262/262 each; all seven gates green.
