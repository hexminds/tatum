---
title: 30 Days from Onboarding to Independent Contribution
doc_id: ONBOARDING-30D
version: 0.7
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
source_of_truth: false
---

# 30 Days from Onboarding to Independent Contribution

> **Prerequisites**: 2–3 hours a day; you hold written authorization allowing you to clone/build/run; without authorization take only the reading days and do not build or commit. After 30 days the goal is **to complete L0/L1 unaided, take part in L2 reviews, and understand the main pipeline**, not "master every module". Real mastery comes from the tasks that follow.
>
> Keep your learning log in `temp/onboarding-journal.md` (`temp/` is not tracked); write three lines a day: what you did, what result you saw, what is still unclear.

## 0. The 30-Day Roadmap

| Week | Theme | End-of-week acceptance |
| --- | --- | --- |
| Week 1 | Orientation, environment, build, tests, L0 | Run the build + full CTest + three documentation gates unaided; complete one L0 |
| Week 2 | Pipeline, lexer, parser, instruction tables, encoding, objects | Explain where the bytes of `mov eax, 60` come from; locate a Golden case |
| Week 3 | Macros, execution engine, disassembler, diagnostics, CLI, quality | Pick the right tests for a change from the verification matrix; read a `tatum-dbg` session |
| Week 4 | Levels, task cards, TDD, review, capstone | Complete one L1 card unaided and close it out; review someone else's diff |

The daily structure is fixed: **read (30–50 min) → do (60–90 min) → record (10 min)**. If you cannot finish the reading, read only the headings and conclusions rather than stalling; if you cannot finish the doing, write down the commands and errors and continue the next day.

## Week 1: Get It Running

### Day 1 Project Positioning and License

- **Read**: the "capabilities", "known limitations" and "license" sections of [`README.md`](README.md); [`docs/charter.md`](../charter.md) §1–§3; `LICENSE` §1–§3.
- **Do**: write, in 10 lines, what Tatum does, what it does not do, what its input and output are, why it is proprietary software, and what external contribution requires.
- **Deliver**: the "Day 1" section of `temp/onboarding-journal.md`.
- **Check**: you can state the two non-goals "does not produce an executable" and "does not provide a linker".

### Day 2 Environment Check

- **Read**: [`docs/onboarding/environment.md`](environment.md) §1–§3.
- **Do**:

  ```sh
  git --version
  cmake --version
  python --version
  cc --version        # cl on Windows
  ```

  If CMake is missing, use `vswhere` per §2 to find the version bundled with Visual Studio.
- **Deliver**: paste each command's version into the journal; note which optional tools are missing.
- **Check**: `git config core.hooksPath .githooks` has been run.

### Day 3 First Debug Build

- **Read**: [`environment.md`](environment.md) §4; [`docs/operations.md`](../operations.md) §2.
- **Do**:

  ```sh
  python tools/build.py
  ```

  The entry point is cross-platform; the manual CMake preset equivalent is in §4.2.
- **Deliver**: the build exit code, the artifact paths, the elapsed time; if it fails, paste the first 20 lines.
- **Check**: `build/debug/bin/tatum --help` prints options.

### Day 4 First Run

- **Read**: the "first program" and "produce a 64-bit ELF object" sections of [`README.md`](README.md).
- **Do**: create `hi.asm` per [`environment.md`](environment.md) §5, run it and verify `48 69`; then run `-E` and `-f elf64 -l` once each.
- **Deliver**: the hex dump of `hi.bin`, and the `mov`/`ret` lines of `hello.lst`.
- **Check**: you can explain which part of `B8 3C 00 00 00` is the opcode and which is the immediate.

### Day 5 First Test Run

- **Read**: [`docs/testing.md`](../testing.md) §1.1; the directory map in [`tests/AGENTS.md`](../../tests/AGENTS.md).
- **Do**:

  ```sh
  ctest --test-dir build/debug --output-on-failure
  python tests/check_docs.py
  python tests/gen_test_docs.py --check
  python tests/doc_version.py --check
  ```

- **Deliver**: the CTest pass/fail/SKIP counts; the output of the three gates.
- **Check**: you can explain that SKIP 77 means "external tool missing", not a failure.

### Day 6 Repository Map and Current Status

- **Read**: [`docs/index.md`](../index.md) §1–§2; [`docs/roles.md`](../roles.md); the "recently completed / next steps" sections of [`docs/development-status.md`](../development-status.md); the newest file in `.ai/sessions/`.
- **Do**: draw your own directory map: what lives in `src/`, `tests/`, `tools/`, `docs/`, `website/`, `.ai/`.
- **Deliver**: the map plus the role you choose (D/T/ARCH/DOC/REL).
- **Check**: within 30 seconds you can say "where to look first for a documentation change, and where for a data row".

### Day 7 First L0: Fix a Real Small Problem

- **Read**: [`workflow.md`](workflow.md) §3.1, §8.
- **Do**: find a typo or a dead link and change one controlled document:

  ```sh
  python tests/doc_version.py --bump docs/<file>.md
  python tests/check_docs.py
  python tests/gen_test_docs.py --check
  python tests/doc_version.py --check
  git diff -- docs/<file>.md
  ```

- **Deliver**: the diff plus the three gate outputs; do not commit on your own, wait for authorization.
- **Week acceptance**: the build, the full CTest, the documentation gates and the L0 are all done.

## Week 2: See How an Instruction Becomes Bytes

### Day 8 The Main Pipeline

- **Read**: [`docs/high-level-design.md`](../high-level-design.md) §1; [`codebase-tour.md`](codebase-tour.md) §2.
- **Do**: without looking at the documents, draw from memory `preproc → lang_lexer → lang_parser →
  lang_ast/IR → lang_exec or lang_asm → lang_obj`.
- **Deliver**: a photo or text version of the hand-drawn diagram.
- **Check**: you can point out that `lang_exec` and `lang_asm` are two dispatch paths.

### Day 9 Lexing

- **Read**: [`syntax-v0.1.md`](../syntax-v0.1.md) §2–§4; `high-level-design` §2; `tests/lexer_diff/README` (if present).
- **Do**: run `ctest -R lexer_dfa_diff`; use `-E` to look at a piece of text before and after macro expansion.
- **Deliver**: a piece of source text → a token list (your own, need not be exact).
- **Check**: you can explain how newline rules differ inside and outside `()`/`[]`.

### Day 10 Syntax and AST

- **Read**: [`syntax-v0.1.md`](../syntax-v0.1.md) §5–§9; the `lang_parser`/`lang_ast` section of `high-level-design`.
- **Do**: pick a normal case in `tests/golden/cases/`, read its input and expected output; run `ctest -R "<case name>"` (or `ctest -R golden`).
- **Deliver**: three sentences on that case: "input → AST/IR → output".
- **Check**: you can tell the three node kinds apart: statement, expression, operand.

### Day 11 Instruction Data Tables

- **Read**: the checklist in [`docs/guide-add-instruction.md`](../guide-add-instruction.md); [`design-insn-tables.md`](../design-insn-tables.md).
- **Do**: find an instruction you know in `tools/insns.dat` and read its forms, gating and encoding fields; run:

  ```sh
  python tests/check_insn_tables.py
  ```

- **Deliver**: an explanation of that data row's fields.
- **Check**: you know the generated output is `src/lang_insn_tables.h` and must never be edited by hand.

### Day 12 The Encoder

- **Read**: the `lang_asm` section of `high-level-design`; the matching rules in [`design-insn-tables.md`](../design-insn-tables.md).
- **Do**: produce a listing with `-l` and verify `B8 3C 00 00 00` for `mov eax, 60`; run `ctest -R "nasm_diff|iced_check"`.
- **Deliver**: an account of "form matching → encoding selection → byte writing".
- **Check**: you can explain why it is not `C7 C0 3C 00 00 00`.

### Day 13 Object Files

- **Read**: [`design-object-files.md`](../design-object-files.md); the `lang_obj` section of `high-level-design`.
- **Do**: produce `bin`, `elf64` and `win64` separately and compare them with `-l`; if you have `llvm-readobj` or `objdump`, inspect the section headers and symbols.
- **Deliver**: one sentence each on how the three formats differ in file header and section table.
- **Check**: you know `-f` chooses the writer and `lang_asm` only fills in the intermediate representation.

### Day 14 Week Acceptance: Explain One Instruction

- **Do**: pick a simple instruction, explain it from source file to object bytes in 10 lines; run a full Debug CTest.
- **Deliver**: the explanation plus the test result.
- **Check**: you can describe the main chain without the documents, and you know where to look up a module you are unsure about.

## Week 3: Macros, Execution, Disassembly and Quality

### Day 15 Preprocessing and Macros

- **Read**: [`macro-system.md`](../macro-system.md); `high-level-design` §3.
- **Do**: write a small `%define` + `%rep` example, run `-E`, and compare with the expansion result.
- **Deliver**: the source file, the expansion, and the rules you observed.
- **Check**: you can explain the difference between a single-line macro and a multi-line macro.

### Day 16 Macro Boundaries and Golden

- **Read**: three macro-related cases in `tests/golden/`; the Golden rules in [`testing.md`](../testing.md).
- **Do**: run `ctest -R golden`; pick a failing or boundary case and read its expected output.
- **Deliver**: the boundary conditions that case covers.
- **Check**: you know which files a new Golden requires (cases/expected/CMake/test-cases).

### Day 17 The Execution Engine

- **Read**: [`design-execution-engine.md`](../design-execution-engine.md) §1–§8; [`reference/tatum-dbg.md`](../reference/tatum-dbg.md).
- **Do**: start `tatum-dbg` and run a short session with `R`/`T`/`G` or the documented commands; record register and memory changes.
- **Deliver**: a 10-line session transcript.
- **Check**: you know the execution engine is an offline model, not a real CPU.

### Day 18 Disassembly and the Round Trip

- **Read**: [`design-disassembler.md`](../design-disassembler.md); the `lang_disasm` section of `high-level-design`.
- **Do**: disassemble `hi.bin` with `--disasm`; reassemble the output and verify the bytes.
- **Deliver**: the round-trip command and its result.
- **Check**: you know the disassembler and the assembler share the instruction tables, and a gap cannot be fixed by changing only the disassembler.

### Day 19 Diagnostics

- **Read**: the code space and severity levels in [`diagnostics.md`](../diagnostics.md); the `diag` section of `high-level-design`.
- **Do**: deliberately write a bad input and record file/line/column/code/text; run the related Golden tests.
- **Deliver**: the full set of fields for one diagnostic.
- **Check**: you know diagnostic text is a user-visible contract and changing it usually needs L2.

### Day 20 CLI and Configuration

- **Read**: [`operations.md`](../operations.md) §4; the `cli/opts/config` part of `high-level-design` §1.
- **Do**: run `tatum --help`, `--show-config default`, `--show-config actual`; change a copy of the configuration file and observe the precedence.
- **Deliver**: the differences between the three outputs.
- **Check**: you know command line > configuration file > defaults.

### Day 21 Week Acceptance: Pick the Tests for a Change

- **Do**: suppose you are changing "one diagnostic's text"; list every command to run per [`testing.md`](../testing.md) §1.1; then suppose you are changing "one data row" and list the other set.
- **Deliver**: two verification checklists.
- **Check**: you can explain why documentation-only changes skip CTest, and why a data row needs both configurations.

## Week 4: Complete One Card Independently

### Day 22 Change Levels and DoR

- **Read**: [`change-control.md`](../process/change-control.md) §1; [`definition-of-ready.md`](../process/definition-of-ready.md) §2.
- **Do**: take five hypothetical changes (typo, data row, diagnostic text, CLI option, architectural non-goal), classify each, and note whether an ADR/approval is needed.
- **Deliver**: a five-line classification table.
- **Check**: when unsure, you know to take the higher level.

### Day 23 Write an L1 Task Card

- **Read**: [`task-card.md`](../process/task-card.md); [`workflow.md`](workflow.md) §4.
- **Do**: pick a low-risk L1 (add a verified data row, add a Golden description, change an internal path in a tool script) and write a complete card: goal, basis, level, the five design elements, whitelist, verification method.
- **Deliver**: a draft at `tracking/task-cards/TC-<three digits>-<slug>.md`; do not implement yet.
- **Check**: ask `OWNER`/your mentor to confirm `status: Confirmed` before writing code.

### Day 24 Implementation: Red → Green

- **Do**: implement per the card; make the test red first, then green:

  ```sh
  ctest --test-dir build/debug -R <case> --output-on-failure
  # see the "actual vs expected" failure
  # change the implementation (whitelist only)
  ctest --test-dir build/debug -R <case> --output-on-failure
  ```

- **Deliver**: both the red and the green output.
- **Check**: the red phase is not an environment failure; you did not edit the Golden to "go green".

### Day 25 Verification Matrix

- **Do**: run what the card says: the related CTest, full Debug, Release if needed, the generated-artifact `--check`, the documentation gates.
- **Deliver**: commands + exit codes + key output.
- **Check**: every failing item is either fixed or written into the card's "deviations", not waved away verbally.

### Day 26 Documentation and Close-out

- **Do**: bump controlled documents; update [`development-status.md`](../development-status.md), [`../../tracking/development-log.md`](../../tracking/development-log.md), `.ai/sessions/`; tick the DoD.
- **Deliver**: the documentation diff and the handoff record.
- **Check**: `git diff` contains only the whitelist; `doc_version.py --check` passes.

### Day 27 Self-Review and Commit

- **Read**: [`workflow.md`](workflow.md) §8.4; [`definition-of-done.md`](../process/definition-of-done.md) §3.
- **Do**: run through the review checklist item by item; once authorized, commit in the required format.
- **Deliver**: the commit message plus a verification summary.
- **Check**: the commit message carries the TC/ADR anchor; no `--no-verify`.

### Day 28 Capstone (pick one)

- **A (tests)**: add a Golden/assertion for an already-documented existing behaviour, including `test-cases.cmake` and `gen_test_docs.py`.
- **B (defect)**: reproduce a logged defect, add the failing test and fix it to green (needs a card).
- **C (documentation)**: execute one onboarding document step by step on your machine and correct the commands, expected output and troubleshooting items (L0).
- **D (tooling)**: add a README to a `tools/` subdirectory covering the entry point, inputs/outputs and whether it is gated (L0/L1).
- **Deliver**: a runnable change + verification record + documentation sync.
- **Check**: the change stays inside the card's whitelist; no opportunistic refactoring.

### Day 29 Capstone Verification and Retrospective

- **Do**: run the full verification matrix; write failures and corrections into the card's "deviations"; update [`development-status.md`](../development-status.md)/[`../../tracking/development-log.md`](../../tracking/development-log.md)/the handoff.
- **Deliver**: a one-page verification report.
- **Check**: anything "not run" states its reason; "should be fine" is not an answer.

### Day 30 Demo and Feedback

- **Do**: spend 15 minutes explaining what you changed, why that way, how you verified it, and what is left; raise the places where the onboarding documents misled you as an issue or a documentation fix.
- **Deliver**: the demo outline plus 3 onboarding improvement suggestions.
- **Check**: you can complete L0/L1 unaided and take part in L2 review; modules you cannot explain go on the next learning list.

## Fixed Weekly Gates

```sh
# Code related (as needed)
python tools/build.py -c both --test

# Documentation related (at least once a week)
python tests/check_docs.py
python tests/gen_test_docs.py --check
python tests/doc_version.py --check

# Site (when docs/ or website/ changed)
cd website
npm ci
npm run docs:build
```

## The 1-Hour-a-Day Alternative

If you only have an hour a day, stretch the 30 days into 6 weeks: week 1 covers Day 1–5 only, week 2 covers Day 6–10, and so on; the end-of-week acceptance cannot be skipped. Do not skip Day 7 (L0) or Day 24 (red→green); those two are the smallest loop for everything that follows.

## The Next Stage After Finishing

- Take a real task card from [`plan/roadmap.md`](../plan/roadmap.md);
- Pick one module and read it three ways: source + design document + tests;
- Try reviewing an ADR, writing the impact surface, the rejected options and the verification gaps;
- If you are on the architecture track, read `high-level-design` and the `design-*` documents and start maintaining your own module map.

The onboarding material itself needs maintenance too: when you find an outdated command, a dead link or inconsistent terminology, fix it through the L0 process in [`workflow.md`](./workflow.md), not just by mentioning it in chat.
