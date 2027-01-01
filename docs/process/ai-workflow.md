---
title: AI Collaboration Workflow
doc_id: PROCESS-AI-WORKFLOW
version: 0.20
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
source_of_truth: true
---

# AI Collaboration Workflow

> **Relation to [`AGENTS.md`](../../AGENTS.md)**: [`AGENTS.md`](../../AGENTS.md) is the contract summary (priorities, permissions, levels, red lines); this file is the **operational expansion** of the process: task lifecycle, context loading, and wrap-up actions. [`AGENTS.md`](../../AGENTS.md) wins on conflict; this file adds no constraints. The verification matrix is in [`../testing.md`](../testing.md) §1.1, the end-to-end operational guide and tiered `python tools/build.py` workflow are in [`dev-test-playbook.md`](./dev-test-playbook.md), and the completion criteria in [`definition-of-done.md`](definition-of-done.md). [`AGENTS.md`](../../AGENTS.md) §2 points here.

## 1. Roles and Permissions

The project is built by one person (funnyddq) working with AI, so the permission distinction shows up as "what the AI may decide on its own":

Role codes, responsibility boundaries, reading paths, and decision rights are in [`../roles.md`](../roles.md); this section only keeps the AI permission tiers.

| Tier | May act autonomously | Must get confirmation first |
| --- | --- | --- |
| 🟢 Green zone | Run check scripts, add tests, fix document wording, format, read code and docs | — |
| 🟡 Yellow zone | Implement inside an approved task group, internal refactoring, add data rows, write document drafts | Changes to task-group scope or acceptance criteria |
| 🔴 Red zone | Draft proposals | Changing the [`AGENTS.md`](../../AGENTS.md) red lines, changing language-visible behavior, changing public API/CLI contracts, changing the verification matrix, deleting documents, changing generated-artifact contracts, git history operations |

When in doubt, treat it as one level higher. Red-zone actions need confirmation whether or not they are already in the plan.

## 2. Task Lifecycle

```
0. Read the required documents (§2.1, §3)
1. Review the previous handoff record (latest under .ai/sessions/)
2. Restate the goal and the related document clauses; ask first where anything is vague
3. Determine the change level (change-control.md §1)
4. L2/L3 write the ADR first; L0/L1 may start directly
5. **Write the design proposal → create the task card** (the five elements of
   "design proposal" in task-card.md §2); for yellow zone and above, write implementation
   code only after the card is `Confirmed`; red zone waits for confirmation
6. Implement: write the failing test first (core code), then the implementation (tdd-policy.md)
7. Verify: per the verification matrix in `../testing.md` §1.1 and the tiered commands in [`dev-test-playbook.md`](./dev-test-playbook.md) (`python tools/build.py -t <target> -R <regex>` / `--fast` / `-c both --test` / `--docs-only`)
8. Wrap up: sync docs, write the handoff record, report test results (§5)
```

### 2.1 Phase Zero: Starting a New Session

Every new session (especially when the user says "continue the development plan") starts in this
order and must not skip steps from memory. **The session-start quick view is the auto-generated
[`.ai/STATUS.md`](../../.ai/STATUS.md) board (≤ 6 KB) plus the latest record under `.ai/sessions/`.
[`docs/development-status.md`](../development-status.md) is a milestone snapshot, read on demand
rather than every session.**

Reading tiers:

- **Read first**: [`.ai/STATUS.md`](../../.ai/STATUS.md) (auto-generated board: overview, active
  cards, recent cards/sessions, open bugs; ≤ 6 KB) and the latest record under `.ai/sessions/`
  (start from [`INDEX.md`](../../.ai/sessions/INDEX.md)). Read
  [`docs/development-status.md`](../development-status.md) (≤ 24 KB) on demand — milestone
  snapshot only.
- **Locate on demand**: [`.ai/handoff-practices.md`](../../.ai/handoff-practices.md) gives practical
  pitfalls by topic as "symptom → criterion → authoritative source"; before touching build/test/
  encoder/disassembler/object formats/diagnostics/front end, read only the matching section, never
  the whole file. [`docs/context-map.md`](../context-map.md) gives each document's section → start
  line → approximate size; use it to locate, then read only 1–3 sections. The current task group is
  in [`docs/plan/roadmap.md`](../plan/roadmap.md); encoding details are in the matching batch of
  [`docs/design-insn-tables.md`](../design-insn-tables.md); language behavior is in the matching
  chapter of [`docs/syntax-v0.1.md`](../syntax-v0.1.md); test strategy is in the matching subsection
  of [`docs/testing.md`](../testing.md).
- **Never read whole**: [`tracking/development-log.md`](../../tracking/development-log.md),
  [`docs/test-cases.md`](../test-cases.md), `tests/test-cases.cmake`, `tools/insns.dat`,
  `src/lang_*_tables.h`, `docs/web/index.html`, Golden files, archived plans, and outputs under
  `temp/` and `build/`. Locate with `grep` or a check script, then read by line range.
- **How to read**: consult `context-map.md` first, then use `Read`'s `offset`/`limit`; a single `Read`
  should stay under 150 lines, and documents longer than 300 lines must never be read whole.
- **Size gate**: `python tools/check_context_budget.py` (already registered in pre-commit) caps status
  at ≤ 24 KB, a single handoff at ≤ 8 KB, a single task card at ≤ 24 KB, and `AGENTS.md` at ≤ 16 KB.
  Exceeding a cap means the material belongs in history (`../../tracking/development-log.md`), not piled into the
  snapshot.

```sh
grep -nE '^## |^### ' docs/plan/roadmap.md
grep -nE '^## ' tracking/development-log.md | tail -10
python tools/check_context_budget.py
```

Ten steps (plus step 0, a hard gate):

0. **Measure the startup cost**: `python tools/check_context_budget.py --boot`. It estimates tokens
   from "AGENTS.md + .ai/STATUS.md + latest handoff"; above 20,000 the script exits with code 1. **When
   over the limit, report the number to the user first and then decide whether to continue** — do not
   quietly start work, and do not trim documents on your own.
1. **Read the current state**: [`.ai/STATUS.md`](../../.ai/STATUS.md) — the auto-generated board
   (overview, active cards, recent cards/sessions, open bugs) — and the latest handoff; read
   [`development-status.md`](../development-status.md) on demand for the milestone snapshot (phase,
   next-step recommendations, open items); locate older history in `../../tracking/development-log.md` with
   `grep`, never by reading it whole.
2. **Read the planned scope**: the matching task group in [`plan/roadmap.md`](../plan/roadmap.md) —
   confirm what is in scope, dependencies, and acceptance criteria; risks are in
   [`plan/risks.md`](../plan/risks.md).
3. **Read the technical basis (only the relevant sections)**: encoding/type words/tuples →
   [`design-insn-tables.md`](../design-insn-tables.md); language behavior →
   [`syntax-v0.1.md`](../syntax-v0.1.md); standalone plans → `plan/archive/<plan>.md`; test
   strategy → [`testing.md`](../testing.md).
4. **Check the worktree**: `git status` should be clean; if there are uncommitted changes, first
   confirm who they belong to and never overwrite them; `git log --oneline -10` confirms the previous
   batch's commit.
5. **Establish a baseline**: build Debug and run the full ctest with the commands in
   [`operations.md`](../operations.md) §2; do not start a new feature unless everything is green.
   Redirect output to `temp/` and read only the summary or the failure tails.
6. **Pin down scope**: confirm with the user first when requirements are unclear or language design is
   involved; write a plan first for multi-step tasks.
7. **Develop**: follow [`AGENTS.md`](../../AGENTS.md) §2.2 and [`tdd-policy.md`](tdd-policy.md);
   instruction data must be cross-checked against both NASM and iced-x86; new configuration must update
   defaults, merge logic, docs, and tests together.
8. **Wrap up**: update the task card and write the session handoff, regenerate `.ai/STATUS.md` and indexes via `python tools/gen_ai_index.py` (daily L0/L1/L2 tasks do **not** manually edit `development-status.md` or `../../tracking/development-log.md`), and sync affected design/specification docs. Run **one** full T3 `python tools/verify.py` when code is frozen (not again after Handoff doc edits; see [`../testing.md`](../testing.md) §1.1) and check against [`definition-of-done.md`](definition-of-done.md).
9. **Commit**: verify `git diff` has no unrelated changes; the commit message carries a type prefix and a number anchor; commit authorization is in [`AGENTS.md`](../../AGENTS.md) §9. **When the user replies "commit" and code/tests have not changed since the green T3 run, run `git add` + `git commit` directly (do NOT re-run `verify.py` or `ctest`).**
10. **Report**: output per [`definition-of-done.md`](definition-of-done.md) §7; confirm every open item
    has been written into the status "open items" table and the matching log entry.

Completed batches are established by [`../../tracking/development-log.md`](../../tracking/development-log.md),
[`development-status.md`](../development-status.md), and git history; never re-implement one or judge
it unfinished from memory.

### 2.2 Phases One to Five

| Phase | Key points |
| --- | --- |
| 1. Understand the task | Read the relevant source, design docs, and existing tests; pin down the requirement and expected behavior; determine the change surface |
| 2. Design the solution | The deliverable is the task card's "design proposal" subsection: change points and files, approach, compatibility impact, rejected alternatives, verification method; for language design, fix semantics and syntax first |
| 3. Implement the change | Small, verifiable steps; follow existing style; avoid unrelated refactoring; add or update cases |
| 4. Build and test | Necessary build → relevant tests → full suite (except documentation-only) → analyze failures → cross-platform verification when needed. **Mandatory, never skipped** |
| 5. Check and report | Confirm no unrelated changes; docs match implementation; generated artifacts regenerated and passing their checks; update log and status; report truthfully per [`definition-of-done.md`](definition-of-done.md) §7 |

## 3. Context Loading Matrix

What to read depends on the task type; avoid reading large files whole ([`../index.md`](../index.md)
§1.4 and §2.1 forbid reading generated artifacts and large data files in full).

| Task type | Must read | As needed |
| --- | --- | --- |
| Any task (starting point) | [`AGENTS.md`](../../AGENTS.md), [`.ai/STATUS.md`](../../.ai/STATUS.md) (auto board), latest under `.ai/sessions/` | [`docs/context-map.md`](../context-map.md), [`docs/index.md`](../index.md), [`docs/development-status.md`](../development-status.md) (milestone snapshot, on demand) |
| Adding an instruction (first layer) | [`AGENTS.md`](../../AGENTS.md) §2.2–§3, [`docs/guide-add-instruction.md`](../guide-add-instruction.md), [`docs/design-insn-tables.md`](../design-insn-tables.md) §2 | [`docs/syntax-v0.1.md`](../syntax-v0.1.md) §9 |
| New encoding kind (third layer) | The above + the relevant module in [`docs/high-level-design.md`](../high-level-design.md) + the match/emit paths in `src/lang_asm.c` | The relevant ADR |
| Lexing / syntax / macros | The matching chapter in [`docs/macro-system.md`](../macro-system.md) or [`docs/syntax-v0.1.md`](../syntax-v0.1.md) | [`docs/high-level-design.md`](../high-level-design.md) §2–§3 |
| Documentation batch | [`../index.md`](../index.md) §1.4, [`../testing.md`](../testing.md) §1.1, [`../index.md`](../index.md) §1 | [`docs/index.md`](../index.md), the relevant documents |
| Config / CLI | §7 of [`docs/keywords.md`](../keywords.md), the Golden notes in [`docs/testing.md`](../testing.md) | `src/opts.c` |
| Build / cross-platform | [`../operations.md`](../operations.md) §2, [`../high-level-design.md`](../high-level-design.md) §7, [`docs/operations.md`](../operations.md), [`docs/testing.md`](../testing.md) | `.gitattributes`, `CMakeLists.txt` |

Read ceiling: no more than 6 documents before starting a single task round; explain first if more are
needed.

## 4. Locator Commands (Avoid Reading Whole Files)

```sh
grep -nE '^## |^### ' docs/design-insn-tables.md   # see the section structure
sed -n 'START,ENDp' docs/syntax-v0.1.md            # read only the relevant range
grep -n 'avx512' tools/insns.dat | head            # locate data rows
```

Large files (`tests/test-cases.cmake`, [`docs/test-cases.md`](../test-cases.md), `tools/insns.dat`,
`src/lang_*tables.h`) may only be accessed with `grep` or check scripts, never read whole.

## 5. Wrap-up Actions

Must be completed before each round ends ([`definition-of-done.md`](definition-of-done.md)):

1. `git diff` has no unrelated changes.
2. Run the checks per [`../testing.md`](../testing.md) §1.1; the report format is in
   [`definition-of-done.md`](definition-of-done.md) §7.
3. Generated artifacts have been regenerated (when applicable).
4. For a milestone transition, [`docs/development-status.md`](../development-status.md)'s status, next
   steps, and open items are updated (daily L0/L1/L2 tasks leave it to the milestone snapshot and
   only regenerate `.ai/STATUS.md`).
5. [`tracking/development-log.md`](../../tracking/development-log.md) has this batch's entry appended.
6. A handoff record is written under `.ai/sessions/` ([`session-handoff.md`](session-handoff.md)).
7. Defects found and fixed are logged in [`tracking/bug-log.md`](../../tracking/bug-log.md); defects in external
   tools such as NASM are logged in [`reference/nasm-bugs.md`](../reference/nasm-bugs.md).
8. When risk items are touched, update their state in [`plan/risks.md`](../plan/risks.md)
   ([`risks.md`](../plan/risks.md) §3).
9. Sync this round's new reusable practical pitfalls to
   [`.ai/handoff-practices.md`](../../.ai/handoff-practices.md) (the template in
   [`session-handoff.md`](session-handoff.md) §4 has the matching checkbox); write "none" when there
   are none. This is the cross-AI handoff entry point — writing only into a tool's local private
   memory does not count as done.

## 6. Anti-patterns (Stop as Soon as You Notice One)

- Claiming a feature exists or is complete without reading the code or docs.
- Claiming completion without building or testing; fabricating test records.
- Changing expected values, deleting cases, or loosening criteria just to make tests pass.
- Hand-editing generated artifacts.
- Leaving open items in the chat instead of writing them into status/log.
- Refactoring unrelated modules along the way.
- Inserting data rows into `insns.dat` without confirming row order (see ADR-0002).
- Treating a default action as already authorized (see
  [`notification-protocol.md`](notification-protocol.md) §2).
