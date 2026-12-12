---
title: Instruction tables use a three-layer data-driven boundary
adr_id: ADR-0001
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0001 Instruction tables use a three-layer data-driven boundary

- **Status**: Accepted
- **Date**: 2026-11-15 (recorded retrospectively; the decision took effect in the instruction-table rework batch)
- **Scope**: `tools/insns.dat`, `tools/gen_insn_tables.py`, `src/lang_asm.c`
- **Related**: `docs/design-insn-tables.md` §1–§2, `docs/guide-add-instruction.md`

## 1. Background and problem

The earliest assembly logic was baked into `src/lang_asm.c` as a family of hand-written encoder functions (about 4500+ lines before the migration). Adding an instruction family meant copy-pasting a set of encoder functions, cost grew linearly with the instruction count, and the same encoding fact was repeated in several places, so it drifted easily.

The question was: how do we make "add an instruction" avoid touching C source as far as possible, without designing a general encoder up front for needs that do not exist yet?

## 2. Decision

Instructions are described as data, converted by a generator into C tables, and matched and encoded by a pattern engine. The data flow:

```
tools/insns.dat → gen_insn_tables.py → src/lang_insn_tables.h
                → lang_asm.c pattern engine (match_insn_op → emit_*_form)
```

And "does this change C" is drawn explicitly as three layers:

| Layer | Situation | Change |
| --- | --- | --- |
| ① pure data | Expressible with existing type words and existing encoding kinds | Change `insns.dat` only, then regenerate |
| ② new type word | A new operand class is needed (such as AVX-512 `k`) | Change only the generator's `TYPE_WORDS` vocabulary |
| ③ new encoding kind | A new prefix or new ModRM semantics (such as EVEX) | Add a kind to the generator and an `emit_*_form` to `lang_asm.c` |

The register table sits outside the three layers: adding a register class changes only `tools/regs.dat` plus a regeneration.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Keep the hand-written encoder families | Cost grows linearly with the instruction count; the same encoding fact is repeated, so one change misses another site |
| Copy NASM's bytecode IR plus interpreter wholesale | Requires designing a whole instruction bytecode and writing an interpreter, far beyond current needs in size and debugging cost; this project does not aim for binary compatibility with NASM |
| Parse `insns.dat` at run time | Adds startup cost and deployment complexity; the table structure would need run-time validation, so errors surface later |

## 4. Consequences

**Positive**

- Layer-one instructions change only a data file, with zero C changes and a small regression surface.
- Encoding facts have a single source, so cross-checks (NASM + iced-x86) only need to cover data rows.

**Negative**

- "Adding an instruction does not touch C" holds only at layer one; deciding which layer applies takes judgement, and a wrong call means rework halfway.
- Generated output must be regenerated (see ADR-0003), adding a step to data changes.
- The pattern engine's generality is bounded by what the data can express; forms it cannot express still need C changes.

## 5. Review triggers

- New additions to one encoding family repeatedly land in layer three (three consecutive batches needing `lang_asm.c` changes), which means a new general mechanism is due.
- Growth in `insns.dat` rows makes the generated table too large and visibly slows compilation.
- A new need appears that neither boundary can classify (neither pure data nor a new encoding kind).

## 6. Basis

- `docs/design-insn-tables.md` §1 background, §2 three-layer boundary table.
- `index.md` §1.4 generated-artifact list (ADR-0003).
- `docs/guide-add-instruction.md` steps 0–8.
