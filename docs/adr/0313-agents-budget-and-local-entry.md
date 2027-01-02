---
title: "Raise the AGENTS.md context budget to 20 KB and restore the local environment entry (L3)"
adr_id: ADR-0313
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
category: decision
source_of_truth: true
---

# ADR-0313 Raise the AGENTS.md Context Budget to 20 KB and Restore the Local Environment Entry (L3)

- **Status**: Accepted (2027-01-02; explicit owner approval to relax `AGENTS.md` from 16 KB to 20 KB and restore the `.local/AGENTS.local.md` entry)
- **Date**: 2027-01-02
- **Scope**: `AGENTS.md`, `tools/check_context_budget.py`, `docs/process/ai-workflow.md`, `docs/development-status.md`, their `docs/zh-Hans/` mirrors, `docs/adr/README.md`
- **Related**: `ADR-0008` (`AGENTS.md` as contract summary), `ADR-0234` (English source of truth), `TC-534`, `TC-535`, `SESSION-20270102-12.md`
**Technical selection sync**: N/A (governance decision on the session-start context budget and local entry clause, not a technical selection)

## 1. Background and problem

`tools/check_context_budget.py` capped `AGENTS.md` at 16 KB (TC-238). After `ADR-0234` made English the source of truth and `TC-532` / `TC-533` added contract clauses, `AGENTS.md` reached 16,351 bytes (184 lines), leaving only 33 bytes of headroom. `TC-535` created a gitignored `.local/` directory with `AGENTS.local.md` plus on-demand host sheets (`ubuntu.md`, `silverfox.md`) following `matum`'s convention, but the matching "read `.local/AGENTS.local.md` first at session start" clause could not be added without exceeding the cap. Pointing to `.local/` only from `.ai/README.md` and `.ai/handoff-practices.md` §1 is unreliable because `AGENTS.md` is the one file injected into every session, while `.ai/` files must be discovered by reading.

## 2. Decision

Raise the `AGENTS.md` single-file cap from 16 KB to **20 KB** (20,480 bytes) in `tools/check_context_budget.py`, sync every prose statement of the cap in controlled documents and their Chinese mirrors, bump affected documents by `+0.1`, and restore a local-entry clause at the top of `AGENTS.md`: when `.local/AGENTS.local.md` exists on this machine, read it first at session start; host sheets under `.local/` are on demand, not read wholesale. `.local/` remains gitignored; machine-specific values stay out of controlled documents and stay out of `.workbuddy/` (see `TC-534`).

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| A. Trim ~40 bytes of existing `AGENTS.md` prose to fit under 16 KB | Leaves 33 bytes of headroom and recurs on the next contract clause; optimizes a byte budget at the cost of churn in an L3 red-zone file |
| B. Keep the pointer only in `.ai/README.md` and `.ai/handoff-practices.md` §1 (`TC-535` state) | `AGENTS.md` is the only injected entry; an AI that does not first read `.ai/README.md` never learns that `.local/` exists, so the local environment traps are missed again |
| C. Commit `.local/` into the repository | Exposes machine-specific addresses and accounts and conflicts with the `TC-535` requirement that local environment notes stay private to the machine |

## 4. Consequences

**Positive**

- The local environment entry sits in the injected contract, matching `matum`'s convention, while host sheets remain on demand.
- `AGENTS.md` gains ~4 KB of headroom (16,351 bytes → ~4.1 KB free), enough for several subsequent contract clauses without another budget change.

**Negative**

- The session-start budget grows by at most 4 KB for every AI collaborator; the overall boot token gate (`--boot`, 20,000 tokens) still bounds the combined size of `AGENTS.md`, `.ai/STATUS.md`, and the latest handoff.
- Four controlled documents plus two Chinese mirrors need cap text synchronized each time this cap changes; the budget gate script and prose are separate sources that must agree.

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- `AGENTS.md` exceeds 18 KB, or `tools/check_context_budget.py --boot` fails the 20,000-token boot gate;
- a second machine-specific channel is proposed for `AGENTS.md`, which would turn the injected summary into a local config file;
- the `.local/` convention is abandoned across the tri-repo setup.

## 6. Basis

- `tools/check_context_budget.py` `RULES` (16 KB entry) and `AGENTS.md` size measurement: 184 lines / 16,351 bytes.
- `matum/AGENTS.md` line 16: `> If .local/AGENTS.local.md exists on this machine (gitignored), read it first at session start.`
- `TC-534` (cross-AI memory home), `TC-535` (`.local/` creation), `SESSION-20270102-12.md` (33-byte headroom finding).
- `AGENTS.md` §4 red zone and §5 L3 trigger ("文档框架本身"); `docs/process/change-control.md` §1 (ADR + explicit approval from funnyddq).
