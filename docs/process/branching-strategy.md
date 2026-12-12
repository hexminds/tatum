---
title: Branching and Commit Strategy
doc_id: PROC-BRANCH
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# Branching and Commit Strategy

> This file defines the branch model, commit granularity, and push rules. The authoritative commit
> message format is in [`AGENTS.md`](../../AGENTS.md) §9; this file adds the branch-level conventions.

## 1. Current State

- A single branch `master`, with no remote protection rules and no CI.
- One person pair-programming with AI, keeping a linear history.
- `origin/master` lags the local branch by a fair amount; pushing happens only after explicit user
  authorization.

These are descriptions of the facts, not an ideal state. The reason there is no "main + PR" process:
the project has no second person reviewing code, so a PR would just be approving one's own work. The
gates earn their keep through local hooks and ctest.

## 2. Default Workflow

```
master ──●──●──●──●──>   one batch of changes = one (or two) commits
```

- Work directly on `master` by default; do not create feature branches.
- After a batch of changes, verify per [`definition-of-done.md`](definition-of-done.md) §3 and commit.
- If a commit hash needs to be recorded afterwards (this project's historical habit), make a separate
  `docs(...)` commit rather than `--amend`-ing already committed history.

## 3. When to Create a Branch

| Situation | Branch | Notes |
| --- | --- | --- |
| Exploratory approach that may be dropped wholesale | `exp/<topic>` | e.g. comparing two changes to the formal model; see [`definition-of-ready.md`](definition-of-ready.md) §6 |
| Need to compare two implementations | `exp/<topic>-<variant>` | Write the comparison into an ADR and record it before deleting the branch |
| A large rework the user wants isolated | `feat/<topic>` | Must be fully green before merging back to `master` |

Name branches in kebab-case with no personal prefix (meaningless in a single-person project). Delete
branches after merging back so stale branches do not accumulate.

## 4. Commit Rules

- **Format**: `<type>(<scope>): <number anchor> <description>`, with bullets expanding the body after a
  blank line.
- `type` is one of `feat|fix|perf|refactor|test|docs|build|ci|chore|style|revert`.
- The number anchor (`TC-x` / `ADR-x` / a batch id such as `B2.5` / a version change) must be kept for
  traceability.
- One commit per batch; "unrelated fixes picked up along the way" get their own commit and are not
  mixed into the main one.
- The pre-commit hook runs the documentation gates automatically; when it fails, fix the content, never
  use `--no-verify`.

## 5. Pushing and Remotes

- **Pushing requires explicit user authorization** (red line 8 in [`AGENTS.md`](../../AGENTS.md)).
  Authorization applies per instance and does not carry over to the next one.
- Before pushing, run `git log --oneline origin/master..master` so the user can see the size of what
  will be pushed.
- `push --force` to a branch others reference is forbidden; `master` is never forced.
- Creating, renaming, or deleting a remote repository is likewise an action that needs approval.

## 6. Rollback

| Goal | Method | Forbidden |
| --- | --- | --- |
| Undo uncommitted changes | `git restore <file>` (confirm they are yours first) | `git checkout -- .`, which overwrites the user's uncommitted work |
| Undo a commit that has not been pushed | A new commit with the inverse change | `reset --hard` (loses history) |
| Undo a pushed commit | A new commit plus an explanation | `push --force` |
| Temporarily view an old state | `git switch --detach <sha>` | Committing directly on the detached head and losing it |

## 7. Relation to Change Levels

L2/L3 changes in [`change-control.md`](change-control.md) need an `Accepted` ADR, but the ADR itself
follows the same branch and commit rules: commit the ADR first (`docs(adr): ...`), then the
implementation, and never mix the two in one commit so the decision can be traced back separately.
