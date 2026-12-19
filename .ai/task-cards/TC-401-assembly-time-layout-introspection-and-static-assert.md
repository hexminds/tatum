---
card_id: TC-401
title: Add Tier B/C layout introspection and zero-byte static assertions
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-19
confirmed: 2026-12-19
related_adr: [ADR-0250]
related_task: []
related_inv: [INV-01, INV-06]
---

# TC-401 Add Tier B/C layout introspection and zero-byte static assertions

## Goal

After this task, an assembly source in `--frontend=lang` can read `__BITS__`, `__SECTION__`, `__PROC__`,
current-CPU `has_isa(name)`, `sizeof`/`alignof`/`offsetof` (Tier B), and check `sym_kind`,
`section_of` and `code_size { ... }` (Tier C) through a zero-byte `#static_assert` that runs after
final layout. Layout-dependent builtins cannot affect code size, so no oscillation is possible.

## Basis

- Specification clause: `docs/syntax-v0.1.md` §4.2.1 / §8.3, `docs/charter.md` §5 (INV-01, INV-06).
- Design section: `ADR-0250` §D2–D3, `docs/design-assembler-passes.md` §3 (two-pass state reset),
  `src/lang_asm.c` §`relax_step` / `AS238` (non-convergence precedent).
- ADR: `ADR-0250` (Accepted 2026-12-19; implementation is authorized under this card).
- Upstream plan item: none committed; consumer-driven candidate under
  `docs/plan/p29-os-kernel-shell-support.md` §3.3. Depends on TC-400 for the Tier A builtin set.

## Change Level and Rationale

**L2.** Adds language-visible builtins, a new statement form (`#static_assert`) and new diagnostics
to `--frontend=lang`; language semantics and the diagnostic surface change (`AGENTS.md` §5 L2 row).
No CLI change, no encoder change, no generated-artifact contract change.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `src/lang_ast.h` / `src/lang_parser.c` — add the `#static_assert(expr, "message")` statement
     node and parse the new builtin names; keep `code_size { ... }` as a block operand.
   - `src/lang_exec.c` / `src/lang_exec_expr.c` — pass Tier B/C names through to assembly context
     (do not evaluate them at expansion time); Tier B names usable in data statements.
   - `src/lang_asm_eval.c` — evaluate Tier B names from `Asm` state and Tier C names in a
     post-final-layout verification callback; add the wrong-position diagnostic.
   - `src/lang_asm_directive.c` — implement `#static_assert` and the `code_size { ... }` block
     size query using `a->secs[].size`/`bytes.len` after layout.
   - `src/lang_asm_internal.h` — declare the shared helpers; reuse `masm_type_find()`/
     `masm_field_find()` and `cpu_has()` rather than duplicating lookups.
   - `src/diag_codes.def` — add codes for wrong context/position, unknown type or field, and
     assertion failure (exact `EX`/`AS` numbers assigned at implementation time; `EX070`+
     reserved by TC-400).
   - `docs/syntax-v0.1.md`, `docs/keywords.md` — document Tier B/C names and `#static_assert`.
   - `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_exec.c`, `tests/test-cases.cmake`,
     `docs/test-cases.md` (generated) — tests per the matrix.
2. **Approach**: tier enforcement lives in the expression dispatcher, not in each builtin. Tier B
   reads `Asm.bits`, `Asm.cur`, `Asm.proc[]`, `a->cpu_feat`, and `MasmType` fields; values are
   stable by construction because a type's layout is fixed at declaration. Tier C is evaluated in
   a new verification step after the final pass (`src/lang_asm.c` after `pass == 2`), with
   `symbol → kind/section` lookups and a byte-count query for `code_size`. `#static_assert` emits
   zero bytes and is skipped for byte accounting in both passes. A Tier C builtin in any other
   position reports `EX070`; a failing assertion reports `EX071` with source position (INV-06).
3. **Compatibility and impact**: no builtin name introduced by TC-400 changes value. Tier B
   `has_isa` differs from Tier A deliberately (current `cpu` directive vs CLI baseline), as
   documented in ADR-0250 §D2. Default output bytes must be unchanged: no directive means no new
   pass work that emits bytes. The new verification step runs only when a `#static_assert` exists.
4. **Rejected alternatives and why**:
   - Evaluate `sym_kind`/`section_of` during pass 1: rejected — forward labels do not exist yet and
     a placeholder would make INV-01 assertions false.
   - Let `#if` branch on `code_size` and iterate: rejected by ADR-0250 §3 — oscillation between
     condition and instruction length; `AS238` is the existing guard precedent.
   - Implement assertions as a preprocessor `%assert` macro: rejected — cannot see assembler
     layout, and the macro layer has no `Asm` state by design (ADR-0243).
5. **Verification method**: unit cases with hand-derived expected values from
   `src/lang_asm_internal.h` structures (e.g. `sizeof(T)` from a known `MasmType`, `offsetof` from
   a known field, `code_size { nop } == 1` at 64-bit, `sym_kind` for label/equ/extern/undefined),
   plus a negative case proving a `#if` using `code_size` reports `EX070` and a failing assertion
   reports `EX071` at the correct file:line:col.

## Files Allowed to Change (whitelist)

- `src/lang_ast.h`
- `src/lang_parser.c`
- `src/lang_exec.c`
- `src/lang_exec_expr.c`
- `src/lang_asm_eval.c`
- `src/lang_asm_directive.c`
- `src/lang_asm_internal.h`
- `src/lang_asm.c` (post-final-layout verification hook only)
- `src/diag_codes.def`
- `docs/syntax-v0.1.md`
- `docs/keywords.md`
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_exec.c`
- `tests/test-cases.cmake`
- `docs/test-cases.md` (generated by `tests/gen_test_docs.py`)
- generated diagnostic artifacts from `tests/gen_diag_codes.py`

## Explicitly Forbidden

- No change to `tools/insns.dat`, `src/lang_asm_encode.c`, CLI options, or generated instruction
  tables.
- No layout-dependent builtin allowed in any size-affecting position (`AGENTS.md` §8, INV-01).
- No hand-edit of generated artifacts; regenerate and run `--check`.
- Implementation is authorized by this Confirmed card after TC-400; stay inside the whitelist.
- No write to any sibling repository, including `matum/.ai/inbox/` and `atalanta/`.

## Test Plan (fill in before implementation)

- Tests added/modified: new cases in `tests/unit/test_lang_asm.c` / `test_lang_exec.c`; register
  in `tests/test-cases.cmake`; regenerate `docs/test-cases.md`.
- Red-phase command and expected failure: `<to be recorded>` — expected failing cases: Tier B/C
  names produce unknown-name errors; `#static_assert` is an unknown statement; `code_size` in `#if`
  is not rejected.
- Failure paths: undefined type/field; union vs struct offsets; wrong mode (`bits 16` vs `bits 64`);
  Tier C in `#if`; assertion failure position; block with forward label inside `code_size`.

## Acceptance

- [ ] Red phase: tests written first and seen failing (record command + failure count)
- [ ] Green phase: relevant tests green after implementation (record command + pass count)
- [ ] Full verification per `AGENTS.md` §2.2 row "编码器/词法/解析器/执行器核心代码"
- [ ] Generated artifacts regenerated and passing their check scripts
- [ ] Controlled documents bumped and this card did only one `+0.1` round
- [ ] Commit message contains a type prefix and the `TC-401` anchor
- [ ] No new compiler warnings
- [ ] Anti-oscillation test: a `#if` using `code_size` is rejected, not iterated
- [ ] Default bytes unchanged: NASM matrices and existing Golden files byte-identical

## Documents to Sync

- [ ] `docs/development-status.md` (snapshot; counts from commands)
- [ ] `docs/development-log.md` (chronicle entry)
- [ ] `docs/syntax-v0.1.md` §4.2.1/§8.3, `docs/keywords.md`
- [ ] `docs/adr/README.md` index entry for ADR-0250
- [ ] `.ai/handoff-practices.md` (post-final-layout evaluation practice)

## Actual Changes / Deviations (fill in when done)

None — Draft only; no implementation has been performed.
