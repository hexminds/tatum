---
title: Preprocessor and assembler share one executable with two front ends
adr_id: ADR-0006
version: 0.5
status: Superseded
owner: funnyddq
last_reviewed: 2026-12-23
source_of_truth: true
---

# ADR-0006 Preprocessor and assembler share one executable with two front ends

- **Status**: **Superseded** (2026-12-23; ADR-0260 retires the two-frontend split: `--frontend`/`-a`/`--assemble` are removed and `--syntax` becomes the single selector binding each dialect to its macro/expansion pipeline)
- **Date**: 2026-11-15 (recorded retrospectively)
- **Superseded by**: ADR-0260
- **Scope**: `src/main.c`, `src/opts.c`, `include/tatum/tatum.h`, the CLI contract
- **Related**: `docs/high-level-design.md` §1, `docs/syntax-v0.1.md` §1

## 1. Background and problem

The project began as a macro preprocessor (read assembly source, expand macros, emit text for a downstream assembler). Later a new language front end grew in the same repository (its own lexer, parser, IR, execution and encoding, emitting binaries or ELF64 directly). The two share one diagnostics facility, argument parsing and output-file management.

The question was whether to keep one executable or split into two programs.

## 2. Decision

**One executable, two front ends**, selected by `--frontend <preproc|lang>`; the default stays `preproc`, so existing behaviour is unchanged. At the library level the choice is `TatumOptions.frontend` (`TATUM_FRONTEND_PREPROC` / `TATUM_FRONTEND_LANG`).

Both front ends share `opts` (GNU-style argument parsing), `diag` (diagnostic context and formatting), `outfile` (output files and safe writing) and `strutil`; the lexical and syntactic modules stay independent (`lexer` vs `lang_lexer`, `preproc` vs `lang_parser`).

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Split into two executables | Diagnostic formatting, argument parsing and safe-output logic would be duplicated or extracted into a library; usage and documentation cost doubles, and the semantics the two share (comments, newlines, diagnostic positions) would drift |
| Keep only the new front end and drop preprocessor mode | Existing user workflows and the whole test baseline depend on `preproc` behaviour; switching the default front end is a breaking change |
| Build two variants with a compile-time switch | One source producing two binaries doubles the test and release matrix for no proportionate gain |

## 4. Consequences

**Positive**

- Diagnostics, arguments and safe-output logic exist once, so the two front ends behave consistently by construction.
- The default front end does not change, so existing scripts and tests are unaffected.

**Negative**

- One CLI option table serves both front ends, so the ownership of shared versus front-end-specific options must be documented (for example `--emit-asm`, `--dump-tokens` and `-f elf64` only apply to `lang`).
- The shared `diag`/`opts` layer means changes there regress both, so tests must run the preproc and lang groups together.
- The branching in `main.c` grows with each front end.

## 5. Review triggers

- A third front end appears, or one front end needs its own dependencies/build configuration.
- Changes to the shared layer repeatedly take effect in only one front end (a sign the coupling points are wrong).
- One of them needs a separate release (for example shipping the preprocessor as a standalone tool).

## 6. Basis

- `docs/high-level-design.md` §1 module breakdown (`TatumOptions.frontend` with `tatum_run_file` / `tatum_run_stream`).
- `--frontend <preproc|lang>` and `-f, --format <bin|elf64>` in `tatum --help`.
- `docs/syntax-v0.1.md` §1 document positioning.
