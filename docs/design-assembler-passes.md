---
title: Assembler Pass Structure and Relaxation Reuse
doc_id: DESIGN-ASM-PASSES
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
category: design
source_of_truth: true
---

# Assembler Pass Structure and Relaxation Reuse

> This file is the **pass-structure contract** for `lang_asm`: which passes exist, what each does, what must be reset between passes, and to what extent the final relaxation round's result can be reused. Language-visible behavior is governed by [`syntax-v0.1.md`](./syntax-v0.1.md) §9, and the object-file format by [`design-object-files.md`](./design-object-files.md); this file only covers "how the passes are ordered and how state is carried between them."

## 1. Phase order

```
                 ┌─ relaxation rounds × N (N ≥ 0) ──────────────┐
IR ──▶ relax ────┤  each round = one full first pass + branch check │──▶ final-round layout
                 └──────────────────────────────────────────────┘              │
                                                                                ▼
                                    pass one (only when relaxation is off) → declaration check
                                                                                ▼
                                                   apply global → set file_off
                                                                                ▼
                                                                 pass two (emit bytes)
                                                                                ▼
                                                   listing render → object-file finalization
```

- When relaxation is enabled (`--branch-relax auto`, the default) and at least one round has run, **the final round's layout is used directly as the first pass's result**; no separate first pass runs (ADR-0036).
- When relaxation is disabled (`--branch-relax none`) there are no relaxation rounds, and the first pass runs separately as before.
- Convergence cap: 1000 rounds; exceeding it reports `branch relaxation did not converge`.

## 2. What each pass does

### 2.1 First pass (including relaxation rounds)

Consumes the IR in statement order:

- Creates sections, records attributes, accumulates `Section.size` (no bytes written);
- Defines labels, maintains the symbol table and symbol appearance order `sym_order`;
- Handles `org` / `global` / `extern` / `cpu` / `bits` and other pseudo-ops;
- Picks the form for direct branches based on the **current** `branch_near[]` layout (`rel8` / `rel16` / `rel32`, or "short jump + `jmp rel16`" expansion when 386 is unavailable) and accumulates size;
- Records statement addresses for the listing (when `want_list` is true, fills in all of a `LstRec`'s `sec/off/size/base` at once);
- Records cross-references (when `want_list` is true, deduplicated by `(name,line)`, ADR-0028/0034).

A relaxation round additionally does two things: it enables `collect_branches` (collecting `BranchRec`), and **at the end of the pass** checks one by one whether each short branch's displacement falls within `rel8` (the decision loop of `relax_step`). The check uses `cur_override` to pin `$` to the branch's own position.

### 2.2 Declaration validation (`global` / `extern`)

After the first pass and before globals are applied: a `global` and an `extern` with the same name is an error, `global` must have a definition in this file, and `extern` must not be defined in this file. **Only the symbol table is consulted, not `file_off`**, so doing this before `file_off` is assigned does not affect the result.

### 2.3 Assigning `file_off`

Concatenates the sections into the output in section order: `bin` accumulates offsets section by section, `elf64` uses 0 throughout (each section has its own offset). This function is **idempotent** (recomputed from 0 every time), so repeated calls do not accumulate.

### 2.4 Second pass (emitting bytes)

Re-evaluates operands in statement order, encodes and writes into `Section.bytes`; relocations, RIP-relative displacement back-patching and the listing's byte columns (`b_off`/`b_len`) are all produced in this pass.

## 3. Final-round reuse invariant (ADR-0036)

For the `Asm` produced by the final relaxation round to be usable directly as the first-pass result, all of the following must hold:

| Precondition | Why | Consequence if unmet |
| --- | --- | --- |
| `want_list` and `list` are ready **within the relaxation rounds** | Listing statement addresses are produced only in the first pass | All listing lines have empty/garbled addresses |
| `branch_near[]` already holds final values within the relaxation round | The second pass chooses branch forms from it | Byte length inconsistent with the first-pass layout |
| `has_cur_override` / `cur_override` cleared after the decision loop | Otherwise the second pass's `$` stays pinned to the last branch's position | Every `$` expression takes a wrong value |
| `cur`, `last_label`, `cpu_restricted`/`cpu_feat`/`cpu_name` reset before the second pass | `cpu`/`bits` take effect **in statement order**, so the second pass must walk through from the beginning again | The latter half of the second pass keeps the last `cpu` setting |
| `collect_branches` no longer affects the second pass | The collection condition includes `pass == 1`, so the second pass does not append `BranchRec` again | Branch records double (leak + wrong decisions) |
| `global` applied after reuse, before the second pass | It only changes `sym_order[].global`, not layout | Exported symbols lost |

Failure path: if any round's `asm_pass` or decision fails → dispose that round's `Asm` and `list`, return an overall failure, and do not proceed to later stages.

## 4. Relationship with the listing / cross-references

- The relaxation round **writes `LstRec` and xrefs once per round**; only the final round's copy is kept (earlier ones are freed together with their `Asm`). The extra cost is one `memset` per round plus one struct assignment per statement, negligible relative to a full pass.
- Branch target expressions are already evaluated once inside `asm_pass` (to compute displacement) and evaluated again in the decision loop — both call `asm_note_ref`, and deduplication by `(name,line)` collapses them to one entry, **with order still determined by the first evaluation (statement order)**, so the listing artifact is byte-for-byte identical to "running the first pass separately".

## 5. Idempotence and ordering constraints

- `assign_file_off` is idempotent; `asm_validate_decls` and global application do not change layout; therefore "set file_off first, then validate, then apply globals" is equivalent to the original "validate, then apply, then set file_off".
- `sec.size` is accumulated only in the first pass; the second pass writes `bytes`; any change that "accumulates size again in the second pass" would make the two passes inconsistent.
- Relaxation may only **upgrade monotonically** (`0 → 1/2`, never downgrade) — this guarantees convergence; introducing a multi-round optimization that "falls back to a short form based on the target address" breaks that guarantee and requires a separate ADR.

## 6. Basis and related documents

- ADR-0036 (final-round reuse), ADR-0028 (listing and cross-references), ADR-0023 (branch forms and `0x67`), ADR-0009 (far pointers and `org`).
- Measurement and verification records are in the TC-037 entry of [`../tracking/development-log.md`](../tracking/development-log.md); the analysis basis is [`comparison/nasm-gap-analysis-2026-11.md`](./comparison/nasm-gap-analysis-2026-11.md) §3.2.
