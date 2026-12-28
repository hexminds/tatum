---
card_id: TC-387
title: "P27-M3: lang operand parameter categories (`reg`/`mem`/`imm`) and compile-time predicates (`is_reg`/`is_mem`/`is_imm`)"
level: L2
status: Done
owner: funnyddq
created: 2026-12-17
completed: 2026-12-17
confirmed: 2026-12-17
related_adr: [ADR-0243, ADR-0029, ADR-0035, ADR-0037, ADR-0038, ADR-0056, ADR-0242]
related_task: [P27-M3]
related_inv: [INV-01, INV-02, INV-03, INV-05, INV-06, INV-08]
---

# TC-387: P27-M3 — `lang` operand semantic parameter categories and compile-time predicates

## Goal

Implement ADR-0243 (P27-M3) on top of the P27-M2 expansion chain:

1. Add the macro-only operand parameter categories `reg`, `mem`, and `imm` to `#macro`
   signatures (closed category set: `tokens`/`ident`/`value`/`stmt`/`reg`/`mem`/`imm`) and reject
   them on `#expr` definitions with `PA026`.
2. Add one shared token-shape classifier (`LangOperandClass` / `LANG_OPERAND_*` and
   `lang_operand_classify`) reusing read-only `lang_cpu_tables` through `lang_is_register()` plus
   a new read-only segment-register helper, enforcing `reg`/`mem`/`imm` at macro invocation time
   (`EX064`–`EX066`) and validating defaults at the same call site.
3. Add reserved compile-time predicates `is_reg(operand)`, `is_mem(operand)`, and `is_imm(operand)`:
   raw operand-token capture in the parser, caller/current-scope substitution and classification in
   `lang_exec_expr`, empty/top-level-comma diagnostics `EX067`, and `1`/`0` results usable in any
   compile-time expression (`#if`, `#const`, `#var`, assignments, `#expr` bodies).

## Basis

- `docs/adr/0243-lang-operand-parameter-categories.md` D1–D5 (Accepted 2026-12-17; covers P27-M3).
- `docs/plan/roadmap.md` §17 P27-M3 row.
- `docs/syntax-v0.1.md` §4.2.1 (`defined`/`is_macro` special forms), §4.4 (parameter category set
  and deferred operand categories); `docs/macro-system.md` Decision 9/10.
- `src/lang_ast.h` / `src/lang_ast.c` (`LangParamClass`, `LangParam`, `LangExpr` call node,
  `lang_expr_free`); `src/lang_parser.c` (`param_class`, `parse_params`, `parse_expr_def`,
  `parse_macro_def`, `parse_call_args`, `parse_atom`).
- `src/lang_exec_internal.h` (`LVal`, `Scope`, `MacroDef`, `Exec`); `src/lang_exec_macro.c`
  (`bind_macro_arg`, `call_macro`, `subst_tokens`); `src/lang_exec_expr.c` (`eval_special_form`,
  `eval_call`, `bind_expr_param`).
- `src/lang_cpu_tables.h` (`RegDef`, `REGS[]`, `sreg`); `src/lang_asm.h` / `src/lang_asm_names.c`
  (`reg_lookup`, `lang_is_register`, `prefix_kind` segment check); ADR-0029 (register-name binary
  search and read-only table sharing).
- `src/diag_codes.def` / `tests/gen_diag_codes.py` (diagnostic registry and coverage gate),
  ADR-0056; ADR-0242 (macro expansion traceback).

## Change Level and Rationale

L2: changes `--frontend=lang` language-visible macro parameter semantics, expression special-form
surface, and adds five diagnostics (`PA026`, `EX064`–`EX067`). Covered by Accepted `ADR-0243`;
commit authorized by the approved P27 plan (roadmap §17: each batch ends with its own commit).

## Design Scheme (Required Before Coding)

### 1. Changes and Files

- `src/lang_ast.h` / `src/lang_ast.c`: extend `LangParamClass` with `LANG_PARAM_REG`,
  `LANG_PARAM_MEM`, `LANG_PARAM_IMM`; add AST-owned `LangTok *raw` and `size_t n_raw` to
  `LangExpr.u.call` (token texts borrowed from `LangPool`); free `raw` in `lang_expr_free`.
- `src/lang_parser.c`: `param_class()` recognizes `reg`/`mem`/`imm`; `parse_params()` takes a
  `macro_ctx`/allow-operand-classes flag so `parse_expr_def` reports `PA026` at the class token
  while `parse_macro_def` accepts them. In `parse_atom`, special-case unqualified `is_reg(`,
  `is_mem(`, `is_imm(` and capture raw tokens up to the matching `)` at delimiter depth zero,
  balancing nested `()`/`[]` (existing `PA004`/`PA007`/`PA009` on unbalanced input).
- `src/lang_asm.h` / `src/lang_asm_names.c`: add read-only `lang_is_segment_register(const char *)`
  backed by `reg_lookup()` + `RegDef.sreg` (no second register list).
- `src/lang_exec_internal.h`: declare `LangOperandClass { LANG_OPERAND_NONE, _REG, _MEM, _IMM }` and
  `lang_operand_classify(const LangTok *v, size_t n)`.
- `src/lang_exec_macro.c`: implement the classifier per D2 (single token register via
  `lang_is_register`; optional segment-register prefix + `:` + `[`...`]` occupying the whole slice
  with non-empty interior; non-empty non-reg/non-mem slice with no `[`/`]`/`,` and no segment
  prefix). Extend `bind_macro_arg` for `reg`/`mem`/`imm`: substitute tokens through caller scope,
  classify, bind accepted slice as `LVAL_TOKENS` (owned, like `tokens`), and report
  `EX064`/`EX065`/`EX066` at the macro call statement `line`/`col` naming the parameter. Defaults
  take the same path.
- `src/lang_exec_expr.c`: evaluate `is_reg`/`is_mem`/`is_imm` as reserved special forms before user
  `#expr` lookup: reject empty or top-level comma raw argument with `EX067` at the predicate call
  position, otherwise substitute raw tokens via `subst_tokens` in the current scope, classify with
  `lang_operand_classify`, and return `1`/`0`.
- `src/diag_codes.def`: append `PA026` and `EX064`–`EX067` with ADR-0243 D4 messages; regenerate
  `src/diag_codes_table.h` and `docs/diagnostics.md` via `tests/gen_diag_codes.py` (578 → 583
  codes; coverage 1545/1545 → 1550/1550).
- Tests: `tests/unit/test_lang_parser.c` (new categories/defaults, `PA026`, predicate raw-token AST
  and empty raw); `tests/unit/test_lang_exec.c` (positive binding/defaults/forwarding/shared
  tokens, literal/parameter/`#const`/`#var`/`#if`/`#expr` predicates, `EX064`–`EX066` shapes,
  defaults mismatches, `EX067`, `EX032` on a tokens-class `#expr` parameter while a value-class
  `#expr` parameter stays usable); `tests/unit_tests.py` new
  `TestLangOperandCategories` (compiled bytes for categories and predicates, diagnostics/positions,
  nested `EX015` traceback, variadic comma `EX067`).
- Docs: `docs/adr/0243-lang-operand-parameter-categories.md` (Accepted v0.2),
  `docs/adr/README.md`, `docs/syntax-v0.1.md`, `docs/macro-system.md`, `docs/plan/roadmap.md`,
  `docs/development-status.md`, `docs/development-log.md`; `.ai/task-cards/`, `.ai/sessions/`,
  `.ai/handoff-practices.md`.

### 2. Approach

- **One classifier**: `lang_operand_classify()` is the only token-shape decision procedure; both
  macro argument binding and predicates call it, so accepted categories and predicate results agree
  by construction. It allocates nothing and emits no diagnostics.
- **Parameter binding**: accepted `reg`/`mem`/`imm` arguments behave like `tokens` after the check
  (`LVAL_TOKENS`, `toks_owned = true`), preserving verbatim substitution (symbols, `$`/`$$`,
  arithmetic/parenthesized text not evaluated at macro time).
- **Raw predicate capture**: the parser stores a copied token slice; execution substitutes any
  parameter/`#const`/`#var` bindings from the current scope, then classifies. A tokens-class
  `#expr` parameter remains `LVAL_EXPR` and hits existing `EX032` under arbitrary token
  substitution; a value-class `#expr` parameter is evaluated to an integer and classifies as an
  immediate.
- **Diagnostics**: operand category errors use the call statement's existing `line`/`col`, so
  nested invocations carry ADR-0242 `EX015` expansion-chain notes; `PA026` points at the offending
  class token; `EX067` points at the predicate call start.
- **Red-phase scaffolding**: add only the `LangParamClass` enumerators and `LangExpr.u.call` raw
  fields needed for the new tests to compile, with no parser/executor behavior (tests must fail on
  assertions, not on compilation).

### 3. Compatibility and Impact

- Existing four categories (`tokens`/`ident`/`value`/`stmt`) and `defined()`/`is_macro()` behavior
  stay unchanged; `tokens` remains the unchecked escape hatch.
- `is_reg`/`is_mem`/`is_imm` become reserved builtin names (`#expr` definitions with those names
  are shadowed); documented in ADR-0243 consequences.
- `--frontend=asm`/`preproc`, `--syntax=nasm`/`masm` operand parsing, CLI options, listing/debug
  output, and generated object bytes for existing programs are unchanged (only new accepted macro
  forms add behavior).
- New diagnostics increase the code table 578 → 583 and coverage calls 1545 → 1550; generated
  `docs/diagnostics.md` and `src/diag_codes_table.h` must be regenerated, not hand-edited.

### 4. Rejected Alternatives

See ADR-0243 §3: `tokens`-only macro checks; one generic runtime operand class; evaluating `imm`
like `value` (would reject symbols/`$`/relocatable expressions); reusing the full
`lang_asm_parse` parser (needs `Asm` layout/CPU state and emits assembly diagnostics before
assembly); hard-coding register names or a second list (violates ADR-0029 / INV-03); predicate
arguments limited to identifiers (cannot express `is_mem([rax])` / `is_imm(sym + 4)`); reusing
`EX026` for all mismatches (wrong message/contract); allowing operand categories on `#expr`
parameters (dead semantics; rejected with `PA026`).

### 5. Verification

- **Red phase (TDD)**: tests added before implementation; run
  `build/tests/unit/Debug/test_lang_parser.exe`,
  `build/tests/unit/Debug/test_lang_exec.exe`, and
  `python tests/unit_tests.py -k TestLangOperandCategories`; record failing case names and
  assertion differences.
- **Green phase**: implement and rerun those commands plus `python tests/unit_tests.py`; full
  Debug/Release `ctest -E "^web_demo_smoke$"` (308/308 target, plus new test count if any); all
  repository gates (`gen_diag_codes.py --check`, `check_docs.py`, `doc_version.py --check`,
  `gen_ai_index.py --check`, `check_context_budget.py`, `format.py --check`, `git diff --check`).
- **Expected values**: diagnostics/messages and columns from source positions in ADR-0243 D4 and
  tokenizer rules; CLI byte expectations measured from unchanged plain `mov`/data encodings
  (`48 8b 45 f8`, `4c 8b 3e`, `64 48 8b 06`) using the current assembler.

## Whitelist

- `src/lang_ast.h`
- `src/lang_ast.c`
- `src/lang_parser.c`
- `src/lang_exec_internal.h`
- `src/lang_exec_macro.c`
- `src/lang_exec_expr.c`
- `src/lang_asm.h`
- `src/lang_asm_names.c`
- `src/diag_codes.def`
- `src/diag_codes_table.h`
- `docs/diagnostics.md`
- `docs/adr/0243-lang-operand-parameter-categories.md`
- `docs/adr/README.md`
- `docs/syntax-v0.1.md`
- `docs/macro-system.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `tests/unit/test_lang_parser.c`
- `tests/unit/test_lang_exec.c`
- `tests/unit_tests.py`
- `.ai/task-cards/TC-387-p27-m3-lang-operand-categories-and-predicates.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/`
- `.ai/handoff-practices.md`

## Explicitly Forbidden

- Hand-editing generated artifacts (`docs/diagnostics.md`, `src/diag_codes_table.h`, indexes)
  instead of regenerating them with their generators.
- Changing `--frontend=asm`/`--frontend=preproc` behavior or existing diagnostic codes/messages.
- Introducing a second register-name list or duplicating `lang_cpu_tables` data.
- Treating malformed `imm` expressions as macro-time expression evaluation errors instead of the
  documented shape check.
- Skipping pre-commit hooks or committing generated binary outputs.

## Test Plan

- Tests added/modified: `tests/unit/test_lang_parser.c`, `tests/unit/test_lang_exec.c`,
  `tests/unit_tests.py` (`TestLangOperandCategories`).
- Red-phase commands: `build/tests/unit/Debug/test_lang_parser.exe`,
  `build/tests/unit/Debug/test_lang_exec.exe`,
  `python tests/unit_tests.py -k TestLangOperandCategories` before implementation; record failing
  case names/counts and assertion differences.
- Failure paths: `PA026` on `#expr` operand classes; `EX064`–`EX066` for wrong operand shapes
  and mismatching defaults; `EX067` for empty/top-level-comma predicate arguments (including a
  variadic token expansion); `EX032` for a tokens-class `#expr` parameter; malformed
  segment/bracket and comma-in-paren shapes; `EX015` traceback ordering on nested operand errors.

## Acceptance

- [x] Red phase: tests written first and seen failing (record command + failure count)
- [x] Green phase: relevant tests all green after implementation (record command + pass count)
- [x] Full verification per `AGENTS.md` §2.2 (instruction/executor core row → Debug/Release ctest)
- [x] Generated artifacts regenerated and passing check scripts
- [x] Controlled documents bumped (one `+0.1` round)
- [ ] Commit message has type prefix and number anchor
- [x] No new compiler warnings

## Documents to Sync

- [x] `docs/development-status.md` (snapshot)
- [x] `docs/development-log.md` (chronicle entry)
- [x] `docs/syntax-v0.1.md`, `docs/macro-system.md`, `docs/plan/roadmap.md`,
  `docs/adr/README.md`
- [x] `.ai/sessions/`, `.ai/task-cards/INDEX.md`, `.ai/handoff-practices.md`

## Red Phase Record (2026-12-17)

- `build/tests/unit/Debug/test_lang_parser.exe`: **12 of 352 checks failed** — new
  `reg`/`mem`/`imm` macro definitions failed `lang_parse` with `PA017` (2 cases), the three
  `#expr` operand-class cases returned `PA017`/`unknown parameter class` instead of `PA026`,
  and the predicate-call parse failed for all four `#const` statements.
- `build/tests/unit/Debug/test_lang_exec.exe`: **70 of 289 checks failed** — all 7 positive
  `exec_ok` cases failed (new categories rejected by parser); all 18 negative diagnostic cases
  failed to produce `EX064`–`EX067`/`EX032` (got `PA017`, `EX028`, or wrong position/message).
- `python tests/unit_tests.py -k TestLangOperandCategories`: **5 test methods failed (17 failed
  including subtests)** — compiled-byte cases hit `PA017` on `reg`/`mem`/`imm`; predicate byte
  compilation hit `PA002`/`PA007`; all 13 category/default diagnostic subtests reported `PA017`;
  `PA026`/`EX067` cases reported `PA017`/wrong code; nested trace case hit `PA017`.
- Scaffolding only: added `LANG_PARAM_REG`/`MEM`/`IMM` and `LangExpr.u.call.raw`/`n_raw` so the
  red tests compile; no parser/executor behavior was implemented.

## Actual Changes / Deviations (fill in when done)

- **Green phase**: `test_lang_parser` **396** (322 → 396), `test_lang_exec` **296** (174 → 296),
  `TestLangOperandCategories` **5/5**, full `tests/unit_tests.py` **492** (487 → 492).
- **Diagnostics**: registered `PA026` + `EX064`–`EX067`; code table **578 → 583**, coverage
  **1545 → 1555** (`docs/diagnostics.md` regenerated by `gen_diag_codes.py`, not hand-edited).
- **Verification**: `gen_diag_codes.py --check` OK (583 codes / 1555/1555), Debug/Release
  `ctest -E "^web_demo_smoke$"` **308/308** each, all repository gates pass.
- **Deviations / implementation notes**:
  - Coverage estimate in the card (1545 → 1550) came in slightly higher at **1555/1555** (five
    more call sites than the design forecast); no functional impact.
  - Red-phase totals (parser 352 / exec 289) grew to 396 / 296 during green implementation as a
    handful of extra shape/default cases were added alongside the fixes; all green.
  - `lang_operand_classify()` emits no diagnostics and allocates nothing; both `bind_macro_arg`
    and the predicates route through it, so category acceptance and `is_*` results agree by
    construction (single classifier invariant).
  - Operand categories are macro-only: `parse_params()` rejects `reg`/`mem`/`imm` on `#expr`
    definitions with `PA026`, and `bind_expr_param()` defensively keeps `#expr` parameter
    semantics unchanged.
