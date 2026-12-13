---
title: The listing cross-reference is precise to the column
adr_id: ADR-0062
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0062 The listing cross-reference is precise to the column

- **Status**: Accepted (funnyddq chose "cross-reference precise to the column" in the "next step" card on 2026-11-21; yellow zone — changes the `-l` generated-artifact contract, which per `process/change-control.md` §1 is L2 and needs an ADR + task card)
- **Date**: 2026-11-21
- **Scope**: `src/lang_asm.c` (`XrefRec`/`XrefSlot`/`XrefOrder`/`XrefAgg` gain a column number, `xref_hash`, the `asm_note_ref` call site, the two comparators, the xref section of `render_listing_symbols`), `tests/unit/test_lang_asm.c`, `tests/golden/expected/lang_listing.lst`, `docs/syntax-v0.1.md` §9.7, the `-l` section of `docs/guide-user-manual.md` and the `.tex`, `docs/03-requirements.md` (the listing entries outside FR-90; a new FR), `docs/07-traceability.md`, `docs/development-{status,log}.md`
- **Prerequisites**: ADR-0028 (the listing's symbol table and cross-reference appendix, whose §5 explicitly says "not covered: reference positions precise to the column (line only)"), ADR-0034 (the xref dedup table and two-level sorting), ADR-0060 (the statistics appendix, likewise a precedent for adding a listing section)

## 1. Background and problem

The `; xref` section currently gives only line numbers:

```
; xref (1)
symbol            refs
msg               4, 7, 9
```

ADR-0028 §5 listed "precise to the column" under "not covered", because the reference collection point at the time was the `LANG_EXPR_IDENT` branch of `asm_eval()`, where only `e->line` was passed out. But `LangExpr` already carries `col` (that is what diagnostics use), so **the data is already at hand**; what is missing is storing and printing it.

The pain point is concrete: when several references appear on one line, the line number cannot locate the position.

```asm
    db msg - start          ; both symbols are on line 4
```

Today it outputs `msg 4` and `start 4`, and the reader has to find which is which on that line. With column numbers they separate at a glance.

## 2. Decision

### D1 Output format: `line:column`

```
; xref (2)
symbol            refs
msg               4:8, 7:8
start             4:14
```

Three reasons:

1. **Consistent with diagnostic coordinates**. Diagnostics are `<file>:<line>:<col>` (`tatum-dbg:1:9`, `a.asm:2:13`), and the listing uses the same "line:col" reading, so there is no second convention to learn.
2. **A comma cannot be used**. The `refs` column is itself a comma-separated list, so writing `4,13` would become `4,13, 7,13` — the reader cannot tell which are lines and which are columns, nor how many references there are.
3. **Two columns cannot be used**. Giving `line`/`col` a column each means a symbol with N references takes N rows, degrading `; xref` from "one symbol per line" to "one reference per line" and multiplying the appendix length several times.

### D2 Column semantics: the start column of the identifier token (1-based)

`mov cx, msg + 1` records `msg`'s column, not that of `+ 1`, nor the whole statement's; `db msg - start` records two different columns within the same statement. This is the same stance as diagnostics pointing at "the token that has the problem".

### D3 The dedup key becomes (name, line, column)

It currently dedups by `(name, line)` (ADR-0034 D1). With columns, two references on the same line at different columns **are recorded separately**:

```asm
    db msg - msg        ; refs become 4:8, 4:14 instead of 4
```

Reason: xref's purpose is "jump to the reference", and two places on the same line with different columns are two different positions; swallowing the second amounts to deciding for the reader that "this line only needs one look", whereas in correctness terms they are two independent references.

This is a **revision** of ADR-0034 D1, not a supplement. ADR-0034 treated "the same symbol referenced multiple times on the same line is recorded once" as property ②, with the reason "the two-pass evaluation + relaxation rounds all hit repeatedly". Narrowing "same place" to `(line, column)` keeps that reason valid — the repeated hits are indeed the same place, with the same key, still recorded once; but **the statement "once per line" no longer holds**, and the scale test's property ② in `test_lang_asm.c` must be rewritten accordingly (`dw C - C` goes from "only one `7` appears" to `7:8, 7:12`).

### D4 The sort key extends to the column in step

- Group sorting: `(name, line, column)` — after grouping, the same name is adjacent and `(line,column)` is ascending within a group, still needing no per-group qsort (ADR-0034 D2's property holds).
- Aggregate sorting: `(minimum (line,column), first_seen)` — the second key still cannot be omitted (ADR-0034 D3: output order must be deterministic when two symbols are referenced on the same line).

### D5 Memory and performance

| Struct | Before | After | Note |
| --- | --- | --- | --- |
| `XrefSlot` | 24 B (`name` 8 + `hash` 8 + `line` 4 + padding 4) | 24 B | `col` fills the existing padding, **zero growth** |
| `XrefRec` | 16 B (`name` 8 + `line` 4 + padding 4) | 24 B (+`col` 4, padding becomes 4) | 100k references +800 KB, acceptable (the listing is an optional artifact; when `want_list` is false nothing is collected) |
| `XrefOrder` | 24 B | 24 B | as above, padding |

The hash function mixes in one more `col`, at negligible cost (FNV-1a is one multiply-add per byte).

### D6 Scope of the incompatible change

The `refs` column of `; xref` changes from `4, 7, 9` to `4:13, 7:13, 9:13`. This is a **breaking change to the generated-artifact contract**, requiring sync of:

- regenerated `tests/golden/expected/lang_listing.lst`;
- assertions like `line_ends_with(l, "4")` in `tests/unit/test_lang_asm.c` changed to carry columns;
- the "cross-reference is line-only, not column" statement in `syntax` §9.7 rewritten;
- the `-l` example and limitation paragraph in the manual md/tex.

**No switch is added** (the same trade-off as ADR-0028 D1 and ADR-0060: do not add a switch for something expressible by default behavior; the line number is still in the prefix, so readers who need the old format can cut at `:`).

### D7 Still not covered

- Distinguishing "read" from "write" in cross-references (this language has no writable symbols).
- The "came from a macro" annotation for macro expansion (another ADR-0028 §5 item, requiring IR tracing).
- `$` does not enter xref (it is not a symbol); label-definition lines do not count as references (status quo, unchanged).

## 3. Alternatives and rejection reasons

| Approach | Rejection reason |
| --- | --- |
| Keep line-only | ADR-0028 §5's original state. Scenarios like `db msg - start` with multiple references on one line cannot locate the exact position, which is exactly xref's purpose |
| `line,col` (comma-separated) | Conflicts with the `refs` list separator: `4,13, 7,13` cannot be parsed |
| `line(col)` | Confused with call syntax `NAME(args)`; parentheses in the listing are already taken by macro-expansion information |
| Split into `line`/`col` columns | One symbol with multiple references takes multiple rows, doubling the appendix length and breaking "one symbol per line" scannability |
| Give only the column, not the line | The line is the primary key (readers find the line first, then the column), and existing assertions and goldens are line-based |

## 4. Validation plan (at landing)

1. **Single reference**: `msg` referenced once → `4:13`;
2. **Multi-line references**: three places on different lines → ascending lines, each with its own column;
3. **Two references on the same line**: `db msg - msg` → `4:x, 4:y` (different columns, not merged);
4. **Column is the identifier, not the statement**: `mov cx, msg + 1`'s column is `msg`'s start column;
5. **Sorting**: aggregation by minimum (line,column), order still deterministic when two symbols are referenced on the same line (ADR-0034 D3's regression);
6. regenerate the `lang_listing.lst` golden, with the diff appearing only in the `refs` column of `; xref`;
7. full ctest in both configurations + the seven gates.
