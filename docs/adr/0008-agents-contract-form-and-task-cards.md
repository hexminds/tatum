---
title: AGENTS.md becomes a contract summary, and task cards become a gate
adr_id: ADR-0008
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0008 AGENTS.md becomes a contract summary, and task cards become a gate

- **Status**: Accepted
- **Date**: 2026-11-18
- **Decision owner**: funnyddq
- **Scope**: `AGENTS.md`, `docs/process/task-card.md`, `docs/testing.md`, `docs/operations.md`, `docs/index.md`, section-number citations repository-wide
- **Supersedes**: the "section numbers stay unchanged" constraint and the "do not shrink to 130 lines" conclusion of ADR-0007

## 1. Background and problem

`AGENTS.md` had been cut from 606 lines (per ADR-0007) to 492, but its form was still a **manual**: rules, process, code style and reading discipline mixed in one file, so a reader had to finish it to learn "what this task should do". Compare lucia: 127 lines of `AGENTS.md` holding only the precedence chain, the pre-task checklist, a quick reference of hard constraints, permissions and levels, single sources of truth and absolute prohibitions, with every detail pushed into `docs/`.

The more concrete gap was that **the task-card mechanism had never been switched on**:

- The current `AGENTS.md` never mentions "task card" or "TC"; `.ai/task-cards/` holds only a README and zero cards to date; `docs/process/task-card.md` had a template, but no section of the contract wired it into the workflow.
- The result was that "decide the design before coding" relied on goodwill: `definition-of-ready.md` had six readiness conditions, yet nothing enforced "the design lives in the card, the card bounds the whitelist".
- The 2026-11-18 documentation restructure (7 renames plus 2 additions) is the counterexample: 21 documents affected, 28 files changed in one go, with no card recording why, what changed and how it was verified.

ADR-0007's judgement at the time was "the citation web is too dense; renumbering costs more than it gains". This round measured that cost: 115 `AGENTS.md §x` citations repository-wide across 40 files; after excluding historical records (old entries in `development-log.md`, old handoffs in `.ai/sessions/`, `docs/superpowers/plans/`, the retired `development-plan.md`, `temp/`), roughly 20 live documents and about 60 citations needed syncing, doable in one commit.

## 2. Decision

**(1) `AGENTS.md` becomes a contract summary shaped like lucia's**, in 10 sections: precedence / pre-task checklist / quick reference of hard constraints / three permission levels / change levels / single sources of truth / terminology red lines / absolute prohibitions / commit rules / what to do on inconsistency; target size 150–180 lines, with `source_of_truth` set to `false` (it is a summary).

(2) Detail moves down to its single source, leaving only quick references and pointers in `AGENTS.md`:

| Old location | New home |
| --- | --- |
| §6.1 verification matrix | `docs/testing.md` §1.1 (that file is the single source for test strategy) |
| §6.2 mandatory flow / §6.4 failure handling | `docs/process/ai-workflow.md` §2, `docs/process/tdd-policy.md` §8 |
| §6.3 test requirements and source of expectations | `docs/testing.md` §7, `docs/process/tdd-policy.md` §6 |
| §6.5 definition of done / §6.6 report format | `docs/process/definition-of-done.md` |
| §5.1 generated-artifact list | `docs/index.md` §1.4 (which already holds the same table) |
| §7 build rules / §8 cross-platform | `docs/operations.md` §2, `docs/high-level-design.md` §7 |
| §9.1 documentation ownership / §9.2 documentation framework | `docs/index.md` §1, §2 |
| §10 configuration management | `docs/keywords.md` section 7 plus the Golden row in `docs/testing.md` |
| §11.4 commit authorization | §9 of the new `AGENTS.md` |

**(3) Introduce the task-card gate (TC mechanism)**:

- A yellow-zone or higher task **may not write implementation code without a card carrying `status: Confirmed`**; the green zone (read-only, added tests, wording, formatting) needs no card.
- Cards gain a **"design (mandatory before coding)"** section stating at least: change points and files; the approach for data structures / interfaces / encoding paths; compatibility and impact surface; rejected options and why; verification method (case names plus source of expectations). Failure to fill that section means DoR is not met.
- L2/L3 still need an `Accepted` ADR on top of the card; for L0/L1 the card's design section suffices.
- When implementation diverges from the design, change the design first and record it under "deviations" at the end of the card; never backfill the design from the code.

**(4) Old section-number citations are synced once**; historical records keep the old numbers per append-only (the same principle as the 2026-11-18 document renames).

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| A. Follow ADR-0007: keep numbers, only slim locally | Conflicts with the new skeleton. Wanting both lucia's 10-section quick reference and the old numbers yields two coexisting numbering schemes, which confuses readers more; and this round measured only about 60 live citations needing sync, so the cost no longer justifies it |
| B. Keep the manual form, just add a task-card section | Does not address the root cause. The manual form produces "never finish reading → go by impression → break the rules", which is exactly what produced the 28-file change without a card on 2026-11-18 |
| C. Copy lucia wholesale, terminology and gate commands included | The facts differ: Tatum verifies with CTest plus six Python check scripts, not `pnpm check`; and the terminology (segment / addressing / three-layer boundary) differs too. Align **structure and constraint strength** only, not content |
| D. Add a gate script requiring "a card to commit" | Binding card numbers to commits needs a `git` hook reading card state, a complex rule that would misfire on documentation-only commits; this round constrains by contract and handoff record, and decides on a script after observing five tasks |

## 4. Consequences

**Positive**

- A new session reads 180 lines and gets everything "that must be obeyed", jumping to detail as needed, consistent with tiered context loading.
- "Decide the design before coding" turns from a verbal agreement into a tickable, auditable card section; the handoff record need only cite the card number, and the audit chain is complete.
- The quick reference makes "one source per fact" explicit and reduces drift between documents.

**Negative and costs**

- Section numbers in historical records (old `development-log.md` entries, old handoffs, old plans) are permanently dead. Known and accepted: they are historical facts and are not rewritten when rules change.
- Readers take one extra hop to see matrix detail. Mitigation: §2.2 keeps an 8-line quick table, so common tasks need no jump.
- Task cards depend on human compliance; no gate validates them, so cards can be skipped. Mitigation: the handoff record must cite the card number, and five consecutive cardless tasks trigger a review.

## 5. Review triggers

- `AGENTS.md` again exceeds 250 lines (detail is flowing back in).
- Three occurrences of "task card disagrees with the implementation", all caused by an undecidable design section.
- Five consecutive implementation tasks with no card (the mechanism exists in name only).
- A second AI collaborator joins, needing machine gates harder than a contract.

## 6. Basis

- The current form of lucia's `AGENTS.md` (127 lines), `docs/process/task-card.md` and `docs/process/ai-workflow.md` §2 (read-only check on 2026-11-18).
- `docs/process/definition-of-ready.md` §5: the six conditions are the filling requirements for the card's "basis" and "verification" columns.
- This repository's `AGENTS.md` 0.4 (492 lines) and `.ai/task-cards/` (README only).
- The user's 2026-11-18 instruction: "rework AGENTS.md along lucia's constraints, align fully, require the design to be settled before coding, and introduce the TC development model."
