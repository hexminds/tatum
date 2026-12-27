---
title: "Document native `#struct` declarations in `--emit-doc`"
adr_id: ADR-0277
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-28
source_of_truth: false
---

# ADR-0277 Document native `#struct` declarations in `--emit-doc`

## 1. Context

`ADR-0253` D3 defined the set of documentable declarations for `--emit-doc` as `#const`, `#var`,
`#expr`, `#macro` and ordinary `name:` labels. `ADR-0276` then added native `#struct` and stated in
§4 (Negative consequences) that "the parser, the executor and the documentation-comment model all
have to learn about it". `TC-458` delivered the parser and executor but did not touch
`src/lang_doc.c`, which was outside its original whitelist.

Measured on commit `990d19c3` (Windows Debug `tatum.exe --syntax=tatum --emit-doc <fmt>`):

- A `/** ... */` block placed directly before `#struct Point` binds to the **next** documentable
  statement after the struct — for example a following `#const BUF_SIZE` — and renders its text
  under `BUF_SIZE` with **no** `DC001` warning.
- Adding `@target Point` reports `warning[DC001]: documentation comment is not attached to a
  declaration` and drops the block from the rendered model (`"items": []` when nothing else binds).

This is the confirmed case described by `ADR-0253` §5 review trigger 2: adjacency binding attaches
the block to the wrong declaration and `@target` is not an acceptable workaround. The owner chose
"Route A" on 2026-12-28: teach the documentation model about `#struct` rather than declaring
`#struct` non-documentable. The draft batch was committed first (`090f4266`) with this ADR still
`Proposed`; the owner then instructed promotion to `Accepted` and confirmation of `TC-467` on
2026-12-28, before any implementation code.

## 2. Decision

- **D1 — Documentable kind and binding.** Add `LANG_DOC_STRUCT` to `LangDocItemKind` and map it to
  the kind string `"struct"`. Teach `stmt_info()` in `src/lang_doc.c` to accept `LANG_STMT_STRUCT`
  and report `s->u.struct_decl.name` as the declaration name. Both default adjacency and explicit
  `@target <name>` therefore match a `#struct` by name, and a doc comment placed immediately before
  a `#struct` binds to that `#struct` instead of falling through to a later statement. A doc comment
  whose `@target` names no declaration still reports `DC001` unchanged.
- **D2 — Source-level field list, no layout offsets.** Add a field record
  `LangDocField { const char *name; const char *type; }` and two fields on `LangDocItem`:
  `LangDocField *fields` and `size_t n_fields`. For `LANG_DOC_STRUCT`, populate `fields` from
  `s->u.struct_decl.fields` in declaration order (`name` and `type` strings are borrowed from the
  intern pool / AST; the `fields` array itself is heap-owned by the model and freed in
  `lang_doc_model_free`). `LangDocItem` does **not** carry numeric field offsets, struct byte size
  or struct alignment. Rationale: `--emit-doc` returns after parsing and before execution
  (`ADR-0253` D5), while layout offsets depend on `align_expr` evaluation in the executor scope and
  on the executor's definition-order struct registry (`src/lang_exec_struct.c`). Numeric offsets
  remain available to assembly source through the `Name.field` constants.
- **D3 — Renderers and existing Golden compatibility.** Only struct items render field data; items
  of the pre-existing kinds render byte-for-byte as before:
  - JSON: `kind` is `"struct"` for struct items and a struct item carries a `"fields"` array of
    `{"name": <string>, "type": <string>}` objects placed immediately after `"params"` (an empty
    struct emits `"fields": []`). Non-struct items omit the `"fields"` key, so the three existing
    `tests/golden/expected/lang_doc.{json,markdown,html}` files stay byte-identical.
  - Markdown: struct items render `## <Name> (\`struct\`, <line>:<col>)`, the brief, and a
    `- Fields:` list with one ``  - `<field>` (`<type>`) `` bullet per field (omitted for zero
    fields), in the same bullet style as `- Parameters:`.
  - HTML: struct items show `struct` in the kind column and render the field list inside the
    description `<td>` using the same `<ul><li><code>` markup pattern as parameters, with
    `html_text` escaping for names and type strings.
- **D4 — Tags, validation and out-of-scope positions.** Existing tag parsing and checks apply
  unchanged. Fields are not macro/expression parameters: `params` / `n_params` are not populated
  from struct fields, so `@param` on a `#struct` reports `DC002` (not declared) and `@return` on a
  `#struct` reports `DC003`, matching `#const` / `#var`. `@type`, `@brief` and generic tags behave
  as on other non-expression declarations. No new diagnostic codes are added. Doc comments written
  *inside* `#struct { ... }` braces are out of scope in v1: they are not bound to individual fields,
  `LangStructField` gains no source position, and the specification states that field-level doc
  comments are not supported. `#include` / `#import` files remain unexpanded for `--emit-doc`
  (`ADR-0253` D5/D7 unchanged).
- **D5 — Boundaries and invariants.** Only the native `tatum` dialect is affected; NASM / MASM /
  asm86 frontends do not use `lang_doc.c`. No lexer, parser, AST, instruction-table, assembler or
  object-file change is made; emitted bytes, `--dump-tokens` and `-E` output are byte-for-byte
  unchanged. `src/lang_doc.h` is an internal header (not `include/tatum/`), so the public C library
  ABI in `include/tatum/tatum.h` is unchanged.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Route B: keep `#struct` non-documentable and only suppress the misattachment | Leaves API documentation unable to describe struct layouts — the declarations where offsets matter most — and contradicts the promise already recorded in `ADR-0276` §4. |
| Compute numeric field offsets, struct size and alignment in `lang_doc.c` | `align(N)` holds a `LangExpr *align_expr` evaluated by `eval_expr_int` against the execution scope; running or duplicating that evaluation in `lang_doc.c` breaks the parse-only boundary of `ADR-0253` D5 and duplicates `lang_exec_struct.c` layout rules, inviting drift (INV-01). |
| Reuse `params` / `LangDocParam` to carry struct fields | `params` entries carry macro parameter `class` values (`tokens`, `imm`, ...) and participate in `DC002` `@param` validation; overloading them would mix two contracts and emit meaningless `class` fields for struct members. |
| Emit `"fields": []` on every item kind for schema uniformity | Uniform schema is cleaner long-term but rewrites all three existing `lang_doc.*` Goldens for kinds that never have fields; emitting `"fields"` only on struct items gives zero churn to existing consumers' Golden files. |
| Bind per-field doc comments inside the braces now | Requires adding source positions to `LangStructField`, touching parser and AST destructors and changing struct span tracking — a separate module/change class that belongs in a later card if requested. |

## 4. Consequences

**Positive**

- `/** ... */` before `#struct` and `@target <StructName>` both attach to the struct; doc blocks no
  longer silently misattach to a following `#const` or label.
- `--emit-doc` reports struct field names and declared types in declaration order across all three
  formats from the AST, with zero executor execution.
- Existing `--emit-doc` Goldens and public C ABI are untouched; no new diagnostic codes are needed.

**Negative**

- `--emit-doc json` gains a new `"kind"` value (`"struct"`) and a conditional `"fields"` key;
  external JSON consumers that switch exhaustively on `kind` must tolerate it.
- Because offsets and sizes are omitted, an API page describes source field types rather than byte
  offsets (users wanting offsets read the `Name.field` constants or listing).
- `LangDocItem` grows by two fields; `lang_doc.c` three renderers and `lang_doc_model_free` must be
  kept in sync (mitigated by `test_lang_doc` unit tests and three new Golden cases).

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- Two independent user requests ask for numeric byte offsets or struct sizes in `--emit-doc`: move
  the layout engine into a shared parse-time module instead of duplicating layout math.
- A confirmed request for per-field descriptions written inside `#struct { ... }`: revisit adding
  line/column spans to `LangStructField` and field-scoped binding.
- A user file places a doc comment inside `#struct { ... }` and it misattaches to a later top-level
  declaration: add a span guard that suppresses binding (or reports `DC001`) for comments inside a
  struct body.

## 6. Basis

- `ADR-0253` D3 (documentable set, binding), D4 (`DC001`–`DC003`), D5 (parse-only `--emit-doc`
  boundary), D7 (non-goals), and §5 review trigger 2.
- `ADR-0276` §4 (Negative consequences: documentation-comment model learns about `#struct`) and
  `docs/syntax-v0.1.md` §4.0, §4.9.
- `src/lang_doc.h` (`LangDocItemKind`, `LangDocItem`, `lang_doc_model_free`), `src/lang_doc.c`
  (`stmt_info`, `find_target`, `validate_params`, `lang_doc_build`, `lang_doc_render_*`).
- `src/lang_ast.h` (`u.struct_decl`, `LangStructField`); `src/lang_exec_struct.c`
  (`exec_struct_stmt`, `struct_layout`, `eval_expr_int` on `align_expr`).
- Probes recorded on commit `990d19c3` (see `## 1. Context`); task card `TC-467`.
