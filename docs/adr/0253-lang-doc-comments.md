---
title: "Add Javadoc-style documentation comments to the lang frontend (L2)"
adr_id: ADR-0253
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-20
category: decision
source_of_truth: false
---

# ADR-0253 Add Javadoc-style documentation comments to the lang frontend (L2)

- **Status**: Accepted (2026-12-20)
- **Date**: 2026-12-20
- **Scope**: lang frontend only — `src/lang_lexer.{c,h}`, new `src/lang_doc.{c,h}`,
  `src/lang_run.c`, `src/cli_args.c`, `src/cli_run.c`, `src/cli_internal.h`,
  `include/tatum/tatum.h`, `src/CMakeLists.txt`, `src/diag_codes.def`.
- **Related**: `docs/syntax-v0.1.md` §2.2 / §4.1–§4.4 / §9.1, `docs/high-level-design.md` §2,
  `AGENTS.md` §2.1 / §5, `docs/process/change-control.md` §1, INV-05, INV-08, ADR-0003.
  Accepted by explicit user confirmation on 2026-12-20 per [`README.md`](README.md) §2.

## 1. Background and problem

The lang frontend discards every comment. There is no way to turn declarations written in a
`.tasm` translation unit — `#const`, `#var`, `#expr`, `#macro`, and ordinary labels — into an API
reference. Developers currently keep such descriptions outside the source, where they drift.

A Javadoc-like facility must satisfy three project-specific constraints:

1. It is **lang-only**. The preproc frontend already has its own configurable comment table
   (`;` / `;;` / `/* */` / `/** **/`); changing that table would expand scope into NASM/MASM
   dialect behaviour and the `comments` config contract.
2. Documentation comments are **not statement semantics**. Adding a token kind would change
   `--dump-tokens`, the formal DFA in `syntax-v0.1.md` §2.5, `lexer-dfa.json`, and the C/JS
   differential corpus, even though the assembler would still emit the same bytes.
3. The generator must be **tatum itself** and must use only C11 / CMake (INV-05); no new runtime
   dependency and no separate published binary.

## 2. Decision

Adopt a lexer-side-channel documentation model: the lang lexer keeps the observable token stream
byte-for-byte unchanged, but records documentation spans for a new CLI dump mode to render.

- **D1 — Syntax.** Recognize `/** … */` as a block documentation comment and `///` as a line
  documentation comment, in the lang frontend only. Ordinary `/* */` and `//` keep their current
  meaning. Both documentation forms are discarded from the token stream like any other comment.
- **D2 — Lexer side channel.** Add an optional `LangDocVec *docs` field to `LangLexOptions`
  (default `NULL`, so existing callers are unaffected). `src/lang_lexer.c` detects `///` and `/**`
  before the existing `//` and `/*` branches, records a `LangDoc` span (file, start/end line and
  column, raw inner text, block/line kind), and then consumes the comment with the existing
  newline-accounting path. Unterminated doc blocks reuse `LX002`. No token is pushed and no DFA
  transition is added.
- **D3 — Document model and binding.** A new `src/lang_doc.{c,h}` builds `LangDocItem` records
  from the spans plus the existing `LangModule` AST. Binding is adjacency by default (next
  top-level documentable statement, skipping blank lines and ordinary comments); `@target <name>`
  binds explicitly to a same-file declaration. Documentable kinds are `#const`, `#var`, `#expr`,
  `#macro`, and ordinary `name:` labels. `LangStmt` itself is not modified; the result lives in a
  separate owned `LangDocModel`, so AST lifecycle and existing tests are untouched.
- **D4 — Tags and validation.** Support `@brief`, `@param <name>[: <class>] <desc>`,
  `@return <type> <desc>`, `@type <type> <desc>`, `@clobber`, `@writes`, `@emits`, `@note`,
  `@see`, `@deprecated`, `@author`, `@version`, `@since`, `@license`, `@copyright`,
  `@commit`, `@tag`, `@branch`, `@ci`, `@todo`, `@bug`, `@warning`, `@example`, `@repo`,
  `@url`, `@issue`, `@pr`, `@workflow`, `@job`. Parameter classes are the existing `LangParamClass` names
  (`tokens` / `ident` / `value` / `stmt` / `reg` / `mem` / `imm`); `#expr` documented result types
  are `int64`, `bool`, `address` (documentation refinements, not a type system). Unknown tags are
  preserved verbatim. New non-fatal warnings: `DC001` orphan doc, `DC002` unknown parameter name
  or class mismatch, `DC003` `@return` on a declaration that has no return value (notably
  `#macro`). These are consistency checks against AST names/classes only.
- **D5 — CLI.** Add `--emit-doc <html|markdown|json>` and a corresponding additive field in
  `TatumOptions`. The mode requires `--frontend=lang` (the default), is mutually exclusive with
  `--assemble`, `--emit-asm`, `--dump-tokens`, `-E`, `--list`, `--disasm`, `--dependencies`, and
  `--format`, and does not derive an output file name. It writes to stdout unless `-o` is given.
  It returns after parsing, before execution/assembly, and does not follow `#include`.
- **D6 — Invariants.** Existing `--dump-tokens` Golden output, `lexer-dfa.json`, the website
  lexer demo, and all assembled bytes must remain byte-for-byte unchanged. The only intentional
  new observable surfaces are the `--emit-doc` output and the three `DC` warnings.
- **D7 — Out of scope.** No cross-file index, no `#include` expansion, no local-label docs, no
  macro-body docs, no enforcement of documented types in expression evaluation.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Add `LANG_TOK_DOC` as a first-class token and attach it in the parser as token-driven metadata | Changes `--dump-tokens` Golden, the §2.5 DFA tables, `lexer-dfa.json`, and the C/JS corpus for a construct that has no statement semantics; D2 gets the same source positions with none of that churn. |
| Ship a separate Python/C `tatum-doc` scanner | Duplicates the lang lexer's string, escape, and newline rules, produces weaker source positions, and contradicts the requirement that tatum itself scans the source. |
| Reuse the preproc `/** … **/` rule and make the feature cross-frontend | Touches the `comments` config table and `comment-priority` behaviour, expanding into NASM/MASM dialect parity and `--show-config` Golden churn beyond the lang-only scope. |
| Follow `#include` and document expanded declarations | Moves the feature into the executor, changes the meaning of "source API" to generated code, and would require a second decision on macro-generated names. |
| Treat `@param` / `@return` types as enforced language types | Changes expression semantics and the `LangParamClass` contract; that is a separate language-level decision, not documentation generation. |
| Emit only JSON and leave rendering to an external site tool | Adds a second artifact and leaves no direct Javadoc-like output from the compiler; the three renderers are small and share one model. |

## 4. Consequences

**Positive**

- `tatum --emit-doc html file.tasm` produces a self-contained API page from the same source that
  is assembled, with anchors for constants, variables, expressions, macros, and labels.
- Existing assembly bytes, token dumps, DFA documentation, and Golden expectations stay unchanged;
  regression risk is confined to the new mode.
- Documented parameter classes and `#expr` result types are checked against the AST, so the most
  common form of doc drift is caught at generation time.

**Negative**

- `TatumOptions` gains a public field, so library consumers must recompile (additive but
  observable).
- Three new diagnostic codes must be registered in `src/diag_codes.def` and regenerated into
  `docs/diagnostics.md`; the hard "every call site carries a code" gate is unaffected.
- Three renderers must be kept consistent with one model, and Markdown/HTML escaping must be
  tested for UTF-8 and CRLF input.
- Documentation-level checks cannot prove that a description is truthful; only names and classes
  are validated.

## 5. Review triggers

Re-open this decision when any of the following is observed:

- Two independent requests to document a declaration coming from `#include` expansion or from a
  macro-generated name (revisit D7 and the executor boundary).
- A confirmed case where adjacency binding attaches a doc block to the wrong declaration and
  `@target` is not an acceptable workaround (revisit D3).
- A second frontend asks for the same `/** … */` syntax (revisit D1 and the cross-frontend
  rejection in §3).
- A request to enforce documented types during expression evaluation (open a new language-level
  ADR rather than amending D4).

## 6. Basis

- `docs/syntax-v0.1.md` §2.2 defines current `//` / `/* */` comments; §4.1–§4.4 define `#const`,
  `#expr`, `#macro`, and parameter classes; §9.1 defines ordinary labels.
- `src/lang_lexer.c` comment branches and `src/lang_lexer.h` `LangLexOptions` / `LangTokVec` are
  the insertion point for D2.
- `src/lang_ast.h` `LangStmt` / `LangParam` / `LangModule` provide the names and classes used by
  D3 and D4 without AST changes.
- `AGENTS.md` §2.1 requires this five-part design before coding; §5 and
  `docs/process/change-control.md` §1 classify a new CLI option and public API field as L2;
  INV-05 forbids new runtime dependencies; INV-08 and ADR-0003 motivate the byte-stability
  invariant in D6.
