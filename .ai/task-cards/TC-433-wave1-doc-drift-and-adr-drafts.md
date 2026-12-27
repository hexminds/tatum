---
card_id: TC-433
title: Wave 1 controlled-doc drift alignment, snapshot slimming and red-zone ADR drafts
level: L0
status: Done
owner: funnyddq
created: 2026-12-27
related_fr: []
related_adr: [ADR-0266, ADR-0267, ADR-0268]
related_task: []
---

# TC-433 Wave 1 Controlled-Doc Drift, Snapshot Slimming and ADR Drafts

## Objective
Align drifted controlled documents with verified code facts, slim `docs/development-status.md` so it is no longer pinned against its 24 KB cap (136 bytes free before this wave), and draft `Proposed` ADRs for the red-zone / L2 items in the owner's Wave 1 scope without implementing any language-visible or CLI contract change.

## Design Proposal (5 Elements)
1. **Change points and files**:
   - `docs/high-level-design.md`: update `tatum-nm` module bullets to `nm_main/nm_elf/nm_coff/nm_archive` + `ar_lib/link_elf/link_image/opts`, mention `link_kex.c`/`link_bin.c` and `lang_asm_masm_*.c`, fix §7 output directory (`build/<config>/bin`) and `console.c` ADR-0252 behavior, fix §8 `TatumOptions` field list prose to point to `include/tatum/tatum.h` (43 fields), and fix the stale `reg_lookup` linear-scan statement.
   - `docs/design-linker.md`: fix §3 COMDAT line and §8 stale lines (COFF static archives now supported in §18/§22, PE exception/unwind and debug info qualified with §21 ELF64 `-g` passthrough).
   - `docs/charter.md`: §2 `tatum-nm` row status `Planned` -> `Implemented` with ADR-0262/0263/0265 coverage.
   - `docs/technology-selection.md` and `docs/zh-Hans/technology-selection.md` (currently aligned): fix §5 stale `CI service` and `ASan/UBSan build configs` rows (GitHub Actions CI exists; sanitizer build trees exist but are manual local trees not run in CI).
   - `docs/adr/0266-native-incbin-and-asset-deps.md`, `docs/adr/0267-compile-and-emit-dependencies-md.md`, `docs/adr/0268-ci-multi-platform-and-sanitizer-jobs.md` (new, `status: Proposed`): red-zone / L2 proposals only (`incbin` in native `tatum` + asset dependency tracking; `-MD` / `-M` decoupling; CI Windows/macOS matrix and scheduled sanitizer jobs). Register in `docs/adr/README.md` §3 with `—` digest; never mark Accepted.
   - `docs/development-status.md`: keep all existing `##` section headings; compress recent-batch rows to the latest 5 with short one-line summaries + links (older batch details already verified present in `docs/development-log.md`); remove the `Closed` `File hygiene` row from Open Items while keeping every genuinely open item; replace stale Key Numbers rows (CTest 329, ADR count 265, mirror pairs 360) with command-verified numbers; condense Build & Test Commands to canonical wrapper + `operations.md` pointer. Also add TC-433..TC-437 entries and Proposed ADR follow-ups. Bump once at closeout.
   - `docs/development-log.md`: append Wave 1 chronicle entry (and preserve any unique fact removed from the snapshot before removing it) and bump once.
   - `docs/context-map.md` (regenerated via `python tools/gen_context_map.py`), `.ai/sessions/SESSION-20261227-01.md`, `.ai/sessions/INDEX.md`, `.ai/task-cards/INDEX.md`, `.ai/handoff-practices.md`, `.ai/task-cards/TC-433..TC-437`.
2. **Approach**: wording and structural compression only for existing truths; every removed fact verified present in `development-log.md`, task cards or ADRs (or appended to `development-log.md` first). Mirror handling: aligned English docs' mirrors are updated equivalently and copy English `version`/`last_reviewed`; behind-baseline mirrors stay untouched so `mirror_parity` remains truthful.
3. **Compatibility and impact**: zero C source, emitted byte, public API or CLI contract change from this card (`INV-07`, `INV-08`). Proposed ADRs are non-binding until owner promotes them to `Accepted`.
4. **Rejected alternatives**: (a) adding ADR status `Accepted` directly for the new proposals — forbidden by AGENTS.md §8 (only human promotes); (b) rewriting `zh-Hans` versions of behind mirrors without translating bodies — rejected because it would fake alignment; (c) keeping 24 KB byte cap without trimming — rejected because it is actively blocking status updates.
5. **Verification method**: `python tools/verify.py --docs-only` (7/7 gates), `python tools/gen_context_map.py --check`, `python tools/doc_version.py --check`, `python tools/check_context_budget.py` (status < 20 KB target), `python tools/check_docs.py --selftest`.

## Allowed Files (Whitelist)
- `.ai/task-cards/TC-433-wave1-doc-drift-and-adr-drafts.md`
- `.ai/task-cards/TC-434-precommit-verify-docs-only.md`
- `.ai/task-cards/TC-435-shared-coff-name-codec.md`
- `.ai/task-cards/TC-436-vocab-binary-lookup.md`
- `.ai/task-cards/TC-437-ci-nasm-insns-env.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/SESSION-20261227-01.md`
- `.ai/sessions/INDEX.md`
- `.ai/handoff-practices.md`
- `docs/high-level-design.md`
- `docs/design-linker.md`
- `docs/charter.md`
- `docs/technology-selection.md`
- `docs/zh-Hans/technology-selection.md`
- `docs/adr/0266-native-incbin-and-asset-deps.md`
- `docs/adr/0267-compile-and-emit-dependencies-md.md`
- `docs/adr/0268-ci-multi-platform-and-sanitizer-jobs.md`
- `docs/adr/README.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/context-map.md`

## Test Plan
- Red state (measured before editing): `development-status.md` = 24,440 / 24,576 bytes (136 B headroom), Snapshot date `2026-12-25` on version `2.324`, Key Numbers ADR 262 vs `check_docs` 265 and mirror pairs 349 vs 360; `check_docs`/`mirror_parity` also showed 8 stale statements listed above.
- Documentation-only row per AGENTS.md §2.2; no new CTest registration so `tests/test-cases.cmake` unchanged.

## Acceptance
- [x] All edited controlled docs bumped exactly once and `last_reviewed` updated (`doc_version.py --bump`)
- [x] Open Items contains zero unclosed-item deletions; every removed historical detail verified in `development-log.md` or task cards
- [x] `development-status.md` ≤ 18 KB (leaves ≥ 6 KB headroom) and `Snapshot date` / Key Numbers match command output
- [x] ADR-0266/0267/0268 exist with `status: Proposed` and are listed in `docs/adr/README.md` §3
- [x] `python tools/verify.py --docs-only` and `python tools/gen_context_map.py --check` pass

## Actual Changes / Deviations
- Aligned drifted controlled docs (`docs/high-level-design.md`, `docs/design-linker.md`, `docs/charter.md`, `docs/technology-selection.md` + `docs/zh-Hans/technology-selection.md`).
- Drafted `Proposed` ADRs `ADR-0266`, `ADR-0267`, `ADR-0268` and registered in `docs/adr/README.md` §3 (also fixed stale `tests/check_docs.py` note in `docs/adr/README.md`).
- Slimmed `docs/development-status.md` from 24,440 B to ~11.0 KB with command-verified 2026-12-27 numbers; appended chronicle to `docs/development-log.md`; regenerated `docs/context-map.md` and `.ai/*/INDEX.md`.
- No deviations.
