---
title: ADR Template
adr_id: ADR-XXXX
version: 0.2
status: Proposed
owner: funnyddq
last_reviewed: YYYY-MM-DD
source_of_truth: false
---

# ADR-XXXX <decision title (one line, starting with a verb)>

- **Status**: Proposed
- **Date**: YYYY-MM-DD
- **Scope**: <module / document / contract>
- **Related**: <design document section / AGENTS clause / commit hash>
- **Technical selection sync**: <docs/technology-selection.md §x.y | N/A + reason for pure license/governance decisions>

> **Four-element requirement** (technical/architecture ADRs): §1 background and problem, §3 alternatives compared, §2 conclusion and rationale, and complete positive and negative examples with at least two full fenced code blocks (a table row or pseudo-code fragment is not an example). Pure license/governance decisions may state `N/A` in the field above. When `Proposed → Accepted`, write the discussion context into `docs/technology-selection.md` in the same batch; at implementation close-out, backfill final diagnostic wording, boundary differences, and actual regression case paths.

## 1. Background and problem

<What problem forced this decision? State the constraints and the limits of the current implementation. A reader without context should be able to understand the problem.>

## 2. Decision

<What was chosen. One paragraph to state it, then the key points.>

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| <Option A> | <Why it is not used; do not write unfalsifiable phrases such as "not elegant enough"> |
| <Option B> | <...> |

## 4. Consequences

**Positive**

- <Benefit, as observable as possible>

**Negative**

- <Cost, limitation, maintenance burden. Listing only benefits is not writing anything.>

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- <An observable, decidable signal, such as "a file exceeds N lines" or "a class of error recurs twice">

## 6. Basis

- <Document section / code location / commit hash>

## 7. Technical selection sync (filled at acceptance / close-out)

- <`docs/technology-selection.md` §x.y written in the same batch, or `N/A` + reason; close-out diagnostics, boundary differences, and regression paths backfilled here>
