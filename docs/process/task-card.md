---
title: Task Card Template and Rules
doc_id: PROCESS-TASK-CARD
version: 1.2
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
source_of_truth: false
---

# Task Card

A task card is the **authorization boundary** of one implementation task: what may be changed, on what basis, what the plan is, and what counts as done. It is not a to-do list. Name it `TC-<three-digit index>-<slug>.md`, keep it in `tracking/task-cards/`, and retain it permanently.

## 1. Rules

- Green-zone actions (running checks, adding tests, document wording, formatting) need no card; **in the yellow zone and above, no implementation code may be written without a card at `status: Confirmed`** (permission tiers in [`AGENTS.md`](../../AGENTS.md) §4, no code without a card in §2).
- The L0–L3 meaning of `level` and how it is judged are in [`change-control.md`](change-control.md) §1; a card records only the conclusion and does not restate the leveling rules.
- Card status: `Draft` = approach undecided or not authorized; `Confirmed` = approved, implementation code may be written; `Done` = accepted and archived; `Abandoned` = dropped, with the reason and a replacement card written at the end of the card.
- **The "design proposal" section is mandatory before coding.** If it cannot be filled in, DoR has not passed ([`definition-of-ready.md`](definition-of-ready.md) §5) and work must not start.
- One card is in principle **1 module + 1 class of change**; cross-module changes are split into several cards.
- "Files allowed to change" is a whitelist; going beyond it must be stated explicitly in the handoff record.
- "Acceptance" must cite the matching row of the verification matrix in [`AGENTS.md`](../../AGENTS.md) §2.2 and must not be silently downgraded.
- L2/L3 tasks must carry an `Accepted` ADR number or work must not start; the card's "design proposal" states the implementation approach only and does not restate the ADR's rationale.
- **Technical selection sync is mandatory**: `Technical selection sync: <docs/technology-selection.md §x.y | N/A + reason>` must be filled in the card. Write discussion context (background / alternatives / rationale / complete positive and negative examples) in the same batch in which an ADR becomes `Accepted`; backfill final diagnostics, boundary differences, and actual regression case paths at implementation close-out.
- When generated artifacts are involved, the card lists "generator + check script"; only the source may be changed, never the artifact (ADR-0003).
- **TDD evidence is an acceptance item**: the card records "red-phase command + failure count" and "green-phase command + pass count"; without evidence the tests are treated as not written first.
- **Coverage/audit cards**: acceptance must state "criterion + undecided bucket". Mnemonics the template does not match and that cannot be judged may only be recorded as "undecided" and never counted as "supported"; the conclusion must report the undecided count alongside, and "few candidate gaps" must not be equated with "complete coverage".
- **Alias/mapping cards**: the design proposal must cite the matching data row in NASM's `x86/insns.dat` (mnemonic, operand signature, encoding fields, operand count) and give at least one byte-for-byte cross-check; alias relationships must not be inferred from mnemonic naming alone.
- When controlled documents are involved, the card lists the files to bump this round; one task does exactly one `+0.1` round, corresponding to one commit ([`document-versioning.md`](document-versioning.md)).
- When the implementation differs from the proposal, **change the proposal first** (and record why under "deviations"); never back-fill the proposal from the implementation to make them "look consistent".
- At close-out, fill in "actual changes / deviations" at the end of the card so it corroborates the handoff record.

## 2. Template

```markdown
---
card_id: TC-001
title: <one-sentence goal>
level: L0 | L1 | L2 | L3
status: Draft | Confirmed | Done | Abandoned
owner: funnyddq
created: YYYY-MM-DD
related_adr: [ADR-NNNN]
related_task: [B2.5 / C3 / ...]
related_inv: [INV-01]
---

# TC-001 <one-sentence goal>

## Goal
<Understandable to someone without context: which command's which output changes once this is done.>

## Basis
- Specification clause: `docs/syntax-v0.1.md` §x / `docs/charter.md` §x / INV-xx
- Design section: `docs/high-level-design.md` §x / `docs/design-insn-tables.md` §x
- ADR: <L2/L3 must be Accepted>
- Upstream plan item: `docs/plan/roadmap.md` <task group>
- Technical selection sync: <docs/technology-selection.md §x.y | N/A + reason>

## Change Level and Rationale
<Leveled per change-control.md §1, with the judgement basis written out.>

## Design Proposal (mandatory before coding)
1. **Change points and files**: <what changes in each file, one sentence per file.>
2. **Approach**: <data structures / interfaces / encoding paths / section offsets and relocation;>
   <relation to existing code: which module is reused, whether functions are added, which layer it sits in.>
3. **Compatibility and impact**: <does it change existing bytes, public APIs, CLI contracts, generated artifacts;>
   <if so, which existing cases / Golden files are affected.>
4. **Rejected alternatives and why**: <at least one; a proposal with no alternative is not a proposal.>
5. **Verification method**: <case name + source of the expected value (SDM table number / NASM version / iced-x86 version / manual derivation)>.

## Files Allowed to Change (whitelist)
- <path>
- <path>

## Explicitly Forbidden
- <e.g. no test-registry changes outside `tests/test-cases.cmake`; no hand edits to generated artifacts>
- <for common prohibitions cite AGENTS.md §8>

## Test Plan (fill in before implementation)
- Tests added/modified: <file + case number>
- Red-phase command and expected failure: <command + expected failing case name and assertion difference>
- Failure paths: <negative cases to cover in this batch>

## Acceptance
- [ ] Red phase: tests written first and seen failing (record command + failure count)
- [ ] Green phase: the relevant tests all green after implementation (record command + pass count)
- [ ] Full verification run per the matching row of `AGENTS.md` §2.2 (state which row)
- [ ] Generated artifacts regenerated and passing their check scripts
- [ ] Controlled documents bumped and this card did only one `+0.1` round
- [ ] ADR approval synced to `docs/technology-selection.md` in the same batch; close-out backfilled actual diagnostics and regression paths
- [ ] Commit message contains a type prefix and a number anchor
- [ ] No new compiler warnings

## Documents to Sync
- [ ] `docs/development-status.md` (snapshot)
- [ ] `tracking/development-log.md` (chronicle entry)
- [ ] <design/specification sections, the matching row in `traceability.md`, ADR index>

## Actual Changes / Deviations (fill in when done)
<Change list, red/green evidence, version-bump list, differences from the design proposal and why,
unresolved problems; write "none" if there are none.>
```

## 3. Relation to the Handoff Record

A task card records **authorization and the plan**; a handoff record in `.ai/sessions/` records **what
actually happened**. When the two disagree, the handoff's "deviations" is the audit starting point, and
[`change-control.md`](change-control.md) §4 decides whether to add an ADR after the fact or roll back.

The handoff record must state this session's card number; changing implementation code without a card
number is handled under [`AGENTS.md`](../../AGENTS.md) §8 item 1 (unauthorized change).
