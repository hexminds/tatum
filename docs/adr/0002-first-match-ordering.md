---
title: Instruction matching uses first-match, with data row order expressing precedence
adr_id: ADR-0002
version: 0.7
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0002 Instruction matching uses first-match, with data row order expressing precedence

- **Status**: Accepted
- **Date**: 2026-11-15 (recorded retrospectively)
- **Scope**: `src/lang_asm.c` matching logic, `tools/insns.dat` row order
- **Related**: `docs/design-insn-tables.md` §3, `docs/plan/risks.md`

## 1. Background and problem

One mnemonic often has several overlapping forms (`83 /N ib` and `81 /N iz`, rel8 and rel32, VEX and EVEX with the same signature). Something deterministic has to decide "which row is used".

NASM scores every template (`MOK_GOOD` / `MOK_FUZZYn`) and picks with flags such as `OPT`, `SM`, `ND` and `SDWORD`. That requires a scoring system and flag semantics.

The question was whether this project should adopt scored matching.

## 2. Decision

Use **first-match**: try rows in `insns.dat` order and let the first form that matches win. Precedence is expressed entirely by data row order — narrower, more specific forms come first, broader forms later.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Port NASM's scored matching | Requires score constants, flag semantics and conflict-resolution rules, making behaviour hard for users to predict; this project's form set is far smaller than NASM's, so the gain does not pay for it |
| Add an explicit `priority` field to the data structure | Row order already expresses precedence; a second field would create two sources of truth, and when order and field disagree nobody can say which is right |
| Sort automatically by how "specific" a form is | Specificity is hard to define (immediate width, prefixes and modifiers interleave), and automatic ordering hides the uncertainty inside the generator |

## 4. Consequences

**Positive**

- The rule is simple and predictable: read `insns.dat` row order and you know which row wins.
- Neither the generator nor the encoder needs a score table, so implementation and debugging are cheap.

**Negative**

- **Row-order sensitive**: inserting a row in the wrong place silently produces a wrong encoding, which tests covering only positive cases will not reveal. This is one of the most frequent sources of error in this project.
- Every batch of new forms needs its insertion point confirmed by hand, and review must cover both the decorated and undecorated paths (the row-order risk in `docs/plan/risks.md`).
- When VEX and EVEX share a signature, the kind exception (A2) has to be recorded separately.

## 5. Review triggers

- An overlapping form appears that row order cannot express (the same order needs different precedence for different operand combinations).
- Silent mis-encodings caused by row order recur in review (≥2 times).
- The number of forms grows past reliable manual checking of row order (for example more than 30 forms for a single mnemonic).

> **Addendum (2026-11-20, ADR-0054 Proposed)**: the first trigger above has in fact fired twice — TC-018 (`8C` omitting `66` under `bits 64`, a silent bad encoding) and TC-067 (the store width of `mov
> [rax], es` can only be determined from row order and comments). ADR-0054 **does not overturn this ADR's
> conclusion** (row order remains the only truth, a `priority` field is still refused); it only adds two things: it writes the
> match / select / encode responsibility boundary as an explicit criterion, and it builds a witness suite for
> **width-free operand shapes** (bare memory, immediates) asserting the actual bytes — so a row-order change that moves
> these defaults goes red. It tried and rejected heavier options (a pairwise combinability table: measured 632 → 379 pairs,
> mostly false positives; run-time size intersection: the data lacks a "which sizes this form allows" column). If the witness
> suite still misses a real regression, the scoring option in §3 of this ADR is to be re-evaluated.

## 6. Basis

- `docs/design-insn-tables.md` §3 point 4 (comparison with NASM's scored matching), line 97 (Tatum expresses precedence through data ordering).
- The row-order risk entry in `docs/plan/risks.md`.
