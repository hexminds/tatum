---
card_id: TC-395
title: P29-M1 — cross-repo reconciliation and completion receipts (matum T-19e and the T-20–T-22 toolchain matrix)
level: L0
status: Done
owner: funnyddq
created: 2026-12-18
completed: 2026-12-18
confirmed: 2026-12-18
related_adr: [ADR-0240, ADR-0245, ADR-0246, ADR-0247]
related_task: [P29-M1]
related_inv: [INV-01]
---

# TC-395 P29-M1: cross-repo reconciliation and completion receipts

> Authorized-by basis: `docs/plan/p29-os-kernel-shell-support.md` §3.1 (P29-M1, Accepted) and
> `docs/plan/roadmap.md` §19. L0: documentation plus a cross-repo handoff note only — no code, no CLI,
> no generated artifacts, no ADR.

## Goal

Reconcile the `tatum` × `matum` toolchain status for the joint OS kernel / Ring-3 Shell phase:

1. Write a completion receipt to `matum/.ai/inbox/` for every `matum` request that P28 (and P26-M2) has
   already satisfied — first and foremost `matum` `T-19e` (high-half / ELF64 freestanding linking),
   which `matum`'s own cross-repo table (`os-kernel-plan.md` §4) still lists as pending.
2. Bring the reconciliation matrix in `docs/plan/p29-os-kernel-shell-support.md` §1.1 up to date so the
   `T-19e` row points at the receipt instead of "receipt owed".
3. Answer any open `matum` inbox request inside `tatum`'s toolchain scope (none pending today:
   `tatum/.ai/inbox/` holds only `.gitkeep`).

Decision criteria:

- A `matum/.ai/inbox/<date>-tatum-*.md` receipt exists that carries all five sections (facts →
  evidence → request → acceptance suggestion → receipt method) and cites exact `TC` / `ADR` anchors.
- `docs/plan/p29-os-kernel-shell-support.md` §1.1 `T-19e` row no longer says "receipt owed".
- No `matum/` file is created or modified other than the new inbox note (`AGENTS.md` §6).

## Basis

- Plan item: `docs/plan/p29-os-kernel-shell-support.md` §1.1 (matrix) and §3.1 (P29-M1); upstream
  `docs/plan/roadmap.md` §19 (P29-M1).
- Downstream: `matum/documents/plan/os-kernel-plan.md` §3 (`T-19e`) and §4 (cross-repo table marks
  the high-half / ELF64 freestanding linker request as pending).
- Evidence to cite: `TC-382` / ADR-0240 (bare-metal base / LMA split), `TC-391` / ADR-0245 (boundary
  symbols), `TC-392` / ADR-0246 (flat binary + section-first), `TC-393` / ADR-0247 (`.symtab` / DWARF),
  `TC-394` / ADR-0248 (ELF64 `.a`).
- Consistency invariant: INV-01 (specification / implementation / test describe the same behavior).

## Change Level and Rationale

**L0.** Only documents and a cross-repo handoff note change; there is no code, CLI, diagnostic,
generated artifact, or object-format change. A cross-repo note is new authorable content, which is
Yellow-zone in `AGENTS.md` §4, so this card is required before writing it (`AGENTS.md` §2.1).

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `matum/.ai/inbox/2026-12-18-tatum-t19e-highhalf-link-reply.md` (new): the completion receipt, in
     the contract's five-section format.
   - `docs/plan/p29-os-kernel-shell-support.md` §1.1: change the `T-19e` row's "Delivered — receipt owed
     (§3.1)" to the receipt filename; bump the version once.
   - `docs/plan/roadmap.md` §19: update the M1 status cell; bump once.
   - `docs/development-status.md` + `docs/development-log.md`: record M1.
2. **Approach**: keep §1.1 as the single live reconciliation matrix and treat the receipt as the
   cross-repo artifact; the receipt cites evidence by path and `TC` / `ADR` anchor, not by restating
   `tatum` internals.
3. **Compatibility and impact**: no code or output changes. `docs/development-status.md` is at the
   snapshot size cap (24538 B / 24576 B), so the M1 status update must be **size-neutral** — relocate an
   older fact to `docs/development-log.md` (append-only) rather than appending, or the
   `check_context_budget` gate fails.
4. **Rejected alternatives and why**:
   - **Edit `matum/documents/plan/os-kernel-plan.md` §4 directly** (flip pending → done): rejected —
     `matum/` is read-only except for new `matum/.ai/inbox/` notes (`AGENTS.md` §6).
   - **Do not write a receipt**, rely on the `tatum` matrix alone: rejected — the cross-repo
     inconsistency stays unrecorded and `matum` cannot reconcile from its side.
   - **Open a code batch instead** (e.g. a linker feature): rejected — nothing is missing; the matrix
     shows P28 already covers every capability the current `matum` OS plan requests.
5. **Verification method**: document gates only (`AGENTS.md` §2.2 "pure docs" row) —
   `python tests/check_docs.py`, `python tests/doc_version.py --check`,
   `python tools/gen_ai_index.py --check`, `python tools/check_context_budget.py --boot`; plus a manual
   check that the receipt has all five sections and that `git status` shows no `matum/` path other than
   the new inbox note.

## Files Allowed to Change (whitelist)

- `matum/.ai/inbox/2026-12-18-tatum-t19e-highhalf-link-reply.md` (new; the only `matum/` path touched)
- `docs/plan/p29-os-kernel-shell-support.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-395-p29-m1-cross-repo-reconciliation-receipts.md`
- `.ai/sessions/SESSION-<date>-<nn>.md`
- `.ai/handoff-practices.md`
- `.ai/task-cards/INDEX.md` (generated)
- `.ai/sessions/INDEX.md` (generated)

## Explicitly Forbidden

- No edits to any `matum/` file other than the new inbox note (`AGENTS.md` §6).
- No code, CLI, diagnostic, generated-artifact, or object-format changes; no ADR.
- No edits to `docs/zh-Hans/` (build-time mirror).
- General prohibitions in `AGENTS.md` §8.

## Test Plan (fill in before implementation)

- No tests: documentation-only change (verification matrix row "pure docs" in `AGENTS.md` §2.2).
- Negative check: confirm the `check_context_budget` snapshot cap still passes after the status edit.

## Acceptance

- [x] Receipt written to `matum/.ai/inbox/` with all five sections and exact `TC` / `ADR` anchors
- [x] `docs/plan/p29-os-kernel-shell-support.md` §1.1 `T-19e` row references the receipt
- [x] `roadmap` §19 and `development-status` / `development-log` synced; status stays within the 24 KB cap
- [x] `check_docs.py`, `doc_version.py --check`, `gen_ai_index.py --check`, `check_context_budget.py --boot` green
- [x] `git status` shows no `matum/` path other than the new inbox note
- [ ] Commit message carries a type prefix and a number anchor (pending commit authorization)

## Documents to Sync

- [x] `docs/plan/p29-os-kernel-shell-support.md` §1.1
- [x] `docs/plan/roadmap.md` §19 (P29-M1 status)
- [x] `docs/development-status.md` (snapshot) + `docs/development-log.md` (chronicle entry)
- [x] `.ai/handoff-practices.md` (size-neutral snapshot edit lesson)

## Actual Changes / Deviations (fill in when done)

- Wrote `matum/.ai/inbox/2026-12-18-tatum-t19e-highhalf-link-reply.md` (five-section completion
  receipt; the only `matum/` path touched).
- `docs/plan/p29-os-kernel-shell-support.md` §1.1: `T-19e` row now cites the receipt; reconciliation
  note updated; version 0.1 → 0.2.
- `docs/plan/roadmap.md` §1 P29 row → "In progress (M1 complete `TC-395`)"; §19 M1 → **Complete**;
  version 0.191 → 0.192.
- `docs/development-status.md` 2.278 → 2.279: Current Phase and Next-phase lines updated; new
  `TC-395` history row; `TC-380`/`TC-381` rows retired to keep the snapshot size-neutral at
  24538 B (cap 24576 B).
- `docs/development-log.md` 0.466 → 0.467: new P29-M1 chronicle section.
- Deviations: none. The `tatum`-side matrix marks `T-19e` delivered while `matum`'s own table still
  reads pending; the residual cross-repo inconsistency is recorded per `AGENTS.md` §10 and closes
  when `matum` applies the receipt. Card status set to `Confirmed` (2026-12-18) before execution.
- Not committed (no authorization this session).
