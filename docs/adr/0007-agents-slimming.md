---
title: ADR-0007 Contract slimming assumes section numbers stay unchanged
adr_id: ADR-0007
version: 0.5
status: Superseded
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0007 Contract slimming assumes section numbers stay unchanged

> **Superseded by ADR-0008 (2026-11-18)**: the constraint "keep every section number unchanged" and the conclusion "do not shrink below 130 lines" are void; `AGENTS.md` became a contract summary with details pushed down and old section numbers renumbered once. This file is kept as decision history and is no longer binding; the rest of the reasoning (the direction of slimming, operational steps moving to `process/`) still holds.

- Status: Superseded (by ADR-0008)
- Date: 2026-11-15
- Decision owner: funnyddq
- Related: ADR-0003 (generated artifacts), `AGENTS.md` §9.2, `docs/process/ai-workflow.md`

## Background

On 2026-11-15 `AGENTS.md` reached 606 lines / 27 KB: it held mandatory rules as well as operational steps, a code-style checklist and reading discipline. The lucia project's `AGENTS.md` was only 127 lines, with rule detail under `docs/`, which read noticeably better.

The problem was that section numbers in `AGENTS.md` were already widely cited — `§5.1` (generated artifacts), `§6.1` (verification matrix), `§6.3` (source of expectations), `§6.5` (definition of done), `§6.6` (report format), `§9.1` (documentation ownership), `§11.4` (commit authorization). Those citations are spread across 40 controlled documents, comments in gate scripts and historical handoff records.

## Decision

**Slim it down, but keep every section number unchanged.** Concretely:

1. Move the **operational steps** (the old §12 ten steps and phases one to five) into `docs/process/ai-workflow.md` §2; `§12` keeps only the six-phase quick table and a reading-discipline summary.
2. Hand the **code-style checklist** (the old §5 fourteen items) to `docs/c-coding-style.md` (which already held 457 lines of the same kind); `§5` keeps only six non-negotiable items.
3. Compress the **test-flow detail** (old §6.2) and **failure handling** (old §6.4) into bullet points, with the full version merged into `docs/process/tdd-policy.md` §8–§9.
4. Compress the **macro-system requirements** (old §4.1) into one paragraph, pointing at `macro-system.md` for detail.
5. Keep `§6.1` verification matrix, `§6.5` definition of done, `§6.6` report format, `§9.1` ownership table and `§11.4` commit authorization **verbatim** — they are high-frequency anchors and are themselves contract.

## Alternatives and reasons for rejection

- **A. Renumber sections and reorganise by topic**: best readability, but it breaks seven classes of citation (dozens of documents plus script comments plus historical sessions), and handoff records cannot be edited retroactively, so it would create permanently dead references. **Rejected.**
- **B. Do not slim, keep the monolith**: zero risk, but every session would have to read 600 lines to reach the rules, contradicting "context loading should be tiered". **Rejected.**
- **C. Cut `AGENTS.md` to 130 lines (matching lucia)**: lucia was a brand-new project whose citation web was built at the same time; Tatum has existing citations in 40 documents, and the verification matrix and generated-artifact list must stay at contract level. Cutting to 130 lines would necessarily split §6.1, at a cost above the benefit. **Rejected.**

## Consequences

Positive:

- 606 → 484 lines, and what was removed is "how to do it", while what remains is "what must be obeyed".
- Once process documents are the single source, changing a process need not touch the contract, and changing the contract need not rewrite the process.

Negative and costs:

- One more level of indirection: reading `AGENTS.md` and seeing "see `ai-workflow.md` §2.1" takes one extra hop. The mitigation is the six-phase quick table kept in §12, so common tasks need no jump.
- Unchanged section numbers mean `§12` is now a "quick table" rather than "the full flow"; the heading still says "AI Agent workflow", but the content is thinner. This is a known, accepted deviation, and the body explicitly states "full steps in ai-workflow.md".

## Review triggers

- `AGENTS.md` again exceeds 500 lines; or
- A third incident of "rules in AGENTS, steps in process, the two disagree".
