---
title: Change Control
doc_id: PROCESS-CHANGE-CONTROL
version: 0.8
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
source_of_truth: true
---

# Change Control

## 1. Change Levels

| Level | Triggers | ADR | Confirmation |
| --- | --- | --- | --- |
| **L0** | Fixing a bug that matches an existing definition, comments, formatting, adding tests, documentation wording | No | None needed |
| **L1** | Internal implementation details, first-layer pure data rows in `insns.dat`, local refactoring that does not change a contract, reordering planned tasks | No (task card is enough) | Task card |
| **L2** | Language-visible behavior, public API/CLI contracts, new encoding kinds, generated-artifact contracts, new runtime dependencies, verification-matrix changes | **Required** | Task card + ADR |
| **L3** | Red lines in [`AGENTS.md`](../../AGENTS.md), architecture invariants, project positioning and non-goals, the documentation framework itself | **Required** | ADR + explicit approval from funnyddq |

When in doubt, treat it as one level higher. The concrete L2 trigger list is in [`../adr/README.md`](../adr/README.md) §1.

## 2. Levels versus the Verification Matrix

The change level decides "whether an ADR and a task card are needed"; [`../testing.md`](../testing.md) §1.1 decides "which verifications to run". They are independent; do not conflate them:

| Change content | Level | Required verification (row in [`../testing.md`](../testing.md) §1.1) |
| --- | --- | --- |
| Documentation wording, new sections (not touching generated artifacts) | L0/L1 | Documentation-only row: `check_docs.py` + the relevant document checks |
| First-layer instruction data rows | L1 | Instruction data row: regenerate + `check_insn_tables.py` + NASM/iced cross-check + full ctest |
| Lexer DFA / corpora / generators | L2 | Lexer DFA row: `check_lexer_dfa.py` + C/JS differential + Golden |
| Core code of encoder / lexer / parser / executor | L2 | Core-code row: failing test first + module tests + full ctest |
| CLI options / diagnostics / exit codes | L2 | CLI row: success and failure path Golden + contract tests + document sync |
| Adding or modifying CTest cases | L1 | Test-registration row: update `tests/test-cases.cmake` + regenerate [`docs/test-cases.md`](../test-cases.md) |
| Configuration options / defaults | L2 | Configuration row: `--show-config` Golden + precedence tests + document sync |

## 3. Document Sync Order

When a change touches several documents, update them in this order so intermediate states are not mistaken for conclusions:

1. **Code / data** → 2. **Tests** → 3. **Generated artifacts** (regenerate) → 4. **Design documents** (`design-*`, [`high-level-design.md`](../high-level-design.md)) → 5. **Specifications** ([`syntax-v0.1.md`](../syntax-v0.1.md), [`macro-system.md`](../macro-system.md), [`keywords.md`](../keywords.md)) → 6. **[`development-status.md`](../development-status.md)** (snapshot) → 7. **[`../../tracking/development-log.md`](../../tracking/development-log.md)** (chronicle) → 8. **`.ai/sessions/`** (handoff) → 9. **ADR index** (when an ADR is added)

Reason: specifications and designs describe "what it should be" while status/log describe "what it is"; updating the former before the latter keeps a process state from being written down as a conclusion.

## 4. When Inconsistencies Appear

1. Stop implementing.
2. Record the deviation under "temporary decisions and deviations" in the current handoff record.
3. State the two conflicting sources, which one takes precedence, and the recommended action (add an ADR / fix the document / revert the code).
4. Wait for a decision. **Do not pick one side and change it so things "look consistent".**

## 5. When an ADR Is Needed but There Is No Time to Write It

Write an ADR skeleton with `status: Proposed` first (background + the decision in one sentence) and note "ADR not finalized" in the handoff record. **Never skip the record on the grounds of "filling it in later"** — a decision without a record is not a decision.

## 6. Rollback

- Roll back code with revert, not `reset --hard`.
- A document whose version was already bumped is not downgraded when code is rolled back; instead, add a "rolled back" note under the same ADR.
- Rolling back a generated artifact requires regenerating it; never restore it by hand.
