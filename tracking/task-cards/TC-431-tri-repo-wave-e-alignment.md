---
card_id: TC-431
title: Tri-repo governance Wave E alignment in tatum
level: L1
status: Done
owner: funnyddq
created: 2026-12-26
related_fr: []
related_adr: []
related_task: []
---

# TC-431 Tri-repo governance Wave E alignment in tatum

## Objective
Align `tatum` with the tri-repo Wave E governance baseline (`matum/docs/plan/tri-repo-governance-baseline.md` v0.3): unified `commit-msg` hook, `CHANGELOG.md` SemVer baseline, doc-lock vs product-SemVer distinction, and cross-repo upstream-probe / `.ai/inbox/` naming conventions.

## Design Proposal (5 Elements)
1. **Change points and files**:
   - `tools/check_commit_msg.py` & `.githooks/commit-msg`: add pure Python 3 stdlib commit message validator (`<type>(<scope>): <ANCHOR> <subject>`) with `--selftest`.
   - `CHANGELOG.md`: add SemVer changelog baseline aligned with `CMakeLists.txt` (`0.1.0`).
   - `docs/process/document-versioning.md` (`0.11 -> 0.12`): explicitly distinguish controlled-document revision locks (`0.1 -> 0.2`) from product SemVer (`CMakeLists.txt` + `CHANGELOG.md`).
   - `docs/process/environment-reproducibility.md` (`0.1 -> 0.2`): document the cross-repo upstream-fix -> downstream-probe rule and unified `.ai/inbox/YYYYMMDD-<from>-<topic>.md` naming, and update the stale `matum` MSVC setup row.
2. **Approach**: pure Python 3 stdlib (`INV-05`), zero third-party dependencies, 100% isomorphic with `matum` and `atalanta`.
3. **Compatibility and impact**: no C source, instruction table, CLI, or object-format changes; `commit-msg` hook bypasses auto-generated `Merge`/`Revert`/`fixup!`/`squash!` subjects.
4. **Rejected alternatives**: enforcing commit format only via documentation was rejected because AI collaborators drift without a machine gate.
5. **Verification method**: `python tools/check_commit_msg.py --selftest`, `python tools/verify.py --docs-only`, and `python tools/verify.py --fast` (exit 0).

## Allowed Files (Whitelist)
- `.ai/task-cards/TC-431-tri-repo-wave-e-alignment.md`
- `.ai/sessions/SESSION-20261226-05.md`
- `.ai/sessions/INDEX.md`
- `.ai/task-cards/INDEX.md`
- `.githooks/commit-msg`
- `CHANGELOG.md`
- `tools/check_commit_msg.py`
- `docs/context-map.md`
- `docs/process/document-versioning.md`
- `docs/process/environment-reproducibility.md`

## Acceptance
- [x] `python tools/check_commit_msg.py --selftest` passes (exit 0)
- [x] `python tools/verify.py --docs-only` passes (exit 0)
- [x] `python tools/verify.py --fast` passes (exit 0)
- [x] `.githooks/pre-commit` and `.githooks/commit-msg` pass on commit
