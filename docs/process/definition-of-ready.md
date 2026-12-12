---
title: Definition of Ready (DoR)
doc_id: PROC-DOR
version: 0.7
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# Definition of Ready (DoR)

> This file answers one question: **when may a task start changing code.** It pairs with
> [`definition-of-done.md`](definition-of-done.md) (definition of done): DoR prevents starting with
> insufficient information, DoD prevents closing with insufficient verification.

## 1. Why DoR Is Needed

Most of Tatum's rework comes not from writing wrong code but from **having no shared picture of "what
done looks like" when work starts**. A typical example: "support AVX-512" can mean adding data rows,
adding `avx512vl` gating, or updating the coverage table in [`syntax-v0.1.md`](../syntax-v0.1.md) §9 —
three readings whose effort and verification differ by an order of magnitude. Aligning after the code
is written means the cost is already paid.

P8's B2.5 and B3 are exactly this class: both were stuck on "the form model cannot express the same
mnemonic selecting xmm/ymm width by L", which is a model gap that should have been identified before
starting and that adding data rows cannot fix.

## 2. Six Ready Conditions

Start only when all are satisfied; if any is not, close the gap or explain it to the user first.

| # | Condition | How to judge | When unmet |
| --- | --- | --- | --- |
| 1 | Goal is decidable | Can state in one sentence which command's which output changes once done | Ask the user; do not guess |
| 2 | Scope has boundaries | Can list what this task will **not** do | Narrow the scope or split the card |
| 3 | Basis is traceable | Can point at a specification section, an ADR number, or an existing implementation file path | Read first, then ask; do not rely on impressions |
| 4 | Verification method is fixed | Can name the CTest case, the check script, or the external cross-check tool (NASM / iced-x86) | Design the test approach before starting |
| 5 | Authorization level is fixed | Classified L0–L3 per [`change-control.md`](change-control.md) §1 | Obtain authorization first for L2/L3 |
| 6 | Context is loaded | The required items were read per the matrix in [`ai-workflow.md`](ai-workflow.md) §3 | Keep reading; do not infer |

Condition 1 is the one most often skipped and the most expensive. "Make `vcvttpd2udq` assemble" is
decidable; "improve AVX-512 support" is not.

## 3. Additional Criteria by Task Type

| Task type | Also required beyond the six |
| --- | --- |
| Instruction data rows | Encoding source (SDM section or a matching entry in an existing implementation), the gating `isa` key, and the Golden expectation (byte-for-byte output from NASM or iced-x86) |
| Encoder / parser / lexer / executor changes | A test case that **currently fails** (actual vs expected output); otherwise there is no TDD red phase |
| Form model / data structure changes | A before/after expressiveness comparison and a list of affected existing data rows (a changed model can silently invalidate old rows) |
| Generators / check scripts | The current diff of the target file (should be non-empty, otherwise there is no proof the change took effect) and the check script's exit-code contract |
| Documentation only | Which gate decides it (`check_docs.py` / `gen_test_docs.py --check` / `check_doc_cpu_names.py`) |

## 4. Four Things That Look Ready but Are Not

1. **A mnemonic without forms.** You know `vcvtqq2ps` should be supported but have not listed its
   operand-form combinations — so you cannot write data rows or judge whether it is "fully supported".
2. **Forms without gating.** The encoding is implemented but no `isa` key is attached, so
   `vaddps xmm1, xmm2, xmm3` is also accepted under `cpu avx512f` (see the B3 gap in
   [`syntax-v0.1.md`](../syntax-v0.1.md) §9.7). This kind of "fake coverage" is harder to find in
   production than a missing implementation.
3. **An implementation without a Golden.** Using the implementation under test as its own expected value
   is no verification at all (explicitly forbidden by [`../testing.md`](../testing.md) §7).
4. **A scope that says "while we're at it".** Phrasing like "while we're here, unify the tuple words"
   makes the scope undecidable; split it out or write it into Non-goals before starting.

## 5. Relation to the Task Card

The six conditions are exactly what the "Basis" and "Verification" fields of the
[`task-card.md`](task-card.md) template require: if you cannot fill those two fields, DoR has not
passed. Task cards are created under `.ai/task-cards/`, written before implementation, archived when
complete, and never deleted.

## 6. Exceptions

Exploratory changes where the user explicitly asks to "try it and see" may skip conditions 2 and 4, but
the handoff record must state "exploratory, no verification", and the work **must not** be committed
directly to `master` (use an `exp/` branch per [`branching-strategy.md`](branching-strategy.md) §3).
