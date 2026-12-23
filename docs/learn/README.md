---
title: Learning Center
doc_id: LEARN-INDEX
version: 0.2
status: Draft
owner: funnyddq
last_reviewed: 2026-12-23
category: guide
source_of_truth: false
---

# Learning Center

> Progressive, hands-on course for **tatum** the assembler. Whereas [`guide-onboarding.md`](../guide-onboarding.md) gets you to a first build and [`guide-user-manual.md`](../guide-user-manual.md) is a reference you look things up in, this center is meant to be **read in order and typed along**. Every module ends with experiments you can run yourself.

The course builds from "assemble one instruction" up to "write, assemble, link, run, and debug a complete executable", exercising all of tatum's macro and assembly-development capabilities: the two macro systems (`#`-directives and `%`-directives), operands and addressing, instruction families and dialects, object files, the linker, the archive tool, and the interactive debugger.

## 1. Prerequisites

- You can build and run the tools (see [`operations.md`](../operations.md) §2). The four binaries are `tatum`, `tatum-dbg`, `tatum-link`, `tatum-ar`.
- You are comfortable running commands from a shell. Command examples are written for a POSIX shell; on PowerShell the `echo '…' | tatum …` form also works, or write the input to a file instead.

## 2. Conventions

- ```bash blocks contain shell commands; ```asm blocks contain tatum source; ```text blocks show expected output (the important part — compare it to yours).
- All examples are self-contained and were run against the release binaries. Where the manual explains the *why*, this course focuses on the *do* and leaves the rationale to the linked authority.
- Read from standard input with `-` and write the result with `-o`; `-E` prints the expanded source to stdout instead of assembling.

## 3. Path map

| # | Module | What you learn | Capabilities covered |
| --- | --- | --- | --- |
| 1 | [`01-foundations.md`](01-foundations.md) | The four tools, the four dialects, the eight output formats, and your first assembled bytes | CLI surface, dialects, `-f`, `bits`/`org`/`section`, listing |
| 2 | [`02-lang-macros.md`](02-lang-macros.md) | The `#`-directive (native `lang`) macro system: constants, expressions, variables, macros, imports, conditionals and loops | `#const` `#expr` `#var` `#macro` `#local` `#import` `#if` `#while` `#repeat` `#for` `#break` `#continue` `#return` |
| 3 | [`03-preproc-macros.md`](03-preproc-macros.md) | The `%`-directive (NASM-compatible) macro system: single/multi-line macros, repetition, conditionals, the context stack, and the full preprocessor-function family | `%define` `%macro` `%rep` `%if…` `%push`/`%pop` `%+` `%defstr` `%deftok` `%substr` `%strcat` … plus all `%name(...)` functions |
| 4 | [`04-assembly.md`](04-assembly.md) | Statements, data pseudo-ops, labels, operands and addressing, prefixes, EVEX/VSIB, instruction families and the four dialects | `db`/`resb`/`times`/`incbin`, addressing forms, `strict`, `LOCK`/`REP`, `--syntax`, diagnostics |
| 5 | [`05-toolchain.md`](05-toolchain.md) | Object files, the linker, the archive tool, and the interactive debugger/execution engine — a full end-to-end executable | `tatum-link`, `tatum-ar`, `tatum-dbg` (assemble/dump/disassemble/execute/breakpoints/watchpoints) |

## 4. Skills checklist

After finishing all five modules you should be able to:

- Explain the difference between `tatum`, `tatum-dbg`, `tatum-link`, `tatum-ar` and when to use each.
- Choose the right dialect (`tatum`, `nasm`, `masm`, `asm86`) and output format for a task.
- Write compile-time logic with `#`-directives **and** with `%`-directives, and know why both exist.
- Describe operands and addressing in all four syntax dialects.
- Assemble object files for ELF/COFF/Mach-O, link a working executable, archive objects, and inspect or single-step code with `tatum-dbg`.

## 5. Where to go next

- Authoritative reference for any topic: [`guide-user-manual.md`](../guide-user-manual.md) (user manual) and the low-level designs it links to.
- The `%`-directive system in depth: [`macro-system.md`](../macro-system.md).
- The `#`-directive system in depth: [`syntax-v0.1.md`](../syntax-v0.1.md).
- Debugger command manual: [`reference/tatum-dbg.md`](../reference/tatum-dbg.md).
- Linker and archive design: [`design-linker.md`](../design-linker.md).