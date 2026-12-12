---
title: Documentation-only changes skip the rebuild and run only the documentation checks
adr_id: ADR-0005
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0005 Documentation-only changes skip the rebuild and run only the documentation checks

- **Status**: Accepted
- **Date**: 2026-11-15 (recorded retrospectively)
- **Scope**: the verification matrix in `docs/testing.md` §1.1, the per-batch verification flow
- **Related**: `docs/testing.md` §1.1, `docs/process/ai-workflow.md` §2, `docs/process/definition-of-done.md`

## 1. Background and problem

The rules say "tests must be run after every change to the code". But a documentation batch (adding a section, clarifying the reader split, adjusting terminology) changes no C source, and demanding a full Debug/Release ctest would cost several minutes per batch and produce no information.

At the other extreme, skipping verification entirely is not acceptable either: a documentation change can break generated-artifact consistency, leave dead references, or make run numbers wrong.

The question was how to give documentation batches a reasonable verification cost without loosening the gates.

## 2. Decision

Verify by **change type**. A documentation-only change (documentation or comment text only, with no change to program logic, configuration, tests or generated artifacts) does not require a rebuild or ctest, but must pass the relevant documentation check scripts:

| Change type | Required verification beyond the build |
| --- | --- |
| Documentation/comments only | The relevant documentation checks (`gen_test_docs.py --check`, `check_doc_cpu_names.py`, `check_docs.py`) |
| Instruction data rows | Regenerate + `check_insn_tables.py` + NASM/iced cross-check + full ctest |
| Core code | Failing test first + module tests + full ctest |
| Generated artifacts/generators | The corresponding check script + `git diff` |

It also states the boundary of "documentation only": a change touching any generated artifact listed in `docs/index.md` §1.4 (including AUTOGEN regions in documents and `docs/test-cases.md`) is **not** documentation only.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Run a full build and ctest for every change | Documentation batches would cost minutes for zero information; the cost is high enough to be skipped in practice, which is worse |
| No verification at all for documentation | Generated artifacts drift (`test-cases.md`, AUTOGEN regions) and references die |
| Decide by a commit-message prefix | Depends on a human declaration that can be misapplied, and cannot cover the direction of "under-declared" |

## 4. Consequences

**Positive**

- A documentation batch's verification cost matches its risk, so the gates are not bypassed for being too heavy.
- The check scripts stay mandatory, so artifact and reference drift still surfaces.

**Negative**

- "Documentation only" must be judged accurately. A wrong call (treating a generated-artifact change as documentation) skips the build, a real risk; hence §6.1 lists the boundary cases explicitly.
- The documentation checks become the only line of defence; a missing check item in those scripts lets things through. That is why this batch adds `tests/check_docs.py`.

## 5. Review triggers

- A case appears that was judged documentation only but actually changed behaviour.
- The documentation checks twice fail to catch a real documentation inconsistency.
- Build times fall to negligible, at which point running everything uniformly becomes affordable.

## 6. Basis

- `docs/testing.md` §1.1 change levels and verification matrix; `docs/process/ai-workflow.md` §2 (the exception at the head of the mandatory test flow); §6.5 definition of done, item 2.
- Commit `8a0c09d` (rule: documentation-only changes skip the rebuild and ctest).
