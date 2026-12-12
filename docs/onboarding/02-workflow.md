---
title: Collaboration Workflow and External Contributions
doc_id: ONBOARDING-WORKFLOW
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# Collaboration Workflow and External Contributions

> This page gives newcomers one executable main line. The authority for change levels, task cards, DoR/DoD, TDD and commits lives in `docs/process/*` and `AGENTS.md`; where they conflict, those win. External developers should read the license boundary in §9 first, then decide whether they may run the commands here.

## 1. Choose a Role First

| Role | You own | You do not own |
| --- | --- | --- |
| `OWNER` | Scope, L3 approval, releases, external authorization | Day-to-day implementation detail |
| `A` (AI Agent) | Read, change, verify, report within the authorized scope | Accepting L3 on its own, committing/pushing on its own |
| `ARCH` | Architectural invariants, cross-module design, ADR review | Accepting L3 alone |
| `D` | Implementation, defect fixes, tests, documentation sync | Going outside the task-card whitelist |
| `T` | Cases, differential runs, regression, test reports | Changing product behaviour to make a test pass |
| `REV`/`SEC` | Code/document review, security boundary | Making scope decisions on behalf of `OWNER` |
| `DOC` | Documentation framework, terminology, versions, indexes | Changing anything other than a generated artifact's source |
| `REL` | Build, release, rollback, deployment | Pushing/releasing without authorization |

Full responsibilities and decision rights are in [`../roles.md`](../roles.md).

## 2. One Main Line

```text
read status → restate the goal → classify L0–L3 → L2/L3 need an ADR first → write the design
→ open a task card → implement once Confirmed (failing test first) → verify against the matrix
→ sync documentation → hand off → commit (once authorized)
```

Stop conditions at each step:

- The goal cannot say "after the change, which output of which command differs": stop, confirm with `OWNER`.
- The level is unclear: treat it as one level higher.
- No `Confirmed` card (yellow zone and above): stop, do not write implementation code.
- Two documents conflict: stop and record per `AGENTS.md` §10; do not harmonise them yourself.

## 3. Change Levels: Decide by Example

| Level | Typical change | Example | What it needs |
| --- | --- | --- | --- |
| L0 | Documentation wording, comments, formatting, added tests | Fix a typo in `glossary.md`; add an assertion that does not change behaviour | Task card optional; version bump + documentation gates |
| L1 | Internal implementation detail, pure data rows, local refactors that keep the contract | Add a verified data row to `tools/insns.dat`; move a tool script into a subdirectory | Task card; no ADR |
| L2 | Language-visible behaviour, public API/CLI, diagnostic text, generated-artifact contract, verification matrix | Rename an option in `tatum --help`; change a diagnostic's text; change a generated artifact's format | **Accepted ADR + Confirmed card** |
| L3 | `AGENTS.md` red lines, architectural invariants, project positioning/non-goals, the documentation framework itself | Change the "does not produce an executable" non-goal; change the document-numbering rule | **ADR + explicit `OWNER` approval** |

When unclear, take the higher level. The full trigger list is [`../process/change-control.md`](../process/change-control.md) §1.

### 3.1 L0 Example: Fix One Terminology Typo

```sh
# 1. Locate
rg -n "instruction form|variant" docs/glossary.md

# 2. Change one place, no opportunistic refactoring
#    edit docs/glossary.md

# 3. Any body change requires a version bump
python tests/doc_version.py --bump docs/glossary.md

# 4. Run the gates
python tests/check_docs.py
python tests/gen_test_docs.py --check
python tests/doc_version.py --check

# 5. Review the diff yourself; do not commit unless you are authorized to
git diff -- docs/glossary.md
```

Expected: all three gates OK; the diff contains only the target paragraph and the `version` line.

### 3.2 L1 Example: Add One Instruction Data Row

Read [`../guide-add-instruction.md`](../guide-add-instruction.md) first and confirm the encoding source (SDM section or NASM/iced-x86 cross-check), the `isa` gating and the Golden expectation, then open the card. Typical commands:

```sh
# 1. Change the data source, not the generated output
#    tools/insns.dat

# 2. Regenerate
python tools/gen_insn_tables.py

# 3. Check the generated output matches the data source
python tests/check_insn_tables.py

# 4. Run the differential checks and the related Golden tests
ctest --test-dir build -C Debug -R "nasm_diff|iced_check|golden" --output-on-failure

# 5. Sync the documentation/case index
python tests/gen_test_docs.py --check
```

When it fails, first decide whether the data row, the generator or a stale differential tag is wrong; do not hand-edit `src/lang_insn_tables.h` or leave a known difference in an `EXPECT` tag.

### 3.3 L2 Example: Change a User-Visible Diagnostic

The order cannot be reversed:

1. Write the ADR (`docs/adr/NNNN-*.md`) covering the current state, options, trade-offs, impact surface, migration and verification; start at `Proposed` and move to `Accepted` only after `OWNER` approval.
2. Open the task card with a whitelist naming only the files to change.
3. Write the failing test first (Golden or assertion) and confirm the failure comes from "old text", not from the environment.
4. Change the implementation and the documentation, regenerate the Golden/diagnostic tables, and run the full Debug/Release CTest.
5. Sync the affected documents: `docs/diagnostics.md`, `guide-*`, `operations.md` and so on.

Changing diagnostic text without an ADR is a level violation.

## 4. Task Cards: The Authorization Boundary

A change in the yellow zone or above requires a `.ai/task-cards/TC-<three digits>-<slug>.md` with `status: Confirmed`. Minimal example:

```markdown
---
card_id: TC-181
title: Fix a terminology typo in glossary
level: L0
status: Confirmed
owner: funnyddq
created: 2026-11-30
related_adr: []
related_task: []
related_inv: [INV-01]
---

# TC-181 Fix a terminology typo in glossary

## Goal
Change "variant" to "instruction form" in `glossary.md` §2; semantics unchanged.

## Basis
- User instruction (date)
- `AGENTS.md` §7 terminology red line

## Change level and rationale
L0: wording only; no behaviour, contract or generated output changes.

## Design
1. Change point and file: one phrase in `docs/glossary.md`.
2. Approach: use the name already in the glossary; add no new term.
3. Compatibility: no API/CLI/generated-artifact impact.
4. Rejected option: add a synonym entry (it would create a second name).
5. Verification: `check_docs.py`, `doc_version.py --check`.

## Files allowed to change (whitelist)
- `docs/glossary.md`

## Test plan
Documentation only; regress with the three documentation gates.

## Acceptance
- [ ] wording matches the glossary
- [ ] `check_docs.py` OK
- [ ] `doc_version.py --check` OK
```

Templates and field explanations are in [`../process/task-card.md`](../process/task-card.md).

## 5. DoR: Six Questions Before Starting

| # | Condition | Self-check question |
| --- | --- | --- |
| 1 | The goal is decidable | After the change, which output of which command differs? |
| 2 | The scope is bounded | What are we **not** doing this time? |
| 3 | The basis is traceable | Which specification section / ADR / code path? |
| 4 | Verification is decided | Which CTest case, check script or external tool? |
| 5 | The authorization level is decided | L0/L1/L2/L3? Where is the L2/L3 ADR/approval? |
| 6 | Context is loaded | Have you read the required documents and the latest handoff? |

If any of the six is unmet, fill it in or ask; do not guess. See [`../process/definition-of-ready.md`](../process/definition-of-ready.md).

## 6. TDD: Red → Green → Refactor

Any change touching correctness (encoder, lexer, parser, executor, data rows) must first show an **expected failure**:

```sh
# 1. Red: add or modify the case, expecting the new behaviour
ctest --test-dir build -C Debug -R <new case name> --output-on-failure

# Expected: the failure states "actual old behaviour vs expected new behaviour",
# not a missing file, absent NASM, wrong path or other environment failure.

# 2. Green: change the implementation, only inside the task-card whitelist
ctest --test-dir build -C Debug -R <new case name> --output-on-failure

# 3. Regression: related modules, then the full suite
ctest --test-dir build -C Debug --output-on-failure
```

If the red phase fails for an environment reason (missing tool, path, permission), fix the environment first; an environment failure is not a red phase. Exemptions and judgement are in [`../process/tdd-policy.md`](../process/tdd-policy.md).

## 7. Verification Matrix: What to Run for What

| Change type | Required verification beyond the build |
| --- | --- |
| Documentation/comments only | The relevant documentation gates; do not rerun the build or CTest |
| Instruction data rows/encoding tables | Regenerate + `check_insn_tables.py` + `nasm_diff`/`iced_check` + full Debug/Release CTest |
| Encoder/lexer/parser/executor | Failing test + module tests + full Debug/Release CTest |
| Configuration keys/defaults/merge logic | `--show-config` Golden + precedence tests + documentation sync |
| Lexer DFA/corpus/generators | `check_lexer_dfa.py` + C/JS diff + `--dump-tokens` Golden |
| Adding/modifying a CTest | `tests/test-cases.cmake` + regenerate `docs/test-cases.md` + `--check` |
| CLI options/diagnostics/exit codes | Success/failure-path Golden + stdout/stderr/rc contract + documentation sync |

The authoritative table is [`../testing.md`](../testing.md) §1.1.

## 8. Closing Out, Committing, Reviewing

### 8.1 Close-out checklist

- [ ] `git diff` contains only files inside the task-card whitelist;
- [ ] the red→green record exists, with both the failing and the passing output;
- [ ] generated artifacts have been regenerated and pass their `--check`;
- [ ] controlled documents are bumped and `doc_version.py --check` passes;
- [ ] `development-status.md`, `development-log.md` and the handoff record are updated;
- [ ] defects are logged in `.ai/bug-log.md` (if any).

### 8.2 Commit format

```text
<type>(<scope>): <anchor> <description>
```

Examples:

```text
fix(lang-asm): TC-181 fix immediate encoding for mov
docs(onboarding): TC-180 add onboarding manual and the 30-day tutorial
```

After a blank line, the body uses bullets for: what changed, the verification result, how it was checked. `type` is one of `feat`/`fix`/`perf`/`refactor`/`test`/`docs`/`build`/`ci`/`chore`; the anchor (TC/ADR) is mandatory.

### 8.3 Branches and pushing

- Internally we work on `master` by default, one commit per batch, keeping batches linear.
- Open a branch only for a comparison experiment (`exp/<topic>-<variant>`) and delete it after merging back.
- **Commit/push authorization comes only from an explicit request in that turn or an approved plan**; without it, do not commit or push. `master` is never `push --force`d.
- The pre-commit hook runs the documentation gates and the format check on staged C/H files; on failure fix the content, never `--no-verify`.

See [`../process/branching-strategy.md`](../process/branching-strategy.md).

### 8.4 What review looks at

1. Whether the goal matches the task card, and whether anything outside the whitelist changed;
2. Whether the failing test really went red first, and whether the criterion is behaviour rather than environment;
3. Whether generated artifacts come only from their sources and whether `--check` passes;
4. Whether documentation, Golden files, diagnostics and the CLI contract are in sync;
5. Whether NASM behaviour was mistaken for the design standard, or a criterion was loosened.

## 9. External Contributions: License First, Then Process

Tatum is **proprietary software**; the root [`LICENSE`](../../LICENSE) is the only authorization basis:

1. **Read-only by default**: without written authorization you may only read and back up; you may not clone and build for production, copy code into other projects, distribute or sublicense.
2. **Contribution terms**: `LICENSE` §3 states that contributions submitted unsolicited are handled under those terms and grant the copyright holder the right to use, modify, distribute and sublicense them; but there is **no public CLA/DCO/issue template/PR process**.
3. **Make contact first**: an external developer who wants to submit code or documentation should obtain written authorization through the contact route published by Hexminds Corporation, agreeing the scope, branch, review and attribution; do not push to `master` directly.
4. **Do not submit what you cannot license**: third-party code, corpora, binaries, generated artifacts, customer data, keys and personal information never belong in a PR or issue.
5. **Security issues**: do not publicly disclose an unfixed vulnerability; contact the copyright holder privately first.

The shortest path once authorized:

```text
read CONTRIBUTING.md → confirm the authorized scope → open a card via the L0/L1 process in 02
→ implement on the agreed branch → run the verification matrix → submit to the agreed reviewer
```

Without authorization the legitimate path is: read the documentation, ask questions within the authorized scope, report documentation typos (without attaching code). "GitHub lets me fork" does not mean the license permits contributing.

## 10. Minimum Information in a Defect Report

```text
version / commit:
platform: Windows 11 / Ubuntu 24.04 / macOS ...
command:
input (minimal .asm):
expected:
actual:
exit code / stdout / stderr:
reliably reproducible:
```

Do not just write "the assembler errors out"; without a minimal input and an expected output the maintainers cannot tell a defect from a usage problem or an environment problem.

## 11. Completion Criteria for This Page

- [ ] You can explain L0–L3 in your own words and give one example of each;
- [ ] You can write a task card with all five elements;
- [ ] You can explain the difference between a red-phase failure and an environment failure;
- [ ] You can pick the commands your change needs from the verification matrix;
- [ ] You can state the internal commit authorization and the external license boundary.

Next: [`03-codebase-tour.md`](./03-codebase-tour.md).
