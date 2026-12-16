---
title: "Complete MASM typed-PTR member access (type PTR mem).field (L2)"
adr_id: ADR-0239
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-17
category: decision
source_of_truth: true
---

# ADR-0239 Complete MASM typed-PTR member access `(type PTR mem).field` (L2)

- **Status**: Accepted (2026-12-17 user instruction "approve and start implementation", accepting
  this ADR and confirming the linked `TC-379` card).
- **Scope**: the `--syntax=masm` expression parser and evaluator only. Other dialects and the
  encoder/disassembler are unchanged. No new encoding kind, no object-file or CLI contract change.
- **Predecessors**: ADR-0231 (MASM completeness B4), TC-331 (which introduced `STRUCT`/`UNION`/
  `RECORD`/`TYPEDEF` and member access).

## 1. Background

P25-M2 audited `--syntax=masm -f win64` system/kernel instructions and directives. Every named
target (system/privileged instructions, `EXTERNDEF`/`PUBLIC`/`ALIGN`, `STRUCT`/`UNION`/`RECORD`,
multi-module symbol boundaries) is already supported. One real gap surfaced at the struct boundary.

TC-331 / ADR-0231 B4 promised member access through an explicitly typed pointer, written
`(type PTR mem).field`, and listed it in the card's verification plan. The shipped implementation
supports two of the three member-access forms:

- `type.field` — a type name as base, yielding the constant field offset (works).
- `var.field` — a typed data variable as base, yielding its address plus the field offset (works).
- `(type PTR mem).field` — a memory expression with an explicit type cast — **rejected** with
  `PA007: expected ')'` because the parser reads `(Point PTR [rbx])` as a plain parenthesised
  expression and does not recognise `type PTR` as a cast.

This is a specification-versus-implementation inconsistency (INV-01), not a new feature. In the
MASM 6.11 / ML64 syntax this is the standard way to access a structure field through a pointer
register, and ML64 14.52 accepts it.

## 2. Decision

Add a typed-PTR cast as a first-class expression form in the MASM dialect, and let the existing
`.field` postfix operator consume it as its base. Concretely:

1. In the MASM expression grammar, recognise `<ident> PTR <expr>` inside parentheses as a cast
   expression carrying the type name and the inner (address) expression.
2. Extend `LANG_EXPR_MEMBER` evaluation so that when the base is a typed-PTR cast, the field offset
   is looked up in the cast's type and added to the evaluated inner address — matching ML64's
   `[reg + field_offset]` result.
3. Keep `type.field` and `var.field` semantics unchanged.

### D1 Byte authority

ML64 14.52 (`S-11`, structural reference; **not** a byte baseline under INV-01) is the syntax
authority: `mov ax, (Point PTR [rbx]).y` with `Point STRUCT / x DW 1 / y DW 2` assembles to
`66 8B 43 02` (`mov ax, word ptr [rbx+2]`). The expected value is hand-derived from the field
offset (`y` at `+2`) and the operand-size prefix, and cross-checked against ML64. NASM is not
consulted: it has no MASM typed-PTR member syntax, so it cannot judge this form.

### D2 Status of the three forms after this decision

| Form | Before | After |
| --- | --- | --- |
| `type.field` | works | unchanged |
| `var.field` | works | unchanged |
| `(type PTR mem).field` | `PA007` | evaluates to `[mem + offset]` in the field's type |

## 3. Rejected options

| Option | Reason |
| --- | --- |
| Treat `PTR` as a no-size prefix and ignore the cast type | Drops the type, so the field offset cannot be resolved; produces wrong bytes silently |
| Regex-rewrite `(Type PTR expr).field` into `expr+offset` in the preprocessor | Preprocessing cannot assemble-time resolve struct offsets or register expressions, and errors would point at generated text (ADR-0231 §3 same reason) |
| Declare the form out of scope and close the gap | TC-331 already promised it in its verification plan; leaving it rejected keeps INV-01 violated |
| Implement only for registers, not general `mem` | Arbitrary boundary; ML64 accepts any memory operand and the evaluator path is identical |

## 4. Consequences and review

- **Positive**: closes the last unfulfilled item in TC-331's verification plan; MASM struct member
  access matches ML64 for all three documented forms.
- **Negative**: adds one expression node kind and a cast branch in the evaluator, a small increase
  to the MASM expression surface; no effect on other dialects.
- **Review triggers**: nested casts, array-of-struct indexing through a typed pointer, or a need to
  use the cast type to set the operand size (e.g. `(BYTE PTR [rbx]).field`) — all out of scope here.
