---
title: Onboarding Index
doc_id: ONBOARDING-INDEX
version: 0.8
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
source_of_truth: false
---

# Onboarding Index

> **Readers**: internal developers joining Tatum for the first time, test engineers, architects/reviewers, documentation/release staff, and external partner developers holding written authorization. **Goal**: decide first whether you are allowed to work and what to read, then walk the environment → workflow → codebase map → 30-day tutorial order through one verifiable loop.

## 0. Read the License Before the Commands

Tatum is **proprietary software**, not an open-source project. The root [`LICENSE`](../../LICENSE) is the only authorization basis:

- By default only **reading** and **one backup copy** are allowed; no right to use, copy, modify, distribute, sublicense or build for production is granted.
- An external developer who wants to clone, build, run, or submit code or documentation must first obtain **written authorization** from Hexminds Corporation; the repository currently has no public CLA, DCO, issue template or PR process.
- Every contribution is handled under `LICENSE` §3; do not submit code, documentation, corpora or binaries you have no right to license.

> Without authorization: you may read this index and the reading paths of `environment`–`codebase-tour`, but do not build, do not copy code into other projects, and do not open a PR. Once authorized, start executing from `environment.md`.

## 1. Five Minutes: What Tatum Is

Tatum is an x86 assembly toolchain implemented in C11: **four standalone tools** — `tatum` (macro preprocessing, assembly, object-file generation and disassembly, with three front ends `preproc`/`lang`/`asm`), `tatum-dbg` (interactive assembly), `tatum-link` (linker) and `tatum-ar` (archive writer) — each depends only on the C runtime, introduces no third-party runtime, and produces identical bytes from the same sources on Windows, Linux and macOS.

Read three places first, do not expand:

1. the capability table in [`README.md`](../../README.md): product boundary and known limitations.
2. [`charter.md`](../charter.md) §1–§3: what it does, what it does not do, non-goals.
3. [`glossary.md`](../glossary.md): the only source of terminology; look up unfamiliar words here first, do not invent synonyms.

The design stance is **clear syntax, explainable behaviour, easy to extend**; it does not chase compatibility with existing assembler syntax, but offers a `--syntax nasm` dialect judged by byte-for-byte differential testing.

## 2. Choose Your Route

Read [`roles.md`](../roles.md) first to confirm your responsibilities and decision rights, then follow a route.

| Route | What you mainly do | Required reading order | First verifiable action |
| --- | --- | --- | --- |
| Developer `D` | Implement, fix defects, add tests | this page → `environment` → `codebase-tour` → `workflow` → `testing` | Complete a Debug build and the full CTest, then do one L0 |
| Tester `T` | Cases, differential runs, regression, reports | this page → `environment` → `testing` → `workflow` → `codebase-tour` | Run CTest in both configurations, add one negative assertion |
| Architecture/review `ARCH`/`REV` | Design, ADR, review | this page → `codebase-tour` → `workflow` → `charter` → `high-level-design` → `adr/` | Review one ADR, write the impact surface and the veto items |
| Docs/release `DOC`/`REL` | Documentation, versioning, release | this page → `environment` → `workflow` → `operations` → `index` | Run one documentation-gate round, fix one index gap |
| External contributor `CONTRIB` | Contribute within written authorization | this page → "External contributions" in `workflow` → `environment` | Confirm authorization and scope first, then work by task card |

## 3. The Four Main Documents

| Document | What question it answers | When to read it |
| --- | --- | --- |
| [`environment.md`](./environment.md) | What do I install, how do I build, how do I run the first program, what if it fails | Day one |
| [`workflow.md`](./workflow.md) | How many change levels exist, how to write a task card, which test to write first, how to commit/review | Before the first change |
| [`codebase-tour.md`](./codebase-tour.md) | Where the code is, how the pipeline runs, which module a change belongs in | The first time you read code |
| [`tutorial-30-days.md`](./tutorial-30-days.md) | What to do each of the 30 days, what to deliver, how to accept it | When you want a systematic pass |

## 4. Where We Are Now

| To find out | Read |
| --- | --- |
| Current phase, recent completions, next steps, key numbers | [`../development-status.md`](../development-status.md) |
| Phases, task groups, batches and scope boundaries | [`../plan/roadmap.md`](../plan/roadmap.md) |
| What actually happened last round and what deviated | the newest file in `.ai/sessions/` |
| Why it is designed this way | [`../adr/README.md`](../adr/README.md) and the matching ADR |
| Test strategy and verification matrix | [`../testing.md`](../testing.md) §1.1 |
| Build, release, environment pitfalls | [`../operations.md`](../operations.md) |

**Do not** read `../../tracking/development-log.md`, `test-cases.md`, `tests/test-cases.cmake` or any generated artifact end to end; locate with `grep` and read by line.

## 5. Shortest Loop (about 60 minutes)

With authorization in place and the environment installed, run the following once, in order; every step has an expected result:

```sh
git clone https://github.com/hexminds/tatum.git
cd tatum
git config core.hooksPath .githooks
python tools/build.py
ctest --test-dir build/debug --output-on-failure
python tests/check_docs.py
python tests/gen_test_docs.py --check
python tests/doc_version.py --check
```

Expected: the build exits 0; CTest is all green (cases needing NASM/iced-x86 report SKIP 77); all three documentation gates print OK. If any step fails, read the troubleshooting table in `environment.md` §7 first; do not skip past it.

## 6. How Work Flows (remember four things)

1. **Classify first**: L0 documentation/test additions, L1 internal implementation or pure data rows, L2 language-visible behaviour / public contract / generated-artifact contract, L3 red lines and architectural invariants; when unsure, take the higher level.
2. **Yellow zone and above needs a card first**: without a task card with `status: Confirmed`, do not write implementation code.
3. **For a correctness change, write the failing test first**; pure documentation is verified by the documentation gates.
4. **Finishing is not just saying so**: tick the DoD, bump controlled documents, update `development-status.md`, append to `../../tracking/development-log.md`, write the handoff record.

Detailed steps and examples are in [`workflow.md`](./workflow.md).

## 7. Who to Ask

| Question | Where to go |
| --- | --- |
| I do not know my responsibilities or decision rights | [`../roles.md`](../roles.md) |
| I do not recognise a term | [`../glossary.md`](../glossary.md) |
| I am unsure of the change level or whether an ADR is needed | [`../process/change-control.md`](../process/change-control.md) §1 |
| I do not know how to open a card or what to put in it | [`../process/task-card.md`](../process/task-card.md) |
| I do not know which verification to run | [`../testing.md`](../testing.md) §1.1 |
| Build/test failure | [`environment.md`](./environment.md) §7, [`../operations.md`](../operations.md) §3 |
| Two documents conflict | `AGENTS.md` §10: stop, record, name both sources, wait for a decision |
| External contribution/licensing | [`../../CONTRIBUTING.md`](../../CONTRIBUTING.md), [`../../LICENSE`](../../LICENSE) |

## 8. Signs You Are Onboarded

- [ ] You can complete Debug and Release builds on your own machine;
- [ ] You can run the full CTest and explain what SKIP 77 means;
- [ ] You can complete an L0 documentation fix unaided (version bump plus three gates);
- [ ] You can explain the difference between L0–L3 and pick the right level for your change;
- [ ] You can draw the main pipeline `source → preprocess → lex → parse → execute/assemble → object file`;
- [ ] You can open an L1 task card unaided and close it against the verification matrix;
- [ ] An external contributor can state the license boundary and the scope they are authorized for.

Next: walk the 30 days in [`tutorial-30-days.md`](./tutorial-30-days.md), or go straight to the L0 exercise in [`workflow.md`](./workflow.md) §4.
