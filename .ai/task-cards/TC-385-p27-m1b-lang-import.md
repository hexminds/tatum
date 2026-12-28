---
card_id: TC-385
title: "P27-M1b: lang `#import` isolated compile-time namespaces, `::` scope token, and declaration-only guardrail"
level: L2
status: Done
owner: funnyddq
created: 2026-12-17
completed: 2026-12-17
confirmed: 2026-12-17
related_adr: [ADR-0241, ADR-0037, ADR-0038]
related_task: [P27-M1b]
related_inv: [INV-01, INV-05, INV-06, INV-08]
---

# TC-385: P27-M1b — `#import "<path>" [as <alias>]` and `::` static namespaces

## Goal

Implement ADR-0241 D3 (P27-M1b) on top of TC-384's multi-file `lang` infrastructure:

1. Add `LANG_TOK_SCOPE` (`::`) to `src/lang_lexer.c` and `tools/lexer-dfa.json`, regenerating the
   DFA artifacts (`docs/web/js/lexer-dfa.js`, `tests/lexer_diff/corpus.json`, `docs/img/lexer-dfa.svg`,
   and the AUTOGEN block in `docs/syntax-v0.1.md`).
2. Parse and execute `#import "<path>" [as <ident>]` in `--frontend=lang`: idempotent canonical-path
   cache, cycle detection (`EX060`), default alias from filename stem (`EX059`), isolated module scope,
   declaration-only guardrail (`EX061`), alias collision check (`EX062`), non-transitive namespace
   lookup (`EX063`), and `home_scope` lexical closure for exported `#expr` / `#macro`.
3. Make `#import`d files contribute to `-M` dependency output (deduplicated resolved paths).

## Basis

- `docs/adr/0241-lang-include-and-import.md` D3, D5 (Accepted 2026-12-17; covers M1b).
- `docs/syntax-v0.1.md` §2.4/§2.5 (lexing), §9.5 (CLI/output).
- `src/lang_lexer.c` (`match_two_char`, `scan_source`), `src/lang_parser.c` (`parse_meta_stmt`,
  `parse_atom`), `src/lang_exec.c` (`exec_include`, `exec_raw`), `src/lang_exec_macro.c`
  (`call_macro`, `register_macro`), `src/lang_exec_expr.c` (`eval_call`), `src/lang_exec_value.c`.
- TC-384 (`src/lang_exec.c` include path resolution, `LangIr.deps`, `LangIrStmt.file`).

## Change Level and Rationale

L2: new language directive (`#import`), new token kind (`SCOPE`), new namespace lookup semantics, and
new diagnostics. Covered by Accepted `ADR-0241` D3/D5; commit authorized by the approved P27 plan
(roadmap §17: each batch ends with its own commit).

## Design Scheme (Required Before Coding)

### 1. Changes and Files

- `src/lang_lexer.h` / `src/lang_lexer.c`: add `LANG_TOK_SCOPE` to `LangTokKind` and token dump name
  `SCOPE`; scan `::` in `match_two_char` ahead of single `:` (which stays `PUNCT`).
- `tools/lexer-dfa.json` / `tools/gen_lexer_dfa.py`: add `colon` class, `COLON` state, and the
  longest-match transitions (`START -> COLON on colon`, `COLON -> START on colon emit SCOPE`,
  `COLON -> START on else peek emit PUNCT`). Regenerate the four artifacts.
- `src/lang_ast.h` / `src/lang_ast.c`: add `LANG_STMT_IMPORT` with `{path, alias}` (alias NULL when
  omitted), `LANG_EXPR_SCOPE` for `alias::NAME`, and a nullable `ns` field on `LANG_EXPR_CALL`
  (plus a `chained` flag so `a::b::X`/`a::b::f()` parse and report `EX063` at execution).
- `src/lang_parser.c`: parse `#import` (double-quoted path only `PA024`; optional `as <ident>` with
  `PA025` on missing/non-ident/unexpected tokens) and qualified `alias::NAME` / `alias::f(...)`
  atoms (`PA002` on missing identifier after `::`).
- `src/lang_exec_internal.h` / `src/lang_exec_value.c`: add `ImportMod` (canonical key, resolved
  display path, isolated top `Scope`, own macro/expr lists), `LVAL_IMPORT` binding, `Scope *home_scope`
  + `ImportMod *owner` on `MacroDef`/`ExprDef`, `Exec.imports`, `Exec.cur_mod`, `Exec.loading_import`,
  `IncludeFrame.canon/is_import`, and local-scope lookup helper for collision checks.
- `src/lang_exec.c`: implement `exec_import` (resolve with the shared search order, canonical key via
  `_fullpath`/`realpath` + lexical fallback, cycle check on the active import stack `EX060`, cache
  reuse, module load in an isolated scope, declarative-only guardrail `EX061`, alias binding with
  collision `EX062`, `EX056`/`EX057`/`EX058`/`EX059` paths, `-M` dep recording), qualified statement
  macro calls, and `exec_trace` import-chain wording.
- `src/lang_exec_macro.c` / `src/lang_exec_expr.c`: resolve unqualified macros/exprs in `cur_mod`'s
  lists (primary file keeps `ex->macros`/`ex->exprs`), bind exported calls with `home_scope` as the
  frame parent, evaluate qualified calls `alias::f(...)` / `alias::CONST`, reject transitive access
  and non-exported members with `EX063`.
- `src/diag_codes.def` + regenerated `src/diag_codes_table.h`/`docs/diagnostics.md`: add `PA025`,
  `EX059`, `EX060`, `EX061`, `EX062`, `EX063`.
- Tests: `tests/unit/test_lang_lexer.c` (`::` token), `tests/unit/test_lang_parser.c` (`#import` and
  qualified atoms), `tests/unit/test_lang_exec.c` (in-memory failures for qualified syntax),
  `tests/unit_tests.py` (CLI black-box `TestLangImportNamespaces` covering exports, guardrail,
  collisions, cycles, clamping, `-M`).
- Docs: `docs/syntax-v0.1.md`, `docs/plan/roadmap.md`, `docs/development-status.md`,
  `docs/development-log.md`; `.ai/task-cards/`, `.ai/sessions/`, `.ai/handoff-practices.md`.

### 2. Approach

- **Module model**: each `#import`ed file gets a heap-allocated `ImportMod` with a parentless top
  `Scope` and its own macro/expr definition lists. During module load `ex->cur_mod` points to it so
  unqualified name resolution (`find_macro`/`find_expr`/`defined`) uses the module's own definitions
  and scope; the primary file keeps the existing `ex->macros`/`ex->exprs` and `ex->global`.
- **Lexical closure**: `MacroDef`/`ExprDef` store `home_scope` (the defining file's top scope) and
  `owner`; argument binding/evaluation happens in the caller context, then `cur_mod` switches to
  `owner` and the call frame's parent is `home_scope` while the body runs.
- **Exports**: only top-scope `#const` bindings (`is_const`, integer), `#expr`, and `#macro` of the
  module are reachable via `alias::NAME`/`alias::f(...)`/`alias::m(...)`; `#var` and nested import
  aliases are private (`EX063`). `alias::X` const substitution also works inside raw assembly
  statements via `subst_tokens`.
- **Idempotence**: modules are cached by canonical key (normalized `\`→`/`, absolute/lexical collapse,
  ASCII-lowercased on `_WIN32`); re-importing the same canonical file reuses the cached module without
  re-parsing/re-executing, and rebinding the same alias in the same scope to the same module is a
  no-op; a different module under an occupied alias is `EX062`. An active import with the same
  canonical key is `EX060` (with `EX058` import-chain notes).
- **Guardrail**: while loading a module (`loading_import`), raw statements are allowed only if they
  start with `extern`, `type`, or `<ident> equ`; everything else reports `EX061` at the offending
  statement. Macro bodies invoked later by the importer run with `loading_import` off (their code
  emission is the importer's own responsibility). Allowed declarative statements enter `LangIr` once
  with the module file attribution.
- **`-M`**: every resolved `#import` path is added to `LangIr.deps` through `lang_ir_add_dep`.

### 3. Compatibility & Impact

- Programs not using `#import` or `::` keep identical bytes/diagnostics: primary-file macro/expr
  resolution stays in `ex->macros`/`ex->exprs` with `home_scope == &ex->global` (existing behavior).
- `::` becomes a single `SCOPE` token instead of two `PUNCT` `:` tokens; existing sources/tests do
  not use `::`, and single `:` is unchanged. `--dump-tokens` gains `SCOPE` as a kind.
- `docs/syntax-v0.1.md` §2.5 AUTOGEN tables, DFA JS/SVG/corpus change with the new state; the
  `lexer_dfa_gen` / `lexer_dfa_diff` tests are updated by regenerating from the data source.

### 4. Rejected Alternatives

- Storing imported macros/exprs in the existing global lists and resolving `alias::m` by name
  rewriting alone: breaks lexical closure and module isolation (an imported `#macro` would shadow
  or collide with the importer's names, and exported macros could not see their own file's private
  constants without self-qualification).
- Treating `::` as two `:` punctuation tokens and recognizing pairs in the parser: contradicts
  ADR-0241 D3.1 (`LANG_TOK_SCOPE`), complicates lookahead across layers, and leaves DFA/JS models
  out of sync with the C lexer.

### 5. Verification

- **Red phase (TDD)**: add parser/lexer unit checks first (`#import` forms, `PA025`, `::` token) and
  the `TestLangImportNamespaces` CLI class; observe failures before implementation.
- **Expected values**: hand-derived `bin`/`text` bytes for `#import` exports and macro expansion
  (e.g. `os::VAL = 0x2A` emitted via `db`), exact `-M` rule including imported deps, exact diagnostic
  codes (`PA024`, `PA025`, `EX056`, `EX057`, `EX058`, `EX059`, `EX060`, `EX061`, `EX062`, `EX063`).
- **Gates**: `python tests/check_lexer_dfa.py`, `lexer_dfa_diff` (Node), `python
  tests/gen_diag_codes.py --check`, unit binaries `test_lang_lexer`/`test_lang_parser`/
  `test_lang_exec`, `tests/unit_tests.py`, Debug & Release `ctest -E "^web_demo_smoke$"`, and all
  pre-commit document/format gates.

## Whitelist

- `src/lang_lexer.h`
- `src/lang_lexer.c`
- `tools/lexer-dfa.json`
- `tools/gen_lexer_dfa.py`
- `docs/web/js/lexer-dfa.js`
- `tests/lexer_diff/corpus.json`
- `docs/img/lexer-dfa.svg`
- `src/lang_ast.h`
- `src/lang_ast.c`
- `src/lang_parser.c`
- `src/lang_exec_internal.h`
- `src/lang_exec.c`
- `src/lang_exec_value.c`
- `src/lang_exec_macro.c`
- `src/lang_exec_expr.c`
- `src/diag_codes.def`
- `src/diag_codes_table.h`
- `tests/unit/test_lang_lexer.c`
- `tests/unit/test_lang_parser.c`
- `tests/unit/test_lang_exec.c`
- `tests/unit_tests.py`
- `docs/diagnostics.md`
- `docs/syntax-v0.1.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-385-p27-m1b-lang-import.md`
- `.ai/task-cards/INDEX.md`
- `.ai/handoff-practices.md`
- `.ai/sessions/`

## Explicitly Forbidden

- Hand-editing generated artifacts (`docs/web/js/lexer-dfa.js`, `tests/lexer_diff/corpus.json`,
  `docs/img/lexer-dfa.svg`, `src/diag_codes_table.h`, `docs/diagnostics.md`) instead of regenerating.
- Changing `--frontend=preproc` / NASM / MASM behavior beyond the new `SCOPE` token.
- Committing generated binary outputs or skipping pre-commit hooks.

## Test Plan

- Added/modified: `test_lang_lexer.c`, `test_lang_parser.c`, `TestLangImportNamespaces` in
  `tests/unit_tests.py`.
- Red-phase command: run unit binary + `python tests/unit_tests.py -k TestLangImportNamespaces`
  before implementation and record failing counts.
- Failure paths: `PA024`/`PA025`, `EX056`, `EX057`, `EX059`, `EX060`, `EX061`, `EX062`, `EX063`.

## Acceptance

- [x] Red phase: tests written first and seen failing (record command + failure count)
- [x] Green phase: relevant tests all green (record command + pass count)
- [x] Full verification per `AGENTS.md` §2.2 (new token kind = lexer DFA + C/JS diff; language
      behavior = Debug/Release ctest)
- [x] Generated artifacts regenerated and passing check scripts
- [x] Controlled docs bumped (one `+0.1` round)
- [x] Commit message has type prefix and number anchor
- [x] No new compiler warnings

## Documents to Sync

- [x] `docs/development-status.md` (snapshot)
- [x] `docs/development-log.md` (chronicle entry)
- [x] `docs/syntax-v0.1.md`, `docs/plan/roadmap.md`, `docs/diagnostics.md` (generated)

## Actual Changes / Deviations (fill in when done)

- **Red phase**: `test_lang_lexer` 13/330 checks failed (no `SCOPE` token); `test_lang_parser`
  failed at `CHECK(imp.n == 1)` and aborted (rc=139) on the newly added `#import` cases;
  `python tests/unit_tests.py -k TestLangImportNamespaces` failed all 5 tests (12 assertion
  failures, `PA022: unknown directive 'import'`).
- **Green phase**: `test_lang_lexer` 330 checks (311 → 330), `test_lang_parser` 322 checks
  (271 → 322), `test_lang_exec` 150 checks, `TestLangImportNamespaces` 5/5, full
  `tests/unit_tests.py` 479 tests (474 → 479); `python tests/check_lexer_dfa.py` OK;
  `python tests/gen_diag_codes.py --check` OK (578 codes, 1543/1543 coverage); Debug and Release
  `ctest -E "^web_demo_smoke$"` 308/308 each (2 skipped external-toolchain cases); build logs
  contain only the pre-existing `preproc_masm.c` C4100 warning.
- **Deviations / implementation notes**:
  - `db alias::expr(...)` is not added: normal statements do not evaluate macro-layer `#expr`
    calls (§8.2), so `alias::NAME` in a raw statement resolves exported `#const` only; exported
    `#expr` is invoked in macro-layer expressions (`#const v = os::twice(3)`) and exported
    `#macro` as a statement / macro call. Tests follow this contract.
  - `equ` declarations in an imported file are attributed to that file (existing per-statement
    `LangIrStmt.file` contract) and are not cross-file symbols for the importer; declarative
    retention is verified via `--syntax=nasm --emit-asm`, and an `equ`-only file's own use is
    verified through its emitted byte.
  - Raw-statement AST slice aliasing (ADR-0038) now additionally requires `ex->n_imports == 0`
    in `exec_raw`; otherwise `--emit-asm` after `#import` could retain a slice pointing into a
    freed `ImportMod` AST.
  - `src/diag_codes.def` reworded `EX057` to cover `#import` nesting and added `PA025` /
    `EX059`–`EX063`; regenerated table and `docs/diagnostics.md` (`src/diag_codes_table.h`).
  - `tests/unit/test_lang_exec.c` was whitelisted but needed no change: namespace execution is
    covered end-to-end by `TestLangImportNamespaces`.
  - Status snapshot numbers were measured this round and refreshed where previously stale:
    `test_lang_lexer` 311 → 330, `test_lang_parser` 271 → 322, `tatum` black box 461 → 479
    (actual suite total was 474 before adding 5 cases), lexer differential corpus 100 → 107.
  - `docs/zh-Hans/` was not edited (generated translation mirror per `AGENTS.md`).
