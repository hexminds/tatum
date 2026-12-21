---
card_id: TC-408
title: Close FR-104 and record the remaining tatum-link boundary items as non-goals
level: L2
status: Done
owner: funnyddq
created: 2026-12-21
confirmed: 2026-12-21
related_adr: [ADR-0257]
related_task: []
related_inv: [INV-08]
---

# TC-408 Close FR-104 and record the remaining tatum-link boundary items as non-goals

## Goal

After this task, `docs/requirements.md` marks FR-104 (`tatum-link`) as `Implemented`, and
`docs/traceability.md` + `docs/development-status.md` agree with the already-implemented reality:
all five ADR-0219 D5 stages landed, and the four remaining `tatum-link` boundary items (4 GByte
segments, group-base `LOC=13`, `LOC=5/6` loader resolution, LE/LX/PharLap output) are formally
recorded as non-goals with re-evaluation triggers, per ADR-0257. No source, CLI, encoder, or
emitted-byte change.

## Basis

- Specification clause: `docs/requirements.md` FR-104; `docs/traceability.md` FR-104 row;
  `docs/design-linker.md` §17 "Not doing" list.
- ADR: `ADR-0257` (Proposed at card creation; this card is authorized to perform its §4
  documentation sync once the ADR is Accepted).
- Upstream plan item: none; this is a scope close-out, not a new deliverable.

## Change Level and Rationale

**L2.** Closes the acceptance state of a requirement (FR-104) and records feature-level non-goals
for `tatum-link`. No language-visible behavior, CLI/API contract, encoder, or generated-artifact
contract changes, so it does not reach L3.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `docs/requirements.md` — FR-104 row: `In progress` → `Implemented`.
   - `docs/traceability.md` — FR-104 row: replace "remaining stages per ADR-0219 D5" with the
     D1–D4 non-goals of ADR-0257 (4 GByte segments, group-base `LOC=13`, `LOC=5/6` loader
     resolution, LE/LX/PharLap output), status `In progress` → `Implemented`.
   - `docs/development-status.md` — Open Items row "16-bit OMF extensions": drop `u`/`q`/`s`
     (resolved via ADR-0254) and the COFF/ELF members (resolved via ADR-0238/0248); keep the four
     D1–D4 items plus the FR-105 Mach-O archive-member item.
   - `docs/adr/README.md` — register ADR-0257.
2. **Approach**: documentation-only edits; no code, no tests, no generated artifacts.
3. **Compatibility and impact**: none — no binary, CLI, or emitted-byte change.
4. **Rejected alternatives and why**: see ADR-0257 §3 (keep "In progress"; defer without a record;
   implement now).
5. **Verification method**: doc-link and cross-reference checks (see Test Plan); grep confirms
   FR-104 is no longer "In progress" and no stale "remaining stages per ADR-0219 D5" string remains.

## Files Allowed to Change (whitelist)

- `docs/requirements.md`
- `docs/traceability.md`
- `docs/development-status.md`
- `docs/adr/README.md` (index entry for ADR-0257)

## Explicitly Forbidden

- No change to any `src/**`, `tools/**`, `tests/**`, CLI, encoder, or generated artifact.
- No hand-edit of generated indexes (`.ai/**/INDEX.md`); regenerate via `tools/gen_ai_index.py`.
- No change to `docs/charter.md` (project positioning) or `docs/design-linker.md` §17 (its "Not
  doing" list is already authoritative; this card only aligns the summary docs to it).
- No write to any sibling repository.

## Test Plan (fill in before implementation)

- Doc checks: `python tools/docs/check_doc_links.py`; regenerate `.ai` indexes with
  `python tools/gen_ai_index.py` and confirm no diff beyond the intended additions.
- Grep gates:
  - `grep -n "FR-104" docs/requirements.md` shows `Implemented`.
  - `grep -rn "remaining stages per ADR-0219 D5" docs/` returns nothing.
  - `grep -n "16-bit OMF extensions" docs/development-status.md` row no longer lists `u`/`q`/`s`
    or COFF/ELF members.

## Acceptance

- [x] ADR-0257 `Accepted` (by the owner) before any controlled-doc edit
- [x] `docs/requirements.md` FR-104 is `Implemented`
- [x] `docs/traceability.md` FR-104 row updated and `Implemented`
- [x] `docs/development-status.md` Open Items row corrected (no stale `u`/`q`/`s` or COFF/ELF)
- [x] `docs/adr/README.md` index entry for ADR-0257 present
- [x] Doc-link check passes; `.ai` indexes regenerated
- [x] No source/CLI/encoder/generated-artifact change in this card
- [x] Commit message contains a type prefix and the `TC-408` anchor

## Documents to Sync

- [x] `docs/requirements.md` (FR-104)
- [x] `docs/traceability.md` (FR-104)
- [x] `docs/development-status.md` (Open Items)
- [x] `docs/adr/README.md` (ADR-0257 index entry)
- [x] `docs/development-log.md` (chronicle entry)

## Actual Changes / Deviations (fill in when done)

- All four whitelisted controlled docs edited exactly as proposed; no deviation.
- `ADR-0257` 0.1 → 0.2 (Proposed → Accepted) before any controlled-doc edit.
- `docs/development-log.md` chronicle entry appended (authorized by "Documents to Sync").
- Version bumps: `requirements.md` 0.10 → 0.11, `traceability.md` 0.81 → 0.82,
  `development-status.md` 2.292 → 2.293, `development-log.md` 0.479 → 0.480,
  `adr/README.md` 1.227 → 1.228.
- Gates: `check_doc_links.py` green (1592 relative links); `gen_ai_index.py` rewrote only
  `.ai/task-cards/INDEX.md`; grep confirms FR-104 `Implemented` and no stale
  "remaining stages per ADR-0219 D5" in any status field.
- Commit: `docs(linker): TC-408 close FR-104 and record tatum-link boundary items as non-goals
  (ADR-0257)`
