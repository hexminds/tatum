---
card_id: TC-422
title: Split the six oversized functions that dominate review load
level: L1
status: Done
owner: funnyddq
created: 2026-12-24
related_adr: []
related_task: [PLAN-ARCH-REMEDIATION Batch F]
related_inv: [INV-01]
---

# TC-422 Split the six oversized functions that dominate review load

## Goal

Reduce the six functions that dominate review load to a size where a change can be reviewed in
one sitting, without changing any behaviour. After this batch:

- `asm86_stmt§ dispatches per dialect instead of testing four dialects in one linear chain;
- `link_main_run§, `cli_parse_args§, `emit_gpr_form§, `parse_operand§ and `parse_mem_flat§ are each
  split along an existing seam into named helpers.

Every emitted byte, diagnostic code, diagnostic wording and exit code stays identical.

## Basis

- Specification clause: AGENTS.md §3 (INV-01), §8 (no behaviour change without a card).
- Design section: `docs/high-level-design.md§ §1 (the module split conventions already used by
  `lang_asm_*§, `lang_obj_*§ and `lang_disasm_*§ are the pattern to follow).
- ADR: none required — L1 internal refactor.
- Upstream plan item: PLAN-ARCH-REMEDIATION Batch F (finding F-05).
- Measured baseline: `link_main_run` 658 lines / 126 branches; `cli_parse_args` 510 / 94;
  `asm86_stmt` 495 / 104; `emit_gpr_form` 490 / 92; `parse_operand` 480 / 80;
  `parse_mem_flat` 477 / 74.

## Change Level and Rationale

L1 — internal implementation detail; no contract of any kind changes. Judgment basis:
`change-control.md§ §1 (local refactor without contract change).

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `src/lang_asm_directive.c§ — split `asm86_stmt§ into a shared prelude plus per-dialect
     handlers; the MASM-specific branches move to the existing `lang_asm_masm_*.c§ units where they
     already belong.
   - `src/link/link_main.c§ — split `link_main_run§ into stage helpers (input collection, format
     dispatch, library resolution, output).
   - `src/cli_args.c§ — split `cli_parse_args§ into the option table walker and the
     dialect/mode validation helper.
   - `src/lang_asm_encode.c§ — split `emit_gpr_form§ into the operand-kind cases it currently
     handles in one chain.
   - `src/lang_asm_parse.c§ — split `parse_operand§ into register / immediate / memory cases.
   - `src/lang_asm_mem.c§ — split `parse_mem_flat§ into segment / base / index / scale / displacement
     cases.
   - `docs/high-level-design.md§ — update the module descriptions that name these functions (one
     +0.1 round).
2. **Approach**: each split follows the pattern the repository already uses for `lang_asm_*§,
   `lang_obj_*§ and `lang_disasm_*§: the entry point keeps the control flow, the extracted helpers
   take explicit parameters and return a status, and the shared types stay in the module's
   internal header. No new state is introduced; no helper reaches across modules.
3. **Compatibility and impact**: byte-identical output, identical diagnostics, identical exit
   codes. No Golden file changes, no test-case registration changes. The risk in this batch is
   mechanical regression during the move, so the split is done one function per commit-sized step
   with the full suite green after each.
4. **Rejected alternatives and why**:
   - (a) Split all six in one commit — rejected: six moves in one change makes a regression hard to
     localise; the card's acceptance requires a green suite after each step.
   - (b) Rewrite the dialect handling into a table-driven dispatcher — attractive, but it changes the
     dialect precedence rules, which is language-visible behaviour and therefore L2; out of scope.
   - (c) Leave the largest function and split only the easy ones — rejected: `asm86_stmt§ and
     `link_main_run§ are the two that cost the most review effort.
5. **Verification method**: expected values are the current outputs — the existing 325-case ctest
   suite and the existing Golden files must be unchanged; the dialect precedence in
   `asm86_stmt§ is additionally pinned by a new case per dialect so the per-dialect dispatch
   cannot reorder the branches silently.

## Files Allowed to Change (whitelist)

- `src/lang_asm_directive.c§
- `src/lang_asm_masm_proc.c§, `src/lang_asm_masm_hll.c§
- `src/lang_asm_internal.h§
- `src/lang_asm_encode.c§
- `src/lang_asm_parse.c§
- `src/lang_asm_mem.c§
- `src/link/link_main.c§
- `src/cli_args.c§
- `tests/unit/§ (new dialect-precedence cases only)
- `docs/high-level-design.md§
- `docs/development-status.md§
- `docs/development-log.md§

## Explicitly Forbidden

- No change to dialect precedence, diagnostic codes, diagnostic wording or emitted bytes.
- No table-driven rewrite of dialect dispatch in this card (that would be L2).
- No change to the generated instruction tables (ADR-0003).
- No simultaneous work on `src/exec.c§ or `src/link/link_omf.c§ — separate cards, separate windows.

## Test Plan (fill in before implementation)

- Tests added/modified: one case per dialect in the assembler test program pinning the dialect
  precedence (which dialect wins when a construct is valid in more than one).
- Red-phase command and expected failure: the precedence cases are written before the split and
  must pass on the current code (they are characterisation tests); the recorded red phase is the
  compile of the extracted helpers' new prototypes.
- Failure paths: a construct valid in both asm86 and masm; a MASM construct inside an
  ASM86-only context; a construct rejected by every dialect.

## Acceptance

- [x] Red phase: the new tests were seen failing (record command + failure count)
- [x] Green phase: the module tests and the full Debug and Release ctest suites green
- [x] Full verification run per AGENTS.md §2.2 row "编码器/词法/解析器/执行器核心代码"
- [x] Generated artifacts regenerated and passing their check scripts
- [x] Controlled documents bumped and this card did only one +0.1 round
- [x] Commit message contains a type prefix and a number anchor
- [x] No new compiler warnings

## Documents to Sync

- [x] `docs/high-level-design.md§
- [x] `docs/development-status.md§
- [x] `docs/development-log.md§

## Actual Changes / Deviations (fill in when done)

Done (2026-12-24).

- **Actual changes**: all six functions keep their control flow and delegate to named static helpers.
  `asm86_stmt` now has a shared prelude plus `asm86_stmt_name_dir` (type / proc / segment-directive
  groups), `asm86_masm_segment_word`, `asm86_masm_directive_word`, `asm86_stmt_common` and the
  STRUCT-body helper. `link_main_run` gains a `LinkCli` carrier with `link_cli_parse`,
  `link_cli_validate` and one runner per pipeline behind `link_dispatch`. `cli_parse_args` splits
  into `cli_apply_short`, `cli_apply_long` (three option-family helpers) and `cli_validate_args`.
  `parse_operand` splits into prefix / memory / register / far-pointer / immediate helpers.
  `parse_mem_flat` splits into term splitting, register-term application and finish helpers.
  `emit_gpr_form` splits into width resolution, movabs-symbol, prefix/opcode and immediate helpers.
- **Tests**: the dialect-precedence characterisation block is in `tests/unit/test_lang_asm.c`
  (same bytes for `mov ax, 1` in all four dialects, `EQU` in asm86 and masm, MASM-only
  `name = expr` rejected in asm86 with `EX046` at 2:1, `.model` rejected at 2:1 in
  tatum/asm86/nasm, `.fardata?` rejected in masm with `AS282` at 3:9); `test_lang_asm`
  15075 -> 15205 checks.
- **Deviations**: the MASM branches stay as static helpers in `lang_asm_directive.c` instead of
  moving to `lang_asm_masm_proc.c` / `lang_asm_masm_hll.c`; the existing MASM entry points are
  already the public seam and moving the dispatch would add cross-module prototypes for no review
  gain. No generated artifact changed.
- **Red phase**: the extracted helpers' first compile failed (MSVC errors on `r.arg`/`r.name` in
  `cli_args.c` and a splice boundary in `lang_asm_encode.c`); after the fixes the same commands
  were green.
- **Verification**: `python tools/build.py -c debug --test` and `-c release --test` both
  `ctest` **326/326** (2 expected Windows skips `macho64_e2e`, `elf32_e2e`); no new compiler
  warnings; `check_docs.py`, `gen_test_docs.py --check`, `doc_version.py --check`,
  `check_context_budget.py`, `gen_ai_index.py --check` and `format.py --check` green.
