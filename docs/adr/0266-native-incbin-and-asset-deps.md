---
title: "Native tatum incbin directive and binary asset dependency tracking (L2)"
adr_id: ADR-0266
version: 0.1
status: Proposed
owner: funnyddq
last_reviewed: 2026-12-27
category: decision
source_of_truth: false
---

# ADR-0266 Native `tatum` `incbin` Directive and Binary Asset Dependency Tracking (L2)

- **Status**: Proposed (2026-12-27)
- **Date**: 2026-12-27
- **Scope**: Native `--syntax=tatum` assembler (`src/lang_asm.c`, `src/lang_asm_data.c`), dependency tracking (`src/preproc_dep.c`, `src/lang_run.c`), `docs/syntax-v0.1.md`, `docs/design-frontends.md`, and tests.
- **Related**: ADR-0085 (NASM `incbin`), ADR-0260 (`--syntax` dialect unification), ADR-0267 (`-MD` compile-and-emit dependencies).

## 1. Background and problem

1. `incbin` is currently restricted to `--syntax=nasm` (ADR-0085); writing `incbin "blob.bin"` in the default `--syntax=tatum` dialect reports `AS121` (`src/lang_asm.c:470-471`). Native `tatum` code embedding fonts, microcode, or firmware blobs has no built-in way to include binary assets and must convert them offline into `db` arrays.
2. Even under `--syntax=nasm`, files referenced by `incbin` are not recorded in `-M` dependency output (registered deviation in ADR-0085). Modifying an embedded binary asset therefore fails to trigger incremental reassembly in Make/Ninja builds.

## 2. Decision (Proposed)

1. **Enable `incbin` in native `--syntax=tatum`** with the same syntax and semantics already specified in ADR-0085: `incbin "path" [, start [, length]]`, resolving relative paths against the including source directory first and then `-I` search directories.
2. **Record `incbin` paths as build dependencies**: when dependency emission (`-M` or `-MD` per ADR-0267) is active, every resolved `incbin` file path is appended to the dependency list alongside `#include`/`%include` files, deduplicated and escaped identically.
3. **Preserve existing diagnostics**: missing files, negative offsets/lengths, and out-of-range slices reuse the existing `incbin` diagnostic codes (`AS*`), with source file/line/column (INV-06).

## 3. Alternatives and rejection reasons

- **Alternative A: Add a `#incbin` hygienic directive instead of `incbin`**. Rejected because `incbin` is a data-emission statement whose size participates in section layout (like `db`/`resb`), not a compile-time macro expansion; using the same keyword across `tatum` and `nasm` avoids split mental models.
- **Alternative B: Leave `incbin` NASM-only and rely on external bin-to-db generators**. Rejected because embedding binary assets is a core assembler workflow and forcing an external generator breaks self-contained builds.

## 4. Negative consequences

- Native `--syntax=tatum` reserves `incbin` as a data-directive keyword (any existing native source using `incbin` as a label without a colon would become a syntax error).
- `-M` in native `tatum` and `nasm` must inspect `incbin` statements (not only `#include`/`%include` directives) so dependency graphs remain sound, adding a lightweight scan or assembly-pass hook.

## 5. Review triggers

- Promote to `Accepted` when owner approves the keyword reservation and `-M` dependency contract.
- Revisit if native `tatum` introduces a dedicated `#embed` compile-time byte-array literal that supersedes statement-level `incbin`.
