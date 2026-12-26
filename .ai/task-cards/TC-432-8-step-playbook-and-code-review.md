---
card_id: TC-432
title: Upgrade tatum dev-test-playbook to 8-step lifecycle with Code Review and Push order
level: L0
status: Done
owner: funnyddq
created: 2026-12-26
related_fr: []
related_adr: []
related_task: []
---

# TC-432 Upgrade tatum dev-test-playbook to 8-step lifecycle with Code Review and Push order

## Objective
Align `tatum`'s `docs/process/dev-test-playbook.md` (and its `zh-Hans` mirror) with the unified 8-step tri-repo lifecycle (`Design -> Pre-Review -> Implement -> Verify -> Code Review -> Handoff -> Commit -> Push`), expanding the Code Review checklist and documenting the bottom-up tri-repo push order (`tatum -> matum -> atalanta`).

## Design Proposal (5 Elements)
1. **Change points and files**:
   - `docs/process/dev-test-playbook.md` (`0.3 -> 0.4`) & `docs/zh-Hans/process/dev-test-playbook.md` (`0.4`): update §1 flowchart to 8 steps, expand §4.2 into a full Code Review checklist (table-driven/generated artifacts, determinism, diagnostics, clang-format, `commit-msg`), and add explicit Push authorization & tri-repo push order in §7.
2. **Approach**: docs-only update preserving all existing TC-428 benchmark data and `tatum` invariants (`INV-01`–`INV-08`).
3. **Compatibility and impact**: no C source, table, or test changes.
4. **Rejected alternatives**: creating a separate `code-review.md` doc was rejected to avoid fragmenting the single operational playbook newcomers read first.
5. **Verification method**: `python tools/verify.py --docs-only` (7/7 gates exit 0).

## Allowed Files (Whitelist)
- `.ai/task-cards/TC-432-8-step-playbook-and-code-review.md`
- `.ai/sessions/SESSION-20261226-06.md`
- `.ai/sessions/INDEX.md`
- `.ai/task-cards/INDEX.md`
- `docs/context-map.md`
- `docs/process/dev-test-playbook.md`
- `docs/zh-Hans/process/dev-test-playbook.md`

## Acceptance
- [x] `python tools/verify.py --docs-only` passes (7/7 gates, exit 0)
- [x] `.githooks/pre-commit` and `.githooks/commit-msg` pass on commit
