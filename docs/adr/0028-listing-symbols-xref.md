---
title: The listing's symbol table and cross-reference appendix
adr_id: ADR-0028
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0028 The listing's symbol table and cross-reference appendix

- **Status**: Accepted (the user chose "listing symbol table and cross-references" from the "next step" card on 2026-11-18)
- **Date**: 2026-11-18
- **Impact**: `src/lang_asm.c` (`render_listing` and reference collection at the symbol-evaluation entry point), `tests/unit/test_lang_asm.c`, `docs/syntax-v0.1.md` (§9.7, the listing subsection), `docs/03-requirements.md` (new FR), `docs/07-traceability.md`, `docs/guide-user-manual.md` (and the `-l` section of the `.tex`), `docs/development-{status,log}.md`, `docs/plan/roadmap.md`
- **Prerequisite**: ADR-0008 (the boundary of H1 listing output: the listing contains statement-level records only), ADR-0003 (the generated-artifact contract), `docs/syntax-v0.1.md` §9.7

## 1. Context and problem

The `-l` listing currently holds statement-level records only (line number, address, bytes, source), and the documentation states explicitly that it carries "no symbol table, cross-reference table or statistics". The practical pain points are concrete:

- To find "which address a label finally landed at" you must go back to the source for the definition and then count offsets in the listing;
- To find "which lines reference a label" you can only search the whole text - and the listing is itself the line-by-line artefact, so the very index that is missing is this one.

The data needed is already in hand: `Asm.sym_order` collects symbols in definition/declaration order on the first pass (`LangObjSym`: name, section, in-section offset), and `Asm.secs[]` has each section's `file_off`, which is exactly how a statement line's address is computed. Only the **reference relation** is missing.

## 2. Decision

### D1 Appended by default, no new switch

The `-l` output gains two sections after the statement lines: `; symbols (N)` and `; xref (M)`. **No switch such as `--list-symbols`**: the listing exists for humans to check line by line, and a symbol table is part of the same artefact; a switch would give "one listing, two layouts", forcing tests and documentation to cover both, for the sole benefit of saving a few lines of output.

The cost is that the existing assertion "the listing ends at the last statement" must change (the unit tests' `list_nth_line(t, N) == NULL` sentinel), and that the sentence in `syntax` §9.7 "no symbol table, cross-reference table" must be rewritten - which is the sentence this change exists to rewrite.

### D2 Symbol table: definition order, address computed like statement lines

```
; symbols (3)
name                 value  sec    line
start                0000   .text  3
msg                  0010   .data  12
main.loop            0005   .text  7
```

- **Order** = definition order (`a->sym_order`), unsorted: consistent with elf64's symbol table order, so readers can follow along with the source.
- **value** = `org + that section's file_off + in-section offset`, using the **same algorithm and the same width** as the statement lines' address column (4 digits under `bits 16`, 8 otherwise).
- **sec** = section name; **line** = the defining line number.
- The name column is left-aligned, with width = the larger of the longest name and 16 (short names waste no horizontal space, long ones simply widen it).
- Under elf64, NULL symbols and section symbols are skipped (they are artefact structure, not user symbols).

### D3 Cross-references: one line per symbol, only those with references

```
; xref (2)
symbol               refs
msg                  14, 18
start                9
```

- Line numbers are **ascending and deduplicated**; the defining line does not count as a reference.
- Only symbols "referenced at least once" are listed, sorted by **first referencing line** (reading order = the order in which the listing is read top to bottom).
- Two blocks rather than one merged table: references can be numerous and cramming them into the same line would break the alignment (the symbol table's value/sec/line columns have fixed widths, while refs is unbounded).

### D4 References are collected at the single symbol-evaluation entry point

Record `(fully qualified name, statement line number)` at the **single entry point** of symbol resolution (the layer where `lang_symtab_find` hits), allocated only when `want_list`. Reasons:

- Branch relaxation, immediates, displacements, `moffs`, far pointers - every reference ultimately goes through this layer, so recording once at the entry covers all forms without writing it into each operand type;
- Deduplicated records are pass-order independent, so the first pass's 0-placeholder evaluation and the second pass's real evaluation do not produce duplicate lines.

### D5 Written to the listing file, never affecting `-f bin` output

The two sections go only into the `-l` target (`opt->listing`) and are fully separate from the output file; without `-l` the cost is zero (`want_list` false means nothing is collected).

### D6 Layout details

- Both sections begin with a header line starting `;` (the same style as the existing `; section x`); data lines carry no `;`, matching statement lines; one blank line separates the sections.
- An empty symbol table still prints `; symbols (0)` - readers must be able to tell "no symbols" from "this part was not emitted".
- Data lines: name column width = `max(longest name, 16)`, value column width = the address column width, and the remaining columns separated by two spaces, left-aligned.

## 3. Alternatives and why they were rejected

| Alternative | Why rejected |
| --- | --- |
| Add a `--list-symbols` switch, off by default | two layouts mean two test suites and two documentation sections; the listing is for humans anyway and the appendix is part of it |
| Sort the symbol table by name | inconsistent with elf64's symbol table order (definition order), so comparing the two requires remapping |
| Merge refs into the symbol table's row | with many references the row grows without bound and destroys the fixed-column alignment |
| Derive references from the first pass's records | the first pass uses 0 as a placeholder value and branch relaxation is not yet settled, so the reference set would be incomplete |
| Also emit statistics (bytes per section, instruction count) | unrelated to this goal, and "statistics" needs a new definition (count statements or expanded rows?) |

## 4. Consequences

**Positive**

- The listing carries its own index: locating a symbol or checking references needs no trip back to the source;
- All data comes from existing structures (`sym_order` + `secs[]`), with no new parsing or layout logic;
- References are collected at the single entry point, so any operand type added later is covered automatically.

**Negative**

- The existing unit-test assertions "the listing ends at the last statement" must change (about 10 spots);
- The listing-boundary sentence in `syntax` §9.7, the `-l` section of the user manual and the related descriptions in `testing` all change;
- The reference table lengthens the listing (in large files there are roughly as many references as statements), without affecting the artefact.

## 5. Not covered

- Statistics (section sizes, instruction counts, total bytes).
- Reference positions down to the column (lines only).
- "came from macro M" annotations on macro expansions (an existing gap, listed separately in `development-status`'s unfinished table).
- Distinguishing "read" from "write" in cross-references (this language has no writable symbol concept; `#const` becomes a literal at execution time).

## 6. Evidence

- `src/lang_asm.c`: `render_listing()` (listing rendering, the `; section` style and the address algorithm), `LstRec` (the per-statement position record), `Asm.sym_order` (`asm_sym_order_append`, called in two places: `global`/`extern` declarations and label definitions), `Asm.secs[]` (`file_off`).
- `src/lang_symbol.h`: `LangSymbol` (fully qualified name, section, org base, in-section offset, defining line and column); symbols are stored by fully qualified name during parsing (local labels are already expanded to `main.loop`).
- `docs/syntax-v0.1.md` §9.7, "the listing (`-l`) contains statement-level records only: no symbol table, cross-reference table or statistics" - the sentence this change rewrites.
- The user chose "listing symbol table and cross-references" from the "next step" card on 2026-11-18.
