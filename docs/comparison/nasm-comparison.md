---
title: Tatum vs NASM Architecture Comparison Report
doc_id: COMPARE-NASM
version: 0.9
status: Archived
owner: funnyddq
last_reviewed: 2026-12-21
source_of_truth: false
---

# Tatum vs NASM Architecture Comparison Report

> This document is the **architecture comparison** (design philosophy, module boundaries); [`nasm-gap-analysis-2026-11.md`](./nasm-gap-analysis-2026-11.md) in the same directory is the **gaps and remediation report** (a measured list of feature/encoding-length/performance gaps with fix progress). The two do not overlap: read this one to learn "why it is designed this way", that one to learn "what is still missing and how far the fixes have gone".

> This document is a **comparative analysis report**, not an authoritative source for any behavior; where it conflicts with [`../design-insn-tables.md`](../design-insn-tables.md) or [`../syntax-v0.1.md`](../syntax-v0.1.md), those two win. NASM's role in this project is "per-instruction byte cross-check baseline", not a design standard (see [`../reference/sources.md`](../reference/sources.md) §1, S-02 and the Non-goal in [`../charter.md`](../charter.md) §3.1). Any operational numbers appearing in the text (mnemonic counts, form counts, case counts) always have their single source in [`../development-status.md`](../development-status.md); this document neither repeats nor invents numbers.

## 1. Summary of Conclusions

Tatum and NASM embody **two design philosophies**:

- **NASM** is a mature "industrial-strength, full-coverage, historically compatible" product that trades a bytecode IR + scoring match for extreme data density and optimization flexibility, at the cost of three decades of accumulated complexity and coarse diagnostics.
- **Tatum** is a "small, explainable, extensible" teaching/research assembler that trades a fixed-field pattern engine + three-layer data-driven design + fully parsed statement model for simplicity, diagnostic quality and cross-platform determinism, at the cost of narrow coverage, weak optimization and an empty ecosystem.

In one sentence: NASM wins on **capability and compatibility**, Tatum wins on **architectural cleanliness and explainability**.

## 2. Tatum Architecture Highlights

Tatum is written in C11 and aims to assemble x86/x86-64 source reliably into flat binary or ELF64 object files (`ET_REL`), with a complete macro preprocessor built in. The core architectural decisions follow.

### 2.1 Three Front Ends: One Executable, Two Language Pipelines and One Chained Pipeline

This is one of the most distinctive decisions (ADR-0006), later extended by ADR-0071 (`asm` composition) and ADR-0072 (default reassigned to `lang`):

```
tatum
 ├─ --frontend=preproc → the legacy `%`-prefix macro preprocessor (lexer/preproc/macro/expr)
 ├─ --frontend=lang (default) → lang_lexer→lang_parser→lang_exec→lang_ir→lang_asm→lang_obj
 └─ --frontend=asm (alias --assemble) → preproc into a tmpfile() stream, then lang (in-memory, ADR-0071)
```

The three front ends share `opts` (GNU-style argument parsing), `diag` (diagnostics), `outfile` (atomic writes) and `strutil`, while the two language pipelines keep their lexer/parser modules independent; `asm` adds no third lexer, only composing the two. This gives one implementation of diagnostic formatting, argument parsing and safe-write logic, so the three front ends behave identically by construction; the cost is that CLI options must distinguish "shared" from "assembling front ends only" (such as `--emit-asm`, `-f elf64`, shared by `lang` and `asm`).

### 2.2 Fully Parsed Statement Model (versus NASM's "Line Pass-Through")

The language front end runs a compiler-style full pipeline:

```
source → lang_lexer (DFA lexing) → lang_parser (AST) → lang_exec (execution/macro expansion)
       → statement IR → lang_asm (two-pass assembly) → lang_obj → bin / elf64
```

The whole source file is lexed and parsed before execution, explicitly abandoning NASM's "read-and-emit as you go, byte identity" line pass-through. Macro expansion produces a statement IR carrying source positions, and the assembler consumes the IR directly with no textual intermediate layer. Consequently: diagnostics can trace macro-expansion chains and source positions precisely; `--emit-asm` is only a diagnostic dump and promises no byte identity with the input.

### 2.3 The Lexer Is a "Single-Counter Automaton", Not an Ordinary DFA

The lexical rules are formalized as a single-counter deterministic automaton `(q, d)` — a depth counter `d` decides whether a newline inside `()`/`[]` ends the statement. The specification, the implementation, the web demo and the C/JS differential test share the single data source `tools/lexer-dfa.json`. Spec and implementation cannot drift, because a generator guarantees it.

### 2.4 Three-Layer Data-Driven Instruction Tables (the Core Highlight)

This is the soul of the architecture (ADR-0001):

```
tools/insns.dat → gen_insn_tables.py → src/lang_insn_tables.h → lang_asm.c pattern engine (match→emit)
```

"Whether C source must change" is explicitly divided into three layers:

| Layer | Scenario | Change |
| --- | --- | --- |
| ① Pure data | Expressible with existing type words + existing encoding kinds | Edit `insns.dat` only + regenerate |
| ② New type word | A new operand class is needed (e.g. AVX-512's `k`) | Edit the generator's `TYPE_WORDS` vocabulary |
| ③ New encoding kind | New prefix/new ModRM semantics (e.g. EVEX) | Add a kind to the generator + `emit_*_form` to `lang_asm.c` |

Encoding specs are classified by prefix and ModRM semantics (class counts and member lists are in [`../design-insn-tables.md`](../design-insn-tables.md) §2; this document does not hard-code them), and the pattern engine takes the first match in `insns.dat` row order (ADR-0002). The register and CPU capability tables are data-driven as well (`regs.dat`, `cpus.dat`), produced by the generator.

### 2.5 Language Layer: Modern-Style Metaprogramming

The language uses a `#` prefix for meta-statements, bare identifiers for macro calls; `{}` is a block, `;` separates statements (it is no longer a comment), and `//` and `/* */` are comments. Metaprogramming capabilities include:

- `#const` / `#var` / `#expr` (parameterized expressions) / `#macro` (with category parameters: `tokens`/`ident`/`value`/`stmt`);
- hygienic macros: `#local` generates fresh names, and formal parameters do not capture call-site symbols;
- `#if`/`#elseif`/`#else`, `#while`/`#repeat`/`#for` (including ranges `a..b` and list literals), `#break`/`#continue`/`#return`;
- a scope chain + macro-expansion frame isolation; recursion depth and loop counts all have explicit limits.

### 2.6 Two-Pass Assembly + Branch Relaxation + ELF64 Relocations

The first pass collects labels and accumulates statement sizes (in `auto` mode direct branches iterate rel8/rel32 to stability), and the second pass evaluates expressions and produces relocations. Under ELF64, symbol references produce `R_X86_64_*` relocations, and memory is RIP-relative by default (`[rel]`/`[abs]` override explicitly). This is full relocatable-object output capability, not flat binary only.

## 3. Core Differences from NASM

| Dimension | NASM | Tatum |
| --- | --- | --- |
| Instruction data representation | Bytecode IR: `insns.dat` encoding strings are compiled by `insns.pl` into compressed bytecode, executed by an interpreter in `assemble.c` | Fixed-field `InsnForm` table + pattern engine that emits directly via `emit_*_form`, no bytecode, no interpreter |
| Prefix modelling | Prefixes themselves are written as data (e.g. `evex.nf0.nd0...`) and interpreted by a generic encoder | Encoding kinds are hard-coded in the generator + C engine (class counts in `design-insn-tables.md`), and a new prefix class means layer ③ C changes |
| Matching strategy | Scoring match: `matches()` scores every template (`MOK_GOOD`/`MOK_FUZZYn`) + flags (`OPT`/`SM`/`ND`…) | First match: take the first fully matching row in `insns.dat` order, with narrower value ranges ordered first (ADR-0002) |
| Optimization model | `-O0/-O1/-Ox`: immediate shortening, automatic movabs, the `strict` keyword | Branch relaxation + form-level short-encoding selection (8086-specific forms ordered by value range and mode), with no `-O` level model |
| Lookup | Perfect hash | Binary search for mnemonics, linear search for registers |
| Coverage | 8086 through APX/AVX-512, full | Common x86-64 subset + major AVX-512 families + 16-bit mode (closed out generation by generation from 8086; current state in [`../development-status.md`](../development-status.md)) |
| Disassembly | Two products from one data source (assembler + disassembler) | Deliberately no disassembler (Non-goal) |
| Syntax | Traditional `%`/`$` style, historically compatible | Modern C-style `#`/`{}`/`//`, incompatible with NASM |
| Output | Multiple formats (bin/obj/elf64/macho…) | Flat binary + ELF64 only |

## 4. Tatum's Strengths

1. **Simple architecture, no historical baggage.** NASM's `assemble.c` carries three decades of special flags (HLE/ZU/NF!/APX…); Tatum's matching/emission layers are cleanly separated, its encoding-spec classification is straightforward, with no Perl and no bytecode interpreter, and no code generation at build time.
2. **Extremely self-contained builds.** It depends only on the C11 standard library + CMake, and the tool scripts only on the Python 3 standard library (INV-05), so a clone builds; generated artifacts are committed and checked by `check_insn_tables.py` for byte-for-byte "regenerate == committed file" identity (INV-02).
3. **Diagnostics are a tier better.** It can produce a custom error chain at the level of `operand N of 'x' must be …` plus a macro-expansion traceback; NASM only has coarse errors like `MERR_OPSIZEMISMATCH`. Every diagnostic carries `file:line:col` mandatorily (INV-06).
4. **More proactive data validation.** The generator rejects illegal data rows (wrong role convention, unknown type words, ambiguous or misordered forms with the same signature); many NASM constraints only surface at run time.
5. **Modern, safe language design.** The fully parsed statement model + hygienic macros + explicit limits avoid the implicit behaviors and macro-hygiene traps of traditional assemblers; ELF64 relocation semantics are defined precisely and agree with the System V ABI.

## 5. Tatum's Weaknesses

1. **Instruction coverage falls far short of NASM.** It is currently a common x86-64 subset (on the order of a thousand mnemonics), with AVX-512 still missing families and gather/scatter and the VEX era still being filled in; NASM covers 8086→APX/AVX-512 in full.
2. **Weak optimization.** Only form-level short-encoding selection (e.g. 8086's `40+r`, `A0`–`A3`, `83 /r` preferred over `81 /r`), without NASM's `-O` level model: no immediate-shortening search, no automatic movabs, no `strict`; relaxation covers branches only.
3. **"Change instructions without changing C" holds only at the first layer.** Deciding which of the three layer boundaries a new instruction falls on takes experience, and a wrong call means rework midway; NASM's bytecode + vocabulary almost always lands in pure data.
4. **First match carries silent risk.** A wrong data ordering silently changes the encoding (narrower value ranges must come first); NASM's scoring match is complex but more robust (ADR-0002 explicitly makes row order part of the semantics — this risk is a known design cost).
5. **Mediocre lookup performance.** Binary search + linear register lookup versus NASM's perfect hash: assembling large files costs one lookup per instruction statement, so there is a gap (negligible at single-user tool scale).
6. **No systematic safety verification.** No sanitizer builds, no fuzz targets, no stress baseline — a known gap acknowledged in charter §7.
7. **Zero ecosystem and compatibility.** Being incompatible with NASM syntax means no existing codebases, tutorials or toolchains to reuse; users must learn a new language. This is the price of "design fastidiousness".

## 6. Conclusion

- NASM's value lies in **capability boundaries**: full coverage, strong optimization, a mature ecosystem — suited to production and to serving as a cross-check baseline.
- Tatum's value lies in **architectural quality**: treating "specification, implementation and tests agree" (INV-01) and "generated artifacts are never hand-edited" (INV-02) as architecture-level invariants — in a single-maintainer, AI-collaborative repository, that is engineering quality far scarcer than instruction coverage.

The two are not on the same track: Tatum does not seek to replace NASM, but to pursue "the same source produces identical bytes on three platforms" (INV-08) and "explainable behavior" — two goals NASM finds hard to deliver fully because of its historical baggage.

## 7. Basis

- [`../charter.md`](../charter.md) §2–§5 (scope, Non-goals, invariants)
- [`../high-level-design.md`](../high-level-design.md) (module division and pipeline)
- [`../syntax-v0.1.md`](../syntax-v0.1.md) (lexer DFA, statement model, ELF64 relocations)
- [`../design-insn-tables.md`](../design-insn-tables.md) (three-layer boundaries, encoding-spec classification)
- [`../reference/sources.md`](../reference/sources.md) (NASM's role as cross-check baseline)
- ADR-0001 (three-layer data-driven), ADR-0002 (first-match order), ADR-0006 (dual front ends), ADR-0071 (asm composition pipeline), ADR-0072 (default front end reassigned to lang)
