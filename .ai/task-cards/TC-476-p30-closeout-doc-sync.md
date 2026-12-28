---
card_id: TC-476
title: P30 closeout doc sync — plan outcomes, design-frontends wrt ..tpoff, roadmap P26-M2/P30, milestone status snapshot
level: L1
status: Done
owner: funnyddq
created: 2026-12-29
confirmed: 2026-12-29
completed: 2026-12-29
related_adr: []
related_task: [P30 closeout]
related_inv: [INV-01]
---

# TC-476 P30 closeout doc sync

## Goal

After this card the P30 records read consistently with the delivered tree:

1. `docs/plan/p30-toolchain-maturity-plan.md` carries an Outcome line for every batch
   (2B, 2C, 3B, 3C, 3D added), actual ADR numbers in the batch headings, a body
   `Status: Done`, and a refreshed baseline line.
2. `docs/design-frontends.md` lists the `wrt ..tpoff` special in the NASM-dialect ELF `wrt`
   family (Tatum extension, ELF64-only, `R_X86_64_TPOFF32`, `AS256`/`AS020`).
3. `docs/plan/roadmap.md` (and its zh-Hans mirror) marks P26-M2 complete (`TC-463` /
   `ADR-0279`) and records P30 (Batches 1A–3D) as complete.
4. `docs/development-status.md` is refreshed as the P30 milestone snapshot (2026-12-29) with
   measured numbers, current next steps, and closed/open items.

No code, test, generator, diagnostic, CLI, or generated artifact changes.

## Basis

- Specification: `AGENTS.md` §3 INV-01; `docs/process/ai-workflow.md` §5.4 (milestone
  transition updates `development-status.md`); `docs/process/document-versioning.md`.
- Design: `docs/plan/p30-toolchain-maturity-plan.md` (Batches 2B, 2C, 3B, 3C, 3D);
  `docs/design-frontends.md` (NASM-dialect ELF `wrt` section); `docs/plan/roadmap.md` §1/§16;
  `docs/design-linker.md` §27; `docs/design-object-files.md` §13.2.
- Cards/sessions: `TC-458`, `TC-462`, `TC-463`, `TC-464`, `TC-465`, `TC-466`; `SESSION-20261229-07`
  (deviations: `docs/design-frontends.md` `wrt` list follow-up; BSD symdef reading).
- Owner direction: 2026-12-29 session — "P30 收尾文档同步".

## Change Level and Rationale

`L1`: documentation wording and bookkeeping only; no language-visible behaviour, CLI contract,
public API, generated artifact, or test changes. No ADR required.

## Design Proposal (mandatory before coding)

1. **Change points and files**
   - `docs/plan/p30-toolchain-maturity-plan.md` (`+0.1`): add Outcome lines for 2B, 2C, 3B,
     3C, 3D; replace `new ADR TBD` with `ADR-0276`/`ADR-0280`/`ADR-0282`/`ADR-0283`; add a body
     `Status: Done` note; refresh the baseline line (`master` at `6609317d`, this closeout takes
     `TC-476`).
   - `docs/design-frontends.md` (`+0.1`): add the `..tpoff` paragraph after the `..sym` block and
     add `wrt ..tpoff` to the completed-modifiers parenthetical of the "Not yet supported" line.
   - `docs/plan/roadmap.md` and `docs/zh-Hans/plan/roadmap.md` (`+0.1`, mirror copies the English
     version/date): P26 row in §1 and §16 M2 row → complete (`TC-463` / `ADR-0279`); add the P30
     row to §1 and a compact §20 Phase P30 batch table pointing at the P30 plan.
   - `docs/development-status.md` (`+0.1`): full milestone snapshot rewrite for 2026-12-29
     (P30 complete), measured key numbers, updated next steps and open items, kept ≤ 24 KB.
   - `.ai/task-cards/TC-476-*.md`, `.ai/sessions/SESSION-20261229-08.md`, `.ai` indexes via
     `python tools/gen_ai_index.py`.
2. **Approach**
   - Plan/roadmap keep their existing structure and voice; outcomes cite the delivered card,
     ADR, new modules, and measured test counts from the cards/sessions. The status snapshot is
     rewritten in full (milestone transition), retiring stale pre-3B next steps and closing the
     Mach-O archive open item (FR-105 delivered by `TC-466`).
   - Numbers in `development-status.md` are measured by command on 2026-12-29
     (`check_docs.py`, `gen_diag_codes.py --check`, `format.py --check`, unit binaries,
     `unit_tests.py`, `gen_test_docs.py --check`); untouched data rows stay as previously
     measured where the data is unchanged.
3. **Compatibility and impact**
   - Controlled docs bump `+0.1` once; `docs/design-frontends.md` and
     `docs/development-status.md` zh-Hans mirrors stay baseline-registered (no mirror edit);
     `docs/zh-Hans/plan/roadmap.md` is aligned today and is synced with the same edits.
   - No generated artifact is hand-edited; `.ai` indexes are regenerated.
4. **Rejected alternatives and why**
   - Leave `development-status.md` untouched (TC-474 daily rule): rejected — P30 is a milestone
     transition, and its Next Steps still says "Batch 3B ready to implement".
   - Backfill `docs/development-log.md` with missing entries: out of scope for a doc sync and the
     daily closeout rule retired manual log edits; the plan outcomes and snapshot carry the facts.
   - Rewrite `docs/plan/p30-toolchain-maturity-plan.md` frontmatter `status: Accepted`: rejected —
     plan docs keep `Draft` and express completion in the body (`architecture-remediation-plan.md`
     convention).
5. **Verification method**
   - `python tools/verify.py --docs-only` (8 gates), `python tools/doc_version.py --check`,
     `python tools/gen_ai_index.py --check`, `python tools/check_context_budget.py --boot`.
   - Read-back checks: every P30 batch heading has an Outcome line; `wrt ..tpoff` appears in
     `design-frontends.md`; roadmap English/Chinese rows match; `development-status.md` ≤ 24 KB.

## Files Allowed to Change (whitelist)

- `docs/plan/p30-toolchain-maturity-plan.md`
- `docs/design-frontends.md`
- `docs/plan/roadmap.md`, `docs/zh-Hans/plan/roadmap.md`
- `docs/development-status.md`
- `.ai/task-cards/TC-476-p30-closeout-doc-sync.md`, `.ai/task-cards/INDEX.md`
- `.ai/sessions/SESSION-20261229-08.md`, `.ai/sessions/INDEX.md`, `.ai/STATUS.md`
- `.ai/handoff-practices.md` (append-only, if a reusable pitfall is found)

## Explicitly Forbidden

- Any `src/`, `tests/`, `tools/`, `include/` or generated artifact change (`docs/diagnostics.md`,
  `docs/test-cases.md`, `src/diag_codes_table.h`).
- Hand-editing `.ai/STATUS.md` or `.ai/*/INDEX.md` (regenerate only).
- Changing any batch scope, verification wording, ordering, or ADR status.
- Commit or push without owner §9 authorization.

## Test Plan

- Documentation only: no test code added or modified.
- Failure paths: `doc_version --check` if a body edit misses a `+0.1` bump; `mirror_parity` if the
  zh-Hans roadmap header is not aligned; `check_context_budget` if `development-status.md`
  exceeds 24 KB.

## Acceptance

- [x] Every P30 batch (1A–3D) carries an Outcome line; headings show the real ADR numbers.
- [x] `wrt ..tpoff` documented in `docs/design-frontends.md`.
- [x] Roadmap P26-M2 and P30 rows updated in English and zh-Hans.
- [x] `development-status.md` refreshed for the 2026-12-29 milestone within 24 KB.
- [x] `python tools/verify.py --docs-only` 8/8 gates green; `.ai` indexes regenerated.
- [ ] Commit message carries a type prefix and a number anchor (commit only on authorization).

## Documents to Sync

- [x] `docs/plan/p30-toolchain-maturity-plan.md`
- [x] `docs/design-frontends.md`
- [x] `docs/plan/roadmap.md`, `docs/zh-Hans/plan/roadmap.md`
- [x] `docs/development-status.md`

## Actual Changes / Deviations

- `docs/plan/p30-toolchain-maturity-plan.md` (0.6 → 0.7, `last_reviewed` 2026-12-29): body
  `Status: Done` note; baseline line refreshed to `6609317d` / closeout card `TC-476`; Outcome
  lines added for Batches 2B (`TC-458` / `ADR-0276`), 2C (`TC-462` / `ADR-0278`), 3B (`TC-464` /
  `ADR-0280`), 3C (`TC-465` / `ADR-0282`), 3D (`TC-466` / `ADR-0283`); the `new ADR TBD`
  placeholders in the 2B/3B/3C/3D headings replaced by the actual ADR numbers. Frontmatter stays
  `Draft` (completion is expressed in the body, per the `architecture-remediation-plan.md`
  convention).
- `docs/design-frontends.md` (0.7 → 0.8): added the `wrt ..tpoff` paragraph after the `..sym`
  block and `..tpoff` to the completed-modifiers parenthetical; the zh-Hans mirror stays
  baseline-registered.
- `docs/plan/roadmap.md` (0.201 → 0.202) and `docs/zh-Hans/plan/roadmap.md` (synced copy):
  P26 §1 row and §16 M2 row marked complete (`TC-463` / `ADR-0279`); P30 row added to §1 and a
  compact §20 Phase P30 batch table (1A–3D) added.
- `docs/development-status.md` (2.353 → 2.354, 18,905 bytes): full milestone snapshot rewrite
  for 2026-12-29 (P30 complete), measured key numbers (CTest 345; diagnostics 623 /
  1882 call sites; 381 docs / 8059 id refs / 283 ADRs; unit test counts; `unit_python` 507;
  `format.py` 166 files), refreshed next steps and open items (FR-105 closed; ADR-0283
  non-goals and embedding Phases 2–3 recorded).
- Verification: `python tools/verify.py --docs-only` 8/8 gates green; `doc_version --check` OK;
  `mirror_parity` OK; `gen_ai_index.py` regenerated `.ai/STATUS.md` and the indexes. No code,
  test, generator, diagnostic, CLI, or generated artifact changed. No deviation from the design
  proposal; no file outside the whitelist was touched.
