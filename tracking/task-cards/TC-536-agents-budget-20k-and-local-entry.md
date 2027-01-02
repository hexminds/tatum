---
card_id: TC-536
title: "Raise AGENTS.md context budget to 20 KB and restore the .local/AGENTS.local.md entry (L3)"
level: L3
status: Done
owner: funnyddq
created: 2027-01-02
updated: 2027-01-02
related_fr: []
related_inv: [INV-01]
related_adr: [ADR-0313]
related_bugs: []
whitelist:
  - AGENTS.md
  - docs/adr/0313-agents-budget-and-local-entry.md
  - docs/adr/README.md
  - docs/process/ai-workflow.md
  - docs/development-status.md
  - docs/zh-Hans/process/ai-workflow.md
  - docs/zh-Hans/development-status.md
  - tools/check_context_budget.py
  - .ai/sessions/SESSION-20270102-13.md
  - .ai/sessions/INDEX.md
  - .ai/STATUS.md
  - tracking/task-cards/TC-536-agents-budget-20k-and-local-entry.md
  - tracking/task-cards/INDEX.md
---

# TC-536 Raise AGENTS.md Budget to 20 KB and Restore Local Entry (L3)

## Goal

Relax the `AGENTS.md` single-file cap from 16 KB to 20 KB with explicit owner approval,
sync every cap statement in controlled documents (plus Chinese mirrors), and add a
matum-style session-start pointer to the gitignored `.local/AGENTS.local.md` (with host
sheets under `.local/` read on demand).

## Basis

- User instruction 2027-01-02T09:46+08:00: "允许放宽AGENTS.md到20k，把那句话加回来。"
  Explicit approval for the L3 red-zone change (`AGENTS.md` §4/§5,
  `docs/process/change-control.md` §1).
- `TC-535` / `SESSION-20270102-12.md`: `.local/AGENTS.local.md` created, but `AGENTS.md`
  was left at 16,351 bytes (33 bytes headroom), so the session-start clause could not be
  added.
- `matum/AGENTS.md` line 16 (read-only reference): `> If .local/AGENTS.local.md exists on
  this machine (gitignored), read it first at session start.`
- `ADR-0313` (Accepted) records the decision, rejected alternatives and review triggers.

## Change Level and Rationale

L3: documentation framework itself (`AGENTS.md` red zone and budget gate). Requires an
`Accepted` ADR (`ADR-0313`) plus explicit `funnyddq` approval; both are present.

## Design Proposal

1. **Change points and files**:
   - `tools/check_context_budget.py`: `RULES` entry `("AGENTS.md", 16 * KB, ...)` →
     `20 * KB`, plus a source comment citing `ADR-0313` / `TC-536`.
   - `AGENTS.md`: version `0.29` → `0.30`, add one blockquote between the title and §1
     pointing to `.local/AGENTS.local.md` (read first at session start) and marking host
     sheets on demand.
   - `docs/process/ai-workflow.md` (`0.20` → `0.21`) and
     `docs/development-status.md` (`2.355` → `2.356`): update cap text 16 KB → 20 KB and
     `last_reviewed: 2027-01-02`; align both `docs/zh-Hans/` mirrors' versions and cap text
     (and refresh the measured `AGENTS.md` size row in the Chinese status mirror).
   - `docs/adr/0313-agents-budget-and-local-entry.md` (new, Accepted) and
     `docs/adr/README.md` (`1.298` → `1.299`): register ADR-0313.
2. **Approach**: keep `.local/` gitignored and `.workbuddy/` pointer-only; the local
   entry lives in the one injected file (`AGENTS.md`), while machine-specific values stay
   out of tracked documents. Prose caps stay in sync with the gate's `RULES`.
3. **Compatibility and impact**: no code behavior, CLI contract, generated artifacts or
   `INV` change; boot token gate (`--boot` ≤ 20,000 tokens) remains the aggregate bound.
   `AGENTS.md` grows from 16,351 to 16,586 bytes, leaving ~3.9 KB of headroom.
4. **Rejected alternatives** (see `ADR-0313` §3): trim ~40 bytes of existing contract
   prose to stay under 16 KB (recurring churn, 33-byte headroom); keep the pointer only
   in `.ai/README.md` + `.ai/handoff-practices.md` §1 (not injected, easy to miss);
   track `.local/` (leaks machine-specific data).
5. **Verification**: `python tools/check_context_budget.py` and `--boot` (expected
   `context-budget: ok`, `context-boot: ok`), `python tools/verify.py --gates-only`
   (expect 10/10: `check_docs`, `doc_version --check`, `mirror_parity`, `gen_ai_index
   --check`, `check_copyright`, etc.); confirm no new `AGENTS.md` line endings drift
   (LF preserved). Pure documentation/gate change → no rebuild or CTest per `AGENTS.md`
   §2.2.

## Explicitly Forbidden

- Committing any `.local/` or `.workbuddy/` file.
- Adding machine-specific host values (addresses, accounts, paths) to `AGENTS.md` or `docs/`.
- Weakening or removing any other `check_context_budget.py` rule.

## Test Plan

Pure doc/gate change: `check_context_budget.py` (default and `--boot`),
`verify.py --gates-only`, `git diff --check`.

## Acceptance

- [x] `AGENTS.md` 0.30 carries the `.local/AGENTS.local.md` session-start clause with
      host sheets marked on demand
- [x] `tools/check_context_budget.py` cap is 20 KB; all prose statements of the cap
      (English + zh-Hans mirrors) agree
- [x] `ADR-0313` Accepted and registered in `docs/adr/README.md`
- [x] `python tools/check_context_budget.py`, `--boot`, and `python tools/verify.py
      --gates-only` all pass

## Documents to Sync

- [x] `AGENTS.md` (+0.1 → 0.30)
- [x] `docs/adr/0313-agents-budget-and-local-entry.md` (new)
- [x] `docs/adr/README.md` (+0.1 → 1.299)
- [x] `docs/process/ai-workflow.md` + `docs/zh-Hans/process/ai-workflow.md` (0.21)
- [x] `docs/development-status.md` + `docs/zh-Hans/development-status.md` (2.356)
- [x] `tools/check_context_budget.py`
- [x] `.ai/sessions/SESSION-20270102-13.md` and generated `.ai` indexes

## Actual Changes / Deviations

- Implemented as proposed. Measured `AGENTS.md`: 186 lines / 16,586 bytes (16.2 KB) /
  3,661 tokens; boot total ≈ 4,973 tokens / 20,000.
- `ADR-0313` uses `Technical selection sync: N/A` as a pure governance decision, exempt
  from the `docs/technology-selection.md` §x.y registration required of technical ADRs
  (`tools/check_docs.py` `TECH_SELECTION_EXEMPT_RE`).
- Deviations: none.
