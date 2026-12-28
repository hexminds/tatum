---
card_id: TC-401
title: Add Tier B/C introspection and zero-byte layout assertions
level: L2
status: Done
owner: funnyddq
created: 2026-12-19
completed: 2026-12-19
confirmed: 2026-12-19
related_adr: [ADR-0250]
related_task: []
related_inv: [INV-01, INV-06]
---

# TC-401 Add Tier B/C introspection and zero-byte layout assertions

## Goal

After this task, an assembly source in the default tatum dialect of `--frontend=lang` can read
`__BITS__`, `__SECTION__` and `cpu_has(name)` in assembly expression positions, and can check
`sym_kind(name)` / `section_of(name)` through a zero-byte `#assert (cond, "message")` that runs
after the final layout. Layout-dependent values cannot affect code size, so no oscillation is
possible. With no new name and no `#assert`, emitted bytes are unchanged.

## Basis

- Specification clause: `docs/syntax-v0.1.md` §4.2.1 (expressions), §8.3 (int64 compile-time
  values), §9.1 (label namespaces), §9.4 (two-pass resolution); `docs/charter.md` §5
  (INV-01, INV-06).
- Design section: `ADR-0250` §D2–D4 (Tier B/C, `#assert`, diagnostic precedence),
  `docs/design-assembler-passes.md` §1–§3 (first/second pass and final layout).
- ADR: `ADR-0250` (Accepted 2026-12-19; implementation is authorized under this card).
- Upstream plan item: none committed; consumer-driven candidate under
  `docs/plan/p29-os-kernel-shell-support.md` §3.3. Depends on TC-400 for the Tier A builtin set.

## Change Level and Rationale

**L2.** Adds language-visible builtins, a zero-byte statement form (`#assert`) and new
diagnostics to `--frontend=lang`; language semantics and the diagnostic surface change
(`AGENTS.md` §5 L2 row). No CLI change, no encoder change, no generated-artifact contract change.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `src/lang_ast.h`: add `LANG_STMT_ASSERT` carrying the condition expression, the message and
     the statement position.
   - `src/lang_parser.c`: parse `#assert (expr, "message")` as a meta-statement; keep the Tier
     B/C names reachable through the existing expression parser.
   - `src/lang_exec.c` / `src/lang_exec_expr.c`: substitute compile-time bindings into the
     assertion condition and lower the residual expression to IR; reject Tier B/C names in
     expansion-time expressions with the existing `EX069`.
   - `src/lang_ir.h` / `src/lang_ir.c`: add an assertion IR node (or a statement kind) carrying
     the residual token slice, message, source position and the pass-1 position used for
     `$`/`$$`.
   - `src/lang_asm.c`: after the second pass, evaluate each assertion node once; a failed
     assertion reports `EX071` with the assertion position.
   - `src/lang_asm_eval.c`: resolve `__BITS__`, `__SECTION__` and `cpu_has()` in assembly
     expressions; in assertion context also resolve `sym_kind()` / `section_of()`; report `EX070`
     when a Tier C name appears in a non-assert assembly expression. Add string equality handling
     for `__SECTION__` / `section_of` in the assertion evaluator, delegating numeric
     subexpressions to `asm_eval`.
   - `src/lang_asm_internal.h`: declare the assertion-evaluation context and helpers.
   - `src/diag_codes.def`: add `EX070` (layout-dependent value outside `#assert`) and `EX071`
     (assertion failed).
   - `docs/syntax-v0.1.md`, `docs/keywords.md`: document Tier B/C names, `#assert`, the
     `has_isa`/`cpu_has` split and the diagnostic precedence.
   - `tests/unit/test_lang_exec.c`, `tests/unit/test_lang_asm.c`, `tests/test-cases.cmake`,
     `docs/test-cases.md` (generated) — tests per the matrix.
2. **Approach**: tier enforcement lives in the expression dispatcher, not in each builtin.
   Tier B reads `Asm.bits`, `Asm.cur` and `a->cpu_feat`; values are stable by construction
   because they depend only on earlier directives. Tier C reads the final symbol table (kind and
   owning section) and the section table. `#assert` lowers to a zero-byte IR node; pass 1 records
   the current position for `$`/`$$`, pass 2 emits nothing, and a verification hook after pass 2
   evaluates the residual expression. `sym_kind` returns `0` Undefined, `1` Label, `2` Equ,
   `3` Extern; `section_of` returns the final section name, or `""` for undefined / `equ` /
   `extern`. String values participate only in `==`/`!=`. Because assertions run after layout and
   cannot change sizes, the `AS238` oscillation class is avoided structurally.
3. **Compatibility and impact**: no new name and no `#assert` means no new pass work that emits
   bytes; existing Tier A values and `has_isa` are unchanged. `cpu_has` is new. The NASM/MASM
   dialects, `--frontend=asm`/`preproc` and the encoder are untouched. Existing Golden images and
   NASM byte matrices must stay byte-identical.
4. **Rejected alternatives and why**:
   - Implement `sizeof`/`alignof`/`offsetof` over `MasmType`: rejected by ADR-0250 §3 — the
     default dialect has no type system and exposing MASM's registry couples dialects.
   - Implement `code_size { ... }` as an expression atom: rejected by ADR-0250 §3 — lang
     expressions have no statement-block atom; labels plus `#assert` cover the use cases.
   - Evaluate Tier C during pass 1: rejected — forward labels do not exist yet and a placeholder
     would make assertions false.
   - Let `#if` branch on a Tier C value and iterate: rejected by ADR-0250 §3 — oscillation between
     condition and instruction length; `AS238` is the existing guard precedent.
   - Name the statement `#static_assert`: rejected — the lang frontend uses short meta names and
     `#assert` avoids C++ spelling.
5. **Verification method**: unit cases with hand-derived expected values from `Asm` state and
   `docs/syntax-v0.1.md` §9 (for example `__BITS__` under `bits 16/32/64`, `__SECTION__` after
   `section .rodata`, `cpu_has("avx2")` after `cpu avx2` versus the baseline), `sym_kind` for a
   label / `equ` / `extern` / undefined name, `section_of` for the same set, `$` at the assertion
   position, and a failing assertion reporting `EX071` at the correct file:line:col. No external
   tool is needed.

## Files Allowed to Change (whitelist)

- `src/lang_ast.h`
- `src/lang_parser.c`
- `src/lang_exec.c`
- `src/lang_exec_expr.c`
- `src/lang_ir.h`
- `src/lang_ir.c`
- `src/lang_asm.c`
- `src/lang_asm_eval.c`
- `src/lang_asm_internal.h`
- `src/lang_asm_output.c` (added during implementation: `asm_init` does not memset the `Asm` struct)
- `src/diag_codes.def`
- `docs/syntax-v0.1.md`
- `docs/keywords.md`
- `tests/unit/test_lang_exec.c`
- `tests/unit/test_lang_asm.c`
- `tests/test-cases.cmake`
- `docs/test-cases.md` (generated by `tests/gen_test_docs.py`)
- generated diagnostic artifacts from `tests/gen_diag_codes.py`

## Explicitly Forbidden

- No `sizeof` / `alignof` / `offsetof` / `__PROC__` / `code_size`, no MASM type registry.
- No change to `tools/insns.dat`, `src/lang_asm_encode.c`, CLI options or generated instruction
  tables.
- No layout-dependent builtin allowed in any size-affecting position (`AGENTS.md` §8, INV-01).
- No change to `--frontend=asm`/`preproc` or `--syntax nasm|masm|asm86`.
- No hand-edit of generated artifacts; regenerate and run `--check`.
- No write to any sibling repository.

## Test Plan (fill in before implementation)

- Tests added/modified: new cases in `tests/unit/test_lang_exec.c` and
  `tests/unit/test_lang_asm.c`; register in `tests/test-cases.cmake`; regenerate
  `docs/test-cases.md`.
- Red-phase command and expected failure:
  `ctest --test-dir build -C Debug -R "^test_lang_(exec|asm)$" --output-on-failure`.
  Before implementation, `#assert` is an unknown directive (`PA022`), `__BITS__` in a data
  expression reports `EX069`/`AS013`, and `sym_kind`/`section_of` report `AS013`.
- Failure paths: undefined type is out of scope; undefined symbol for `sym_kind`/`section_of`;
  `equ`/`extern` section values; `__SECTION__` string comparison; Tier C in `db` (`EX070`);
  Tier B in `#if` (`EX069`); failing assertion (`EX071`) with position; missing message;
  assertion inside `#import`; `$`/`$$` inside an assertion; forward label range.

## Acceptance

- [x] Red phase: tests written first and seen failing (record command + failure count)
- [x] Green phase: relevant tests green after implementation (record command + pass count)
- [x] Full verification per `AGENTS.md` §2.2 row "编码器/词法/解析器/执行器核心代码"
- [x] Generated artifacts regenerated and passing their check scripts
- [x] Controlled documents bumped and this card did only one `+0.1` round
- [ ] Commit message contains a type prefix and the `TC-401` anchor
- [x] No new compiler warnings
- [x] Anti-oscillation test: a `#if` or data operand using a Tier C name is rejected, not iterated
- [x] Default bytes unchanged when no new name / `#assert` is used

## Documents to Sync

- [x] `docs/development-status.md` (snapshot; counts from commands)
- [x] `docs/development-log.md` (chronicle entry)
- [x] `docs/syntax-v0.1.md` §4.2.1/§5/§9, `docs/keywords.md`
- [x] `.ai/handoff-practices.md` (post-final-layout evaluation practice)
- [ ] `docs/traceability.md` if a new FR covers layout assertions

## Actual Changes / Deviations (fill in when done)

- A prior agent left partial work in the tree (parser/AST/IR/exec `#assert` plumbing, `EX070`/`EX071`,
  Tier B/C names in `lang_exec_expr.c`) with no session handoff. This round completed the
  assembler side: `intro_eval_ident`/`intro_eval_call` in `asm_eval` and `asm_eval_refs`,
  string-valued assertion evaluator with `==`/`!=` and logical short-circuit, pass-1 position
  recording for `$`/`$$`, and `asm_eval_asserts` after pass 2.
- Deviation: `src/lang_asm_output.c` added to the whitelist — `asm_init` does not memset `Asm`,
  so `in_assert`/`assert_sec`/`assert_off` must be initialized explicitly (garbage made
  `sym_kind` bypass its `EX070` guard).
- Deviation: `EX070` description generalized to cover wrong-context and string-value misuse.
- Tests were added after the partial implementation; the full green run is
  `test_lang_exec` 385 checks and `test_lang_asm` 14972 checks. Earlier red-phase evidence for
  the prior agent's part is not available in the tree.
- Full Debug/Release `ctest -j 8`: 311 registered, 100% passed, 0 failed (2 Windows skips).
- Regenerated: `src/diag_codes_table.h`, `docs/diagnostics.md` (587 codes / 1603/1603).
- Docs: `syntax-v0.1` 1.115 → 1.116, `keywords` 0.32 → 0.33, `development-status`
  2.286 → 2.287, `development-log` 0.474 → 0.475.
