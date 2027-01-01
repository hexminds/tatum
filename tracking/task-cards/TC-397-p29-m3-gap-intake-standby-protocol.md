---
card_id: TC-397
title: P29-M3 — toolchain-gap intake & standby batch protocol close-out (L0, docs only)
level: L0
status: Done
owner: funnyddq
created: 2026-12-18
completed: 2026-12-18
confirmed: 2026-12-18
related_adr: []
related_task: [P29-M3]
related_inv: [INV-01]
---

# TC-397 P29-M3: toolchain-gap intake & standby batch protocol close-out

> Authorized-by basis: `docs/plan/p29-os-kernel-shell-support.md` §3.3 (P29-M3, Accepted) and
> `docs/plan/roadmap.md` §19. Docs-only close-out: no code, no CLI, no diagnostic, no
> generated-artifact change; no ADR required (L0).

## Goal

Close out P29-M3 so that the `tatum`-side intake protocol and its standby candidate list are the
single, authoritative, delivered artifact, and the roadmap marks M3 `Complete`. After this card:
`matum/.ai/inbox/` request → `tatum` triage (L0/L1/L2) → L1 task card, or L2 `Accepted` ADR + task
card → a new numbered `P29-Mxx` batch → receipt back to `matum` — is recorded as the standing intake
path, and the standby candidate list carries **no committed batch numbers** until a request exists.
No speculative toolchain work is started by this card.

## Basis

- Plan item: `docs/plan/p29-os-kernel-shell-support.md` §3.3 (P29-M3 spec) and §1.2 (non-goals).
- Roadmap: `docs/plan/roadmap.md` §19 M3 row ("Not started: protocol recorded in §3.3") and §1 P29
  row ("M3 not started").
- Intake/triage rule the protocol codifies: `AGENTS.md` §6 (never edit `matum/` outside
  `.ai/inbox/`), §8 (no speculative encoding/linker work), §4 (permission tiers).
- Receipt contract: `docs/plan/p29-os-kernel-shell-support.md` §4.5 (five-section format).

## Change Level and Rationale

**L0.** This batch changes only controlled documentation (`p29-os-kernel-shell-support.md` §3.3
wording if a review gap is found, roadmap, status, log) and generated AI indexes. It adds no code,
no test, no CLI option, no diagnostic, and no object-format behavior. Per `AGENTS.md` §2.1 a
`Confirmed` task card is still required before touching Yellow-zone controlled docs; a Draft card is
created now and awaits confirmation.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `docs/plan/p29-os-kernel-shell-support.md` §3.3: the intake protocol and standby candidate list
     are **already authored** (written when the plan reached 0.3). This card only (a) verifies the
     §3.3 chain is complete and internally consistent, and (b) amends §3.3 wording **only if** review
     finds a gap; otherwise §3.3 stands as the delivered artifact. Version bump +0.1 once.
   - `docs/plan/roadmap.md` §1 (P29 row → M1–M3 complete) and §19 (M3 row → `Complete (TC-397)`).
     Version bump +0.1 once.
   - `docs/development-status.md` + `docs/development-log.md`: record M3 close-out (status edit kept
     size-neutral within the 24576 B cap by retiring an older logged row).
   - `.ai/task-cards/TC-397-*.md` (this card), `.ai/sessions/SESSION-<date>-<nn>.md` (handoff),
     generated `.ai/task-cards/INDEX.md` + `.ai/sessions/INDEX.md`.
2. **Approach**: this is a **close-out**, not a new protocol authoring. The §3.3 intake path is
   checked against the review list below; the standby candidate list is confirmed to carry no
   committed batch numbers. No `P29-Mxx` batch is opened and no `.ai/inbox/` note is written, because
   no `matum` request is pending. The deliverable is §3.3 itself, now formally closed.
   - Review list for §3.3 completeness: (1) the chain `inbox → triage → L1/L2 → P29-Mxx → receipt`
     is present and each arrow names its artifact; (2) L0/L1/L2 classification is referenced, not
     re-derived; (3) the standby list is illustrative and carries no batch numbers; (4) the receipt
     format points at §4.5's five-section contract.
3. **Compatibility and impact**: documentation only. No byte-for-byte behavior change, no public API
   or CLI contract change, no generated code/test artifact change (only the AI index generator is
   re-run). Existing doc gates (`check_docs.py`, `doc_version.py --check`) stay green.
4. **Rejected alternatives and why**:
   - **Author a separate protocol document** (e.g. a new `docs/process/` page): rejected — `PLAN-P29`
     is `source_of_truth: true` and its §3.3 is the designated home; a parallel doc would drift from
     the plan.
   - **Start a standby candidate now** (e.g. pre-emptively encode a privileged instruction or
     `--keep-section`): rejected — forbidden by `AGENTS.md` §8 and plan §1.2/§3.3 (items open only on
     a `matum` request).
   - **Assign committed `P29-Mxx` numbers to standby candidates**: rejected — §3.3's verification
     requires the candidate list to carry no committed numbers until a request exists.
   - **Skip the task card and just flip the roadmap rows**: rejected — plan §4.1 requires a
     `Draft → Confirmed` card before touching controlled docs.
5. **Verification method**: doc gates `python tests/check_docs.py`,
   `python tests/doc_version.py --check`, `python tools/gen_ai_index.py --check`; manual check that
   §3.3's chain is complete and the standby list has no committed batch numbers; no file under
   `matum/` created or modified.

## Files Allowed to Change (whitelist)

- `docs/plan/p29-os-kernel-shell-support.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-397-p29-m3-gap-intake-standby-protocol.md`
- `.ai/sessions/SESSION-<date>-<nn>.md`
- `.ai/task-cards/INDEX.md` (generated)
- `.ai/sessions/INDEX.md` (generated)

## Explicitly Forbidden

- No `src/`, no `tests/`, no `tools/insns.dat`, no CLI/diagnostic/encoding change (`AGENTS.md` §8).
- No file under `matum/` (this batch writes no inbox note; `AGENTS.md` §6).
- No committed batch numbers on standby candidates; no speculative toolchain work.
- No hand-edit of generated documentation; no edits to `docs/zh-Hans/`.

## Test Plan (fill in before implementation)

- No test code change (L0 docs-only). Red/green phases are the doc gates: run
  `check_docs.py` / `doc_version.py --check` before and after the doc edits.
- Failure path: `doc_version.py --check` fails if any controlled doc is edited without a `+0.1` bump;
  `check_docs.py` fails if a cited section/anchor is missing; the manual check fails if the standby
  list gains a committed batch number.

## Acceptance

- [ ] §3.3 review list passes: intake chain complete, standby list carries no committed numbers
- [ ] `docs/plan/roadmap.md` §1 (P29 → M1–M3 complete) and §19 (M3 → `Complete (TC-397)`)
- [ ] `docs/development-status.md` + `docs/development-log.md` synced; status edit size-neutral
- [ ] `python tests/check_docs.py` green
- [ ] `python tests/doc_version.py --check` green (each controlled doc bumped exactly once)
- [ ] `python tools/gen_ai_index.py --check` green
- [ ] No `matum/` path touched; no `src/`/`tests/` change
- [ ] Commit message carries a type prefix and a number anchor (pending commit authorization)

## Documents to Sync

- [ ] `docs/plan/p29-os-kernel-shell-support.md` §3.3 (close-out; wording only if a gap is found)
- [ ] `docs/plan/roadmap.md` §1 + §19
- [ ] `docs/development-status.md` (snapshot) + `docs/development-log.md` (chronicle entry)
- [ ] `.ai/task-cards/INDEX.md` + `.ai/sessions/INDEX.md` (regenerated)

## Actual Changes / Deviations (fill in when done)

- (to be filled at close-out)
