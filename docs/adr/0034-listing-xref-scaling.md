---
title: "Listing cross-references at scale ((name,line) hash set plus sorted grouping)"
adr_id: ADR-0034
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0034 Listing cross-references at scale

- **Status**: Accepted (the user picked "deduplicate `--list` xrefs" on 2026-11-19)
- **Date**: 2026-11-19
- **Scope**: `asm_note_ref` in `src/lang_asm.c`, and the cross-reference part of `render_listing_symbols`

## 1. Background and problem

When ADR-0028 introduced the listing's `; symbols` and `; xref` sections, only correctness was considered: references were appended one at a time at the evaluation entry point (`LANG_EXPR_IDENT` in `asm_eval`), and duplicates of the same `(name, line)` were suppressed by a **linear scan of the collected table**; rendering then did a **linear scan of the aggregate table** per symbol, and a **linear scan** of the line numbers inside each aggregate to deduplicate. All three are "scan the existing items per item", which is quadratic as soon as the input grows.

Measured (Release, N each of `L_i: nop` + `jmp L_i`, references resolved in place and all reaching `asm_note_ref`; the control group is the same corpus without `-l`):

| N (references) | Assemble only | With `-l` | xref cost |
| --- | --- | --- | --- |
| 25,000 | 0.122s | 0.856s | 0.733s |
| 50,000 | 0.233s | 2.999s | 2.766s (3.8×) |
| 100,000 | 0.470s | 11.128s | 10.658s (3.9×) |

Double the size, nearly 4× the cost — textbook quadratic. The analysis note separately measured 800,000 lines at 13.6s (against 2.5s for plain assembly, 5.4×), consistent with this.

This path's input depends only on the **number of file lines**, not on instruction complexity, so it is easier to hit than the three fixed in TC-034: any source of a few hundred KB or more with `-l` will run into it.

## 2. Decision

### D1 Deduplication at insertion becomes a `(name, line)` open-addressing hash set

`asm_note_ref`'s linear scan is replaced by an FNV-1a open-addressing table (starting at 256 slots, doubling at load factor 0.7), keyed by `(name, line number)`. Entries store only a **name pointer** (the copy of the name is still owned solely by `xrefs[]`, not allocated twice), and comparison checks the line number before `strcmp`.

- Open addressing rather than chaining: entries are small three-word structs with no deletion, so open addressing saves the per-entry `next` pointer and malloc.
- Why deduplicate at insertion rather than "append everything, sort and deduplicate at render time": the number of reference observations is references × evaluation passes (two passes plus relax rounds), so appending everything inflates `xrefs` 2–3× and makes sorting 2–3× bigger too. Deduplicating at insertion keeps `xrefs` down to distinct entries, minimizing both memory and the later stages.

### D2 Aggregation at render time becomes "sort once, group once"

`render_listing_symbols` used to linear-scan `n_aggs` per reference to find the owning symbol. Now the index array of `xrefs` is sorted by `(name, line)` once (O(R log R)) and then a single sequential pass groups it — entries with the same name are necessarily adjacent, and line numbers within a group are already ascending (D1 guarantees no duplicate lines in a group).

This also drops "linear duplicate check of line numbers within an aggregate" and "`qsort` the line numbers of each aggregate": D1's deduplication already makes `(name,line)` unique within a group, and D2's sort key includes the line number, so each group comes out ascending for free.

### D3 Aggregate ordering moves from insertion sort to `qsort`, keyed by `(min line, first-reference order)`

Aggregates used insertion sort by "smallest referencing line" ascending (O(U²), U being the number of referenced symbols). Now `qsort` keys on `(min line, first-reference order)`.

**Both keys are required**: the old insertion sort only swapped when `aggs[j-1].min > cur.min`, so equal minima kept their creation order (stable) — and creation order is "the order in which they were first referenced". Sorting on the minimum line alone makes the output order undefined when **two different symbols are referenced on the same line** (e.g. `dw A-B`), so the listing would no longer be byte-identical to the existing one.

### D4 Not in this batch

| Item | Why not this batch |
| --- | --- |
| Name interning, so comparisons reduce to pointer equality | Belongs to the "token interning + arena" batch of ADR-0033 D4, and touches both the lexer and the IR; this batch's `strcmp` only runs during sorting and hash collisions, so it is no longer the bottleneck |
| Rendering cost of the `; symbols` section | That section is "one line of text per symbol", O(S), which cannot go lower; the output size of `--list` is what it is, not a complexity problem |
| The listing's byte-column rendering | Same: O(bytes), unrelated to xrefs |

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Replace all three with hashes, aggregation included | Aggregation is **batch** work: one sort plus one grouping pass beats maintaining a second table, in less code; this repo's existing style is "sort, then binary search or group" (ADR-0029, ADR-0033) |
| Sort and deduplicate only at render time, nothing at insertion | `xrefs` would inflate 2–3× (evaluation passes) and the sorting cost would grow with it; besides, `asm_note_ref` is called from the evaluation hot path, and an O(R) append is cheap in time but its memory cost cannot be recovered |
| Use a `(name, line)` sort instead of a hash for insertion-time deduplication | Insertion is **online** while sorting is batch; binary search would mean keeping a sorted array across every insert (O(R) shifting), which is no optimization at all |
| Add an "xref cap" switch when `-l` is on | It does not treat the cause: the user wants the complete xref, and every new switch adds a semantics surface and a test surface |

## 4. Consequences

- **Listing output is byte-identical**: not one line-number assertion in `golden_lang_listing` or the unit tests changes; the ordering semantics (ascending smallest referencing line, ties broken by first-reference order, ascending line numbers within a group) are preserved explicitly by D2/D3.
- Zero cost without `-l`: `asm_note_ref` still returns early on `want_list`.
- Complexity: insertion O(1) amortized (the table doubles by load factor), aggregation O(R log R), aggregate sorting O(U log U). Overall O(R²) → O(R log R).
- Memory: one extra hash table (from `256 × 24B`, doubling with the distinct reference count), but `xrefs` **shrinks** thanks to insertion-time deduplication (distinct before, distinct after, no more and no less — the saving comes from the temporary structures in the aggregation phase).

## 5. Review triggers

- If `--list`'s output itself becomes the bottleneck (not just the time), consider paginating xrefs or emitting them only at the end of the file;
- if name interning arrives, D1's comparison can try pointer equality first and fall back to `strcmp` on collision;
- if "reference counts" rather than "reference line numbers" are wanted later, D1's key needs another dimension.

## 6. References

- Analysis note `temp/analysis/2026-11-19-nasm-gap-analysis.md` §4.2 (a temporary report).
- Measurement setup and script: `temp/bench_list.py` (a temporary script, not committed; like `tools/bench_assemble.py` it is not in CTest).
- Measurements in the TC-035 entry of `docs/development-log.md`.
