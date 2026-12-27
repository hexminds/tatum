---
card_id: TC-458
title: Deliver the native `#struct` layout directive — field offset constants, size/alignment, packing and nesting
level: L2
status: Draft
owner: funnyddq
created: 2026-12-28
related_fr: []
related_adr: [ADR-0276, ADR-0241, ADR-0261]
related_task: [P30 Batch 2B]
related_inv: [INV-01, INV-08]
---

# TC-458 Deliver the native `#struct` layout directive

> **This card is `Draft` on purpose.** It stays a draft until `ADR-0276` reaches `status:
> Accepted` (owner decision) — an L2 change may not have implementation code written before the
> ADR is accepted (`AGENTS.md` §2.1, `docs/process/change-control.md` §1). The design proposal
> below is complete enough to be reviewed alongside the ADR; flipping the card to `Confirmed` is
> the owner's move.

## Goal
`--syntax tatum` can describe a record layout: a native `#struct` meta-statement computes the
offsets once and binds them as ordinary compile-time constants, so a native user stops
hand-maintaining `#const` offset tables. Packing, explicit alignment and nested structs are
supported; the instruction tables and the object-file emitters are untouched.

## Basis
- Upstream plan item: `docs/plan/p30-toolchain-maturity-plan.md` §4 Batch 2B (`TC-458`) — the
  design target and its verification requirement ("cross-check computed offsets and sizes against
  NASM `struc` and MASM `STRUCT`").
- ADR: `ADR-0276` (Proposed, 2026-12-28) — the syntax, the layout rules, the emitted constants,
  the grammar extension and the new diagnostics.
- Current state: the native dialect has `#const` / `#expr` / `#if` / `#macro` / `#ident` / `#sym`
  (`docs/syntax-v0.1.md` §4) but no record layout; a native user writes the offset table by hand.
- Constraints measured while drafting: the native lexer emits `.` as a separate token and
  `is_id_char` excludes it (`src/lang_lexer.c`); the lexer is load-bearing (`..`-prefixed
  identifiers, the MASM `.name` path, float literals), so the qualified name is a **parser**-level
  addition; the macro layer already resolves a qualified name for `alias::NAME` (ADR-0241 D3.3).

## Change Level and Rationale
L2: a new language-visible meta-statement, new grammar, new diagnostics and new normative text in
`docs/syntax-v0.1.md`. Requires `ADR-0276` at `status: Accepted` before implementation.

## Design Proposal (mandatory before coding)
1. **Change points and files**:
   - `src/lang_ast.h`: a new statement kind `LANG_STMT_STRUCT` carrying the modifier flags, the
     struct name and the field list.
   - `src/lang_parser.c`: parse the `#struct` directive — the optional `packed` / `align(N)`
     prefix modifiers, the struct name, the `{ ... }` body and the `name: type` fields.
   - `src/lang_exec.c` (or a new `src/lang_exec_struct.c`): the layout engine — field placement,
     the struct's alignment and size, the cycle check, and the binding of the emitted constants
     (`Name.field`, `Name.__size__`, `Name.__align__`, and the flattened nested paths).
   - `src/lang_exec_expr.c`: the `sizeof(Name)` builtin in the macro-layer expression evaluator.
   - `src/lang_exec*.c` (scope lookup / operand substitution): the dotted qualified name
     (`IDENT ('.' IDENT)+`) resolving to the single scope key `Name.field`.
   - `src/diag_codes.def`: the new codes `EX077`–`EX080`.
   - `docs/syntax-v0.1.md` §4: the normative text for `#struct`.
   - `docs/diagnostics.md`: the new codes.
   - Tests: `tests/unit/test_lang_exec.c` (layout and diagnostics) and a NASM cross-check case.
2. **Approach**:
   - The directive lives in the **macro layer** (the lang frontend), because that is where the
     native dialect's meta-statements live and where compile-time constants are bound. The
     assembler keeps receiving plain identifiers and numbers, so no assembler, instruction-table
     or object-file change is needed.
   - The layout is computed at definition time and **flattened** into scope constants: for a
     nested struct used as a field, the fully qualified path (`Name.field.Inner.g`) is bound as
     well, so a use site never has to walk a path.
   - The dotted name is a **parser**-level qualified name, not a lexer change: the lexer already
     emits `.` as a separate token, and a float literal can only follow a number, so
     `IDENT '.' IDENT` is unambiguous in the native dialect.
   - The layout rules follow C / MASM: natural alignment per field, the struct's alignment is the
     maximum of its fields', `packed` removes all padding, `align(N)` raises the alignment, and
     the size is rounded up to the alignment.
3. **Compatibility and impact**:
   - New syntax only: existing sources keep their meaning. A user who already writes a constant
     named `Name.field` cannot (the native lexer never produced a dotted identifier), so no
     existing binding is shadowed.
   - No emitted-byte change for existing programs (INV-08 unaffected); the new feature emits no
     bytes by itself.
   - New diagnostics are additive: `EX077`–`EX080` plus the existing `EX016` for a duplicate
     struct name.
   - The macro layer's scope grows by one entry per field path, so a program with many structs
     pays a small scope cost.
4. **Rejected alternatives and why**:
   - *Flat constant names (`Name_field`)* — no grammar change, but it diverges from the NASM /
     MASM spelling this feature exists to match and cannot express nested paths; the plan's target
     spelling is `Name.field`.
   - *Let the native lexer accept `.` inside identifiers* — the lexer is load-bearing (`..`
     identifiers, MASM `.name`, float literals) and `TC-457` decided not to touch it.
   - *Reuse `::` for members* — `::` already means "imported module alias" (ADR-0241 D3.3);
     overloading it would make `Name::field` ambiguous.
   - *Implement the layout in the assembler* — the assembler never sees `#` meta-statements.
   - *Arrays in the first version* — an element offset needs its own semantics; `ADR-0276`
     records arrays as a review trigger.
5. **Verification method**:
   - Red phase: the new unit cases fail before the implementation (no `#struct` → the parser
     reports an unknown directive).
   - Unit: layout cases for every field type, `packed`, `align(N)`, nesting, the size rounding,
     and the four diagnostics.
   - Black box: native-dialect sources that use the emitted constants in operands and compare the
     produced bytes with hand-computed offsets.
   - Cross-check: the same layout expressed in NASM `struc` and (when `ml64` is available) MASM
     `STRUCT`, compared field by field; the NASM comparison runs in CI (NASM 3.02 is pinned), the
     MASM one SKIPs 77 without `ML64_EXE` (the existing skip semantics).
   - Regression: full Debug/Release CTest 329/329 on Windows and on the remote Ubuntu host, the
     T0 doc gates, and the INV-08 byte-identity check.

## Files Allowed to Change
`src/lang_ast.h`, `src/lang_parser.c`, `src/lang_exec.c`, `src/lang_exec_expr.c`,
`src/lang_exec_struct.c` (new), `src/diag_codes.def`, `src/diag_codes_table.h` (generated),
`docs/syntax-v0.1.md`, `docs/zh-Hans/syntax-v0.1.md`, `docs/diagnostics.md`,
`docs/zh-Hans/diagnostics.md`, `tests/unit/test_lang_exec.c`, `tests/compare_nasm/*`,
`tests/test-cases.cmake`, `docs/development-status.md`, `docs/development-log.md`,
`.ai/task-cards/TC-458-*`, `.ai/task-cards/INDEX.md`, `.ai/sessions/*`, `.ai/bug-log.md`.

## Explicitly Forbidden
- No change to the instruction tables, the encoders, the object-file emitters or the assembler.
- No lexer change (the `.`-in-identifier rule stays as it is).
- No change to the NASM / MASM dialect behaviour.
- No hand edit of a generated artifact.
- No third-party dependency (INV-05).
- No commit or push without owner §9 authorization.

## Test Plan (fill in before implementation)
- Tests added/modified: `tests/unit/test_lang_exec.c` (layout + diagnostics) and one NASM
  cross-check case; the CTest registration and `tests/test-cases.cmake` descriptions follow.
- Red-phase command and expected failure: the new unit cases fail with the parser's
  unknown-directive diagnostic before the implementation lands.
- Failure paths: unknown type, duplicate field, cycle, invalid alignment, and a malformed body.

## Acceptance
- [ ] `ADR-0276` is `Accepted` before any implementation code is written.
- [ ] Red phase recorded.
- [ ] `#struct` computes offsets, size and alignment; `packed`, `align(N)` and nesting behave as
      specified.
- [ ] The emitted constants and `sizeof()` are usable in operands and in `#if` / `#const`.
- [ ] `EX077`–`EX080` fire for the four error classes, and the diagnostics are documented.
- [ ] Offsets and sizes cross-check against NASM `struc` (and MASM `STRUCT` when available).
- [ ] Full verification per `AGENTS.md` §2.2; no emitted-byte change for existing programs.
- [ ] Controlled documents bumped and this card did only one `+0.1` round per file.
- [ ] Commit message contains a type prefix and a number anchor.

## Documents to Sync
- [ ] `docs/syntax-v0.1.md` §4 (the normative `#struct` text) and its zh-Hans mirror
- [ ] `docs/diagnostics.md` (`EX077`–`EX080`) and its zh-Hans mirror
- [ ] `docs/development-status.md` (snapshot) / `docs/development-log.md` (chronicle)
- [ ] `docs/adr/README.md` (the ADR row, if the status changes)

## Actual Changes / Deviations
(filled in at close-out)