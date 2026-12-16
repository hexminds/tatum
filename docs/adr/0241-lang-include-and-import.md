---
title: "Lang frontend multi-file inclusion: `#include` fragment embedding and `#import` compile-time namespaces (L2)"
adr_id: ADR-0241
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-17
category: decision
source_of_truth: true
---

# ADR-0241 Lang frontend multi-file inclusion: `#include` fragment embedding and `#import` compile-time namespaces (L2)

- **Status**: Accepted (2026-12-17, approved by user along with TC-384 and per-batch commit authorization).
- **Date**: 2026-12-17
- **Scope**: `--frontend=lang` (`src/lang_lexer.*`, `src/lang_ast.*`, `src/lang_parser.c`, `src/lang_exec*.c`, `src/lang_ir.*`, `src/lang_run.c`, `src/diag_codes.def`, `tools/lexer-dfa.json`, `docs/syntax-v0.1.md`, `docs/keywords.md`). Does not change `--frontend=preproc` or `--syntax=nasm`/`masm` compatibility semantics.
- **Related**: `docs/syntax-v0.1.md` §2/§4/§9.5, `docs/high-level-design.md` §1, ADR-0006 (dual front ends), ADR-0037 (text interning), ADR-0038 (slice aliasing), ADR-0049 (lang macro boundaries), `matum` ADR-0016 / ADR-0017 (`::` static qualifier convention).

## 1. Background and problem

`--frontend=lang` currently supports only single-file compilation (`src/lang_parser.c` and `src/lang_exec.c` have no file-inclusion directive, and `src/lang_run.c` rejects `-M` with `CL007`). Multi-file assembly projects must therefore fall back to `--frontend=asm` (`preproc` → `lang`) using NASM-style `%include`, which introduces two architectural problems:

1. **Fragment pasting vs. declaration sharing are conflated**: traditional `%include` / C `#include` dumps everything into the caller's global scope, requiring manual `#ifndef` include guards, risking `#const`/`#macro` name collisions, and allowing an included file to accidentally emit instructions into the wrong `section`.
2. **Ecosystem alignment with `matum` without over-engineering the assembler**: `matum` adopts a four-layer Package/Module/Namespace/Symbol model with `::` as the static qualifier (`matum` ADR-0016/0017), while also preserving NASM/MASM/Tatum backend interchangeability. An assembler must NOT introduce Package manifests or black-box symbol mangling (ABI symbol names must remain exact), yet human-authored `--frontend=lang` sources still need clean compile-time namespace isolation and multi-file organization.

## 2. Decision

Introduce **two orthogonal `#`-prefixed inclusion directives** in `--frontend=lang`, implemented in two incremental slices (**P27-M1a** and **P27-M1b**):

### D1 `#include "path"` — explicit AST-level fragment embedding (P27-M1a)

- **Syntax & quotes**: `#include "<path>"` followed by statement end. Only **double-quoted** string literals (`"..."`) are accepted (single quotes `'...'` and backticks `` `...` `` are rejected with `PA024`; trailing tokens report `PA002`). The raw path inside `"..."` is used verbatim (no escape decoding, matching `docs/syntax-v0.1.md` §2.4 where `"..."` processes no escapes). An empty path `""` reports `EX056`.
- **Search order**: probe absolute paths directly (`/` prefix, or `<drive>:/` / `<drive>:\` on Windows); for relative paths, probe `dir_of(current_file)` first, then `-I` search directories (`TatumOptions.include_dirs`) in CLI order — identical to `preproc`.
- **Execution & lifetime**: the resolved file is independently lexed (`lang_lex`) and parsed (`lang_parse`) sharing the same `LangPool` (ADR-0037) and inheriting `LangLexOptions` (`meta_prefix`, `syntax`), then executed in the **current scope** and **current section** position. Because child `LangModule`s are freed before `lang_exec` returns, any `LangIrStmt` emitted while `include_depth > 0` MUST copy its `LangTok` array (`owned = true`, strings still borrowed from `LangPool`), avoiding dangling slice aliases (ADR-0038).
- **Non-idempotent & depth guard**: a file may be `#include`d multiple times at different positions (e.g. data tables or repeated templates). Nesting is bounded by `--max-include` (`TatumOptions.max_include`, default `TATUM_DEFAULT_MAX_INCLUDE = 64`); exceeding it reports `EX057` with `EX058` include-chain notes.
- **Source attribution**: child files execute with their resolved path (interned in `LangPool`) as `ex->file`. `LangIrStmt` carries `const char *file` (borrowed from `LangPool`) so `lang_asm` diagnostics, `--list` `; source <file>` transitions, and `-g` line tables attribute statements to the actual source file.

### D2 `--frontend=lang -M` dependency emission (P27-M1a)

- Lift the `CL007` rejection of `-M` (`--dependencies`) on `--frontend=lang` (stdin + `-M` without `-o` still reports `CL008`, matching `preproc`; `-M` remains mutually exclusive with `-l`, `--emit-asm`, `--dump-tokens`, and `--frontend=asm` per ADR-0070/0072).
- Execution & format: run `lang_lex` → `lang_parse` → `lang_exec` to collect dependencies (starting with the input file, then every resolved `#include` / `#import` path deduplicated by exact string in first-appearance order), format the Makefile rule `<target>: <dep1> <dep2> ...\n`, write via `outfile_write_text`, and skip assembly.
- Escaping and default target match `src/preproc_dep.c` byte-for-byte: `\` → `/`, escape spaces (`\ `), `#` (`\#`), `$` (`$$`), and non-drive `:` (`\:`); when `-o` is absent, default target is `<basename-without-last-ext>.o`.

### D3 `#import "path" [as alias]` — idempotent, declaration-only compile-time namespace import (P27-M1b)

#### D3.1 Syntax, `::` token, and canonical deduplication key
- **Syntax**: `#import "<path>" [as <ident>]` (double-quoted path, same quote/empty-path rules as D1; `as` must be followed by a single `LANG_TOK_IDENT`, otherwise `PA025`). When `as <ident>` is omitted, the default alias is the filename stem (after stripping directory and last extension); if the stem is not a valid ASCII identifier (`[A-Za-z_][A-Za-z0-9_]*`), report `EX059`.
- **Tokenization**: add `LANG_TOK_SCOPE` (`::`) to `tools/lexer-dfa.json` and `src/lang_lexer.c` (longest match ahead of single `:`). `::` is currently unused in `lang`, avoiding all conflicts with local labels (`.loop`), member access (`.`), labels (`foo:`), and parameter annotations (`x: ident`), while matching `matum` ADR-0017.
- **Canonical deduplication key (pure C11, cross-platform)**:
  - Each `#import` resolves its file using D1's search order, then builds a canonical key: normalize `\` to `/`, lexically collapse `.` and `..` segments against the absolute/working path (`_fullpath` on `_WIN32`, `realpath` on POSIX when available, lexical fallback otherwise), and on `_WIN32` ASCII-lowercase the key.
  - The original resolved path is preserved for diagnostics, listings, and `-M`.
  - If the canonical key is currently on the active `#import` stack, report cyclic import (`EX060`) with `EX058` chain notes.
  - If the canonical key was already imported in this translation unit, reuse its cached read-only namespace without re-parsing or re-executing the file (idempotent / include-once).

#### D3.2 Declaration-only guardrail (exact allowlist / denylist)
An `#import`ed file executes in an isolated module scope and **must not emit machine-code bytes, data bytes, or section/mode state changes**:

- **Allowed**:
  - Compile-time meta-statements: `#const`, `#var` (private to import-time execution, never exported), `#expr`, `#macro`, `#local` (inside `#macro`), `#if`/`#elseif`/`#else`, `#while`/`#repeat`/`#for` (`#break`/`#continue`/`#return`), `#import` (nested), and `#include` (subject to the same guardrail).
  - Pure declarative assembly statements (`LANG_STMT_RAW` with no byte/section side effects): `extern ...`, `type ...`, and `<ident> equ <expr>`. These declarative statements are emitted into `LangIr` once (on first load of that canonical path).
- **Disallowed** (reported with `EX061` at the offending statement):
  - Any instruction, label definition, data/space directive (`db`/`dw`/`dd`/`dq`/`dt`/`do`/`float`/`double`/`resb`/`resw`/`resd`/`resq`/`align`/`alignb`/`times`), `section`, `org`, `bits`, `cpu`, `global`, `default`.

#### D3.3 Namespace scoping, collisions, non-transitivity, and lexical closure
- **Binding scope**: `#import "p" as a` binds alias `a` in the **current lexical scope** (top-level `#import` binds at module top scope; `#if (WIN64) { #import "win64.tasm" as os }` binds `os` inside that `{}` block).
- **Collision rule**: binding an alias whose name already exists as an alias, `#const`, `#var`, `#expr`, or `#macro` in the **same scope** reports `EX062`. An inner `{}` block may shadow an outer alias (consistent with `#const`/`#var`).
- **Exports & non-transitivity**: only `#const`, `#expr`, and `#macro` defined directly at the imported file's top scope are visible through `alias::NAME` / `alias::macro(...)`. `#var` is private. Nested `#import`s inside the imported file are **not transitively re-exported** (`a::b::X` is rejected with `EX063`).
- **Lexical closure for imported `#expr` and `#macro`**: each `MacroDef` and `ExprDef` retains a pointer to its **defining file's top scope** (`Scope *home_scope`, kept alive in `Exec`'s imported-module table until `lang_exec` returns). When the importer calls `alias::m(...)` or `alias::f(...)`, the call frame's parent scope is `home_scope` rather than the importer's global scope, so `alias::m` resolves its own file's `#const`/`#expr`/`#macro` and own `#import` aliases without requiring self-qualification.

### D4 Scope boundaries preserved

- `--frontend=preproc` and `--syntax=nasm`/`masm`/`asm86` are completely unchanged; `lang` directives (`#include`/`#import`/`::`) are never leaked into NASM/MASM dialect contracts.
- No Package manifests, no Module visibility modifiers, and no assembly symbol mangling are introduced.
- Selective import (`#import "path" { A, B }`) is deferred to a future additive L2 ADR (syntax is conflict-free with D3).

### D5 Diagnostic code allocation (`src/diag_codes.def`)

| Code | Level | Slice | Condition |
| --- | --- | --- | --- |
| `PA024` | error | M1a | `#include` / `#import` missing or non-double-quoted path string |
| `PA025` | error | M1b | `#import ... as` missing identifier alias or unexpected token |
| `EX056` | error | M1a | `#include` / `#import` file not found, unreadable, or empty path |
| `EX057` | error | M1a | `#include` nesting depth exceeds `--max-include` |
| `EX058` | note | M1a | Include / import traceback note (`included from <file>:<line>` / `imported from <file>:<line>`) |
| `EX059` | error | M1b | `#import` default alias derived from filename stem is not a valid identifier |
| `EX060` | error | M1b | Cyclic `#import` detected |
| `EX061` | error | M1b | Disallowed non-declarative statement inside `#import`ed file |
| `EX062` | error | M1b | `#import` alias collides with an existing name in the same scope |
| `EX063` | error | M1b | Unknown namespace alias, unknown member in `alias::NAME`, or transitive `a::b::X` access |

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Textual concatenation before `lang_lex` | Destroys per-file line numbers, comment/block boundaries, and AST-level diagnostics |
| Bare `import` without `#` prefix | Breaks `lang`'s clean `#`-for-meta / bare-for-assembly boundary, complicates `#if (...) { #import ... }` conditional imports, and requires context-sensitive lookahead to avoid clashing with `import:` labels or `extern import` |
| `$import` prefix | `$` is already occupied by current-address `$`, section base `$$`, NASM hex `$1234`, and ASM86 `$TITLE` |
| Directory-free `#namespace` with auto-scanning | Requires multi-file CLI inputs or directory scanning/manifests, breaking single-command zero-config `tatum main.tasm` |
| Full Package/Module system with symbol mangling | Violates assembler ABI transparency (exact linker symbol names) and `INV-05` zero-dependency simplicity |

## 4. Consequences

**Positive**

- `--frontend=lang` becomes viable for real multi-file assembly projects with accurate per-file diagnostics, listings, debug info, and `-M` dependency generation.
- `#import` eliminates `#ifndef` include guards, prevents `#const`/`#macro` global pollution, and aligns `alias::NAME` with `matum` ADR-0017.
- Splitting into M1a (`#include` + multi-file infrastructure + `-M`) and M1b (`::` + `#import`) keeps each batch small, testable, and independently verifiable, and all edge cases are pinned so any contributor can implement either slice without ambiguity.

**Negative**

- `#import` locates files by path string (resolved via current dir / `-I`), so moving a file requires updating the `#import` path line (though body references `alias::...` remain unchanged).
- `LangIrStmt` grows by one pointer (`const char *file`) and `lang_exec` gains file-I/O responsibility (previously pure in-memory AST execution).
- Adding `LANG_TOK_SCOPE` (`::`) in M1b touches `tools/lexer-dfa.json` and requires regenerating lexer DFA docs/JS and passing `check_lexer_dfa.py` + `lexer_dfa_diff`.

## 5. Review triggers

- Repeated real-world demand for `#import "path" { A, B }` selective unqualified imports → open an additive L2 ADR.
- If a multi-file `lang` project exceeds single-command path-based `#import` ergonomics and requires a dedicated namespace index → re-evaluate directory-free `#namespace` mapping.
- If `lang` is embedded in a sandboxed environment where filesystem reads during `lang_exec` must be intercepted → add a virtual file-loader callback to `TatumOptions`.

## 6. Basis

- `docs/syntax-v0.1.md` §2.1, §2.4, §2.5, §9.5
- `src/lang_parser.c` (`parse_meta_stmt`), `src/lang_exec.c`, `src/lang_run.c` (`CL007` on `-M`), `src/preproc_directive.c` (include search order), `src/preproc_dep.c` (`dep_escape` / `dep_default_target`)
- `matum/documents/adr/0016-four-layer-package-architecture.md`, `matum/documents/adr/0017-namespace-and-member-separators.md`
