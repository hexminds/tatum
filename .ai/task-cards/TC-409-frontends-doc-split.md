---
card_id: TC-409
title: Split the output/CLI and three-frontend contract out of syntax-v0.1 into design-frontends.md
level: L2
status: Done
owner: funnyddq
created: 2026-12-21
confirmed: 2026-12-21
related_adr: [ADR-0258]
related_task: []
related_inv: []
---

# TC-409 Split the output/CLI and three-frontend contract out of syntax-v0.1 into design-frontends.md

## Goal

After this task, `docs/design-frontends.md` exists as the 12th low-level design document, owning
the cross-frontend output/CLI contract (migrated from `syntax-v0.1.md` §9.5) plus a §1 frontend
architecture written against the implementation. `syntax-v0.1.md` §9.6 Instruction Encoding is
renumbered §9.5 and §9.7 Current Limitations is renumbered §9.6, and every §9.5/§9.6/§9.7
reference repository-wide (including the Chinese mirror and the C test comments) is rewritten on
the mapping in ADR-0258 §1. No source, CLI, encoder, or emitted-byte change.

## Basis

- Specification clause: `docs/syntax-v0.1.md` §9.5 (Output and CLI) — now superseded by
  `docs/design-frontends.md` §2; `docs/syntax-v0.1.md` §9.6/§9.7 renumbering.
- ADR: `ADR-0258` (Accepted at card creation; this card performs its §2 D1–D3 work).
- Upstream plan item: none; this is a documentation restructure, not a new deliverable.

## Change Level and Rationale

**L2.** Restructures the low-level design document set and renumbers a specification chapter with
repository-wide reference sync. No language-visible behavior, CLI/API contract, encoder, or
generated-artifact contract changes, so it does not reach L3.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `docs/design-frontends.md` — new document: §1 frontend architecture (three frontends,
     `tatum_run_file`/`tatum_run_stream` entry, `preproc.c` dispatch, `run_pipeline` in-memory
     two-stage), §2 Output and CLI (migrated §9.5.1–§9.5.4 → §2.1–§2.4).
   - `docs/syntax-v0.1.md` — delete §9.5, renumber §9.6→§9.5 and §9.7→§9.6, fix internal refs.
   - Cross-reference sync on the ADR-0258 §1 mapping in: `docs/traceability.md`,
     `docs/index.md`, `docs/keywords.md`, `docs/guide-user-manual.md`, `docs/design-insn-tables.md`,
     `docs/plan/roadmap.md`, `docs/plan/risks.md`, `docs/external-tools/nasm-bugs.md`,
     `tests/unit/test_lang_asm.c`, and the Chinese mirror under `docs/zh-Hans/`.
   - `docs/adr/README.md` — register ADR-0258.
   - `tools/gen_context_map.py` + `docs/context-map.md` — add the new document.
2. **Approach**: documentation-only; the new document is produced by extracting §9.5 verbatim and
   renumbering, so no prose is invented except the §1 architecture section.
3. **Compatibility and impact**: none — no binary, CLI, or emitted-byte change.
4. **Rejected alternatives and why**: see ADR-0258 §3.
5. **Verification method**: grep confirms no stale `syntax` §9.5/§9.6/§9.7 references remain that
   should have moved; the doc gates pass (see Test Plan).

## Files Allowed to Change (whitelist)

- `docs/design-frontends.md` (new)
- `docs/syntax-v0.1.md`
- `docs/traceability.md`, `docs/index.md`, `docs/keywords.md`, `docs/guide-user-manual.md`
- `docs/design-insn-tables.md`, `docs/plan/roadmap.md`, `docs/plan/risks.md`
- `docs/external-tools/nasm-bugs.md`
- `docs/adr/README.md` (index entry for ADR-0258)
- `tools/gen_context_map.py`, `docs/context-map.md` (regenerated)
- `docs/zh-Hans/syntax-v0.1.md`, `docs/zh-Hans/design-insn-tables.md`,
  `docs/zh-Hans/guide-user-manual.md` (mirror sync)
- `tests/unit/test_lang_asm.c` (comment references only)

## Explicitly Forbidden

- No change to any `src/**` implementation, CLI behavior, encoder, or emitted bytes.
- No hand-edit of generated indexes (`.ai/**/INDEX.md`); regenerate via `tools/gen_ai_index.py`.
- No hand-edit of `docs/diagnostics.md` / `docs/test-cases.md` / `docs/context-map.md`
  (regenerate via the owning tool).
- No write to any sibling repository.

## Test Plan (fill in before implementation)

- Doc checks: `python tests/check_docs.py`; regenerate `.ai` indexes with
  `python tools/gen_ai_index.py` and `docs/context-map.md` via `tools/gen_context_map.py`.
- Grep gates:
  - `grep -rn "§9\.5\b" docs/syntax-v0.1.md` returns only the new §9.5 Instruction Encoding heading
    and internal "(see 9.5)" references — no Output and CLI heading.
  - No `§9.7` remains in `docs/` outside the Chinese mirror's own content (which is also synced).
  - `grep -rn "syntax.*§9\.5[^0-9]" docs/` returns nothing (all Output/CLI refs point at
    `design-frontends.md` now).

## Acceptance

- [x] ADR-0258 `Accepted` before any controlled-doc edit
- [x] `docs/design-frontends.md` created with §1 architecture + §2 migrated Output and CLI
- [x] `docs/syntax-v0.1.md` §9.5 removed, §9.6→§9.5 and §9.7→§9.6
- [x] All cross-references rewritten on the ADR-0258 §1 mapping (English + Chinese + C comments)
- [x] `docs/index.md` lists 12 low-level design documents and registers `design-frontends.md`
- [x] `docs/adr/README.md` index entry for ADR-0258 present
- [x] `docs/context-map.md` regenerated; `.ai` indexes regenerated
- [x] Doc gates pass (`check_docs`, `doc_version`, `gen_ai_index`, `check_context_budget`)
- [x] No source/CLI/encoder/generated-artifact change in this card
- [x] Commit message contains a type prefix and the `TC-409` anchor

## Documents to Sync

- [x] `docs/design-frontends.md` (new)
- [x] `docs/syntax-v0.1.md`
- [x] `docs/traceability.md`, `docs/index.md`, `docs/keywords.md`, `docs/guide-user-manual.md`
- [x] `docs/design-insn-tables.md`, `docs/plan/roadmap.md`, `docs/plan/risks.md`
- [x] `docs/external-tools/nasm-bugs.md`
- [x] `docs/adr/README.md`
- [x] `docs/context-map.md` (regenerated), `tools/gen_context_map.py`
- [x] `docs/zh-Hans/syntax-v0.1.md`, `docs/zh-Hans/design-insn-tables.md`,
  `docs/zh-Hans/guide-user-manual.md`
- [x] `tests/unit/test_lang_asm.c`

## Actual Changes / Deviations (fill in when done)

- `docs/design-frontends.md` created: §1 frontend architecture + §2 migrated §9.5 (renumbered to
  §2.1–§2.4). No prose invented beyond §1.
- `docs/syntax-v0.1.md` §9.5 removed, §9.6→§9.5, §9.7→§9.6; internal "See §9.5" / "(see 9.5)"
  redirected to `design-frontends.md`.
- All §9.5/§9.6/§9.7 cross-references synced per ADR-0258 §1 in English, Chinese mirror, and
  `tests/unit/test_lang_asm.c`.
- `docs/index.md` low-level design count 11 → 12; `docs/traceability.md` gained a `frontends`
  abbreviation; `tools/gen_context_map.py` gained the `design-frontends.md` entry and
  `docs/context-map.md` regenerated; `docs/adr/README.md` registered ADR-0258.
- Gates green; commit anchor `TC-409`.
