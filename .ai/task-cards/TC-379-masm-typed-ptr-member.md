---
card_id: TC-379
title: Complete MASM typed-PTR member access (type PTR mem).field
level: L2
status: Completed
owner: funnyddq
created: 2026-12-17
confirmed: 2026-12-17
completed: 2026-12-17
related_adr: [ADR-0231, ADR-0239]
related_inv: [INV-01, INV-06]
---

# TC-379: Complete MASM typed-PTR member access `(type PTR mem).field`

## Goal

Make `--syntax=masm` accept `(Point PTR [rbx]).y` (a structure field accessed through an explicitly
typed pointer memory operand) and emit the same bytes as ML64 (`66 8B 43 02` for `mov ax,
(Point PTR [rbx]).y` with `Point` fields `x DW 1`, `y DW 2`), closing the last unfulfilled item in
TC-331's verification plan. `type.field` and `var.field` stay unchanged.

## Basis

- P25-M2 audit (`temp/m2_audit.py`, `temp/m2_ptr_probe.py`): `(Point PTR [rbx]).y` reports
  `error[PA007]: expected ')'`; `p.y` and `Point.y` assemble.
- `.ai/task-cards/TC-331-masm-struct-union-record-typedef.md` line 104 lists
  `(type PTR [bx]).field` offset access in the verification plan, but no test was landed.
- `src/lang_parser.c:358–370` treats `(...)` as a plain expression and cannot parse `type PTR`.
- `src/lang_asm_eval.c:392–439` (`LANG_EXPR_MEMBER`) handles only a type-name base or a typed
  variable base; no typed-pointer-memory base path exists.
- ML64 14.52 cross-check: `mov ax, (Point PTR [rbx]).y` → `66 8B 43 02` (`word ptr [rbx+2]`).

## Change Level & Rationale

L2: language-visible syntax and expression semantics change in the MASM dialect. No new encoding
kind, no public CLI/API or object-file contract change, no other dialect affected. ADR-0239 required.

## Design Scheme (Required Before Coding)

### 1. Changes and Files

- `src/lang_asm_parse.c`: In `parse_operand` (MASM mode only), recognise an operand of the exact
  token shape `( IDENT PTR [ ... ] ) . IDENT` and rewrite it into `[ ... + <field_offset> ]`,
  reusing the existing `parse_mem`/`parse_mem_flat` path. Resolve the offset via `masm_type_find`
  → `masm_field_find` (typedef chains resolved as in `asm86_width_of_expr`). Diagnose unknown type
  / unknown field with the existing `AS012`/`AS282` codes; any other shape falls through unchanged.
- `tests/unit/test_lang_asm.c`: Add a failing-then-passing test for `(Point PTR [bx]).y` (16-bit,
  expected `8B 47 02` = `mov ax,[bx+2]`, NASM-confirmed) and a 64-bit case matching ML64
  `66 8B 43 02`; negative tests for unknown type and unknown field.
- `.ai/task-cards/TC-379-masm-typed-ptr-member.md`, `docs/adr/0239-masm-typed-ptr-member.md`: this
  card and its ADR.
- Docs/status/log/session files per the wrap-up checklist.

### 2. Approach

Rewrite at the token level in `parse_operand`: `(Point PTR [bx]).y` becomes the token sequence
`[ bx + 2 ]`, where `2` is the resolved field offset. This keeps the base/index register decomposition
in `parse_mem_flat` untouched and avoids adding a new AST node kind across four switch sites. It mirrors
the ASM86 `symbol[reg]` → `[symbol+reg]` rewrite already in `parse_operand` (lines 617–635). No
encoder/table change.

### 3. Compatibility & Impact

`type.field` and `var.field` outputs are untouched (golden tests exist). Other dialects never enter
the MASM-only parse branch. Error codes: malformed casts continue to report `PA007`/`PA002`; unknown
type/field report the existing `AS012`/`AS282`. No generated artifact, no diagnostic-code table, no
CLI contract change.

### 4. Rejected Alternative

Preprocessor regex rewrite of `(Type PTR expr).field` → `expr+offset` was rejected: struct offsets
and register expressions are assembly-time, not preprocessing-time, and rewrite errors would point at
generated text instead of the source (ADR-0231 §3).

### 5. Verification

1. Write the failing test first: `(Point PTR [bx]).y` currently yields `PA007`; record the red phase.
2. Byte authority: hand-derived field offset (`y = +2`) plus ML64 14.52 (`66 8B 43 02` for the
   64-bit case). NASM is not a judge for this MASM-only form.
3. Module test `test_lang_asm`, then full Debug/Release `ctest -E "^web_demo_smoke$"`, plus
   `check_insn_tables.py` and the doc/budget gates per AGENTS §2.2.
4. Re-run `temp/m2_audit.py` boundary cases to confirm no regression in the other two member forms.

## Whitelist

- `src/lang_asm_parse.c`
- `docs/diagnostics.md` (regenerated: 4 new diagnostic call sites reuse AS012/AS282/PA007; call sites 1497→1501, coverage 100%)
- `tests/unit/test_lang_asm.c`
- `docs/adr/0239-masm-typed-ptr-member.md`
- `.ai/task-cards/TC-379-masm-typed-ptr-member.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/*`
- `.ai/sessions/INDEX.md`
- `docs/development-status.md`
- `docs/zh-Hans/development-status.md`
- `docs/development-log.md`
- `docs/zh-Hans/development-log.md`

## Non-goals

- Nested casts, array-of-struct indexing through a typed pointer.
- Using the cast type to set operand size (e.g. `(BYTE PTR [rbx]).field`).
- Changing `type.field` / `var.field` semantics.
- Any encoder, disassembler, object-file, or CLI change.

## Actual Changes & Deviations

- **Design deviation (recorded before coding, per AGENTS §2.1)**: the initial scheme added a
  `LANG_EXPR_TYPEDPTR` AST node across `lang_ast.{c,h}`, `lang_parser.c` and `lang_asm_eval.c`.
  On reading the implementation, member operands are token-rewritten in `parse_operand` and memory
  operands are decomposed by `parse_mem_flat`, not by `LANG_EXPR_MEMBER` evaluation. The scheme was
  revised to a token-level rewrite in `parse_operand` only — smaller blast radius, reuses the
  existing memory path, no new AST kind. Whitelist narrowed accordingly before any code was written.
- Implemented the `( IDENT PTR [ ... ] ) . IDENT` token rewrite in `parse_operand`; the lexer emits
  the field as a single `.name` IDENT, so both that form and `PUNCT "."`+IDENT are accepted. Field
  offset resolved via `masm_type_find` → typedef chain → `masm_field_find`; unknown type/field reuse
  `AS012`/`AS282`, malformed shape reuses `PA007`.
- TDD red confirmed: the new C test failed with `PA007` before the change; green after.
- Bytes: 16-bit `(Point PTR [bx]).y` → `8B 47 02` (NASM-confirmed `[bx+2]`); 64-bit win64 →
  `66 8B 43 02` (ML64 14.52 identical). Added C tests (positive + 2 negative) and
  `TestMasmSyntax.test_masm_typed_ptr_member_win64`.
- Diagnostics regenerated: 4 new call sites reuse existing codes; call sites 1497→1501, coverage 100%.
- Verification: Debug/Release `ctest -E "^web_demo_smoke$"` both **308/308** (3 non-Windows E2E
  skipped); `check_insn_tables.py`, `check_docs.py` (6500 refs), `gen_test_docs.py --check`,
  `doc_version.py --check`, `gen_ai_index.py --check`, `format.py --check`, `check_context_budget.py`
  all pass. Zero new compiler warnings from changed files (a pre-existing C4100 in `preproc_masm.c`
  from `5d3db19` surfaced only in a full Release rebuild; file not touched this round).
