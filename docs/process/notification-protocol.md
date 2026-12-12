---
title: Notification and Interaction Protocol
doc_id: PROC-NOTIFY
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# Notification and Interaction Protocol

> This file defines **when the AI interrupts the user, when it proceeds on its own, and how it
> reports**, during development. The goal is twofold: never miss a decision point, never drown the work
> in process noise.

## 1. Three Notification Tiers

| Tier | Trigger | Handling |
| --- | --- | --- |
| **Blocking (tier A)** | Insufficient information to determine the goal; two specifications found to conflict; verification environment unusable with no workaround; L3 authorization needed | Raise it immediately with 2–4 clickable options and the consequence of each; do not keep guessing |
| **Needs confirmation (tier B)** | Direction choices before starting; irreversible actions such as commit/push/delete; a change that would touch files outside the task scope; loosening a test or skipping verification | Raise it **before** acting; do not act without confirmation |
| **Informational only (tier C)** | A stage completed; a problem found that is unrelated to the task but does not affect delivery; a predictable routine command was run | Collect it in the stage report, listed item by item, without interrupting for each one |

Order of judgement: first ask "if I guess wrong right now, is the cost irreversible?" Yes → tier A. No →
check whether it exceeds scope → tier B. Neither → tier C.

## 2. Hard Prohibitions

1. **A default action is not authorization.** Saying "I'll go with X by default" and then executing is an
   unauthorized destructive/out-of-scope action. Wait until the user explicitly chooses or explicitly
   says "go with the default". When a card is raised and no answer comes, the correct move is to stop
   and wait, or re-list the options in the message body — **not** to treat silence as consent.
2. **Never swallow a decision with "we'll discuss it later".** Anything that needs the user's judgement
   is either asked in the current round or written into the open items of
   [`development-status.md`](../development-status.md); it cannot live only in the conversation.
3. **Never report progress repeatedly during a long task.** No status spam mid-flight; surface only at
   stage boundaries and on exceptions.
4. **Never fabricate execution results.** Do not write "should pass" for a command that was not run, and
   do not write "basically passing" for one that failed.

## 3. Question Format

- Options must be **clickable**, not "1./2./3., reply with a number" text that requires typing.
- Each option states **what it does** and **what follows**, not a vacuous label like "recommended
  option A".
- Put the recommended option first and say why, but do not use that to steer the user past a real
  trade-off.
- When multiple selections are allowed, say so explicitly; mutually exclusive options never share one
  multi-select question.
- Give enough known information before asking so the user only has to judge, not re-research.

## 4. Report Format

Per [`definition-of-done.md`](definition-of-done.md) §7: what changed / scope / new tests / commands run
/ test results / open items. Additional requirements:

- **Test results carry measured numbers** (e.g. `215/215`, `3726 checks`), not "passed".
- **Every open item must have an owner destination**: which file it goes into, or that it is left for
  the next round.
- **Deviations get their own paragraph**: explain where the work differs from the plan (e.g. "P3
  numbering was not done because it would invalidate 169 references") instead of hiding it in the body.
- Actions not performed (not committed, not pushed) must be stated explicitly so the user does not
  assume they are done.

## 5. Silent Execution Zone

The following are tier C: no per-action confirmation, but they must be listed in the report:

- Reading files, running read-only checks, creating temporary build directories.
- Running tests and gate scripts.
- Writing temporary scripts and logs under `temp/`.
- Updating [`development-status.md`](../development-status.md) /
  [`development-log.md`](../development-log.md) / `.ai/sessions/*` — these are the wrap-up actions
  required by [`AGENTS.md`](../../AGENTS.md) and are not out-of-scope changes.

## 6. Exception Handling

| Situation | Action |
| --- | --- |
| A gate script itself errors (not a content problem) | First decide whether it is an environment problem or a script defect; log environment problems to [`.ai/bug-log.md`](../../.ai/bug-log.md) and work around them with `unset`; fix script defects as defects |
| Build environment unusable | Report the actual error text plus the workarounds already tried; never present "environment problem" as "tests passed" |
| A larger design problem discovered | Raise it as tier A; do not fix it on the side in this batch (red line 9) |
| A user instruction conflicts with a specification | Point out the two conflicting sources and ask the user to decide; never "unify them" on your own |
