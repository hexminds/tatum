---
title: tatum-dbg debug command-set expansion (memory, breakpoints, flags)
adr_id: ADR-0113
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0113 tatum-dbg debug command-set expansion (memory, breakpoints, flags)

- **Status**: Accepted (2026-11-29T21:09:59+08:00; the user chose "approve the full plan" on the option card, i.e. approved the `D` data-source unification, the new `E`/`P`/`F`, and folding `G` into persistent breakpoints)
- **Date**: 2026-11-29
- **Impact scope**: `src/dbg.c`, `src/exec.h`/`src/exec.c` (new public accessors only), `tests/unit_tests_dbg.py`, `docs/reference/tatum-dbg.md`, `docs/design-execution-engine.md`
- **Related**: ADR-0112 (execution-engine authorisation), TC-159/TC-160 (R/T/G and the executor), ADR-0052 (interactive front end), AGENTS.md §4/§5 (L2 needs an Accepted ADR)

## 1. Background and problem

After P18 landed, `tatum-dbg` has `R`/`T`/`G`, but "common debugging features" still leave three real gaps:

1. **Memory state is invisible and unmodifiable**. The execution engine reads and writes `Dbg.mem` (the 64 KiB offline image), while `D` dumps `Dbg.image.data` (the bytes produced by assembling the source). After `T`/`G` runs `push`/`pop`/`mov [addr]`, memory has changed but `D` still shows the old assembly-time bytes — they are not the same data. The user reads "dump" in the manual but cannot see the effect of execution, an INV-01 (spec, implementation and tests describe the same behaviour) inconsistency.
2. **Breakpoints are passed only once, as `G` arguments**. `G [addr [bp ...]]` requires retyping breakpoint addresses every run; there are no persistent breakpoints set once and hit across runs.
3. **FLAGS can only be read and written as a whole**. `R FLAGS=xxxx` writes the whole flag register, but cannot set or clear a single flag such as `CF`/`ZF`, and has no symbolic display.

None of these changes the instruction whitelist or introduces new execution semantics; they fill in the command layer of the debug front end.

## 2. Decisions

Add three commands to `tatum-dbg` and let `D` and the execution engine see the same memory:

| Command | Semantics |
| --- | --- |
| `D [addr [len]]` | Now dumps **execution memory** `d->mem` (no longer the assembly image); before any execution the two sources are byte-identical, so existing Goldens are unchanged. The default range is still `org..org+image.len`; an explicit `addr` may fall anywhere in the 64 KiB image |
| `E addr byte [byte ...]` | Writes hex bytes into `d->mem`; an invalid address or byte reports `DB004`, an address beyond 64 KiB reports `DB005` |
| `P [addr \| -addr \| *]` | Persistent breakpoint management: no argument lists, `addr` adds, `-addr` removes, `*` clears; the cap remains `DBG_MAX_BREAKPOINTS` (8) |
| `F [flag[=0\|1]]` | With no argument, lists the 9 flags symbolically; with an argument, sets/clears a single flag, value limited to 0/1 |

Supporting decisions:

1. **`G` with no breakpoint argument**: when `G` is given no explicit `bp`, it automatically uses the persistent breakpoints managed by `P`; explicit `bp` still applies only to that run and is not written to the persistent table.
2. **Diagnostic-code reuse**: invalid arguments use `DB004`, out-of-range addresses use `DB005`; no new diagnostic codes, and the diagnostic format and exit-code contract are unchanged.
3. **The execution engine's public interface gains only thin accessors**: `exec_mem_get/exec_mem_set`, `exec_flag_get/exec_flag_set`, reading and writing directly on `ExecCpu`, with no new module-level global state, preserving the reentrancy constraint of ADR-0112.
4. **`W` still writes the assembly image to disk**, not execution memory — saving to disk means "save the assembly result of the source", not "save the memory snapshot after running".
5. **No expansion of the instruction whitelist, no symbolic source-level debugging, no conditional breakpoints/watchpoints**; these need new execution semantics or a new ADR.

## 3. Alternatives and why they were rejected

| Option | Reason for rejection |
| --- | --- |
| Add an `M` command for execution memory and keep `D` on the assembly image | Two "dump" commands would confuse which data is real memory, contradicting DEBUG's `D` semantics; and `D` would still show fake data after execution, leaving the INV-01 problem unsolved |
| Have `E` write both `d->image.data` and `d->mem` | `d->image` is the input to the next assembly; writing it would make "reassemble" swallow memory patches; execution state and source state should be separate |
| Extend `G`'s arguments into persistent breakpoints (`G -p addr`) | `G` already takes three positional arguments; stuffing management semantics in would fork the syntax; a separate `P` is easier to test |
| Add dedicated diagnostic codes such as `DB014` | The existing `DB004` (bad argument) / `DB005` (out of range) already cover it; new codes only add code-table and gate burden with no actionable information gain |
| Reuse the register path for flags via `R CF=1` | `exec_reg_index` does not recognise names like `CF`, and mixing them into the GPR name table blurs the concept of "register"; a separate `F` is clearer |
| Conditional breakpoints, memory watchpoints | Need new execution semantics (expression evaluation, write triggers), beyond the integer-whitelist authorisation of ADR-0112 |

## 4. Consequences

**Positive**

- `D` and `T`/`G` see the same memory, and execution results become observable for the first time.
- Breakpoints are reusable, no longer retyped for every `G`.
- All three new commands are in the `dbg.c` command layer; the `tatum` batch path and output bytes are unchanged.

**Negative**

- The change in `D` semantics makes "use `D` after execution" differ from older versions; this is an **intentional correction** that must be marked clearly in the manual, while ensuring output before execution is byte-identical (existing Goldens guard this).
- Whether `P`'s persistent breakpoints survive reassembly with `A`/`B`/`O` needs defining: this batch **keeps** them (breakpoints are a property of the debug session, not of the image).
- `tatum-dbg`'s public help table gains three lines and `?` output changes (Golden sync required).

## 5. Review triggers

- When conditional breakpoints, watchpoints or symbolic source-level debugging are needed, open a new ADR (this one does not expand).
- When an execution-memory snapshot must be saved to disk, open a new ADR (`W` is unchanged in this batch).
- If the `D` semantics change breaks an existing Golden and "before/after execution" cannot be distinguished, re-evaluate falling back to a separate new command.

## 6. Basis

- ADR-0112 §2: the execution engine's authorised scope and zero-side-effect discipline.
- ADR-0052 §4 D1/D6: `tatum-dbg` as a separate binary, with pipeline output comparable line by line.
- AGENTS.md §3 INV-01: spec, implementation and tests describe the same behaviour.
- AGENTS.md §7: terminology red lines ("breakpoint" is not "CPU check").
