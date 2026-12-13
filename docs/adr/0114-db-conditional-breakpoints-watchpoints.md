---
title: tatum-dbg conditional breakpoints and memory watchpoints
adr_id: ADR-0114
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0114 tatum-dbg conditional breakpoints and memory watchpoints

- **Status**: Accepted (2026-11-29T21:57:31+08:00; the user chose "approve the full plan" on the option card, i.e. approved `C` single-comparison conditional breakpoints, `M` write-only watchpoints, zero changes to `exec.{h,c}`, and diagnostic reuse of `DB004`)
- **Date**: 2026-11-29
- **Impact scope**: `src/dbg.c` (the only file changed), `tests/unit_tests_dbg.py`, `docs/reference/tatum-dbg.md`, `docs/design-execution-engine.md`
- **Related**: ADR-0113 §5 (conditional breakpoints/watchpoints require a new ADR), ADR-0112 (execution-engine authorisation and zero-side-effect discipline), TC-161 (persistent breakpoints `P`), ADR-0052 D6 (pipeline output comparable line by line)

## 1. Background and problem

After the three P18 batches, `tatum-dbg` breakpoints have only one semantic: address hit. `P <addr>` sets one and `G` stops each time the IP reaches it. There is no way to express "stop only when ZF=1", so in a loop that repeatedly passes the same address but fails only in a particular state, the user can only inspect manually with `F`/`R` after each breakpoint.

Memory state is likewise only passively viewable: `D` dumps execution memory but cannot express "stop when 0x1234 is overwritten". ADR-0113 §5 explicitly lists conditional breakpoints and watchpoints as review triggers and requires a new ADR; this ADR responds to that trigger.

The minimal boundary this batch holds to: **do not modify the execution engine**. The existing thin accessors in `src/exec.{h,c}` (`exec_reg_get`/`exec_reg_index`/`exec_flag_get`/`exec_mem_get`) suffice to implement condition evaluation and write watchpoints, and the engine's zero-side-effect discipline and whitelist stay unchanged.

## 2. Decisions (to be confirmed)

- **D1 Conditional breakpoints use a new command `C <addr> <expr>`**, not an extension of `P`'s syntax.
  - `P` remains pure address breakpoints, and `C` is a separate table of "address + condition"; both participate in every `G`, with hit output `breakpoint at XXXX` and `breakpoint at XXXX (<expr as written>)` respectively.
  - `<expr>` is a **single comparison** `lhs op rhs`:
    - `lhs`/`rhs` ∈ { register names (the same name table `R` accepts), the 9 flag names, `byte[<hex addr>]`, `<hex immediate>` };
    - `op` ∈ { `=`, `!=`, `<`, `>`, `<=`, `>=` };
    - numbers compare as unsigned 64-bit; flags compare as 0/1.
  - No expression parser library; parsing and evaluation stay in this file, and unknown symbols report `DB004`.
- **D2 The first version of watchpoints detects writes only**, with the command `M [addr | -addr | *]` (list / add / remove / clear), a cap of 8, independent of `P`/`C`.
  - Each step of `G` snapshots the watch addresses byte-wise before and after `exec_step()`; a value change stops it, printing `watchpoint at XXXX` and a register summary, after which `G` returns.
  - **Inherent limitation of per-instruction-boundary snapshots**: multiple writes to the same address within one instruction report only the net change; writing back the original value (write A, then write A back) is not detected. This limitation goes into the manual and is not considered a bug.
- **D3 Read watchpoints are not in this batch**. Precisely detecting memory "reads" requires the engine to expose access records or callback hooks, crossing the engine-authorisation boundary of ADR-0112; a separate ADR will evaluate it.
- **D4 All diagnostics reuse `DB004`** (invalid argument, unknown symbol, over the cap, removing an unset entry); no new diagnostic codes; `gen_diag_codes.py` only updates the call-site count.
- **D5 Session properties and reassembly**: `C`/`M` entries, like `P`, survive reassembly with `A`/`B`/`O`; `G`'s explicit-bp merge logic is unchanged, and `C`/`M` participate in every run automatically.
- **D6 The help table** gains `C` and `M` rows, so `?` output changes (manual sync required).

## 3. Impact and consequences

- **Zero changes to `src/exec.{h,c}`**: ADR-0112's "zero side effects on failure" and whitelist discipline are kept as-is; condition evaluation happens when a breakpoint address is hit but before that instruction executes, so it reads CPU state after the previous instruction, consistent with common debuggers.
- Watchpoint snapshots compare at most 8 bytes per step, and the `DBG_MAX_GO_STEPS` (1,000,000) cap is unchanged; in pipeline mode all new output is deterministic line-oriented text that can be compared.
- Conditional expressions support a single comparison only; compound booleans (&&/||), hit counts within a loop (ignore count) and multi-byte watchpoints are not in this batch, see §4.
- New black-box cases cover both "keep running when the condition is false" and "stop only when the condition is true", avoiding a path that only tests hits and would let a wrong evaluator pass.

## 4. Review triggers

- When read watchpoints, compound condition expressions, multi-byte/range watchpoints or symbolic conditions are needed, open a new ADR (read watchpoints especially need a re-assessment of whether to extend the engine interface).
- Advanced breakpoint semantics such as "stop on the Nth hit" or "run a command automatically on hit" are a separate case.
- If the net-change limitation of write-only watchpoints proves unacceptable in real use, reopen an ADR to evaluate the engine access-record approach, rather than quietly changing `exec_step()` in this batch.

## 5. Basis

- ADR-0113 §5: conditional breakpoints, watchpoints and saving execution-memory snapshots all require a new ADR.
- ADR-0112 §2: the authorised scope of offline execution and the zero-side-effect-on-failure discipline.
- ADR-0052 D6: the interactive front end's pipeline output must be comparable line by line.
- AGENTS.md §3 INV-01: spec, implementation and tests describe the same behaviour.
