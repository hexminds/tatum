---
title: Onboarding Guide
doc_id: GUIDE-ONBOARDING
version: 0.11
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
category: guide
source_of_truth: false
---

# Onboarding Guide

> This is the entry page for onboarding material; detailed content is collected under [`onboarding/`](./onboarding/README.md). This page only answers "what to read first and how to proceed"; it does not duplicate the environment setup, workflow, or day-by-day plan.

## 1. Five minutes: what Tatum is

Tatum is an x86 assembly toolchain implemented in C11: **four standalone tools** — `tatum` (macro preprocessing, assembly, object-file generation and disassembly, with three front ends `preproc`/`lang`/`asm`), `tatum-dbg` (interactive assembly), `tatum-link` (linker) and `tatum-ar` (archive writer) — with no third-party runtime dependencies. Windows, Linux and macOS build the same bytes from the same source.

Read these three places first, without expanding further:

1. The "Capabilities" and "Known limitations" sections of [`../README.md`](../README.md).
2. [`charter.md`](./charter.md) §1–§3: scope, principles and non-goals.
3. [`glossary.md`](./glossary.md): the single source for terminology.

Tatum is **proprietary software**; external contributors should first read [`../CONTRIBUTING.md`](../CONTRIBUTING.md) and §0 of [`onboarding/README.md`](./onboarding/README.md) for the licensing boundary.

## 2. Onboarding material

| Document | Question it answers | When to read |
| --- | --- | --- |
| [`onboarding/README.md`](./onboarding/README.md) | Whether I may contribute and which route to take | Day one |
| [`onboarding/environment.md`](./onboarding/environment.md) | What to install, how to build, how to run the first program and handle errors | Day one |
| [`onboarding/workflow.md`](./onboarding/workflow.md) | Change levels, task cards, TDD, verification, commit/review and external contribution | Before the first change |
| [`onboarding/codebase-tour.md`](./onboarding/codebase-tour.md) | Where the code lives, how the pipeline flows and which module takes a change | First code read |
| [`onboarding/tutorial-30-days.md`](./onboarding/tutorial-30-days.md) | What to do and deliver each day for 30 days | For a systematic walkthrough |

## 3. Shortest closed loop (about 60 minutes)

Once authorization is granted and the environment is installed:

```sh
git config core.hooksPath .githooks
python tools/build.py
ctest --test-dir build/debug --output-on-failure
python tests/check_docs.py
python tests/gen_test_docs.py --check
python tests/doc_version.py --check
```

If any step fails, consult §7 of
[`onboarding/environment.md`](./onboarding/environment.md) first. Do not
skip steps or hide the problem by changing compiler options.

## 4. Choose a route

| Route | Reading order | First exercise |
| --- | --- | --- |
| Developer `D` | This page → `onboarding/environment` → `codebase-tour` → `workflow` → `testing` | Make an L0 documentation fix, then pick up an L1 card |
| Test `T` | This page → `onboarding/environment` → `testing` → `workflow` → `codebase-tour` | Run CTest in both configurations and add a negative-case assertion |
| Architecture/review `ARCH`/`REV` | This page → `onboarding/codebase-tour` → `workflow` → `charter` → `high-level-design` → `adr/` | Review an ADR and write its impact and rejection points |
| Docs/release `DOC`/`REL` | This page → `onboarding/environment` → `workflow` → `operations` → `index` | Run the document gates and fix an index gap |
| External collaborator `CONTRIB` | This page → `CONTRIBUTING` → `onboarding/workflow` §9 → `environment` | Confirm authorization first, then execute the card |

Responsibilities and decision rights are in [`roles.md`](./roles.md).

## 5. Four things to remember

1. **Classify first**: L0 documentation/additional tests, L1 internal
   implementation or pure data rows, L2 language-visible behavior/public
   contracts/generated-artifact contracts, L3 red lines and architecture
   invariants. If unsure, choose the higher level.
2. **A card is required at yellow level and above**: do not write implementation
   code without a task card in `status: Confirmed`.
3. **Write the failing test first for correctness changes**; pure documentation
   is verified by the document gates.
4. **Finishing is not just saying it is done**: check the DoD, bump the version,
   update status/log, and write a handoff record.

Detailed steps and examples are in
[`onboarding/workflow.md`](./onboarding/workflow.md).

## 6. Ten forbidden actions

1. Do not assert that a feature exists or is complete without reading the
   code/documents.
2. Do not claim completion without building and testing; do not fabricate test
   records.
3. Do not modify goldens, relax criteria, delete cases or skip tests to pass.
4. Do not hand-edit generated artifacts; change the source, regenerate, and run
   the corresponding `--check`.
5. Do not treat NASM behavior as the design standard; adjudicate differences by
   SDM/iced-x86 first.
6. Do not write implementation code without a task card (yellow level and
   above) or without a design proposal.
7. Do not overwrite uncommitted user changes or do unrelated refactoring.
8. Do not "tidily unify" conflicting documents on your own; stop and record it
   per `AGENTS.md` §10.
9. Do not leave open issues in the conversation; write them into
   `development-status.md`, `../tracking/development-log.md` or `tracking/bug-log.md`.
10. Do not commit, push or perform destructive Git operations without
    authorization.

## 7. Signs that onboarding is complete

- [ ] Can complete Debug/Release builds and the full CTest suite.
- [ ] Can complete an L0 independently (bump the version plus three document
      gates).
- [ ] Can explain L0–L3 and classify their own change.
- [ ] Can draw the main pipeline and explain where an instruction's bytes come
      from.
- [ ] Can open an L1 card independently and finish it against the verification
      matrix.
- [ ] External collaborators can state the licensing boundary and authorized
      scope.

After choosing a route, go directly to
[`onboarding/environment.md`](./onboarding/environment.md); for a
systematic study, follow
[`onboarding/tutorial-30-days.md`](./onboarding/tutorial-30-days.md).
