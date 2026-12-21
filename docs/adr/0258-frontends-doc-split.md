---
title: "Split the output/CLI and three-frontend contract out of syntax-v0.1 into design-frontends.md (L2)"
adr_id: ADR-0258
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-21
category: decision
source_of_truth: false
---

# ADR-0258 Split the output/CLI and three-frontend contract out of `syntax-v0.1.md` into `design-frontends.md` (L2)

- **Status**: Accepted (2026-12-21)
- **Date**: 2026-12-21
- **Scope**: documentation only — move `syntax-v0.1.md` §9.5 (Output and CLI, including §9.5.1 Listing Format, §9.5.2 Preprocessor Listing Format, §9.5.3 `--syntax=nasm`, §9.5.4 `--syntax=asm86|masm`) into a new low-level design document `docs/design-frontends.md`, rewrite the three-frontend architecture section against the current implementation, and renumber the two sections that follow (§9.6 Instruction Encoding → §9.5, §9.7 Current Limitations → §9.6), including every cross-reference across the repository and the Chinese mirror. No source, CLI, encoder, or emitted-byte change.

- **Related**: ADR-0071 (asm pipeline = preproc + lang in memory), ADR-0072 (asm was briefly the default frontend, reverted to `lang`), ADR-0070 (preprocessor listing), ADR-0074 / ADR-0162 / ADR-0217 (`--syntax` dialects), ADR-0241 (lang `#include`/`#import`/`-M`).

## 1. Background and problem

`syntax-v0.1.md` §9 is the "lang frontend" chapter, but its §9.5 is titled "Output and CLI". The title no longer matches the content or the implementation: the section has grown into the full cross-frontend surface — the three frontends (`preproc` / `lang` / `asm`), output-format selection, `-O` encoding levels, `-g` debug info, `-W` warning promotion, `--syntax` dialects, `-l` listing, and the two listing formats. That surface is the shared "how do you drive tatum and what does it emit" contract, not the `lang` language specification.

Two problems follow. First, §9.5 is the single largest section of the chapter (~240 lines), and its "Output and CLI" title undersells it: a reader looking for the frontend dispatch (`preproc` → `lang` → `asm`) or the listing formats has to know that they live under "lang frontend §9.5". Second, the frontend architecture is documented as a flat bullet list of CLI options, while the implementation has a real structure — a single entry point that dispatches on `opt->frontend`, and an in-memory two-stage pipeline — that the prose never states.

The chapter renumbering is a mechanical consequence: once §9.5 is extracted, the two sections after it (§9.6 Instruction Encoding, §9.7 Current Limitations) must shift up by one so the chapter keeps contiguous numbering.

## 2. Decision

Create `docs/design-frontends.md` as the 12th low-level design document. It owns two things:

1. **A new §1 "Frontend architecture"** written against the implementation: the three frontends, the `tatum_run_file()` / `tatum_run_stream()` entry points, the `preproc.c` dispatch on `opt->frontend`, and `run_pipeline()` (asm = preproc then lang over an in-memory `SBuf`, line markers always on, `%pragma` state passed on the stack).
2. **The migrated §9.5 content** as §2 "Output and CLI", renumbered §9.5.1→§2.1, §9.5.2→§2.2, §9.5.3→§2.3, §9.5.4→§2.4. The prose is moved verbatim; the only changes are the section numbers and the internal cross-references that pointed at §9.5.x.

Then renumber `syntax-v0.1.md` §9.6 → §9.5 and §9.7 → §9.6, and rewrite every cross-reference repository-wide on this mapping:

| Original reference | New reference |
| --- | --- |
| `syntax` §9.5 / §9.5.1–9.5.4 (Output and CLI) | `frontends` §2 / §2.1–§2.4 (`design-frontends.md`) |
| `syntax` §9.6 (Instruction Encoding) | `syntax` §9.5 |
| `syntax` §9.7 (Current Limitations) | `syntax` §9.6 |

### D1 New document `design-frontends.md`

- `doc_id: DESIGN-FRONTENDS`, `status: Accepted`, `category: design`, `source_of_truth: true` (it now owns the output/CLI and frontend contract, in the same way `design-insn-tables.md` owns the encoding tables).
- §1 describes the three frontends and the dispatch/pipeline structure; §2 is the migrated Output and CLI surface.

### D2 Chapter renumbering in `syntax-v0.1.md`

- Delete §9.5 (Output and CLI) entirely; it lives in `design-frontends.md` §2 now.
- Renumber `### 9.6 Instruction Encoding` → `### 9.5 Instruction Encoding`.
- Renumber `### 9.7 Current Limitations` → `### 9.6 Current Limitations`.
- Rewrite internal references: "See §9.5" (the diagnostic-promotion note) and "(see 9.5)" (the output-format note) point to `design-frontends.md` §2; "(see 9.6)" (decorator and branch-relaxation notes) becomes "(see 9.5)"; "remaining gaps in 9.7" becomes "remaining gaps in 9.6".

### D3 Cross-reference sync

Apply the §1 mapping table to every file that references §9.5/§9.6/§9.7, including the Chinese mirror (`docs/zh-Hans/`), the `tests/unit/test_lang_asm.c` source comments, `docs/traceability.md` (which gains a `frontends` abbreviation), `docs/index.md` (12 low-level design documents), `docs/plan/roadmap.md`, `docs/plan/risks.md`, `docs/keywords.md`, `docs/guide-user-manual.md`, `docs/design-insn-tables.md`, `docs/external-tools/nasm-bugs.md`, and the regenerated `docs/context-map.md`.

## 3. Alternatives

### Rejected: keep §9.5 in place and only retitle it

Retitling "Output and CLI" alone would not fix the underlying mismatch — the section is cross-frontend, not lang-specific, and it is still 240 lines buried inside the lang chapter. The "what does tatum emit and how do I drive it" contract is a peer of the instruction tables and object files, not a subsection of the language spec.

### Rejected: split §9.5 across multiple documents

The CLI surface and the two listing formats are tightly coupled (the listing is defined by which frontend produced it), and `--syntax` is defined by the shared preprocessor plus per-dialect tables. One document owning the whole surface keeps the cross-references to a single target and avoids three new files with mutual references.

### Rejected: leave the section numbers as-is and cite §9.6/§9.7 around the gap

A chapter with §9.5 missing and §9.6/§9.7 present is not valid numbering, and the "why is there no §9.5" question would recur for every reader. Renumbering is a one-time, mechanical cost.

## 4. Negative consequences

- One-time churn: every `§9.5/§9.6/§9.7` reference across the repository (and the Chinese mirror) changes in the same commit. The mapping is mechanical but wide; a stale reference degrades into a broken or wrong section pointer, which is why the change is done in a single atomic commit with a grep gate.
- Readers with bookmarks into `syntax-v0.1.md` §9.5 must now look in `design-frontends.md` §2, and bookmarks into §9.6/§9.7 shift by one.
- The new document duplicates the role of `keywords.md` §7 (CLI reference) to a degree; `keywords.md` remains the option-by-option reference, `design-frontends.md` the normative contract, and the two must be kept consistent (the same split already exists between `keywords.md` and the other design docs).

## 5. Review triggers

- Reopen if a fourth frontend is added, or if the `asm` pipeline gains a third stage (the §1 dispatch description would need a new branch).
- Reopen if the listing format adds a third class beyond the assembly/preprocessor split (the §2.1/§2.2 split would need a §2.5).
- Reopen if `--syntax` gains a fifth dialect value, or if a dialect is frozen/removed (§2.3/§2.4 change accordingly).