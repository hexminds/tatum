---
adr_id: ADR-0203
title: Move the external-tool defect log into docs/external-tools
version: 1.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0203 Move the external-tool defect log into `docs/external-tools/`

## Status

Accepted (2026-12-03; the user chose the directory layout and "delete the old path outright").

## Background

- `AGENTS.md` §2.9 and §6 record external-tool defects such as NASM bugs in
  `.ai/nasm-bugs.md`, reusing the project-level `BUG-NNN` numbering.
- `.ai/` is the runtime record of AI collaboration (task cards, handoffs, this repo's own defect log),
  while external-tool defects are **long-lived controlled facts** with a different lifecycle.
- `docs/` already holds `comparison/` (external comparison reports) and `compatibility/`
  (encoding compatibility reports), but has no place for the external-tool defect log.

## Decision

1. Create `docs/external-tools/` and move the NASM defect log to
   `docs/external-tools/nasm-bugs.md`, giving it document front matter with
   `source_of_truth: true`.
2. The directory grows per external tool; defects of tools such as iced-x86 can later be added at the same level,
   named `<tool>-bugs.md`.
3. The old `.ai/nasm-bugs.md` is **deleted outright**, with no stub left behind; update
   `AGENTS.md`, `docs/index.md`, the process documents, the source table, the test script
   `check_docs.py` and the references in the current task cards and handoffs in step.
4. The `BUG-NNN` numbering sequence, entry format and append-only rule are unchanged;
   `.ai/bug-log.md` continues to hold this repo's code defects only.
5. Historical records (`development-log.md`, existing ADRs, existing handoffs) are not rewritten;
   they describe the facts of their time, and this ADR plus the new chronicle entry explain the move.

## Rejected options

- **Put it under `docs/comparison/`**: that directory is by convention for comparison reports with
  `source_of_truth: false`, which clashes with the authority of an append-only log.
- **Create `docs/nasm/bugs.md` per tool**: a directory for a single file is top-heavy,
  and the lookup path is less obvious than `external-tools/`.
- **Leave a redirect stub at `.ai/nasm-bugs.md`**: that creates a second non-authoritative file,
  inconsistent with the repository's "no compatibility layers" stance.

## Impact

- `docs/index.md` §1.2 registers the new document and §1.8 drops the old row.
- The `BUG-NNN` definition source in `tests/check_docs.py` moves to the new path.
- Every Markdown link to the old path is updated in step, and `check_docs` must pass.
- Tools and scripts do not depend on that path, so nothing else changes.
