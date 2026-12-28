---
card_id: TC-386
title: "P27-M2: lang `#macro` expansion-chain pool and traceback propagation into asm diagnostics, listings, and `-g` line tables"
level: L2
status: Done
owner: funnyddq
created: 2026-12-17
completed: 2026-12-17
confirmed: 2026-12-17
related_adr: [ADR-0242, ADR-0063, ADR-0064, ADR-0098, ADR-0106, ADR-0241]
related_task: [P27-M2]
related_inv: [INV-01, INV-05, INV-06, INV-08]
---

# TC-386: P27-M2 — `LangIr` `#macro` expansion-chain pool and propagation into asm diagnostics, `-l` listings, and `-g` line tables

## Goal

Implement ADR-0242 (P27-M2) on top of the P27-M1a/M1b multi-file `lang` infrastructure:

1. Record every native `lang` `#macro` invocation in a structured `LangExpNode` pool on
   `LangIr` and stamp emitted statements with `LangIrStmt.exp_id`; capture macro name, call-site
   file/line/col, definition file/line/col, and parent link, with macro-body statements carrying
   the definition file (`MacroDef.def_file`).
2. Propagate the chain into assembly-stage diagnostics: bind the active `exp_id` around each
   `asm_pass` statement and extend the trace hook so `lang_asm` errors carry the existing `EX015`
   call-site notes (inner→outer) and `PP105` definition-site notes (outer→inner), without changing
   the primary diagnostic location or adding diagnostic codes.
3. Render `; <- #<name> (<call_file>:<call_line>)` expansion chains in `-l` listings for
   `lang` macro-expanded statements when no `%line` mark chain exists, and resolve `-g`
   DWARF/CodeView line-table rows to the outermost call line through one shared resolver
   (`lang_ir_debug_line`).

## Basis

- `docs/adr/0242-lang-macro-expansion-chain.md` D1–D5 (Accepted 2026-12-17; covers P27-M2).
- `docs/plan/roadmap.md` §17 P27-M2 row.
- `src/lang_ir.h` / `src/lang_ir.c`: `LangIrStmt`, `LangIr`, `LangSrcMap`/`LangSrcMark`,
  `lang_ir_push*`, `lang_srdefs_trace` (`PP105`, remap-detach technique).
- `src/lang_exec_internal.h`, `src/lang_exec.c`, `src/lang_exec_macro.c`: `Exec.stack`/
  `CallFrame`, `exec_trace` (`EX015`), `MacroDef`, `register_macro`, `call_macro`, `exec_raw`
  IR push sites, `ex->file` switching for `#include`/`#import`.
- `src/lang_asm.c`: `asm_pass`, `collect_spans`, `lang_asm_assemble`; `src/lang_asm_output.c`:
  `render_listing` `; <-` chain suffix, `src_line_of`/`src_in_macro`; `src/dwarf.{h,c}`:
  `emit_line`; `src/codeview.{h,c}`: `codeview_emit_win` `f2 LINES`; `src/lang_run.c`:
  `lang_diag_remap`, `lang_macro_defs_trace`, debug emitter call sites.
- ADR-0063 / ADR-0064 / ADR-0098 / ADR-0106 (`%line`, `PP105`, listing chain, `#at`/`#def`),
  ADR-0095 (source position criterion), ADR-0241 (multi-file `lang` attribution).

## Change Level and Rationale

L2: changes the `lang` IR contract (`LangIr`/`LangIrStmt`), execution-time file attribution inside
macro bodies, assembly-stage diagnostic notes, listing output, and debug line-table rows. Covered
by Accepted `ADR-0242`; commit authorized by the approved P27 plan (roadmap §17: each batch ends
with its own commit).

## Design Scheme (Required Before Coding)

### 1. Changes and Files

- `src/lang_ir.h` / `src/lang_ir.c`:
  - add `LangExpNode { name, call_file, call_line, call_col, def_file, def_line, def_col, parent }`
    and `LangExpPool { v, n, cap }`; add `LangIrStmt.exp_id` (0 = not macro-expanded) and
    `LangIr.exp_pool`; initialise/free them in `lang_ir_init`/`lang_ir_free`; add an `exp_id`
    parameter/setter to the IR push helpers or a dedicated `lang_ir_set_exp`.
  - add TLS active-node hook `lang_exp_set_active(const LangIr *ir, int exp_id)` /
    `lang_exp_trace()` mirroring `lang_srcmap_set_active`; emit `EX015` and `PP105` notes with
    the remap hook temporarily detached.
  - add `int lang_ir_debug_line(const LangIr *ir, size_t stmt_index)` implementing the D4
    precedence: matching `%line` `src_line > 0` → outermost node `call_line` → `s->line`.
- `src/lang_exec_internal.h` / `src/lang_exec.c` / `src/lang_exec_macro.c`:
  - add `def_file` to `MacroDef` (captured from `ex->file` in `register_macro`); add `exp_cur`
    to `Exec`.
  - in `call_macro`, append a `LangExpNode` (parent = saved `exp_cur`) and switch `ex->file` to
    `m->def_file` for the body, restoring both on every exit; `#expr` calls are not recorded.
  - ensure statements emitted by macro bodies (including `exec_raw` zero-substitution slices)
    carry the active `exp_id`; keep `ex->n_children`/`ex->n_imports` slice guards.
- `src/lang_asm.c`: bind `ir->v[i].exp_id` around each statement dispatch in all passes/rounds
  and clear it before return; clear on `lang_asm_assemble` exits.
- `src/lang_run.c`: replace the direct assembly-stage trace hook with one that runs
  `lang_srdefs_trace()` and, when the active `%line` mark has no macro metadata, runs
  `lang_exp_trace()`; clear the active-node hook in `lang_trace_clear` and all exits; pass
  `&ir` (not `&ir.srcmap`) to debug emitters.
- `src/lang_asm_output.c`: in `render_listing`, when no matching `%line` mark exists and
  `s->exp_id != 0`, append `; <- #<name> (<call_file>:<call_line>)` inner→outer capped at 8
  rendered levels plus ` <- ...`; if a mark exists with no chain, fall back to the pool chain;
  keep symbol/xref sections unchanged.
- `src/dwarf.h` / `src/dwarf.c` / `src/codeview.h` / `src/codeview.c`: take `const LangIr *ir`
  and resolve line numbers through `lang_ir_debug_line`; keep `LangAsmSpan.line` unchanged.
- Tests: `tests/unit/test_lang_exec.c` (pool nodes/fields/parent chain, distinct invocations,
  `#expr` excluded), `tests/unit/test_lang_asm.c` (listing chain, cap), `tests/unit_tests.py`
  (`TestLangMacroExpansionChain`: asm-stage `EX015`/`PP105` notes, cross-file macro body
  attribution, listing chain, `--emit-asm` unchanged; plus ELF DWARF and Win64 CodeView
  line-row methods).
- Docs: `docs/adr/0242-lang-macro-expansion-chain.md` (already Accepted), `docs/adr/README.md`,
  `docs/syntax-v0.1.md`, `docs/plan/roadmap.md`, `docs/development-status.md`,
  `docs/development-log.md`; `.ai/task-cards/`, `.ai/sessions/`.

### 2. Approach

- **Pool**: one `LangExpNode` per `#macro` invocation, 1-based `exp_id` (0 = none), `parent`
  links enclosing invocation; strings interned in `LangPool` and borrowed (ADR-0037). Node array
  owned by `LangIr` and released in `lang_ir_free`.
- **Call context**: `call_macro` captures caller `ex->file`/statement line/col for the node, then
  sets `ex->file = m->def_file` while executing the body so body statements/diagnostics/relative
  includes resolve against the defining file. `Exec.exp_cur` tracks the innermost active node.
- **Asm diagnostics**: `asm_pass` sets/clears the active node per statement; the trace hook emits
  call notes inner→outer (`EX015`) followed by definition notes outer→inner (`PP105`) without
  remapping pool coordinates; it defers when a `%line` mark carries macro metadata.
- **Listing/debug**: `render_listing` adds the `#`-prefixed chain only as a fallback to `%line`
  metadata; `lang_ir_debug_line` is the single resolver for both DWARF and CodeView line rows,
  returning the outermost call line for macro-expanded statements.

### 3. Compatibility and Impact

- `--frontend=asm` / `--frontend=preproc`, `--emit-asm`, `-M`, CLI options, diagnostic code
  allocation (`src/diag_codes.def` unchanged), and non-`-g` object bytes are unchanged.
- Pure `lang` macro-expanded statements change as follows (intended per ADR-0242): assembly-stage
  diagnostics gain `EX015`/`PP105` notes; `-l` rows gain `; <- #...` chains; `-g` line rows map
  to the outermost invocation line; statements in cross-file/`#import`ed macros are attributed
  to the defining file.
- Mixed `%line` + native `#macro` input keeps `%line` metadata authoritative; pool data is fallback
  only. Existing `%line` tests/goldens must stay unchanged.

### 4. Rejected Alternatives

See ADR-0242 §3: transient `Exec.stack` only (lost after exec), per-statement chain strings
(bloat/underspecified), textual `%line` round-trip (lifetime and module-boundary violation),
line-lookup side maps (ambiguous for repeated invocations), NASM-style primary-location move
(diverges from existing exec diagnostics), DWARF `.debug_macro`/CodeView macro records (deferred),
and concatenating both chains in mixed input (contradictions/duplicates).

### 5. Verification

- **Red phase (TDD)**: add failing unit checks in `test_lang_exec` (pool nodes/fields/`exp_id`),
  `test_lang_asm` (listing chain format/cap), and `TestLangMacroExpansionChain` in
  `tests/unit_tests.py` (asm `EX015`/`PP105` notes, cross-file attribution, listing chain,
  ELF/CodeView line rows) before implementation; record failure counts.
- **Expected values**: hand-derived positions from the test sources; existing `%line` PP105 /
  listing-chain expectations as format reference; existing DWARF/CodeView row decoders in
  `tests/unit_tests.py`.
- **Gates**: `test_lang_exec`, `test_lang_asm`, `python tests/unit_tests.py`, Debug and Release
  `ctest -E "^web_demo_smoke$"`, `python tests/check_docs.py`, `python tests/doc_version.py --check`,
  `python tools/gen_ai_index.py --check`, `python tools/check_context_budget.py`,
  `python tools/format.py --check`, `git diff --check`.

## Whitelist

- `src/lang_ir.h`
- `src/lang_ir.c`
- `src/lang_exec_internal.h`
- `src/lang_exec.c`
- `src/lang_exec_macro.c`
- `src/lang_asm.c`
- `src/lang_asm_output.c`
- `src/dwarf.h`
- `src/dwarf.c`
- `src/codeview.h`
- `src/codeview.c`
- `src/lang_run.c`
- `tests/unit/test_lang_exec.c`
- `tests/unit/test_lang_asm.c`
- `tests/unit_tests.py`
- `docs/adr/0242-lang-macro-expansion-chain.md`
- `docs/adr/README.md`
- `docs/syntax-v0.1.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-386-p27-m2-lang-macro-expansion-chain.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/`

## Explicitly Forbidden

- Hand-editing generated artifacts (`docs/diagnostics.md`, `src/diag_codes_table.h`,
  `docs/test-cases.md`, indexes) instead of regenerating.
- Changing `--frontend=asm` / `--frontend=preproc` behavior or diagnostic code allocation.
- Committing generated binary outputs or skipping pre-commit hooks.

## Test Plan

- Tests added/modified: `tests/unit/test_lang_exec.c`, `tests/unit/test_lang_asm.c`,
  `tests/unit_tests.py` (`TestLangMacroExpansionChain`).
- Red-phase commands: `build/tests/unit/Debug/test_lang_exec.exe`,
  `build/tests/unit/Debug/test_lang_asm.exe`,
  `python tests/unit_tests.py -k TestLangMacroExpansionChain` before implementation; record
  failing case names and counts.
- Failure paths: missing/non-existent pool nodes, shared `exp_id` for nested statements,
  cross-file definition file attribution, `EX015`/`PP105` ordering, 8-level listing cap,
  `%line` precedence, `#expr` non-recording.

## Acceptance

- [x] Red phase: tests written first and seen failing (record command + failure count)
- [x] Green phase: relevant tests all green (record command + pass count)
- [x] Full verification per `AGENTS.md` §2.2 (language behavior → Debug/Release ctest)
- [x] Generated artifacts regenerated and passing check scripts
- [x] Controlled docs bumped (one `+0.1` round)
- [x] Commit message has type prefix and number anchor
- [x] No new compiler warnings

## Documents to Sync

- [x] `docs/development-status.md` (snapshot)
- [x] `docs/development-log.md` (chronicle entry)
- [x] `docs/syntax-v0.1.md`, `docs/plan/roadmap.md`, `docs/adr/README.md`
- [x] `.ai/sessions/`, `.ai/task-cards/INDEX.md`

## Actual Changes / Deviations (fill in when done)

- **Red phase**: `test_lang_exec` 2/174 checks failed (`exp_pool.n`, node parent chain);
  `test_lang_asm` 5/14899 checks failed (native listing chains missing); `TestLangMacroExpansionChain`
  3/4 tests failed (asm-stage `EX015`/`PP105` notes, cross-file macro attribution, `-l` chain);
  ELF/Mach-O/Win inherited line-row tests 3/3 and Win64 CodeView row test 1/1 failed with rows
  `[2, 7]` instead of `[6, 7]`; `--emit-asm` regression passed.
- **Green phase**: `test_lang_exec` **174** (150 → 174), `test_lang_asm` **14899**,
  `TestLangMacroExpansionChain` **4/4**, inherited ELF row tests **3/3**, Win64 CodeView row test
  **1/1**, full `tests/unit_tests.py` **487** (479 → 487).
- **Deviations / implementation notes**:
  - Corrected two hand-derived red expectations to the ADR-0242 contract: the C listing base row
    uses the macro-body line (source line 2, not 3); `def_col` is 2 because `LangStmt` records the
    `macro` keyword token column (`#macro` starts with `#` at column 1), matching D1's "existing
    `LangStmt` line/col".
  - No diagnostic codes added; new `EX015`/`PP105` call sites raised coverage 1543/1543 →
    **1545/1545**, and `docs/diagnostics.md` was regenerated by `gen_diag_codes.py`.
  - `relax_check_branches()` also binds the branch statement's active node around target
    evaluation so relaxation-round diagnostics carry the chain.
  - Debug emitters take `const LangIr *ir` directly (resolving through `lang_ir_debug_line`);
    spans keep raw statement lines (`tatum-dbg` contract unchanged).
