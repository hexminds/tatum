---
title: "Remove numeric numbering from baseline documents in favour of semantic names"
adr_id: ADR-0233
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-12
source_of_truth: false
---

# ADR-0233 Remove numeric numbering from baseline documents in favour of semantic names

- **Status**: Accepted (funnyddq explicitly approved on 2026-12-12: remove all numbering, frozen ledgers not chased per convention)
- **Date**: 2026-12-12
- **Scope**: the 9 numbered documents in the `docs/` root, repository-wide references (about 2056 active references),
  `tests/check_docs.py`, `website/.vitepress/config.mts`, `website/scripts/prepare-docs.mjs`,
  `AGENTS.md` (a red line, within the user's explicit instruction)
- **Related**: ADR-0232 (D4 index layering), `00-index.md` §1.1, commit `b5db871`

## 1. Background and problem

The baseline documents carried their roles in `00`–`09` numbers: references stayed stable and renaming never changed a number. But there are three structural contradictions:

1. **06 is one-to-many**: among 00–09 only `06` maps to 10 files, and those 10 filenames lack the
   `06-` prefix. The number fails as "the one referable identifier" on 06, so contracts can only say
   "the 06 group design documents".
2. **Numbers are closed**: 00–09 are all taken, so a new baseline document has nowhere to go and squeezes into §1.2
   "supplementary", one root cause of §1.2 becoming a junk drawer.
3. **State and classification are coupled**: `design-execution-engine.md` is a low-level design, yet Draft
   plus `source_of_truth: false` exclude it from the 06 table, so documents on one topic fall under two
   classes by state.

Before ADR-0232 we considered sub-numbers under 06 or extra slots; funnyddq chose the more thorough option on 2026-12-12:
**remove the numbering entirely and reference documents by semantic name**.

## 2. Decision

### D1 Filename mapping (all numbering removed)

| Old name | New name |
| --- | --- |
| `00-index.md` | `index.md` |
| `01-charter.md` | `charter.md` |
| `02-glossary.md` | `glossary.md` |
| `03-requirements.md` | `requirements.md` |
| `04-tech-selection.md` | `tech-selection.md` |
| `05-high-level-design.md` | `high-level-design.md` |
| `07-traceability.md` | `traceability.md` |
| `08-security-privacy.md` | `security-privacy.md` |
| `09-operations.md` | `operations.md` |

The `06` group never had a numeric prefix, so its filenames stay; they are collected by topic (including the Draft
`design-execution-engine.md`), and maturity is expressed only by the frontmatter `status`.

**D1b Eliminate abbreviations** (added by funnyddq on 2026-12-12): `tech-selection.md` →
`technology-selection.md`, `language-spec.md` → `language-specification.md`.
Reason: these are the only abbreviated filenames in the root, inconsistent with "semantic document names";
active references migrate along, and frozen ledgers are not chased per D2.

### D2 Reference migration

- Repository-wide **active** references switch to the new names (link text, path strings, frontmatter notes,
  script constants, site configuration).
- **Frozen ledgers are not chased**: the roughly 524 old names in `docs/development-log.md`, `docs/adr/`,
  `docs/comparison/`, `.ai/sessions/`, `.ai/bug-log.md` stay as written, following the existing
  "frozen snapshots are not chased" convention.
- `index.md` comes from renaming `00-index.md`; the site rewrites entry
  `'00-index.md': 'index.md'` is deleted with it (the source name no longer exists); other rewrites stay.

### D3 De-number the index and gates

- `index.md` §1.1's table drops the "number" column and registers by document name; the §1.1 heading becomes
  "Baseline documents"; the paragraph "why 06 is ten files" is rewritten as "why low-level design splits into ten".
- `check_docs.py`: `check_index()`'s `00-index.md` path constant becomes `index.md`;
  `check_self_claims()`'s "06 count" assertion becomes a "low-level design document count" assertion (or is
  removed when it cannot parse stably, leaving `check_subdir_coverage` as backstop); the `_selftest()`
  fixture and error text follow; the DOC header check description follows.
- `AGENTS.md` §1 priority chain, §3 hard-constraint cheat sheet and §6 single-source-of-truth table number references
  all switch to the new document names (a red-line file, within the user's explicit instruction).

### D4 Documentation centre rework (the five items suggested last round)

1. **Sidebar from data**: the root sidebar is generated from a frontmatter `category` field, removing 31
   hardcoded filenames; a build-time assertion adds "every docs root document has a sidebar home".
2. **One dimension**: `nav` keeps only task entrances (home / onboarding / manual / ADR / status),
   the sidebar groups on the single axis of "reader journey", and nav drops "language spec / architecture", duplicated from the sidebar.
3. **ADR sidebar grouped by volume**: reuse the five number ranges of `adr/digests/` and turn 233 flat
   entries into collapsible groups.
4. **Sidebar state badges**: read Draft / Deprecated / Archived / non-authoritative from frontmatter `status`,
   the same source as `index.md` §3 state semantics.
5. **Remove dead configuration**: drop the `'/compatibility/'` sidebar section and the empty mirror directory; add
   `context-map.md`, `design-execution-engine.md` and `design-linker.md` — three missing documents —
   to the sidebar.

### D5 Reading order belongs to the navigation map

Numbers no longer imply a linear reading order; `context-map.md` gives reading paths by role (contributor /
user / reviewer), and `index.md` §1.1 registers only identity and authority.

## 3. Alternatives and rejection reasons

- **Keep 00-index.md, drop only 01–09**: funnyddq rejected. The map page is part of the numbering too, and a
  partial removal leaves "de-numbering" incomplete; besides, the new name `index.md` is naturally the site home.
- **Keep numbers, give 06 sub-numbers 06.1–06.10**: considered before ADR-0232, but the user chose
  the more thorough option. Sub-numbers still carry a numbering mental load and do not close the closed-number problem.
- **Add a `doc-` prefix**: funnyddq rejected. The `docs/` directory already expresses the document nature; the prefix is redundant.
- **Migrate the frozen ledgers too**: funnyddq rejected, following the existing "frozen snapshots are not chased" convention;
  the old-to-new mapping is recorded in `index.md` for reference.

## 4. Negative consequences and acceptance

- **One-off huge diff**: about 2056 active references change, and history and new names coexist (about
  524 old names). Accepted because: the naming scheme is a long-term contract, and the later it changes the higher the cost.
- **Red-line `AGENTS.md` change**: within the user's explicit instruction; afterwards the version must be bumped and
  `check_docs.py` must pass.
- **External links may break**: off-site links pointing at old filenames, such as on GitHub, will 404. Accepted because:
  this project's documentation centre uses in-repo paths, off-site links are not contracts, and Git renames can keep part of the
  GitHub redirects.
- **The build-time sidebar assertion may conflict with new documents**: a new document without a `category` field errors,
  which is the point — mandatory registration, no room for drift.

## 5. Review triggers

- A new baseline document again has no home (the sidebar assertion does not cover it) → review D4's category value domain.
- A new "one-to-many role" need appears (like the old 06) → review whether D1 should introduce directory-level groups.
- Old names in frozen ledgers cause real reader friction → review whether D2 should provide a redirect note page.

## 6. Grounds

- 2026-12-12, two architecture audits: `06` actually has 10 documents with no numeric prefix; 00–09 are all taken;
  `design-execution-engine.md` was excluded for Draft; the documentation centre sidebar's 31 hardcoded
  filenames missed 3 documents, 233 ADRs sat flat, and a dead `compatibility/` configuration remained.
- Reference counts: 2580 filename references repository-wide, 2056 in active areas and 524 in frozen areas.
- funnyddq explicitly approved all of D1–D5 and the "frozen ledgers are not chased" rule on 2026-12-12.
