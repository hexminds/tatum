---
title: The listing's statistics appendix
adr_id: ADR-0060
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0060 The listing's statistics appendix

- **Status**: Accepted (funnyddq chose "draft an ADR batch" in the "stance" card on 2026-11-21; red zone — changes the `-l` output contract)
- **Date**: 2026-11-21
- **Scope**: `src/lang_asm.c` (add a category flag to `LstRec`, append one section in `render_listing`), `tests/unit/test_lang_asm.c` (listing sentinel assertions), the `-l` cases in `tests/golden/`, `docs/syntax-v0.1.md` §9.7, the `-l` section of `docs/guide-user-manual.md` and the `.tex`, `docs/03-requirements.md` (new FR), `docs/07-traceability.md`, `docs/development-{status,log}.md`
- **Prerequisites**: ADR-0028 (the listing's symbol table and cross-reference appendix, whose §3 rejected "output statistics along the way" and gave the reason that the stance was undefined), ADR-0008 (the listing contains only statement-level records), `docs/syntax-v0.1.md` §9.7

## 1. Background and problem

`-l` currently has three segments: statement lines, `; symbols (N)`, `; xref (M)`. ADR-0028 §3 explicitly kept "statistics" outside the door; the reason was not that it was unwanted but that **there was no stance**:

> Output statistics along the way (per-section byte counts, instruction counts) | unrelated to this goal, and "statistics" needs a new stance definition (count by statement or by expanded line)

That stance still does not exist today, but the need is concrete: given a listing, one wants to know "how big `.text` is, how many instructions are in it, how many bytes are data". All these quantities already exist in the implementation; what is missing is printing them under a clearly stated stance.

The first sentence of `syntax-v0.1.md` §9.7 now says "the listing ... **does not include statistics** (per-section byte counts, instruction counts)", and this ADR changes exactly that sentence.

## 2. Decision

### D1 Append by default, with no new switch

Following ADR-0028 D1's stance: `-l`'s output appends a section `; stats (N sections)` after the cross-references. **No `--list-stats`-style switch is introduced** — two layouts for the same listing means two test suites plus two documentation sections, while the benefit is only a few lines of output saved.

The cost is the same as ADR-0028's: the existing assertion that "the listing ends after the cross-references" must be changed once more.

### D2 Stance: one byte-count column + three "count" columns, units never mixed

```
; stats (N section(s))
name                 size  stmts  insns  data
.text                0012      4      3     0
.data                0010      2      0     2
; total              0022      6      3     2
```

| Column | Meaning | Source |
| --- | --- | --- |
| `size` | section size (bytes) | `Section.size` (authoritative value from the first layout pass) |
| `stmts` | number of statements that land in the section | the section's `LstRec` count |
| `insns` | **number of instructions** | statements that emit bytes and are categorized as "instruction" |
| `data` | **number of data declarations** | statements categorized as "data" |

Three stance conventions:

1. **Units**: `size` is bytes, the other three columns are "counts". Data bytes are not mixed into the same row, because `db "abc"` is 1 statement but 3 bytes, and mixing them in leaves the reader no way to explain it.
2. **The part where `stmts != insns + data` is layout statements**: `section`/`org`/ `align`/`global`/`extern`/`type`/`resb`/`resw`/`resd`/`resq` and label lines. The difference is not given its own column, but is named in the documentation — this is the one thing the reader must remember.
3. **`stmts` counts "after expansion"**: statements expanded from macros and `%rep` are counted one by one, corresponding one-to-one with listing lines. Counting "how many were written in the source" is a different quantity, not in this section (see §5).

### D3 Mark "instruction / data" at the dispatch point, not by testing strings at render time

`LstRec` gains a category field (`LST_KIND_INSN` / `LST_KIND_DATA` / `LST_KIND_OTHER`), assigned at the statement dispatch point:

- data category = `db`/`dw`/`dd`/`dq` (matched by `is_data_directive()`), `float`/`double` (the `asm_float_data()` call site);
- instruction category = all other statements that emit bytes;
- layout category = `global`/`extern`/`type`/`org`/`section`/`align`/`res*`/ `bits`/`cpu` and pure label statements. **`align` is layout, not judged by "does it emit bytes"**: it does write padding bytes, but it is not an instruction.

**Rejected: "compare the first token against directive names in `render_listing()`"** — that would write "what counts as data" as a string table, which has to follow `lang_asm.c`'s dispatch order; `float`/`double`/`res*` are already three independent checks, and adding another in the future would require remembering to update rendering too. Setting the category at the dispatch point is "whoever decides, annotates".

### D4 `nobits` sections and empty sections

- `nobits` sections are listed as usual: `size` has a value (`resb 32` gives `.bss` 32 bytes), `insns`/`data` are 0, and `stmts` counts its statements. **Do not omit the row just because "there are no file bytes"** — omitting it would make readers think the section does not exist.
- A section with no statements (only declared in `section`) also gets a row, with all three columns 0.
- With no sections at all, print `; stats (0 sections)` plus an all-zero `; total` row, the same stance as ADR-0028 D6's "print `; symbols (0)` even when the symbol table is empty".

### D5 Position and alignment

- Position: after `; xref`, as the **last section** of the listing.
- The header is singular or plural by count (`; stats (1 section)` / `; stats (3 sections)`).
- Column widths: the name column is `max(longest section name, 16)` (the same rule as the symbol table); `size` is right-aligned with the address column's width (4 digits for `bits 16`, 8 otherwise), the same stance as the statement lines' address column.
- One blank line between sections; data rows carry no `;`, the `; total` row does.

## 3. Alternatives and rejection reasons

| Approach | Rejection reason |
| --- | --- |
| Add a `--list-stats` switch, off by default | Two layouts need two test suites and two documentation sections; ADR-0028 already rejected a similar approach on the same grounds |
| Give only section byte counts, no counts | What users want is "the instruction count"; giving only bytes is as good as not doing it |
| Express it via a byte identity (`bytes = insn + data + pad`) | `nobits` sections break it outright: `resb 32` raises `size` by 32 while `bytes` is 0, so `pad` comes out negative or zero and the semantics skew |
| Judge "instruction/data" at render time with a directive string table | The stance drifts with new directives; `float`/`double`/`res*` are already three independent checks (D3) |
| Merge statistics into the `; section xxx` header line (`; section .text (18 bytes, 3 insns)`) | It would break the line-by-line correspondence of "section header → statement lines", requiring every `-l` golden case to change, and the header lines are skipped by readers in long files |
| Count by "source statements" rather than "expanded statements" | It requires IR tracing back to the macro/`%rep` original line, which is unavailable today; and it runs counter to the purpose of line-by-line listing comparison |

## 4. Consequences

**Positive**

- A listing carries "how big this file is, how many instructions, how much data" by itself, without going back to count the artifacts;
- Categories are marked at the dispatch point, so future data-class directives are covered automatically;
- Column-width rules are shared with the symbol table and cross-references, keeping the visuals consistent.

**Negative**

- The listing gains one more section at the end (about 4–20 lines), slightly increasing `-l`'s output size;
- **The listing sentinel assertion is changed for the third time**. The first two were ADR-0028 adding two sections ("the listing ends after the last statement" failed) and this one adding a third segment ("the listing ends at xref" fails). It is recommended to switch to **locating by section header** (finding the line boundaries of `; symbols`/`; xref`/`; stats`) rather than "line N", otherwise adding a fourth section next time means changing it again — this is the debt to pay off along the way this time.
- One description each in `syntax` §9.7, the user manual and the `.tex` must change; a new FR and traceability row are added.

## 5. Not covered

- Per-statement byte counts (only section granularity).
- "Source statement count" (the raw count before macro expansion) — requires IR tracing, a separate effort.
- The "came from a macro" annotation for macro expansion (an existing gap, unrelated to this section).
- A count summary of symbols/references (the `; symbols (N)` and `; xref (M)` headers already give N and M).

## 6. Review triggers

1. The listing gains a fourth section (then write it per D5's "locate by section header", and the sentinel should not need changing again).
2. A new data-class directive (e.g. `incbin`) is added without registering at D3's annotation point — the `stmts == insns + data + layout` test goes red, and either the annotation is added or the stance changes.
3. Someone asks for "per-statement byte counts" or "source statement count" — that is §5, a separate ADR.

## 7. Evidence

- `src/lang_asm.c:8000` `render_listing()`: statement-line rendering and the section header `; section %s`; at the end `src/lang_asm.c:8084` calls `render_listing_symbols()`.
- `src/lang_asm.c:89`–`96` `LstRec`: `sec`/`off`/`size`/`base`/`b_off`/ `b_len` — **it has "are there bytes", not "instruction or data"**, which is why D3 adds a category.
- `src/lang_asm.c:6522` `is_data_directive()` (`db`/`dw`/`dd`/`dq`); `src/lang_asm.c:6612` `asm_data()`; `float`/`double` dispatch at `src/lang_asm.c:7592`/`7598`; `res*` determination at `src/lang_asm.c:6711`.
- `src/lang_asm.c:7899` `render_listing_symbols()`: the appendix's column-width rules and `; name (N)` header style; this section's format is copied from it.
- `docs/syntax-v0.1.md` §9.7 first sentence "the listing (`-l`) contains statement-level records + symbol table + cross-references ... **does not include statistics** (per-section byte counts, instruction counts)" — rewritten by this ADR.
- `docs/adr/0028-listing-symbols-xref.md` §3 table's last row (rejection reason: stance undefined), §5 first item (statistics not covered).
- The user chose "H1 statistics" in the "next step" card on 2026-11-21.
