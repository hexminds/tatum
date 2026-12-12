---
title: Probe Report on 16/32/64-bit Instruction Coverage and tatum-dbg Execution Capability (2026-11-29)
doc_id: COMPARE-COVERAGE-PROBE
version: 0.7
status: Archived
owner: funnyddq
last_reviewed: 2026-12-12
source_of_truth: false
---

# Probe Report on 16/32/64-bit Instruction Coverage and `tatum-dbg` Execution Capability

> **This document is a read-only probe snapshot, not an authoritative source for behavior.** Where it conflicts with [`../charter.md`](../charter.md), [`../development-status.md`](../development-status.md) or [`../design-disassembler.md`](../design-disassembler.md), those win; regression numbers have their single source in `development-status.md`, and this document records only the results measured here.
>
> Evidence timestamp: **2026-11-29T14:54:23+08:00**. Under test: `build/bin/Debug/tatum.exe` and `build/tests/unit/Debug/test_lang_disasm.exe`. **No product code was modified**; probe scratch files were written only to the system temp directory and `temp/`.

## 0. Summary of Conclusions

| Question | Conclusion |
| --- | --- |
| Is 16/32/64-bit instruction coverage complete? | **Complete under the current three criteria.** CTest 283/283 all green (the first standalone run had an intermittent `golden_str_substr` failure; both the isolated re-run and the full re-run passed, so it is not counted as a regression); syntax matrix 117 cases (95 same / 2 registered gap / 0 diff), macro matrix 186 cases (183 same / 0 gap / 0 diff), corpus 71/71, disassembly round-trip unit test 1622 checks all passed. There is no "known unimplemented bit width or encoding family" |
| How many disassembly text boundaries remain? | **5**, all textual-expressiveness boundaries of the "a synonymous encoding was chosen instead" kind (rip-rel 4, cpu gating 1), not decoding defects; see `design-disassembler.md` §8.1 |
| Can `tatum-dbg` gain single-step/registers? | **Not under the current positioning.** Three independent boundaries: NON-GOAL (no JIT / runtime code generation), ADR-0052 D4 "execution (`G`/`T`/`R`) is likewise out: this project has no emulator and does not intend to have one", and roadmap §12 P17 "execution remains outside the project's positioning". Implementation-wise, `tatum_core` has no CPU state, no memory model and no execution engine |

> **Scope addendum (2026-12-03)**: "complete" below holds only for the **current three criteria** (full CTest, syntax matrix, macro matrix, corpus) and is **not NASM-full-mnemonic completeness**. The 599 "undetermined" rows from the 2026-11 audit are not inside the three criteria; the 2026-12 mnemonic-level census has since classified **363** of those names as assemblable by NASM but not by tatum. See [insn-coverage-census-2026-12.md](./insn-coverage-census-2026-12.md).

## 1. Measuring the Coverage Criteria (Using the Current Three)

Commands and raw output summaries:

| Criterion | Command | Result |
| --- | --- | --- |
| Full CTest | `ctest --test-dir build -C Debug` (CMake path taken from `build/CMakeCache.txt`) | 283/283 all green (confirmed by re-run) |
| Syntax matrix | `python tests/compare_nasm/nasm_syntax_matrix.py --tatum build/bin/Debug/tatum.exe` | 117 cases: nasm passes 97, byte-identical 95, mismatching EXPECT **0** |
| Macro matrix | `python tests/compare_nasm/nasm_macro_matrix.py --tatum build/bin/Debug/tatum.exe` | 186 cases: byte-identical 183, silent byte differences 0, tatum rejects 0, mismatching EXPECT **0** |
| Real corpus | `python tools/e2e/nasm_syntax_corpus.py --tatum ...` | `files=91 baseline_fail=20 eligible=71 pass=71`, known gaps 0 |
| Disassembly round-trip | `build/tests/unit/Debug/test_lang_disasm.exe` | `1622 checks passed` |

**Reading**: there are no real gaps within the current criteria. The 2 `gap` rows in the syntax matrix and the 3 `nasm_err` rows in the macro matrix are all **registered deliberate deviations**, itemized in [`nasm-syntax-linebreak-evidence-2026-11.md`](./nasm-syntax-linebreak-evidence-2026-11.md) §3 and ADR-0074 §4.2. Finding "new incompleteness" requires defining a new criterion first (new SDM instruction families, a larger corpus, a new cross-check script), which is new-card scope rather than filling in an existing list.

The disassembler's 5 text boundaries follow `design-disassembler.md` §8.1: the decoded text is correct, but reassembly picks another synonymous encoding; 4 of the rip-rel cases cannot be reproduced from session source because the source language has no `rip` register. These are **not fixable feature gaps**; fixing them requires changing the language's expressiveness (a new register/modifier), which is L2 and needs a new ADR.

## 2. Evidence on `tatum-dbg` Execution Boundaries

### 2.1 Three Independent Boundaries (Any One Blocks the Work)

1. **The project charter's NON-GOAL.** `charter.md` §3 item 4: "no JIT / runtime code generation. The assembler is an offline tool." Changing a Non-goal is **L3 and requires funnyddq's approval + an Accepted ADR** (AGENTS.md §4/§5).
2. **ADR-0052 D4 (Accepted).** `docs/adr/0052-interactive-assembler-frontend.md` §4 verbatim: "execution (DOS DEBUG's `G`/`T`/`R`) is likewise out: this project has no emulator and does not intend to have one." Overturning it requires a new ADR that explicitly repeals that clause; it is not enough to write "an exception this time" in a card.
3. **The roadmap §12 P17 boundary**: "execution (`G`/`T`/`R`) remains outside the project's positioning." P17 currently covers input and display only (line editing, paste, redraw, coloring).

### 2.2 Current State of the Code: No Reusable CPU State

| Fact | Evidence |
| --- | --- |
| The interactive tool has no register/memory model | `Dbg` in `src/dbg.c` holds only `SBuf body` (session source), `SBuf image` (flat binary bytes), `bits`, `org`, theme and line-editing state; across its 1015 lines there is no CPU state field |
| No execution engine | `src/lang_exec.*` executes the **meta-language** (`#macro`/`#if`/macro expansion of statement IR), not machine code; across all `src/*.h`, `rax`/`eip`/`rip` appear only in instruction tables, the decoder and lexer data, and there is no writable CPU register set |
| The disassembler only decodes, never executes | `src/lang_disasm.c` decodes to text per `insns.dat` and returns bytes plus a `known` flag; no side effects, no register access |
| The current command set has no execution semantics | `cmd_loop()` dispatches only `A/D/O/B/W/U/Q/?`; `W` is the only write-to-disk action |

### 2.3 What "Single-Step + Registers" Would Mean (Scoping)

Working back from DOS DEBUG's minimal semantics (`T` single-step, `R` view/set registers, `G` run), the required components are:

| Component | Minimal content | Current state |
| --- | --- | --- |
| CPU state | 16-bit: AX/BX/CX/DX/SI/DI/BP/SP/CS/DS/ES/SS/IP/FLAGS; 32-bit adds E*, 64-bit adds R8–R15/RIP | none |
| Memory model | flat address space mapped by `org` + stack | only the raw `image` byte buffer |
| Decode → execute | the **semantics** of each instruction (not just its text): data movement, arithmetic/logic, flags, branches, stack operations, string operations, I/O, interrupts; VEX/EVEX vector semantics on top | the disassembler yields text only; `insns.dat` has no semantics column |
| Side-effect boundary | how memory writes, port I/O and system calls (`int 21h` etc.) are isolated | undefined |
| Commands and echo | `T`/`R`/`G` syntax, register-name parsing, flag display, cursor after a single step | none |

This is not "adding a few commands" but **adding an x86 execution engine** as an independent architectural component, comparable in scope to the existing `tatum_core` (assembly + macros + disassembly + object files) or larger. Even the minimal usable subset — "integer GPRs plus common arithmetic/branches only" — requires defining an instruction whitelist and a policy for unsupported instructions (trap / treat as `db` / refuse to single-step) first, otherwise no acceptable criterion exists.

## 3. Recommended Path

1. **Instruction coverage**: the current criteria are all green, so no new work; to pursue broader SDM coverage, open a separate card first to define the criterion and corpus, rather than folding it into this one.
2. **Execution capability**: first draft an ADR that "revokes Non-goal item 4 + repeals the execution part of ADR-0052 D4" (a draft is attached separately as `ADR-0112-execution-engine-scope.md`, status Proposed), and open a task card only after funnyddq approves it as Accepted; the card must first pin down the instruction whitelist, the register model and the unsupported-instruction policy before any implementation code may be written.
3. Until the ADR is approved, `tatum-dbg` keeps `A/D/O/B/U/W/Q/?` and gains no execution commands.

## 4. Basis

- Full CTest output (measured this time, see §1)
- This run's output from `tests/compare_nasm/nasm_syntax_matrix.py` / `nasm_macro_matrix.py` / `tools/e2e/nasm_syntax_corpus.py`
- The `Dbg` structure and `cmd_loop()` dispatch in `src/dbg.c`
- `docs/adr/0052-interactive-assembler-frontend.md` §4 D4
- `docs/charter.md` §3 Non-goals
- `docs/plan/roadmap.md` §12 P17 boundary
- `docs/design-disassembler.md` §7, §8.1
