---
title: Reuse the final relaxation round as the first pass
adr_id: ADR-0036
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0036 Reuse the final relaxation round as the first pass

- **Status**: Accepted (the user picked "merge the relaxation round with the first pass" on 2026-11-19)
- **Date**: 2026-11-19
- **Scope**: `relax_step` and `lang_asm_assemble` in `src/lang_asm.c`; new [`design-assembler-passes.md`](../design-assembler-passes.md)

## 1. Background and problem

The current flow is "relaxation round × N + first pass + second pass", and every round is a full pass 1: rebuild the symbol table, re-parse every operand, re-accumulate section sizes. The relaxation round's exit condition is `changed == false` — that is, **this round's layout is exactly what the next round would compute**. So at exit, the `Asm` in hand already holds the symbol table, `sec.size`, and `branch_near` that the first pass would compute — and we dispose it and recompute everything from scratch.

Measured (Release, 200,000 lines):

| Corpus | Default | `--branch-relax none` | Delta |
| --- | --- | --- | --- |
| No branches (`mov rax, rbx` × 200,000) | 0.475s | 0.374s | **21%** |
| With branches (`int` skeleton) | 0.585s | — | ≈ 0.13s of it |

That 21% on branch-free files is **pure wasted work**: the relaxation round changes nothing, yet it still runs a full pass.

## 2. Decision

**Keep the final round's `Asm` and use it as the first pass**, instead of running a separate one. The relaxation loop changes from "build every round, destroy every round" to "build every round; destroy and rebuild when `changed` is true, keep when it is false":

```
for (;;) {
    build Asm (want_list/list are ready before entering the round)
    pass 1
    assign_file_off
    judge branch displacement → changed?
    on failure: destroy + return failure
    if changed: destroy, next round
    else: keep, break out
}
```

### 2.1 Preconditions for reuse

Reuse is not "one function call saved"; it has six hard preconditions (each written up in `design-assembler-passes.md` §3):

1. `want_list` and `list` are already ready **inside the relaxation round** (listing statement addresses are produced only by the first pass). The approach is to set `want_list` before entering the round and allocate `list` per round.
2. Clear `has_cur_override`/`cur_override` after the judgement loop — otherwise pass 2's `$` would be pinned to the last branch's position.
3. Reset `cur`, `last_label`, `cpu_restricted`/`cpu_feat`/`cpu_name` before pass 2 (`cpu`/`bits` take effect in statement order, so pass 2 must walk from the start again).
4. `collect_branches` takes effect only when `pass == 1`, so pass 2 does not append duplicate `BranchRec` entries.
5. `global` application and declaration validation happen after reuse and before pass 2 (they only change `sym_order[].global` and report errors, not the layout).
6. `assign_file_off` is idempotent, so "fix offsets first, then validate, inside the relaxation round" is equivalent to the original order.

### 2.2 `--branch-relax none` keeps the original path

With relaxation disabled there is no round to reuse, so the first pass runs separately as before. Both paths share the second half (validate → global → fix offsets → pass 2) without duplicating code.

### 2.3 Cost of collecting the listing and xref inside the relaxation round

Each round adds one `memset(list)` and one struct assignment per statement; xref converges via `(name,line)` deduplication (ADR-0034), and one extra evaluation costs one hash lookup. Negligible relative to the whole pass.

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Skip the relaxation round only when "the input has no branches" | The predicate must scan the whole IR for branches, and must still cover the most common shape "has branches but all within rel8"; final-round reuse works for both without a new predicate |
| Turn the relaxation round into a lightweight pass that "only computes sizes, no symbol table" | Two semantics coexisting means `$`, `org`, `cpu`, `align` each written twice; one mistake is a silent wrong address |
| Let the first pass iterate to convergence directly (drop the separate relaxation round) | This is the same decision, just described from a different angle; the implementation still needs a "layout then judge" loop, so the round structure stays |
| Relaxation-round reuse + caching parsed operands (saving the duplicate parsing of both passes) | Belongs to the "token interning + arena" batch (ADR-0033 D4); the change surface spans the IR and parsing layers, a card of its own |

## 4. Consequences

- **Zero output change**: layout, bytes, symbol order, relocations, listing, and cross-references are all unchanged; not a single golden or unit-test expectation changes. This is also the batch's only acceptance hard metric.
- Time: −21% on branch-free files, −15% to −20% on typical files (saving exactly that one duplicated first pass).
- Code: `relax_step` is split into "build + run + judge", and `lang_asm_assemble` holds the final round's `Asm`; the failure path must destroy each round cleanly (both the `Asm` and `list`).
- The complexity risk is concentrated in one place: **the list of state that must be reset before pass 2**. Missing one item is not a crash but a silent wrong value (especially `has_cur_override` and `cpu_*`), so those four are written into the design doc and called out in this ADR.

## 5. Review triggers

- If a multi-round "fall back to the short form by target address" optimization is introduced (relaxation is currently monotonic, upgrade-only), the preconditions for final-round reuse must be re-argued;
- If `--list` becomes streaming (no longer rendering the whole thing at once), the timing of `list` allocation must change with it;
- If parallel assembly of multiple sections is ever supported, the exclusive-ownership assumptions of `assign_file_off` and the global `Asm` must be re-estimated.

## 6. References

- [`design-assembler-passes.md`](../design-assembler-passes.md) §2–§4.
- Measurement and verification: the TC-037 entry in `docs/development-log.md`.
- Analysis: `comparison/nasm-gap-analysis-2026-11.md` §3.2.
