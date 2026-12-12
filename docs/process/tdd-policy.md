---
title: TDD Policy
doc_id: PROC-TDD
version: 1.0
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# TDD Policy

> This file describes the **concrete form** of test-first work here. The authoritative rules are
> [`AGENTS.md`](../../AGENTS.md) §2.2 and [`../testing.md`](../testing.md) §1.1; this file adds "what a
> red phase looks like in this project", and §8 is the full treatment of failures.

## 1. Why a Separate Document

The textbook red-green-refactor cycle assumes the thing under test is a function you can call at will.
Most of Tatum's work is a **data-driven encoding table**: the behavior to test is decided jointly by the
rows in `tools/insns.dat`, the gating in `tools/cpus.dat`, and the encoder's match order. Applying the
textbook form directly yields a fake red phase such as "write an empty test that is bound to pass".

## 2. Scope

| Change type | TDD requirement | Notes |
| --- | --- | --- |
| Encoder / lexer / parser / executor | **Mandatory** | A failing test must exist first, and the failure must be "not implemented / implemented wrong", not "test written wrong" |
| Instruction data rows | **Mandatory**, red phase via Golden | Add the Golden expectation first (sourced from NASM or iced-x86); the assembler's output disagreeing with it is the red state |
| Form model / data structures | **Mandatory** | Write the case that expresses the new requirement first (e.g. the xmm-destination form of a half-width conversion) and confirm the current model cannot pass |
| Generators (`tools/gen_*.py`) | Use `--check` instead of a red phase | The artifact diff is the evidence; when changing generation logic, run `--check` first to confirm the current output matches |
| Check scripts (`tests/check_*.py`) | **Mandatory**, and self-tested | A new rule must be provably able to fail by injecting an error, see §4 |
| Documentation only | Not applicable | Just run the documentation gates per [`../testing.md`](../testing.md) §1.1 |

## 3. Three Requirements of the Red Phase

1. **Name the failing case.** The report must state the case name (e.g. `unit_lang_asm/vex_vl_gating`)
   and the assertion difference; never just "the test failed".
2. **The failure must be attributable.** If it is red because the test itself is wrong (copied expected
   value, missing registration), that is process noise: fix it and then enter the green phase; never
   count noise as progress.
3. **Do not add skipped cases.** Writing `SKIP` first and filling in the feature later means there was no
   red phase.

## 4. Check Scripts Must Be Tested Too

`tests/check_*.py` are gates, and a broken gate is more dangerous than no gate — it creates the illusion
of "already verified". Therefore:

- `check_docs.py` has `--selftest`: it builds a minimal repository in a temporary directory and injects
  each class of error (missing `doc_id`, `adr_id` not matching the filename, broken link, ADR number gap,
  reference to an undefined ID) to confirm each is detected.
- Adding a gate rule requires adding a self-test case at the same time, otherwise the rule is not
  effectively live.
- A failing self-test means the gate is broken: log it as a defect in [`.ai/bug-log.md`](../../.ai/bug-log.md);
  defects in external tools such as NASM go to [`external-tools/nasm-bugs.md`](../external-tools/nasm-bugs.md).

## 5. Green Phase and Refactoring

- The green phase makes the **minimal change that passes the failing case** and does not refactor
  unrelated code along the way ([`AGENTS.md`](../../AGENTS.md) §8: no changes unrelated to the task).
- During refactoring, Golden files and cases **must not change**. A changed Golden means changed
  behavior, which is not refactoring, and [`change-control.md`](change-control.md) decides whether an ADR
  is needed.
- Run the relevant tests after each step; only run the full Debug/Release ctest once everything is done.

## 6. Legitimate Sources of Expected Values

From most to least trustworthy:

1. Encoding tables in the Intel SDM (derived by hand, with the table number and page cited in a comment).
2. Measured output from NASM and iced-x86 (when the two disagree, follow the SDM and record the
   difference).
3. Already-committed Golden files (valid only for **unchanged** behavior).
4. The implementation's own output — **never usable as an expected value**
   ([`../testing.md`](../testing.md) §7).

The tools and versions used for external cross-checks must be recorded in the test comments or
[`development-log.md`](../development-log.md); otherwise nobody can tell six months later whether the
Golden still holds.

## 7. Common Deviations

| Deviation | Consequence | Handling |
| --- | --- | --- |
| Implementation first, tests after | Tests degrade from a "specification" to a "snapshot of the status quo": they catch regressions but not mistakes | Add a reference case derived from the SDM/NASM |
| Golden generated from this implementation | Same as above, and harder to notice | Switch to an external source; if impossible, register it as a known risk |
| Loosening an assertion after a failure | Hides a real defect | Forbidden (§8); fix the implementation or write an ADR |
| Adding a case without registering it | `gen_test_docs.py --check` turns red | Update `tests/test-cases.cmake` and regenerate [`docs/test-cases.md`](../test-cases.md) |

## 8. Failure Handling (Red Line)

When a test fails ([`AGENTS.md`](../../AGENTS.md) §8 forbids hiding failures):

1. Do not ignore the failure.
2. Do not delete cases to dodge the problem.
3. Do not change expected values to make tests green.
4. Analyze the cause; if this change caused it, fix it and rerun.
5. If it is unrelated to this change, still record it and explain.
6. If it cannot run for environmental reasons, report that explicitly; never claim it was verified.

**Do not mark a change complete before the relevant tests pass.**

## 9. Coverage Dimensions

When behavior is added or changed, each of the following dimensions needs at least one case:

| Dimension | Specific requirement |
| --- | --- |
| Normal path | Valid input yields the expected output (bytes, diagnostics, exit code) |
| Error path | Invalid input is rejected with the right message and position |
| Boundaries | Both ends of the value range, `disp8` ±127/N boundaries, empty input, over-long input |
| Interaction | Combinations such as decorator × width × prefix; nesting of macros and conditionals |
| Regression | Existing behavior unchanged (covered by existing cases, which must not be loosened because of a new change) |

Assembler-specific dimensions ([`../testing.md`](../testing.md) §7): token recognition, parsing,
expression evaluation, symbol definition and reference, macro expansion, instruction encoding, output
format, error positions.
