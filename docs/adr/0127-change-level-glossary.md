---
title: Change-level terms into the glossary
adr_id: ADR-0127
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0127 Change-level terms into the glossary

- **Status**: Accepted (2026-11-30, user instruction "complete the change-level entries for the glossary and create an ADR")
- **Date**: 2026-11-30
- **Scope**: `docs/glossary.md` §3 (new term row), `docs/adr/README.md` (index)
- **Related**: `AGENTS.md` §5 (change-level quick reference), §7 (term red lines), `docs/process/change-control.md` §1 (level authority), `docs/process/task-card.md` §1 (`level` field entry)

## 1. Background and problem

The `L0`–`L3` change levels are widely used in `AGENTS.md` §5, `process/change-control.md` §1, the task card's `level` field, and item 5 of `definition-of-ready.md`, but `glossary.md` has no corresponding entry.

`AGENTS.md` §7 requires "only names from `docs/glossary.md`", and requires new terms to enter the glossary first. The glossary gap raises two concrete problems:

1. Readers see `level: L0 | L1 | L2 | L3` on a task card and can only jump to the process documents to reverse-engineer the meaning; the entry is incomplete;
2. "Change level" is easily confused with "priority" and "risk level" in everyday speech, lacking a forbidden-term constraint.

The previous audit already added an entry in `task-card.md` pointing to `change-control.md` §1; this ADR fixes the glossary's own gap and makes explicit that **definition ownership stays in change-control §1**, not a second copy of the level rules in the glossary.

## 2. Decision

Add one term row to `glossary.md` §3 "Engineering and verification":

- **Term name**: change level (变更级别), values `L0`–`L3`.
- **Definition granularity**: one sentence of scope per level, plus an entry pointing to "see `change-control.md` §1 for the determination"; the full trigger list, ADR requirement, and confirmation method stay only in change-control §1.
- **Forbidden usage**: priority, risk level.
- **No new or adjusted levels**, no change to the `AGENTS.md` §5 quick reference, no change to the verification matrix.

The task card's `level` field and item 5 of `definition-of-ready.md` continue to point to `change-control.md` §1; the glossary only carries the term index and the forbidden-term constraint.

## 3. Alternatives and reasons for rejection

| Alternative | Reason for rejection |
| --- | --- |
| Copy the full level table into the glossary | Creates a dual source of truth; `AGENTS.md` §6 requires each category of fact to have a single authority, and the glossary would inevitably drift when the level rules change |
| Only add a pointer in `task-card.md`, no glossary entry | The task card is a template, not a term authority; `AGENTS.md` §7 explicitly requires terms to enter the glossary first, a pointer cannot replace an entry |
| Use "change grade" (变更等级) as the term name | Inconsistent with the existing wording in `AGENTS.md` §5 and `change-control.md` §1, creating synonym drift |

## 4. Consequences

**Positive**

- The glossary gains `L0`–`L3`; `AGENTS.md` §7 "terms follow the glossary" no longer has a known gap.
- The definition still exists only in `change-control.md` §1, adding no second copy of the level rules.
- "Priority" and "risk level" are registered as forbidden usage, reducing confusion with existing concepts.

**Negative**

- One more pointer between the glossary and `change-control.md`; `check_docs.py` only verifies IDs and link existence, not section-number semantics, so a broken pointer would not be caught by the gate.
- The term row is still a one-sentence restatement; when `change-control.md` §1 changes levels, this row must be reviewed in sync.

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- The level names, count, or trigger scope of `change-control.md` §1 change.
- The glossary entry and `change-control.md` §1 diverge.
- The `AGENTS.md` §5 quick reference is rewritten, or levels are no longer four.

## 6. Basis

- `AGENTS.md` §5 (change-level quick reference), §6 (single source of truth), §7 (term red lines)
- `docs/process/change-control.md` §1 (level authority)
- `docs/process/task-card.md` §1 (`level` and card-status definition entry)
- `.ai/sessions/SESSION-20261130-08.md` (audit record of the glossary gap)
