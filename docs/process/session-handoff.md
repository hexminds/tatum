---
title: Session Handoff Protocol
doc_id: PROCESS-SESSION-HANDOFF
version: 0.12
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-26
source_of_truth: true
---

# Session Handoff Protocol

## 1. Why It Is Mandatory

An AI's context does not carry over between sessions. **Code stays; reasons do not.** Without a handoff record the next session can only read the code, so rejected proposals get raised again, temporary decisions get mistaken for architectural constraints, and finished work gets confused with unfinished work.

This project previously delegated part of that job to [`docs/development-log.md`](../development-log.md) (batch-level chronicle) and [`docs/development-status.md`](../development-status.md) (snapshot), but neither records **the temporary decisions and deviations inside a single session**. The handoff record covers that layer.

## 2. Division of Labour with Existing Documents

| Document | Answers | Granularity | Maintenance |
| --- | --- | --- | --- |
| `.ai/sessions/SESSION-*.md` | What this session did, why, and where it deviated | One session | New file, append-only |
| [`docs/development-status.md`](../development-status.md) | Where we are now, what comes next | One batch | Rewritten in full |
| [`docs/development-log.md`](../development-log.md) | How the whole project got here | One batch | Appended |
| [`.ai/bug-log.md`](../../.ai/bug-log.md) | Defect symptoms/root causes/fixes/lessons (code in this repo) | One bug | Appended |
| [`.ai/handoff-practices.md`](../../.ai/handoff-practices.md) | Practical-pitfall index for the next AI (symptom → criterion → authoritative source, **not a source of truth**) | Per-session deltas | Synced at handoff |
| [`external-tools/nasm-bugs.md`](../external-tools/nasm-bugs.md) | Defects in external tools such as NASM | One external-tool bug | Appended |

Each fact is written in one place only: the handoff record holds this session's detail, and the log only cites the handoff's id rather than repeating it.

## 3. When to Write

| Moment | Requirement |
| --- | --- |
| End of every AI collaboration session | Mandatory |
| Context about to switch or be compacted | Mandatory |
| A deviation, temporary decision, or unresolved problem appears | Mandatory, written on the spot |
| Stopping to wait for a user decision | Mandatory; state who decides what |
| Question only, no file changed | May be skipped |

Name it `SESSION-<YYYYMMDD>-<two-digit index>.md`, keep it in `.ai/sessions/`, and commit it rather than ignoring it.

**Timestamp format (mandatory)**: any recorded "moment" uses ISO 8601 with seconds and offset `YYYY-MM-DDTHH:MM:SS+08:00`, and ranges are written `<start> ~ <end>`. Date-only fields (frontmatter `date`, task-card `created`) stay `YYYY-MM-DD`. Historical records are not rewritten; the rule only binds new records.

Status values:

| Status | Meaning | Required |
| --- | --- | --- |
| `Complete` | All goals for this session are done, verification and document sync included | Test evidence, document-sync checkboxes |
| `Partial` | There are definite unfinished items or deviations, but work can continue | "Unresolved / blocked" and "first thing next session" |
| `Blocked` | Needs a user decision or is blocked by the environment; cannot continue | Blocking reason, who decides what |

## 4. Template

```markdown
---
session_id: SESSION-20261115-01
date: 2026-11-15
author: funnyddq + AI
milestone: P8
related_cards: [TC-00x]
related_adr: [ADR-NNNN]
status: Complete | Partial | Blocked
---

# SESSION-20261115-01

## Time
<YYYY-MM-DDTHH:MM:SS+08:00> ~ <YYYY-MM-DDTHH:MM:SS+08:00>

## Goal of This Session
<one sentence>

## Actual Changes
| File | Change | Related |
| --- | --- | --- |
| <path> | <what was done> | ADR-xxxx / B2.5 |

## Decisions Made
- <decision>: reason <...>; codified in an ADR <...> or not

## Temporary Decisions and Deviations
- <temporary handling that contradicts the docs or has no ADR; write "none" if there are none>

## Unresolved / Blocked
- <problem, who needs to decide, recommended next step>

## Bug Records
- <BUG-NNN plus one sentence only; details live in .ai/bug-log.md. Write "none" if there are none>

## Test Evidence
- Commands: <the commands actually executed>
- Results: <pass count / fail count / SKIPs and why>
- Verification not run: <reason; never omit silently>

## Document Sync
- [ ] development-status.md
- [ ] development-log.md
- [ ] Design/specification documents
- [ ] Generated artifacts regenerated
- [ ] `.ai/handoff-practices.md` (this session's new reusable pitfalls synced; write "none" if there are none)

## Must Read at the Start of the Next Session
1. `AGENTS.md`
2. `.ai/sessions/<this file>`
3. <documents touched this session>

## First Thing Next Session
<concrete and actionable; do not write "continue development".>
```

## 5. Opening Protocol (New Session)

1. Read [`AGENTS.md`](../../AGENTS.md) (red lines and the verification matrix).
2. Read [`docs/development-status.md`](../development-status.md) (current state).
3. Read the latest handoff record in `.ai/sessions/`.
4. Re-check that the previous session's "test evidence" and "document sync" are complete.
5. Restate: current phase, in-flight tasks, open questions, known deviations.
6. Wait for confirmation before acting.

**Forbidden**: starting work without reading the handoff record; treating the previous session's
temporary decisions as settled architecture.

## 6. Retention Policy

- **Archive only, never delete**: `git rm` or physically deleting any handoff record is a violation
  (`AGENTS.md` §8, "deleting documents").
- **Archive by month**: after a month rolls over, move the previous month's records into
  `.ai/sessions/archive/<YYYY-MM>/`. 2026-11 and earlier already live in `archive/2026-11/`.
- **Index**: `.ai/sessions/INDEX.md` is the sole search entry point (date / session / subject /
  location). It is **generated** — re-run `python tools/gen_ai_index.py` after writing a new record
  and never hand-edit the file; the pre-commit hook fails on a stale index.
- **Records containing "deviations" or "temporary decisions" are kept forever**, and archiving does not
  change their citability (`tools/check_docs.py` validates SESSION references recursively).
- **Per-file size**: ≤ 8 KB (gated by `tools/check_context_budget.py`, effective 2026-12-02). Going over
  means the detail belongs in `development-log.md` and the handoff should keep only conclusions and
  pointers.
