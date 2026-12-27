---
card_id: TC-458
title: Deliver the native `#struct` layout directive — field offset constants, size/alignment, packing and nesting
level: L2
status: Done
owner: funnyddq
created: 2026-12-28
related_fr: []
related_adr: [ADR-0276, ADR-0241, ADR-0261]
related_task: [P30 Batch 2B]
related_inv: [INV-01, INV-08]
---

# TC-458 Deliver the native `#struct` layout directive

> **Status note.** The owner accepted `ADR-0276` on 2026-12-28 ("接受，按草案开工"), which
> promotes the card from `Draft` to `Confirmed`: an L2 change may not have implementation code
> written before its ADR is `Accepted` (`AGENTS.md` §2.1,
> `docs/process/change-control.md` §1). The design proposal below is the reviewed design and is
> the binding contract for the implementation.

## Goal
`--syntax tatum` can describe a record layout: a native `#struct` meta-statement computes the
offsets once and binds them as ordinary compile-time constants, so a native user stops
hand-maintaining `#const` offset tables. Packing, explicit alignment and nested structs are
supported; the instruction tables and the object-file emitters are untouched.

## Basis
- Upstream plan item: `docs/plan/p30-toolchain-maturity-plan.md` §4 Batch 2B (`TC-458`) — the
  design target and its verification requirement ("cross-check computed offsets and sizes against
  NASM `struc` and MASM `STRUCT`").
- ADR: `ADR-0276` (Accepted, 2026-12-28) — the syntax, the layout rules, the emitted constants,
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
`docs/zh-Hans/diagnostics.md`, `src/lang_ast.c`, `src/lang_exec_internal.h`, `src/lang_exec_macro.c`, `src/CMakeLists.txt`,
`tests/CMakeLists.txt`, `docs/high-level-design.md`,
`tests/unit/test_lang_exec.c`, `tests/compare_nasm/*`,
`tests/test-cases.cmake`, `docs/test-cases.md` (generated), `docs/development-status.md`, `docs/development-log.md`,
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
- [x] `ADR-0276` is `Accepted` before any implementation code is written (owner, 2026-12-28).
- [x] Red phase recorded (2026-12-28): the new cases were run against pristine `HEAD` sources in a
      scratch worktree (`git worktree add --detach temp/wt-head HEAD`, test file copied in,
      `python tools/build.py -c debug`, `build/debug/tests/unit/test_lang_exec.exe`): **58 of 718
      checks failed** — every `#struct` case fails with `PA022 unknown directive 'struct'` and the
      `sizeof` cases fail with undefined-identifier diagnostics — while the two compatibility-pin
      cases (a macro parameter followed by `.name`) pass at HEAD, pinning the pre-existing behavior.
      Working tree after the fixes: **741/741**.
- [x] `#struct` computes offsets, size and alignment; `packed`, `align(N)` and nesting behave as
      specified (unit cases; `nasm_struct_layout` cross-check green).
- [x] The emitted constants and `sizeof()` are usable in operands and in `#if` / `#const` (unit
      cases; operand-position substitution pinned against HEAD `-E` output).
- [x] `EX077`–`EX080` fire for the four error classes, and the diagnostics are documented
      (`docs/diagnostics.md` regenerated with the zh-Hans mirror; unit cases per code).
- [x] Offsets and sizes cross-check against NASM `struc` (`tests/compare_nasm/nasm_struct_layout.py`,
      6 cases; the MASM leg skips without `ML64_EXE`).
- [x] Full verification per `AGENTS.md` §2.2 (Debug + Release full CTest) — `python tools/verify.py`
      (T3) exit 0 on final source, recorded in `temp/tc458-verify.log`: Debug **330/330** (15.5 s) and
      Release **330/330** (15.4 s), 2 expected Windows skips each (`elf32_e2e`, `macho64_e2e`), 0 compiler
      warnings; `test_lang_exec` 741/741; no emitted-byte change for existing programs. (Re-verified
      by the takeover session after the English comment sweep.)
- [x] Controlled documents bumped and this card did only one `+0.1` round per file
      (`syntax-v0.1.md` 1.130, `development-status.md` 2.340, `adr/README.md` 1.247,
      `development-log.md` 0.523).
- [ ] Commit message contains a type prefix and a number anchor — commit pending owner §9
      authorization.

## Documents to Sync
- [x] `docs/syntax-v0.1.md` §4 (the normative `#struct` text) and its zh-Hans mirror
- [x] `docs/diagnostics.md` (`EX077`–`EX080`) and its zh-Hans mirror
- [x] `docs/development-status.md` (snapshot) / `docs/development-log.md` (chronicle)
- [x] `docs/adr/README.md` (the ADR row: `Proposed` → `Accepted`)

## Actual Changes / Deviations
- Implementation landed as designed: `LANG_STMT_STRUCT` and `LANG_EXPR_QUALIFIED` in the AST;
  `parse_struct` in `src/lang_parser.c` (a modifier is `packed` when followed by an identifier,
  `align` when followed by `(`, so a struct may itself be named `packed` or `align`); the layout
  engine in the new `src/lang_exec_struct.c` (definition-time layout, flattened constants, cycle
  detection via an incomplete registry marker); `sizeof(Name)` in the expression evaluator and in
  operand-position substitution; diagnostics `EX077`–`EX080`; the lexer untouched.
- **Behavior fixes made during review** (both inside the ADR's semantics):
  1. A dotted qualified name that misses the scope now **falls back to the ordinary
     per-identifier substitution** instead of emitting the whole chain untouched. The first
     implementation broke macro-parameter substitution before a dot (`p.init` no longer expanded
     the parameter; the `-E` output drifted from HEAD). Verified `-E`/diagnostic byte-identity
     against HEAD on three probe sources; pinned by two new unit cases. The spec (§4.9, §8.2) and
     the zh-Hans mirror describe the fallback.
  2. Flattened nested paths now treat a built-in width name exactly like the layout does (no paths
     through a struct that shares a built-in width name), consistent with `field_type` and §4.9.
- **Whitelist amendments recorded at closeout** — files modified beyond the original card text,
  all directly implied by the approved design and now folded into `Files Allowed to Change` above
  (owner blessing requested on review; also listed in `SESSION-20261228-06.md`):
  - `src/lang_exec_internal.h` — the `LangStructInfo` record and the new declarations (the design
    bullet "src/lang_exec*.c (scope lookup / operand substitution)" spans the shared header).
  - `src/lang_exec_macro.c` — operand-position substitution of qualified names and `sizeof(...)`
    (same design bullet; the substitution lives here).
  - `src/lang_ast.c` — freeing `LANG_EXPR_QUALIFIED` segment arrays and `LANG_STMT_STRUCT` fields
    in the existing AST destructors (missed in the first deviation list).
  - `src/CMakeLists.txt` — registers the new `src/lang_exec_struct.c` in `tatum_asm` (implied by
    "`src/lang_exec_struct.c` (new)").
  - `tests/CMakeLists.txt` — registers the `nasm_struct_layout` cross-check (the whitelist listed
    `tests/test-cases.cmake` only).
  - `docs/high-level-design.md` — updates the `lang_exec` split from 4 to 5 units to include
    `lang_exec_struct.c` (required by the `check_arch_docs` T0 gate added in `TC-456`; bumped 0.59 → 0.60).
  - `docs/test-cases.md` — regenerated by `tools/gen_test_docs.py` from `tests/test-cases.cmake` (INV-02).
- **ADR §4 gap flagged, not implemented**: ADR-0276 §4 states the documentation-comment model has
  to learn `#struct`, but `src/lang_doc.c` is outside this card's whitelist, so it was not touched.
  Measured behavior: a `///` comment before `#struct` binds to the next documentable declaration
  (per `syntax-v0.1.md` §4.0, `#struct` is not documentable), so consecutive comments can both
  attach to the following declaration without a `DC001` warning. **Owner decision requested**: a
  follow-up card extending the doc model, or an ADR amendment dropping that consequence.
- **Comment language**: the first session wrote new comments in Chinese following surrounding
  file style. During the takeover closeout (owner: "接手工作，继续"), all newly added Chinese comments
  in `src/`, `tests/unit/test_lang_exec.c` and the docstring/comments/status prints in
  `tests/compare_nasm/nasm_struct_layout.py` were translated to English per `AGENTS.md` §1, verified
  by script (zero new CJK comment blocks vs `HEAD`) and re-formatted with `clang-format` 23.1.4. Any
  Chinese still visible in `git diff` of `src/lang_ast.h` enum lines is pre-existing comment text
  shifted by one space of column alignment, left untouched per the do-not-translate-existing rule.
- The spec gained the edge cases the implementation settles (empty struct, reserved field names,
  `#struct` in a macro body, imported struct types, the miss fallback) in §4.9 / §8.2 with the
  zh-Hans mirror; `docs/diagnostics.md` regenerated for `EX077`–`EX080` (611 codes, 1723/1723
  call sites).
- **Takeover completion (2026-12-28, takeover session)**: the interrupted session had pre-checked
  the `development-log.md` checkbox before appending the chronicle entry and left `607`/`1707` stale
  in two `development-status.md` lines and `high-level-design.md` unbumped. The takeover session
  wrote the log entry (0.523), bumped `high-level-design.md` to 0.60, regenerated `context-map.md`,
  aligned all status numbers with command measurements, ran final T3 (`temp/tc458-verify.log`),
  set the card `Done` (commit still pending §9 authorization), and recorded the `lang_doc.c` item
  in `development-status.md` Open Items and `SESSION-20261228-06.md`.