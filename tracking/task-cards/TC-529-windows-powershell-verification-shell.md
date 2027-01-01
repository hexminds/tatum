---
card_id: TC-529
title: "Record the Windows PowerShell verification-shell convention in operations and handoff notes"
level: L0
status: Done
owner: funnyddq
created: 2027-01-02
updated: 2027-01-02
related_fr: []
related_adr: []
related_bugs: []
whitelist:
  - docs/operations.md
  - docs/zh-Hans/operations.md
  - .ai/handoff-practices.md
  - tracking/task-cards/INDEX.md
  - .ai/sessions/SESSION-20270102-07.md
  - .ai/STATUS.md
  - .ai/sessions/INDEX.md
---

# TC-529 · Record the Windows PowerShell Verification-Shell Convention

## Goal

Record, in tatum's own environment documentation, that Windows build/test/gate commands
must be launched from PowerShell and not from a Git Bash (MSYS2) parent session, and that
the `0xC0000022` / `NtCreateDirectoryObject` signature means "re-run from PowerShell" before
any code diagnosis. Documentation only; no behavior change.

## Whitelist

- `docs/operations.md`
- `docs/zh-Hans/operations.md`
- `.ai/handoff-practices.md`
- `tracking/task-cards/INDEX.md`, `.ai/STATUS.md`, `.ai/sessions/INDEX.md` (generated)
- `.ai/sessions/SESSION-20270102-07.md`

## Design

1. `docs/operations.md` §1.1 (Windows): add a blockquote after the PowerShell/Git Bash PATH
   note stating the rule, the verbatim failure signature, the "session-environment hazard,
   not a code defect" verdict, and the requirement to state the launching shell in
   verification records; bump version 0.78 → 0.79 (zh-Hans mirror aligned, same version).
2. `docs/zh-Hans/operations.md` §1.1: Chinese mirror of the same blockquote.
3. `.ai/handoff-practices.md` §1: one symptom → criterion → source entry.
4. Rejected: adding a §3 environment-limit table row instead — §1.1 is where the
   PowerShell/Git Bash distinction already lives and the handoff targets it directly.

## Acceptance

- [x] `docs/operations.md` §1.1 blockquote added, version 0.79; zh mirror aligned.
- [x] `.ai/handoff-practices.md` §1 entry added.
- [x] Doc gates pass (`python tools/verify.py --docs-only`).
