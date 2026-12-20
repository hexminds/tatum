---
title: Pass Architecture: Two-pass Design vs. Multi-pass Convergence
doc_id: DESIGN-PASS-ARCH
version: 0.1
status: Draft
owner: funnyddq
last_reviewed: 2026-12-20
category: design
source_of_truth: false
---

# Pass Architecture: Two-pass Design vs. Multi-pass Convergence

> This file is the **pass-count rationale** for the tatum assembler: why it is designed as two passes plus monotonic branch relaxation instead of the multi-pass-to-convergence model NASM uses, what the multi-pass model actually buys, and where the two-pass design's boundary lies. The operational pass-structure contract — which passes exist, what each does, what is reset between them, and to what extent the final relaxation round is reused — is in [`design-assembler-passes.md`](./design-assembler-passes.md); this file only answers "why two passes and not N passes."

## 1. The question: two passes or many passes?

An assembler that allows forward references must decide instruction lengths before it can place labels, but some lengths depend on label values. There are two classic answers:

- **Two passes**: run once to compute sizes, once to emit — and if a length turns out to be wrong, either accept a sub-optimal encoding or restart with a fixed upgrade rule.
- **Multi-pass to convergence**: re-run sizing (and, in NASM, preprocessing) until a full pass makes no further change.

NASM chose the second, and carried it for thirty years. tatum chooses the first, made safe by construction: only **one** length-affecting quantity is ever uncertain (whether a short branch fits in `rel8`), it is resolved by **monotonic** upgrades, and every other length dimension is fixed up front. This file documents the comparison and the boundary of that choice.

## 2. NASM's multi-pass model and its cost

The full evidence is in [`comparison/nasm-architecture-analysis.md`](./comparison/nasm-architecture-analysis.md) §3.1–§3.1.2 (NASM 3.02, read-only source analysis plus measured benchmarks); this section summarizes what matters for the pass-count decision.

### 2.1 The pass loop re-reads, re-lexes, and re-expands every pass

`pp_reset()` sits **inside** the pass loop in `asm/nasm.c`, so "one more pass" means the source is re-read, re-lexed, and every macro/conditional re-expanded the same number of times. The pass count is not a property of the source size but of the pass state machine; `-Ov` prints it directly (`1+A+B`).

### 2.2 The structural floor is 4 passes (5 for `-f bin`)

The state machine (`asm/nasm.c:1817-1832`) runs `PASS_FIRST → PASS_OPT → PASS_STAB → PASS_FINAL`; `PASS_OPT` advances to `PASS_STAB` unconditionally, so it runs at least once. The floor is therefore **4 passes**, regardless of optimization level or content; `-f bin` raises it to 5 because `bin` creates section-start labels after the first pass, forcing one extra `PASS_OPT`. A two-line source (`bits 32` / `mov eax, 1`) still takes 5 passes.

### 2.3 Optimistic forward branches grow the pass count linearly

When a branch target is unknown, NASM's matcher treats it **optimistically as `rel8`** ("be optimistic in pass 1"); if it does not fit, it grows, every later label moves, and the pass must converge again. Because each pass absorbs only **one level** of shrinkage, the pass count grows linearly with the length of a forward-reference cascade: `n` groups of forward `jmp` over 130-byte padding cost `4 + n` passes. `-O0`/`-O1` disable this relaxation and stay at the floor, at the price of pessimizing every short branch.

### 2.4 Measured evidence

| Source | Passes `-O0` | Passes `-Ox` |
| --- | ---: | ---: |
| `tiny.asm` (2 bare instructions) | 5 | 5 |
| `jumps.asm` (2000 groups of forward `jmp`) | 5 | **2004** (33.38 s) |

The 2004-pass run is ~476× the `-O0` cost for the same source, and the growth is linear in the number of forward-reference levels (1/2/4/8/16/32/2000 groups → 5/6/8/12/20/36/2004 passes). The cost compounds with preprocessing: on a macro/conditional-heavy source, 63–73% of the total time is spent re-computing the same expansion once per pass.

## 3. tatum's answer: two passes plus monotonic relaxation

### 3.1 Expansion happens before assembly, exactly once

tatum splits the pipeline at the IR boundary: the compile-time executor `lang_exec` expands macros and resolves conditionals **once**, before any bytes exist, and the assembler `lang_asm` consumes the resulting IR. The preprocessor does not read assembler state (no `$` in a `%if`, no pass-number macro), so "expand once, then assemble" loses no semantics — the opposite of NASM, where the preprocessor *can* read assembly state and therefore must re-run per pass (§4).

### 3.2 A single relaxation dimension: short branch → `rel8`

The only length-affecting quantity that can be unknown during sizing is whether a `short` branch's displacement fits in `rel8`. Relaxation therefore iterates **one** dimension, and only in the upgrade direction (`short → near`, and on 386-less targets `near → short jump + jmp` expansion), which guarantees finite convergence. The operational details and the 1000-round convergence cap are in [`design-assembler-passes.md`](./design-assembler-passes.md) §1 and §5; the reuse of the final relaxation round's layout as the first pass (so no separate first pass re-runs) is ADR-0036.

### 3.3 The eliminated "EA size changed" dimension

NASM's own changelog records the classic 0.93-era bug where "EA size changed across passes, making instruction lengths inconsistent between pass1/pass2" — a second relaxation dimension (memory-operand displacement width) that multi-pass had to absorb. tatum eliminates it structurally: a displacement that **contains a symbol** uses a fixed width — `disp16` for 16-bit addressing, `disp32` for 32/64-bit addressing — so its length is decided in the first pass and never re-negotiated. `disp8` is chosen only for **known** values (identical in both passes), and the single symbol-disp8 exception is the narrow ASM86 V2.0 profile (`--compat asm86-v2` + `bin` + value known), per ADR-0163. The encoding rules live in `src/lang_asm_mem_encode.c` `mem_analyze()`.

## 4. What multi-pass buys that two passes cannot

### 4.1 NASM's preprocessor-visible layout semantics

NASM's extra passes are not purely for relaxation — they are load-bearing for a language feature: the preprocessor can read layout and pass number. Three reproducible sources where real assembly and `-E` materialization disagree (comparison doc §3.1.2):

| Source | Real assembly | `-E` materialized |
| --- | --- | --- |
| `%assign off $-$$` + `db off` | `90 01` | error: `$` not supported in preprocess-only mode |
| `%if (here - $$) == 5` | `00 00 00 00 00 11` | error: symbol references not supported |
| `%if __?PASS?__ == 2` → `db 0xAA` / else `db 0xBB` | `AA` | `BB` (preliminary-pass text) |

For these idioms the expansion is a function of the current pass's layout, so "expand once, assemble N times" is not an optimization but a *different language subset*. This is the one scenario where multi-pass is genuinely not replaceable by a two-pass design.

### 4.2 tatum's boundary: layout-dependent introspection is deferred

tatum reaches the same capability class without a multi-pass loop by disciplining **when** each question is answered, per ADR-0250: Tier A queries (operand shape, register metadata, `__FILE__`/`__LINE__`) are answered at expansion time and depend only on the token slice plus immutable configuration; Tier B queries (`__BITS__`, `__SECTION__`, `cpu_has`) read state established by *earlier* directives, so they cannot oscillate; Tier C queries (`sym_kind`, `section_of`) are layout-dependent and are valid **only** inside the zero-byte `#assert` statement, evaluated once **after** the final layout. A layout-dependent value therefore can never steer an instruction's size, which is exactly the oscillation that multi-pass exists to absorb. The consequence is stated plainly in the comparison doc: the day tatum gains `__?PASS?__` or lets `%if` read `$`, the default pipeline must degrade to re-running every pass, or that semantics would be fake.

## 5. Convergence guard and the future boundary

The two-pass design is an invariant, not a coincidence. Its guards are:

- **Monotonic-only relaxation** (ADR-0036, [`design-assembler-passes.md`](./design-assembler-passes.md) §5): upgrades may only go `0 → 1/2`, never downgrade. Introducing a "fall back to short based on the target address" optimization breaks convergence and requires a separate ADR.
- **Convergence cap**: 1000 rounds, exceeding it reports `branch relaxation did not converge` ([`design-assembler-passes.md`](./design-assembler-passes.md) §1) — the analogue of NASM's `ERR_UNDEAD` stall guard, kept so a future regression fails loudly instead of looping.
- **No second length dimension**: any future feature that makes another length depend on a not-yet-known value (a new displacement-width choice, a new layout-dependent conditional) would re-introduce the multi-pass requirement and must go through change control with its own ADR.

## 6. Related documents

- [`design-assembler-passes.md`](./design-assembler-passes.md) — the pass-structure contract (what each pass does, reset rules, final-round reuse invariants).
- [`comparison/nasm-architecture-analysis.md`](./comparison/nasm-architecture-analysis.md) §3.1–§3.1.2 — the NASM multi-pass evidence and the three materialization experiments.
- ADR-0036 — relaxation-round / first-pass merge (the two-pass collapse).
- ADR-0163 — ASM86 V2.0 compatibility profile (the sole symbol-disp8 exception).
- ADR-0250 — assembly-time introspection with a three-tier evaluation discipline (how layout-dependent queries are deferred to post-layout `#assert`).
