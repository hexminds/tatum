---
title: "Add a native `#struct` layout directive to the `tatum` dialect"
adr_id: ADR-0276
version: 0.1
status: Proposed
owner: funnyddq
last_reviewed: 2026-12-28
source_of_truth: false
---

# ADR-0276 Add a native `#struct` layout directive to the `tatum` dialect

- **Status**: Proposed
- **Date**: 2026-12-28
- **Scope**: `--syntax tatum` meta-statements / macro layer (`src/lang_parser.c`, `src/lang_exec*.c`) /
  `docs/syntax-v0.1.md` §4
- **Related**: `docs/plan/p30-toolchain-maturity-plan.md` §4 Batch 2B (`TC-458`); `ADR-0250`
  (meta-statement family); `ADR-0261` (`#ident` / `#sym`, compile-time strings); `ADR-0241` D3.3
  (qualified `alias::NAME` resolution); `ADR-0274` (dotted names in the assembler); `TC-457`
  (the `#ident` / `#sym` implementation and the "do not touch the lexer" decision)

## 1. Background and problem

The native `tatum` dialect has meta-statements for constants (`#const`, `#expr`), control flow and
documentation comments (`docs/syntax-v0.1.md` §4), but it has **no** way to describe a record
layout. A native user who wants a struct must hand-maintain an offset table:

```text
#const Point_x = 0
#const Point_y = 4
#const Point_size = 8
```

That table is duplicated by hand for every struct, drifts from the real layout, and has no way to
express padding, alignment or nesting. The two existing dialects solve this with their own
mechanisms — NASM's `struc` / `STRUC` and MASM's `STRUCT` / `.MODEL` — but neither is available
in `--syntax tatum`, whose whole point is to be the native spelling.

The P30 plan (Batch 2B) names the target: a declarative `#struct` that emits field offset
constants and a size constant "purely at assembly time", with optional `packed` / `align(N)` and
nested structs, with **zero** impact on the instruction tables or the object-file emitters.

Two constraints shape the design:

- The native dialect's lexer emits `.` as a **separate token**; `is_id_char` does not include it
  (`src/lang_lexer.c`). The assembler, by contrast, already accepts dotted names (ADR-0274) and
  builds `base.member` names (`dotted_name()` in `src/lang_asm_symbol.c`).
- The lexer is load-bearing: the `..`-prefixed identifier rule (NASM's `wrt ..gotpc` family and
  `..@N.name`), the MASM `.name` handling and the float literals all depend on it. `TC-457`
  explicitly decided **not** to touch it.

## 2. Decision

Add a `#struct` meta-statement to the native dialect, implemented in the **macro layer** (the
lang frontend), which computes the layout once and binds ordinary compile-time constants for
every field, so that struct offsets are usable exactly like any other `#const`.

**Syntax**

```text
#struct [packed] [align(N)] Name { field: type, field: type, ... }
```

- `packed` and `align(N)` are optional prefix modifiers; `align(N)` takes a power of two.
- A field is `name: type`. The type is either a built-in width — `byte` (1), `word` (2),
  `dword` (4), `qword` (8), `tword` (10), `oword` (16) — or the name of another `#struct`.
- Arrays (`field: dword[4]`) are **not** in this version; see "Review triggers".

**Layout rules** (C-like, MASM-compatible)

- Every field is placed at the smallest offset greater than or equal to the running offset that
  is a multiple of the field's alignment.
- A built-in width's alignment equals its size. A nested struct's alignment is that struct's
  alignment.
- A struct's alignment is the maximum of its fields' alignments; `packed` sets it to 1 and places
  every field at the running offset with no padding.
- `align(N)` raises the struct's alignment to `N`; a field whose natural alignment exceeds `N`
  still keeps its own alignment, so the struct's alignment is `max(N, natural)`.
- The size is the running offset rounded up to a multiple of the struct's alignment.

**Emitted constants** (bound in the enclosing scope, as `int64` constants)

- `Name.field` — the byte offset of the field.
- `Name.__size__` — the total size.
- `Name.__align__` — the struct's alignment.
- For a nested struct used as a field, the **fully qualified** path is bound as well:
  `Name.field.Inner.g` is the offset of `g` inside the nested struct, counted from the start of
  `Name`.
- `sizeof(Name)` — a macro-layer builtin returning the size, equivalent to `Name.__size__`.

**Grammar**

- The native dialect gains a **dotted qualified name** in expression and operand position:
  `IDENT ('.' IDENT)+`. It resolves as a single scope key spelled with the dots
  (`Name.field`), mirroring the existing qualified reference `alias::NAME` (ADR-0241 D3.3).
- No lexer change: `.` is already a separate token, and a float literal can only follow a
  number, so `IDENT '.' IDENT` is unambiguous.

**Diagnostics** (new codes, continuing after `EX076`)

| Code | Meaning |
| --- | --- |
| `EX077` | unknown field type (neither a built-in width nor a known struct) |
| `EX078` | duplicate field name in one struct |
| `EX079` | struct cycle (a struct contains itself, directly or transitively) |
| `EX080` | invalid alignment (not a power of two) |

A duplicate `#struct Name` reuses the existing `EX016` (redefinition). Syntax errors inside the
body use the parser's existing `PA0xx` codes.

**Scope of the change**: `src/lang_parser.c` (the directive and the body grammar), `src/lang_exec*.c`
(the layout engine, the constant bindings, the `sizeof` builtin), `docs/syntax-v0.1.md` §4 (the
normative text), `docs/diagnostics.md` (the new codes), and the tests. **No** instruction table,
no object-file emitter and no assembler change is involved: the offsets are constants, and the
assembler keeps receiving plain identifiers and numbers.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Implement `#struct` in the assembler stage | The native dialect's `#` meta-statements are parsed and executed by the lang frontend (`src/lang_parser.c`, `src/lang_exec.c`); the assembler never sees them. Moving layout there would duplicate the scope model. |
| Emit flat constant names (`Name_field`) | Needs no grammar change, but it diverges from the NASM / MASM spelling this feature exists to match, and it cannot express nested paths without a second naming scheme. The plan's target spelling is `Name.field`. |
| Let the native lexer accept `.` inside identifiers | The lexer is load-bearing: the `..`-prefixed identifier rule (NASM `wrt ..gotpc`, `..@N.name`), the MASM `.name` handling and float literals all depend on the current rules. `TC-457` decided not to touch it for the same reason. A parser-level qualified name is sufficient. |
| Reuse `::` for struct members (`Name::field`) | `::` already means "imported module alias" (ADR-0241 D3.3); overloading it would make `Name::field` ambiguous between a module and a struct, and would break the existing "unknown alias" diagnostics. |
| Emit assembler labels instead of constants | A field offset is not an address; labels would need a section and would change the emitted bytes. INV-08 forbids incidental byte changes. |
| Make `#struct` a `%`-style preprocessor directive | The native dialect's meta-statement family is `#`-prefixed (`#const`, `#if`, `#macro`, `#ident`, `#sym`); a `%` spelling would belong to the text-preprocessing dialects, where the layout cannot be computed. |
| Support arrays in the first version | Arrays change what a field's "offset constant" means (an element offset needs an index). Keeping them out keeps the first version small and reviewable; see "Review triggers". |

## 4. Consequences

**Positive**

- A native user writes one `#struct` instead of a hand-maintained `#const` offset table, and the
  offsets cannot drift from the layout.
- Nested structs and both packing models are available without leaving the native dialect.
- The offsets are ordinary constants, so they work in every context a `#const` works in
  (operands, `#if`, other `#const` expressions).

**Negative**

- The native dialect gains a dotted-name form in expressions and operands. It must not collide
  with float literals (it cannot: a float follows a number) nor with the MASM member access
  (`base.field`), which lives in the separate `--syntax masm` path.
- The layout rules become a user-visible contract: they must be cross-checked against NASM
  `struc` and MASM `STRUCT`, and a divergence between the two external dialects has to be
  resolved in favour of one of them.
- The macro layer's scope grows by one entry per field (plus the nested paths), so a large struct
  set costs scope entries.
- `#struct` is a new statement kind in the lang AST, so the parser, the executor and the
  documentation-comment model all have to learn about it.

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- Arrays are requested (`field: dword[4]`): the semantics of a field offset for an array element
  need their own decision, and the emitted-constant set changes.
- A second layout flavour is requested (`#union`): the layout engine's shape (padding model,
  alignment model) should be revisited before it is generalised.
- A dotted name collides with a future syntax in the native dialect (for example a range
  operator or a member-access operator).
- The NASM `struc` and MASM `STRUCT` layouts are measured to disagree on a case this ADR has to
  pick a side on: the choice of the "natural alignment" model must be revisited.

## 6. Basis

- `docs/plan/p30-toolchain-maturity-plan.md` §4 Batch 2B — the design target.
- `docs/syntax-v0.1.md` §4 (`#const`, `#expr`, `#ident` / `#sym`), §4.8, §8.2 — the meta-statement
  family and the "macro layer vs assembler expression" split.
- `src/lang_parser.c` — the `#` directive dispatch (`parse_binding`, `LANG_STMT_*`).
- `src/lang_exec.c` / `src/lang_exec_expr.c` — `scope_define`, the constant bindings, the builtin
  dispatch (`str` / `hex` / `strlen` / `substr`, the ADR-0256 query builtins).
- `src/lang_lexer.c` — `is_id_start` / `is_id_char` (no `.`), the `..`-prefixed identifier rule.
- `ADR-0241` D3.3 — qualified `alias::NAME` resolution, the precedent for a qualified name.
- `ADR-0274` — dotted names in the assembler (the spelling this ADR mirrors).
- `TC-457` — the decision not to change the lexer.