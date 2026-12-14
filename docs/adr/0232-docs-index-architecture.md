---
title: Documentation index architecture governance (L3 structural improvement)
adr_id: ADR-0232
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0232 Documentation index architecture governance (L3 structural improvement)

- **Status**: Accepted (funnyddq explicitly approved all of D1–D5 on 2026-12-12)
- **Date**: 2026-12-12
- **Scope**: `docs/index.md`, `docs/adr/README.md`, `docs/comparison/`,
  `docs/compatibility/`, `docs/reference/`, `tests/check_docs.py`
- **Related**: `index.md` §1.2/§1.3/§1.5/§3/§4, `adr/README.md` §2,
  `process/document-versioning.md` §1–§4, `check_docs.py`, commit `da1f544`

## 1. Background and problem

Commit `da1f544` (L0) fixed four instances of **index drift**, but not the root cause. A
structural audit of the 305 documents under `docs/` on 2026-12-12 found five systemic problems:

1. **The evidence layer is split up**: `reference/sources.md` (external sources), `comparison/*.md`
   (measured evidence, 15 files), `compatibility/` (a single encoding note), `tools/probes/`
   (evidence scripts) belong to one cognitive layer — the input evidence of a decision — yet sit
   under four rule sets with separately written archiving rules. Before the audit `comparison/README.md` missed 2 reports, one `Accepted` and named by `development-status.md`
   as the place a conclusion is carried forward, showing that scattered registration had
   already caused a real omission.
2. **§1.2 "supplementary documents" is a junk drawer**: one table mixes state snapshots, a chronicle, a navigation
   map, testing strategy, role specs, community rules, 6 onboarding guides, coding style, deprecated docs and separate
   plans. It is defined by "not belonging elsewhere", not by responsibility, so placing a new document depends on human judgement.
3. **State semantics conflict**: `design-disassembler.md`, `design-execution-engine.md`
   are both `status: Draft` and `source_of_truth: true`, while `index.md` §3
   defines Draft as "not finally binding". Of the 15 `comparison/` reports, 14 sit at Draft,
   against an "archiving means freezing" positioning. The repository has 159 `source_of_truth: true`
   documents (ADR 121/231); §4 gives field values but no decision rule.
4. **ADR states and the index contradict each other**: `ADR-0054`'s file and index row are both `Proposed`, but its
   decision (D8's `strict` preference) already landed through TC-070; `ADR-0176`'s file is
   `Proposed` while the index says `Accepted`. Per `adr/README.md` §2, "only Accepted
   is binding", so landed facts hang on a non-binding decision and the authority chain breaks.
5. **The gates have blind spots**: `check_docs.py` enforces per-file registration in the `docs/` root and ADR
   index coverage, but not registration completeness for `comparison/`, `process/`, `plan/`, `reference/`,
   `onboarding/`, `external-tools/`, `compatibility/`, nor index self-description against tables (the
   "seven/ten" contradiction slipped through that way). Drift can still happen under commit
   gates, the mechanical reason the first four problems cannot self-heal.

All of the above was measured on 2026-12-12; the L0 patch fixed only symptoms, not the classification axes, state machine or gates.

## 2. Decision

The approach is **"one layer unified, two splits, three semantics completed, gates as backstop"**, delivered as five
sub-decisions. This ADR fixes direction and rejection reasons only; implementation goes into each task card.

**D1 — Unify the evidence layer.** `reference/sources.md`, `comparison/`,
`compatibility/`, `tools/probes/`, `tools/e2e/` move under one "evidence and proof" section of `index.md`.
The four remain different carriers (register / snapshot / note / script) but share
one rule set: always `source_of_truth: false`, never change conclusions after freezing, carry landing through new ADR/TC
work, and keep single measurements from mixing with `development-status.md`'s numbers. `compatibility/`'s
single report moves into `comparison/` and the directory is deleted; the move changes paths and registration only, not report bodies.

**D2 — Split the §1.2 junk drawer.** Three groups by responsibility: (1) "state and history"
(`development-status.md`, `development-log.md`, `development-plan.md`);
(2) "guides and onboarding" (`guide-*`, `onboarding/`, `roles.md`, `community.md`);
(3) "specs and tools" (`c-coding-style.md`, `context-map.md`, `testing.md`,
`design-execution-engine.md`). `superpowers/` keeps its own note. Grouping touches no
frontmatter, number or contract content, only the index presentation.

**D3 — Complete the state semantics.** (1) Give `source_of_truth: true` a decidable rule:
**"that problem has exactly one repository-wide adjudicating source, and its status is Accepted or Deprecated"**;
Draft documents always mark false and move to true when they become Accepted. On that basis
`design-disassembler.md` and `design-execution-engine.md` drop to false for now
(content unchanged, restored when each becomes Accepted). (2) The document state machine gains `Archived`:
for reports that are "frozen, no longer evolving with the implementation, but still evidence", after Accepted and
not currently binding; 14 Draft `comparison/` reports move to Archived, and the single
Accepted `insn-form-gap-audit-2026-12.md` also moves to Archived (it is an evidence snapshot,
not a current contract). (3) Align ADR states: `ADR-0054` turns Accepted per its landed reality;
`ADR-0176`'s file turns from Proposed to Accepted (matching the index). Both change frontmatter
and the index status column only, never the body.

**D4 — Layer the ADR index.** Each row of `adr/README.md`'s §3 main table keeps only "number / title /
status / one-line conclusion", and the hundreds-of-words summaries move to `adr/digests/` volumes
(by number range, such as `0001-0050.md`); every main-table row links to its volume anchor.
At the same time `adr/README.md` joins `development-status.md`'s "never read whole" list,
and the index top says "locate in the main table first, then read the volume by anchor".

**D5 — Gates as backstop.** `tests/check_docs.py` gains two checks: (1) for every `docs/`
subdirectory, compare the actual `.md` file set with the link set of its manifest (the matching index section / README / digest map),
with an empty symmetric difference; (2) decidable self-description assertions (such as "the 06 group count equals table row
count", "`§N` references in the index point at existing sections"). A new check must have a failing case (red) before
the implementation (green).

## 3. Alternatives and rejection reasons

| Option | Rejection reason |
| --- | --- |
| Keep the status quo and rely on humans spotting drift | Before `da1f544` two reports were missed in a row, section numbers were wrong, and "seven/ten" contradicted itself; humans are unreliable, and what the gates do not cover recurs |
| Turn `source_of_truth` into a namespaced enum (such as `truth.scope: glossary`) | It would touch 304 frontmatters and `check_docs.py`, a one-off diff too large to verify in batches; one decidable rule suffices for the existing conflicts |
| Cut every ADR index row down to its title and put all reasons in the ADR body | The index loses its "one line per decision" value and readers must open every file; splitting volumes loses less information than deleting all summaries |
| Only add gates, leaving classification and states alone | Gates can turn a missed registration red but cannot fix the Draft+true conflict or the junk drawer's placement ambiguity; a mechanical backstop cannot replace structural governance |
| Also promote `compatibility/`, `tools/e2e/` to `source_of_truth: true` | They are one-off measurement snapshots, in direct conflict with "the single adjudicating source", and contradict `INV-01` (spec/implementation/test descriptions agree) |

## 4. Consequences

**Positive**

- The evidence layer has one rule set and one manifest, and the gates find missed registrations automatically (`D1`/`D5`).
- `source_of_truth` and `status` no longer contradict; ADR states match the index and the authority chain is traceable (`D3`).
- `adr/README.md` drops from 141 KB to about 20 KB for the main table, readable by anchor per volume (`D4`).
- New §1.2 documents have an explicit placement rule instead of human judgement (`D2`).

**Negative**

- 15 report paths change (`compatibility/` → `comparison/`) and 14 states migrate,
  producing a large one-off diff; old paths in history are not chased, per existing practice.
- `Archived` is a new state value and must be synced into `index.md` §3, `adr/README.md` §2's
  state diagram and `check_docs.py`'s legal value set; missing one turns a gate red.
- After `ADR-0054`/`0176` turn Accepted, "to be confirmed" wording in their bodies needs
  cleanup at the next review, but this batch leaves the body alone and takes a technical debt.
- With the gates extended, existing unregistered items may all go red at once and must be fixed in the same card, not by loosening
  the criteria.

## 5. Review triggers

- If index drift (missed registration / self-description
  contradiction / state conflict) still occurs more than once within 30 days of the extended `check_docs.py`, review whether D5's criteria are too narrow.
- If the `source_of_truth` true/false ratio skews again (true > 2/3 or any Draft+true),
  review whether D3's rule needs per-type refinement.
- If `adr/README.md`'s main table exceeds 40 KB again, review D4's volume granularity.
- If a second single-file top-level directory appears (like the old `compatibility/`), review D1's placement rule.

## 6. Grounds

- 2026-12-12 structural audit: 305 md files under `docs/`; 159 with `source_of_truth: true`;
  `comparison/` 15 reports (14 Draft / 1 Accepted); `adr/README.md` 141149 B.
- Commit `da1f544`: the four L0 drifts and the verification record.
- `index.md` §3 state definitions, §4 frontmatter conventions, §5 maintenance rules.
- `adr/README.md` §2 state machine (only Accepted is binding).
- `process/document-versioning.md` §2–§4: any body change bumps the version; generated files and templates exempt.
- `AGENTS.md` §1 priorities, §5 change classes (the document framework itself is L3), §8 prohibitions.
