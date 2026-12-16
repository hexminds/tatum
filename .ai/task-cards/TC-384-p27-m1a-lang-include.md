---
card_id: TC-384
title: "P27-M1a: lang frontend `#include`, multi-file source attribution, and `-M` dependency output"
level: L2
status: Completed
owner: funnyddq
created: 2026-12-17
confirmed: 2026-12-17
completed: 2026-12-17
related_adr: [ADR-0241, ADR-0037, ADR-0038]
related_task: [P27-M1a]
related_inv: [INV-01, INV-05, INV-06, INV-07, INV-08]
---

# TC-384: P27-M1a — `lang` frontend `#include`, multi-file source attribution, and `-M` dependency output

## Goal

Implement the first slice of ADR-0241 (`P27-M1a`):

1. Add `#include "<path>"` AST-level fragment inclusion to `--frontend=lang` with include search order (absolute → including file's directory → `-I` dirs), `--max-include` nesting guard (default 64), and include-chain diagnostics.
2. Propagate per-statement source file paths (`LangIrStmt.file`) across `lang_exec` → `lang_asm` so errors, `-l` listings, and `-g` debug info attribute statements inside included files to the actual file.
3. Enable `-M` (`--dependencies`) on `--frontend=lang` to emit deduplicated Makefile dependency rules for `#include`d files.

## Basis

- `docs/adr/0241-lang-include-and-import.md` (D1, D2; must be `Accepted` before coding).
- `src/lang_parser.c:1043` (`parse_meta_stmt` directive dispatch).
- `src/lang_exec.c` / `src/lang_exec_internal.h` (execution context, `LangPool`, `TatumOptions`).
- `src/lang_run.c:117` (currently rejects `-M` on `lang` with `CL007`).
- `src/preproc_directive.c` (reference search order and `-M` rule formatting).

## Change Level and Rationale

L2: new language directive (`#include`) in `--frontend=lang` and CLI contract relaxation (`--frontend=lang -M` accepted instead of `CL007`). Requires `ADR-0241` to be `Accepted` and this card `Confirmed` before writing implementation code.

## Design Scheme (Required Before Coding)

### 1. Changes and Files

- `src/lang_ast.h` / `src/lang_ast.c`: add `LANG_STMT_INCLUDE` to `LangStmtKind` and `struct { const char *path; } include;` to `LangStmt.u` (raw string token text borrowed from `LangPool`).
- `src/lang_parser.c`: add `include` branch in `parse_meta_stmt()`, requiring a single double-quoted `LANG_TOK_STRING` (`"..."`) followed by statement end (`PA024` on missing/non-double-quoted path, `PA002` on trailing tokens).
- `src/lang_ir.h` / `src/lang_ir.c`: add `const char *file` to `LangIrStmt` (borrowed from `LangPool`); keep `lang_ir_push` backwards-compatible or add `lang_ir_push_at(ir, file, ...)`.
- `src/lang_exec_internal.h` / `src/lang_exec.c`:
  - Track `include_depth`, `max_include` (from `opt->max_include`, default `TATUM_DEFAULT_MAX_INCLUDE`), include stack (`IncludeFrame` for trace notes), loaded child `LangModule` list (freed on `exec` cleanup only after execution finishes — or held in `Exec` and owned until `lang_exec` returns, with `owned=true` for emitted tokens from child modules so `LangIr` never aliases freed child AST slices!), and dependency list (`deps`).
  - Resolve `#include` path (strip outer `"` verbatim with no escape decoding per ADR-0241 D1, reject empty `""` with `EX056`, probe absolute / `dir_of(ex->file)` / `opt->include_dirs`), read file, `lang_lex` → `lang_parse` into child `LangModule` sharing `ex->pool`, execute statements in current scope, and record resolved path in `deps`.
  - Report dedicated diagnostic codes for decode failure / file not found (`EX056`), include depth exceeded (`EX057`), and include-chain trace note (`EX058`).
- `src/lang_run.c`:
  - Remove `CL007` rejection of `opt->emit_dependencies` on `lang`; when `emit_dependencies` is set, run lex → parse → exec to collect dependencies, format Makefile rule (`<target>: <input> <deps...>`), write via `outfile_write_text`, and return without assembling.
  - Validate stdin + `-M` without `-o` (`CL007`, matching `preproc`).
- `src/lang_asm.c` / `src/lang_asm_output.c`: use `stmt->file` (when non-NULL) for diagnostics, listing `; source <file>` transitions, and `-g` line tables when no `%line` override is active.
- `src/cli_run.c`: verify `-M` + `--frontend=lang` is allowed (keep `-M` + `--frontend=asm` / `-l` mutually exclusive per ADR-0070/0072).
- `src/diag_codes.def` & `docs/diagnostics.md` (regenerated): add `PA024`, `EX056`, `EX057`, `EX058` and update `CL007` description.
- `docs/syntax-v0.1.md`, `docs/high-level-design.md`, `docs/plan/roadmap.md` (add P27), `docs/adr/README.md`, `docs/development-status.md`, `docs/development-log.md`.
- Tests: `tests/unit/test_lang_parser.c`, `tests/unit/test_lang_exec.c`, `tests/unit_tests.py` (CLI/black-box tests for `#include` and `--frontend=lang -M`), `tests/test-cases.cmake` & `docs/test-cases.md` (if new CTest entries added).

### 2. Approach

- **Memory lifetime safety (critical)**: `LangIrStmt` normally aliases AST token slices (`owned = false`, ADR-0038) when `mod` outlives `ir`. For child modules loaded inside `lang_exec`, child `LangModule`s are freed before `lang_exec` returns, so any `LangIrStmt` emitted while `include_depth > 0` MUST set `owned = true` (deep-copying the `LangTok` array while strings remain interned in the shared `LangPool`). This guarantees zero dangling pointers with minimal overhead and no API break to `lang_exec()`.
- **Lex options propagation**: child files inherit the same `LangLexOptions` (`meta_prefix`, `syntax`) from `TatumOptions`.
- **Error non-cascading**: if a child file fails lexing or parsing, `lang_exec` reports the failure with an `EX058` include-chain note and stops expanding that branch cleanly.

### 3. Compatibility & Impact

- Existing single-file `--frontend=lang` programs: 100% unchanged bytes and diagnostics.
- `--frontend=preproc` and `--frontend=asm` (including NASM/MASM dialects): completely untouched.
- Existing CLI tests that asserted `tatum --frontend=lang -M` fails with `CL007` (if any in `tests/unit_tests.py`): must be updated to verify the new `-M` dependency output contract, and documented in ADR-0241.

### 4. Rejected Alternative

Holding all child `LangModule`s in `LangIr` so child statements could keep `owned = false` slice aliasing was rejected: it would couple `LangIr` lifetime and headers to `LangAst`, violating the one-way dependency `lang_ir` ← `lang_exec` (`docs/high-level-design.md` §1). Deep-copying only the `LangTok` array (`owned = true`) for included files keeps module boundaries completely clean.

### 5. Verification

1. **Red phase (TDD)**: add failing unit tests in `test_lang_parser.c` (`#include "a.tasm"`, missing path `PA024`) and `test_lang_exec.c` (basic include, relative path, `-I` search, nested include, `--max-include` cycle `EX057`, missing file `EX056`, shared scope `#const`/`#macro` across include) before writing implementation.
2. **Expected values**: assemble a multi-file `lang` program (`main.tasm` `#include`s `defs.tasm` + `table.tasm`) and verify exact output bytes (hand-derived x86-64 encodings + data bytes), exact child filename/line in assembly error diagnostics and `-l` listing, and exact `-M` Makefile dependency output.
3. **Full gates**: run `test_lang_parser`, `test_lang_exec`, `test_lang_asm`, `tests/unit_tests.py`, full Debug & Release `ctest -E "^web_demo_smoke$"`, `python tests/gen_diag_codes.py --check`, and all pre-commit doc/format gates.

## Whitelist

- `src/lang_ast.h`
- `src/lang_ast.c`
- `src/lang_parser.c`
- `src/lang_ir.h`
- `src/lang_ir.c`
- `src/lang_exec_internal.h`
- `src/lang_exec.c`
- `src/lang_run.c`
- `src/lang_asm.c`
- `src/lang_asm_output.c`
- `src/cli_run.c`
- `src/diag_codes.def`
- `tests/unit/test_lang_parser.c`
- `tests/unit/test_lang_exec.c`
- `tests/unit_tests.py`
- `docs/adr/0241-lang-include-and-import.md`
- `docs/adr/README.md`
- `docs/diagnostics.md`
- `docs/syntax-v0.1.md`
- `docs/high-level-design.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-384-p27-m1a-lang-include.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/`

## Deviations / Actual Changes

- Child-module lifetime safety: stored loaded child `LangModule`s in `Exec.children` until
  `lang_exec` finishes (so `#macro`/`#expr` defined in an `#include`d file remain valid when
  invoked later in the parent file), and disabled ADR-0038 slice aliasing whenever
  `ex->n_children > 0` so `LangIr` never borrows tokens from freed child modules.
- Stdin + `-M` without `-o` already reports `CL008` in `cli_args.c`; aligned `lang_run.c`,
  `ADR-0241 D2`, and `TestLangIncludeAndDeps` to `CL008` instead of introducing a duplicate
  `CL007` check in `cli_run.c`.
- Updated `tests/golden/CMakeLists.txt` (`golden_lang_cli_dependencies`), `tests/test-cases.cmake`,
  `docs/test-cases.md`, and generated `src/diag_codes_table.h` (added to scope alongside
  `docs/diagnostics.md`).
