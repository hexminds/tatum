---
title: "Decouple dependency emission from object output and add -MD/-MF/-MT (L2)"
adr_id: ADR-0267
version: 0.1
status: Proposed
owner: funnyddq
last_reviewed: 2026-12-27
category: decision
source_of_truth: false
---

# ADR-0267 Decouple Dependency Emission from Object Output and Add `-MD` / `-MF` / `-MT` (L2)

- **Status**: Proposed (2026-12-27)
- **Date**: 2026-12-27
- **Scope**: CLI contract (`src/cli_args.c`, `src/cli_run.c`, `include/tatum/tatum.h`), dependency emission (`src/preproc_dep.c`, `src/lang_run.c`), `docs/keywords.md`, `docs/design-frontends.md`, `docs/high-level-design.md`, and CLI Golden tests.
- **Related**: ADR-0260 (`--syntax` dialect unification), ADR-0266 (`incbin` asset dependency tracking), INV-07 (CLI public contract).

## 1. Background and problem

Currently, `-M` / `--dependencies` is a standalone mode mutually exclusive (`CL006`) with non-`bin` `-f`, `-l`, `-g`, and object emission (`docs/high-level-design.md` §1 `cli/main`): running `-M` discards the expanded/assembled output and writes only Makefile rules to stdout or `-o`.

Build systems such as Ninja (`depfile = $out.d`) and Make expect the assembler to emit the object file and its `.d` dependency file in a single invocation (`-MD -MF <depfile> -MT <target>`). Requiring two invocations doubles assembly wall-clock time or forces build systems to omit header/asset dependency tracking.

## 2. Decision (Proposed)

1. **Preserve `-M` / `--dependencies` unchanged** (INV-07 backward compatibility): `-M` continues to emit dependencies only without producing an object file.
2. **Add `-MD` (compile and emit dependencies)**: assembles normally (compatible with `-f`, `-o`, `-l`, `-g` across all four `--syntax` dialects) and, upon successful assembly, atomically writes a Makefile dependency file via `outfile_write_text`.
3. **Add `-MF <file>` and `-MT <target>`**:
   - `-MF <file>` sets the dependency output path (default for `-MD`: `<output>.d`; rejected if `-MF` equals `-o` or `-l`).
   - `-MT <target>` overrides the rule target name (default: the `-o` path).
   - Using `-MF` or `-MT` without `-M` or `-MD` reports `CL006`.
4. **Failure atomicity**: if assembly fails (exit code 1), neither the object file nor the `.d` file is written or modified.

## 3. Alternatives and rejection reasons

- **Alternative A: Relax `-M` to always emit objects when `-f` is given**. Rejected because it breaks INV-07 backward compatibility for callers expecting `-M` to write dependencies to `-o` without assembling.
- **Alternative B: Emit `.d` only in a post-processing Python wrapper**. Rejected because Ninja invokes `tatum` directly and INV-05 forbids requiring Python at assemble time.

## 4. Negative consequences

- Adds three CLI flags (`-MD`, `-MF`, `-MT`) and corresponding `TatumOptions` fields, expanding the CLI contract surface that must be documented and Golden-tested.
- Both the `%`/MASM preprocessor path and the native `tatum` `#include`/`#import` path must funnel dependency paths through a shared collector so `-MD` behaves identically across all four dialects.

## 5. Review triggers

- Promote to `Accepted` when owner approves the flag names (`-MD`, `-MF`, `-MT`) and default `<output>.d` naming.
- Revisit if Ninja/CMake integration additionally requires `-MP` (phony targets for deleted headers) or `-MMD`.
