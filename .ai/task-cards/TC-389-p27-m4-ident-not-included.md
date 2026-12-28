---
card_id: TC-389
title: P27-M4 closure — `#ident(...)` hygienic identifier synthesis not included (decision-only ADR)
level: L2
status: Done
owner: funnyddq
created: 2026-12-17
completed: 2026-12-17
confirmed: 2026-12-17
related_adr: [ADR-0244, ADR-0049]
related_task: [P27-M4]
related_inv: [INV-01]
---

# TC-389 P27-M4 closure

> **L2 (decision batch)**: no code, no syntax, no generated artifact changes; the deliverable is a
> normative decision. On 2026-12-17 the user selected "close M4 (recommended)" after reviewing
> NASM `%+` / MASM `&` capabilities, the `#local` gap, and the downstream corpus evidence, so this
> card is `Confirmed` and implementation (documentation only) starts.

## Goal

`tatum --frontend=lang` stays unchanged. The roadmap's last optional P27 item, `#ident(...)`
controlled hygienic identifier synthesis, is **closed as not included**: `#local` + `#for` covers the
common case, and the per-iteration gap has no consumer. The full design is frozen in ADR-0244
Appendix A with observable review triggers so a future reopen does not repeat the argument.

Decision criteria:

- `docs/syntax-v0.1.md` §10 contains a `%+`-class pasting row marked "not included" citing
  ADR-0049 / ADR-0244, and §11 states P27-M4 is settled.
- `docs/plan/roadmap.md` §17 M4 and the phase-overview P27 row read "closed by ADR-0244".
- `docs/development-status.md` no longer lists P27-M4 under "Not started".
- No `src/`, `tests/`, generated-artifact, or `docs/zh-Hans/` change (`git status` shows docs and
  `.ai/` only).

Not in scope: implementing `#ident(...)`; changing `#local`, `#for`, parameter categories, preproc
`%` directives, `--syntax=nasm`/`masm`, or any diagnostic code.

## Basis

- Specification clauses: `docs/syntax-v0.1.md` §4.4 (`ident` does not gensym), §4.5 (`#local`
  granularity), §5.2 (`#for` ranges), §6 (hygiene), §8.2 (juxtaposition substitution), §8.3
  (int64-only compile-time values), §10/§11
- Design section: ADR-0244 Appendix A (frozen design), `docs/plan/roadmap.md` §17 P27
- ADR: **ADR-0244** (Accepted, 2026-12-17); rejudges ADR-0049 §5 trigger 2
- Upstream plan item: `docs/plan/roadmap.md` §17 row **M4**

## Change Level and Rationale

**L2.** The batch changes a language-boundary conclusion (`#ident` will not exist) and records the
rejudgment of ADR-0049 D2/D3, which is the same class as TC-057 / ADR-0049. No implementation changes,
but a decision about language-visible capability requires an Accepted ADR.

## Design Scheme (Required Before Coding)

### 1. Change Points and Files

- `docs/adr/0244-lang-ident-synthesis-not-included.md` (new): decision, evidence, frozen Appendix A,
  review triggers.
- `docs/adr/README.md`: add one master-table row and bump the version.
- `docs/syntax-v0.1.md` §10/§11: add the `%+`-class pasting row and the settled-P27-M4 sentence; bump
  the version.
- `docs/plan/roadmap.md` §1 phase table (P27 row) and §17 M4 row; bump the version.
- `docs/development-status.md`: move P27-M4 from "Not started" to the closed/completed summary and add
  the TC-389 history row; bump the version.
- `docs/development-log.md`: append one entry; bump the version.
- `.ai/task-cards/TC-389-p27-m4-ident-not-included.md`, `.ai/sessions/SESSION-20261217-12.md`, plus
  the generated `.ai/*/INDEX.md` files (`python tools/gen_ai_index.py`).

### 2. Approach

Fix the decision in ADR-0244 first (rationale, alternatives, negative consequence, review triggers,
Appendix A design), then propagate the wording in `change-control.md` §3 order: specification →
roadmap → status → log → ADR index. The specification row describes the external capability
(`%+`-class pasting) rather than naming `#ident` as if it existed, so the section-10 table stays a
NASM-to-lang comparison; ADR-0244 Appendix A carries the detailed frozen design. Status keeps a
one-line "closed by ADR-0244" record instead of silently dropping the item.

### 3. Compatibility and Impact

- No code, tests, generated artifacts, CLI options, diagnostics, or object bytes change.
- `#local`/`#for`/`tokens`/`ident` semantics and all existing programs are untouched.
- CTest registration stays at 308 (no build or ctest run needed for this pure-documentation batch per
  `testing.md` §1.1).
- `docs/zh-Hans/` is generated at build time and is not hand-edited.

### 4. Rejected Alternatives and Why

- **Implement `#ident(...)` now** — no consumer; speculative syntax and diagnostics; ADR-0244 §3.
- **Leave M4 as "Optional / Not started"** — recreates a TBD, the state ADR-0049 eliminated.
- **General `%+`-style token pasting** — breaks hygiene and contradicts ADR-0049.
- **Non-hygienic synthesis plus collision checks** — the macro layer has no symbol table; the check
  would be late and partial (ADR-0244 §3).

### 5. Verification Method

Pure-documentation row of `AGENTS.md` §2.2: related document checks only; no rebuild and no ctest.

Expected results:

- `python tools/check_docs.py` passes (ADR number continuity, front matter, index row).
- `python tools/gen_test_docs.py --check` passes (no CTest change).
- `python tools/doc_version.py --check` passes after every touched controlled document is bumped one
  round.
- `python tools/gen_ai_index.py --check` passes after index regeneration.
- `python tools/check_context_budget.py` passes (status snapshot within the 24 KB cap).
- `python tools/format.py --check` passes (no source files staged).
- `grep -n "P27-M4" docs/plan/roadmap.md docs/development-status.md` shows the closed wording, not
  "not started".

## Files Allowed to Change (whitelist)

- `docs/adr/0244-lang-ident-synthesis-not-included.md` (new)
- `docs/adr/README.md`
- `docs/syntax-v0.1.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-389-p27-m4-ident-not-included.md`
- `.ai/sessions/SESSION-20261217-12.md`
- `.ai/task-cards/INDEX.md` (generated)
- `.ai/sessions/INDEX.md` (generated)

## Explicitly Forbidden

- No changes under `src/` or `tests/`; no new diagnostic codes; no generated artifacts.
- No edits to `docs/zh-Hans/` (build-time mirror).
- No edits to other `syntax-v0.1.md` sections beyond §10/§11; no opportunistic wording cleanup.
- No edits to ADR-0049 itself; ADR-0244 records the rejudgment.
- General prohibitions in `AGENTS.md` §8.

## Test Plan (fill in before implementation)

- Tests added/modified: none (decision batch).
- Red phase: not applicable; substitute evidence is that all document gates are green before the
  edits and stay green after.
- Failure paths: `doc_version.py --check` rejects a changed controlled document without a version
  bump; `check_docs.py` rejects a missing or discontinuous ADR row; `gen_ai_index.py --check` rejects
  a stale index.

## Acceptance

- [x] `check_docs.py` passes (ADR-0244 registered, numbering continuous)
- [x] `gen_test_docs.py --check` passes (CTest count unchanged at 308)
- [x] `doc_version.py --check` passes (each touched controlled document bumped once)
- [x] `gen_ai_index.py --check` and `check_context_budget.py` pass
- [x] `format.py --check` passes; `git status` shows only whitelisted files
- [x] Roadmap/status wording no longer says "Optional / Not started"
- [ ] Commit message carries a type prefix and a number anchor (pending commit authorization)

## Actual Changes

- New `docs/adr/0244-lang-ident-synthesis-not-included.md` (Accepted); `docs/adr/README.md`
  1.210 → 1.211 with the new row.
- `docs/syntax-v0.1.md` 1.108 → 1.109: §10 gains the `%+`-class pasting row, §11 records P27-M4
  settled.
- `docs/plan/roadmap.md` 0.183 → 0.184: §1 P27 row and §17 M4 row read "closed by ADR-0244".
- `docs/development-status.md` 2.271 → 2.272: phase header, completed summary, "Not started" list,
  and the TC-389 history row; two oldest history rows (`TC-374`, `TC-373`) moved out to keep the
  snapshot within the 24 KB cap (history remains in `development-log.md`).
- `docs/development-log.md` 0.460 → 0.461: appended the TC-389 / ADR-0244 entry.
- Gates: `check_docs.py` OK (244 ADRs), `gen_test_docs.py --check` OK (310 registered cases),
  `doc_version.py --check` OK (5 changed documents bumped), `gen_ai_index.py --check` OK,
  `check_context_budget.py` OK (24.0 KB / 24 KB), `format.py --check` OK. No build or ctest run
  (pure-documentation row of `AGENTS.md` §2.2).

## Deviations

- None.

## Documents to Sync

- [x] `docs/adr/0244-lang-ident-synthesis-not-included.md` + `docs/adr/README.md`
- [x] `docs/syntax-v0.1.md` (§10/§11)
- [x] `docs/plan/roadmap.md` (§1 P27 row, §17 M4)
- [x] `docs/development-status.md`
- [x] `docs/development-log.md`
- [x] `.ai/task-cards/` + `.ai/sessions/` and their generated indexes
