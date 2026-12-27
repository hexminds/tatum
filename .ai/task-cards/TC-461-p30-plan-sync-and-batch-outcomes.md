---
card_id: TC-461
title: Sync the P30 plan document — batch outcomes, the TC-459/TC-460 card-number collision, and the real forward card numbers
level: L1
status: Done
owner: funnyddq
created: 2026-12-28
related_fr: []
related_adr: [ADR-0268]
related_task: [P30 Batch 1C]
related_inv: [INV-01]
---

# TC-461 Sync the P30 plan document

## Goal
`docs/plan/p30-toolchain-maturity-plan.md` still reads as if every batch were pending, and its
forward card numbers collide with the cards that were actually issued during Batch 1C. This card
records what the executed batches delivered, resolves the numbering collision explicitly, and
re-points the remaining batches at the real next-free card numbers.

## Basis
- The plan's own baseline line still says "master at `e6e832e1`; next task card starts at
  `TC-455`", and its Batch 1C / 2A sections carry only *Scope* and *Verification* lines — no
  outcome.
- **Numbering collision (recorded per `AGENTS.md` §10)**: the plan reserved `TC-459` for Batch 2C
  (ergonomics bundle) and `TC-460` for Batch 3A (linker script). Both numbers were in fact issued
  during Batch 1C: `TC-459` = the 3-OS CI / sanitizer repair, `TC-460` = the three memory-safety
  fixes it surfaced. The plan's forward references are therefore stale.
- Authority: `AGENTS.md` §6 — task authorization lives in `.ai/task-cards/`, and the plan itself
  is `source_of_truth: false`. The registry wins; the plan is corrected to match, with the
  conflict recorded rather than silently unified.

## Change Level and Rationale
L1: document wording and bookkeeping. No code, no contract, no behaviour.

## Design Proposal (mandatory before coding)
1. **Change points and files**:
   - `docs/plan/p30-toolchain-maturity-plan.md`: baseline line, outcome lines for Batches 1A / 1B /
     1C / 2A, the card-number note, and the forward card numbers of Batches 2B / 2C / 3A / 3B.
   - `.ai/task-cards/TC-461-*`, `.ai/task-cards/INDEX.md`, `.ai/sessions/*`.
2. **Approach**: keep the plan's structure and voice; add one **Outcome** bullet per executed
   batch, one note that explains the collision and points at the registry as the source of truth,
   and renumber the four forward references to the real next-free numbers. No batch is dropped or
   rescoped, and no scope text is rewritten.
3. **Compatibility and impact**: the plan is `source_of_truth: false` and `status: Draft`; only its
   bookkeeping changes. No other document depends on its card numbers (the ADR index and the task
   registry are the authorities).
4. **Rejected alternatives and why**:
   - (a) *Renumber the issued cards* (`TC-459`/`TC-460` → free numbers) — impossible and wrong:
       both cards are committed, referenced from four commits, and closed.
   - (b) *Leave the plan's numbers and let the reader notice* — that is the silent-drift outcome
       `AGENTS.md` §10 forbids.
   - (c) *Delete the forward card numbers from the plan* — the plan's batches stay ordered and
       numbered; only the *card* number is provisional, so marking it provisional is enough.
5. **Verification method**:
   - `python tools/verify.py --docs-only` (8 gates) and `python tools/doc_version.py --check`.
   - The plan's card numbers must not collide with the registry: every `TC-NNN` mentioned in the
     plan must either exist in `.ai/task-cards/INDEX.md` or be a free number.
   - `python tools/gen_ai_index.py` after adding this card.

## Files Allowed to Change
`docs/plan/p30-toolchain-maturity-plan.md`, `.ai/task-cards/TC-461-*`,
`.ai/task-cards/INDEX.md`, `.ai/sessions/*`.

## Explicitly Forbidden
- No change to any batch's scope, verification wording or ordering.
- No change to `docs/adr/README.md` or to the task registry's existing entries.
- No hand edit of a generated artifact.
- No commit or push without owner §9 authorization.

## Test Plan
- Tests added/modified: none (documentation only).
- Red phase: the plan's baseline line and the forward card numbers are stale / colliding — the
  check is by reading them against `.ai/task-cards/INDEX.md`.
- Failure paths: a batch number that still points at an issued card, or a card number that is
  neither issued nor free.

## Acceptance
- [x] Every executed batch (1A, 1B, 1C, 2A) carries an outcome line.
- [x] The numbering collision is recorded with both sources named, and the authority is stated.
- [x] No `TC-NNN` in the plan points at a card that was issued for different work.
- [x] Controlled document bumped once (`+0.1`) and all doc gates green.
- [x] Commit message contains a type prefix and a number anchor.

## Documents to Sync
- [x] `docs/plan/p30-toolchain-maturity-plan.md`

## Actual Changes / Deviations

1. `docs/plan/p30-toolchain-maturity-plan.md` (0.2 → 0.3):
   - the baseline line now points at `590429f5` and at the next free card (`TC-462`);
   - **Outcome** lines were added for the executed batches: 1A (`TC-455`), 1B (`TC-456`),
     1C (`TC-459` + `TC-460`) and 2A (`TC-457`);
   - a **Card numbering** note records the collision — `TC-459` and `TC-460` were issued during
     Batch 1C (the CI repair and the memory-safety fixes) and `TC-461` by this sync — and states
     that the task-card registry is the authority (`AGENTS.md` §6) while this plan is
     `source_of_truth: false`;
   - the forward card numbers were re-pointed at the real next-free numbers: Batch 2B keeps
     `TC-458` (it was never issued), and Batches 2C / 3A / 3B / 3C / 3D become `TC-462` …
     `TC-466`.
2. No deviation from the design proposal, and no file outside the whitelist was touched. No batch
   scope, verification wording or ordering was changed.

## Verification Evidence

- **Numbering check**: every `TC-NNN` in the plan is either a card that exists in
  `.ai/task-cards/INDEX.md` (`TC-455`–`TC-457`, `TC-459`–`TC-461`) or a free number
  (`TC-458`, `TC-462`–`TC-466`); `TC-458` was verified as never issued before it was kept.
- `python tools/verify.py --docs-only`: **8/8** gates green; `python tools/doc_version.py --check`:
  OK; `python tools/gen_ai_index.py`: regenerated (the new card changes the registry).
- The plan is `status: Draft` with `source_of_truth: false`; the zh-Hans mirror does not exist
  (a registered "missing mirror" warning), so no mirror work was due.