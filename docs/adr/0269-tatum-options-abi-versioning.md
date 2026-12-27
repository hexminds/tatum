---
title: "Version TatumOptions with struct_size ABI guard and grouped sub-structs (L2)"
adr_id: ADR-0269
version: 0.1
status: Proposed
owner: funnyddq
last_reviewed: 2026-12-27
category: decision
source_of_truth: false
---

# ADR-0269 Version `TatumOptions` with `struct_size` ABI Guard and Grouped Sub-Structs (L2)

- **Status**: Proposed (2026-12-27)
- **Date**: 2026-12-27
- **Scope**: Public C library header (`include/tatum/tatum.h`), option initialization helper `tatum_options_init()`, CLI & internal callers (`src/cli_run.c`, `src/preproc.c`, `src/lang_run.c`, unit tests), `docs/high-level-design.md`.
- **Related**: Architecture review finding `F-11` (`docs/plan/architecture-remediation-plan.md`), INV-07 (public API/CLI contract).

## 1. Background and problem

`TatumOptions` in `include/tatum/tatum.h` has grown to 46 flat fields with no `struct_size` or ABI version field (finding `F-11`, previously deferred). Today there are very few external C library consumers; once downstream projects such as `matum` link `tatum` directly as a library, adding or reordering fields without a `struct_size` guard becomes an ABI-breaking hazard.

## 2. Decision (Proposed)

1. **Add `size_t struct_size` as the first field of `TatumOptions`** and provide an inline/exported initializer `void tatum_options_init(TatumOptions *opt)` that zero-initializes the struct and sets `opt->struct_size = sizeof(TatumOptions)`.
2. **Preserve `{0}` convenience**: callers passing `opt->struct_size == 0` are accepted as current-version zero-initialized defaults; callers passing a non-zero `struct_size` smaller than `sizeof(TatumOptions)` have trailing fields treated as zero; callers passing `struct_size > sizeof(TatumOptions)` are rejected cleanly with `CL011` (forward-version mismatch).
3. **Group fields into cohesive inline sub-structs** (`preproc`, `asm_opt`, `output`, `diag`) while keeping every field's zero-value default semantics unchanged.

## 3. Alternatives and rejection reasons

- **Alternative A: Keep flat `TatumOptions` and add only `struct_size`**. Rejected because 46+ flat fields already mix preprocessor, assembler, ROM, diagnostic, and output concerns and will continue to grow.
- **Alternative B: Opaque `TatumOptions *` allocated with `tatum_options_new()` / `free()`**. Rejected because stack-allocated `{0}` initialization is simpler for C11 callers and avoids heap allocation on the API boundary.

## 4. Negative consequences

- Source-level break for existing internal callers (`src/cli_run.c`, `src/preproc.c`, `src/lang_run.c`, unit tests) that access flat field names; all in-repo call sites must be updated in the same batch.

## 5. Review triggers

- Promote to `Accepted` before any external repository (`matum`, `atalanta`) links `tatum` as a C library.
- Revisit if `tatum-link`, `tatum-ar`, or `tatum-nm` also expose public C library headers and share a common ABI-versioning convention.
