---
card_id: TC-407
title: Extend lang-frontend introspection with symbol metadata, mnemonic/segment-register queries, __CPU__ and section attributes
level: L2
status: Done
owner: funnyddq
created: 2026-12-20
completed: 2026-12-20
confirmed: 2026-12-20
related_adr: [ADR-0255]
related_task: []
related_inv: [INV-01, INV-06]
---

# TC-407 Extend lang-frontend introspection with symbol metadata, mnemonic/segment-register queries, __CPU__ and section attributes

## Goal

After this task, a `--frontend=lang` source (default tatum dialect) can read, at expansion time
(`#if`, `#const`, `#var`, `#expr`, macro bodies), the two read-only shape predicates
`is_mnemonic(name)` and `is_segment_register(name)`; in assembly expressions and `#assert`, the
numeric `__SECTION_FLAGS__`; and inside `#assert` only, the final symbol metadata
`sym_type(name)`/`sym_bind(name)`/`sym_vis(name)`/`sym_global(name)`, the string `__CPU__`
(`==`/`!=` only), and the numeric `__SECTION_ALIGN__`. With no new builtin and no `#assert`,
emitted bytes are unchanged for every format and dialect.

## Basis

- Specification clause: `docs/syntax-v0.1.md` §4.2.1 / §8.3 / §9; `docs/charter.md` §5
  (INV-01, INV-06).
- Design section: `ADR-0250` §D1–D5 (three-tier discipline, `#assert`, diagnostic precedence).
- ADR: `ADR-0255` (Accepted 2026-12-20; implementation is authorized under this card).
- Upstream plan item: none committed; consumer-driven candidate under
  `docs/plan/p29-os-kernel-shell-support.md` §3.3. Depends on TC-400 (Tier A
  `query_kind`/`eval_query_builtin`) and TC-401 (`#assert`, `intro_eval_ident`/`intro_eval_call`/
  `assert_string_value`, `EX069`/`EX070`), whose machinery this card reuses.

## Change Level and Rationale

**L2.** Adds nine language-visible builtins to `--frontend=lang`; language semantics and the
diagnostic surface change (`AGENTS.md` §5 L2 row). No CLI change, no encoder change, no
generated-artifact contract change, so it does not reach L3.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `src/lang_parser.c` — add `is_mnemonic`/`is_segment_register` to `is_operand_predicate`
     (the ADR-0243 reserved-name list) so their operand is captured raw, exactly like
     `is_label`/`op_size`.
   - `src/lang_exec_expr.c` — add `QUERY_IS_MNEMONIC`/`QUERY_IS_SEGREG` to
     `query_kind`/`eval_query_builtin`; extend `introspect_assembly_context` with `__CPU__`,
     `__SECTION_FLAGS__`, `__SECTION_ALIGN__`, `sym_type`, `sym_bind`, `sym_vis`, `sym_global` so
     expansion-time use of the Tier B/C names reports `EX069`.
   - `src/lang_asm_eval.c` — `intro_eval_ident`: `__SECTION_FLAGS__` (numeric, `Section.flags`),
     `__CPU__` (string, `EX070` in a numeric context), `__SECTION_ALIGN__` (`EX070` outside
     `#assert`); `intro_eval_call`: `sym_type`/`sym_bind`/`sym_vis`/`sym_global` (`EX070` outside
     `#assert`); `assert_string_value`: `__CPU__` (string, alongside `__SECTION__`).
   - `src/diag_codes.def` — no new codes expected: `EX067`/`EX069`/`EX070`/`EX071`/`AS013` already
     cover the contexts; add a code only if a genuinely new condition appears.
   - `docs/syntax-v0.1.md`, `docs/keywords.md` — document the nine names, their tiers and values.
   - `tests/unit/test_lang_exec.c`, `tests/unit/test_lang_asm.c`, `tests/test-cases.cmake`,
     `docs/test-cases.md` (generated) — tests per the matrix.
2. **Approach**: Tier A reuses the read-only `lang_is_mnemonic`/`lang_is_segment_register` from
   `src/lang_asm_names.c` (already exposed via `lang_asm.h`; no modification) — a single-identifier
   operand yields `1`/`0`, a non-identifier operand yields `0`, no capability check, no diagnostic;
   in an assembly operand they keep `AS013`. Tier B `__SECTION_FLAGS__` reads `Section.flags`
   (stable: set at section creation or at a `section` directive declaring attributes, never raised
   by `align`/`sectalign`/data/instruction directives inside the section); `__CPU__` reads
   `Asm.cpu_name` (or `"all"`). Tier C runs only when `a->in_assert`, at the same point as
   `sym_kind`/`section_of`: `sym_type`/`sym_vis`/`sym_global` read the `LangObjSym` record fields
   verbatim; `sym_bind` reproduces `lang_obj_add_sym`'s derivation (`bind != LOCAL ? bind :
   (global ? GLOBAL : LOCAL)`); an undefined name or an `equ` returns `0` for all four; an `extern`
   symbol returns `sym_global`/`sym_bind` = `1`. `__SECTION_ALIGN__` mirrors `asm_finalize_obj`'s
   `os->align` (`attr_align` for `-f bin`, else `max(attr_align, max_align)`). Tier enforcement
   stays in the dispatchers, not in each builtin.
3. **Compatibility and impact**: no new name and no `#assert` → byte-identical output. Existing
   Tier A values, `has_isa`, `cpu_has`, `sym_kind`/`section_of` are unchanged. `--frontend=asm`/
   `preproc`, `--syntax nasm|masm|asm86` and the encoder are untouched. Existing Golden images and
   NASM byte matrices stay byte-identical.
4. **Rejected alternatives and why**: `__SECTION_ALIGN__` as Tier B (rejected — `attr_align`/
   `max_align` are raised later in the section, so a mid-section value is not final and could
   reintroduce the `AS238` oscillation class); `sym_*` at expansion time (rejected — final metadata
   is only known after layout); `__CPU__` numeric (rejected — the numeric question is already
   `cpu_has`); folding `sym_global` into `sym_bind` (rejected — loses the `weak` distinction and the
   export-group fact); a per-format normalized `__SECTION_FLAGS__` (rejected — the ELF64 `SHF_*`
   vocabulary is already the canonical internal representation); capability check inside
   `is_mnemonic` (rejected — `lang_is_mnemonic` is a pure name-shape predicate).
5. **Verification method**: unit cases with hand-derived values from `Asm.sym_order` records
   (`global foo` → `sym_bind == 1`, `weak foo` → `sym_bind == 2`, `extern bar` → `sym_global`/
   `sym_bind == 1`, undefined → all `0`), `Section.flags` (`.data` → `SHF_WRITE|SHF_ALLOC` = 3),
   `Asm.cpu_name` (default `"all"`, after a `cpu` directive), and `attr_align`/`max_align`
   (`align 32` vs `db` widths) against `asm_finalize_obj`'s `sh_addralign`.

## Files Allowed to Change (whitelist)

- `src/lang_parser.c`
- `src/lang_exec_expr.c`
- `src/lang_asm_eval.c`
- `src/diag_codes.def`
- `docs/syntax-v0.1.md`
- `docs/keywords.md`
- `tests/unit/test_lang_exec.c`
- `tests/unit/test_lang_asm.c`
- `tests/test-cases.cmake`
- `docs/test-cases.md` (generated by `tests/gen_test_docs.py`)
- generated diagnostic artifacts from `tests/gen_diag_codes.py` (only if a new code is added)

## Explicitly Forbidden

- No change to `src/lang_asm_names.c` (its predicates are reused as-is), `src/lang_asm_encode.c`,
  `tools/insns.dat`, or any generated instruction table.
- No layout-dependent builtin allowed in any size-affecting position (`AGENTS.md` §8, INV-01).
- No change to `--frontend=asm`/`preproc` or `--syntax nasm|masm|asm86`, no CLI option, no new
  output format.
- No hand-edit of generated artifacts; regenerate and run `--check`.
- No write to any sibling repository.

## Test Plan (fill in before implementation)

- Tests added/modified: new cases in `tests/unit/test_lang_exec.c` (Tier A) and
  `tests/unit/test_lang_asm.c` (Tier B/C); register in `tests/test-cases.cmake`; regenerate
  `docs/test-cases.md`.
- Red-phase command and expected failure:
  `ctest --test-dir build -C Debug -R "^test_lang_(exec|asm)$" --output-on-failure`. Before
  implementation, the new names report `EX028 undefined function` (Tier A, expansion),
  `AS013`/`EX069` (Tier B/C) depending on position; record the failing count.
- Failure paths: `is_mnemonic()`/`is_segment_register()` empty or top-level-comma operand
  (`EX067`); non-identifier operand → `0`; `__CPU__` in a numeric context (`EX070`); `sym_*`/
  `__SECTION_ALIGN__` in a non-`#assert` assembly expression (`EX070`); `sym_*`/`__CPU__`/
  `__SECTION_FLAGS__`/`__SECTION_ALIGN__` at expansion time (`EX069`); `sym_*` with a
  non-identifier argument (`EX024`).

## Acceptance

- [ ] Red phase: tests written first and seen failing (record command + failure count)
- [ ] Green phase: the relevant tests all green after implementation (record command + pass count)
- [ ] Full verification run per `AGENTS.md` §2.2 row "编码器/词法/解析器/执行器核心代码"
- [ ] Generated artifacts regenerated and passing their check scripts
- [ ] Controlled documents bumped and this card did only one `+0.1` round
- [ ] Commit message contains a type prefix and the `TC-407` anchor
- [ ] No new compiler warnings
- [ ] Default bytes unchanged: NASM byte matrices and existing Golden files byte-identical (full Debug/Release CTest green)

## Documents to Sync

- [ ] `docs/development-status.md` (snapshot)
- [ ] `docs/development-log.md` (chronicle entry)
- [ ] `docs/syntax-v0.1.md` §4.2.1, `docs/keywords.md`
- [ ] `docs/adr/README.md` index entry for ADR-0255 (already Accepted in this card's pre-work)
- [ ] `docs/traceability.md` — no new FR; introspection maps to existing FRs, no change needed

## Actual Changes / Deviations (fill in when done)

- (none yet)
