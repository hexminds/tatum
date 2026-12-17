---
title: "Lang operand semantic parameter categories and compile-time predicates (L2)"
adr_id: ADR-0243
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-17
category: decision
source_of_truth: true
---

# ADR-0243 Lang operand semantic parameter categories and compile-time predicates (L2)

- **Status**: Accepted (2026-12-17, approved by user; TC-387 implements P27-M3)
- **Date**: 2026-12-17
- **Scope**: `--frontend=lang` only (`src/lang_ast.{h,c}`, `src/lang_parser.c`,
  `src/lang_exec_internal.h`, `src/lang_exec_macro.c`, `src/lang_exec_expr.c`, `src/lang_asm.h`,
  `src/lang_asm_names.c`, `src/diag_codes.def`, tests). Does not change `--frontend=asm` /
  `--frontend=preproc`, `--syntax=nasm`/`masm` operand parsing, the instruction encoder, CLI
  options, or generated object bytes.
- **Related**: `docs/plan/roadmap.md` §17 P27-M3, `docs/syntax-v0.1.md` §4.2.1/§4.4 (parameter
  categories deferred until the instruction semantic layer), ADR-0029 (register-name binary
  search), ADR-0035 / ADR-0037 / ADR-0038 (scopes, text pool, slice aliasing), ADR-0056
  (diagnostic codes), ADR-0241 (`#import` namespaces), ADR-0242 (`#macro` expansion-chain pool).

## 1. Background and problem

`--frontend=lang` macro parameters currently have four closed categories: `tokens` (default),
`ident`, `value`, and `stmt` (`docs/syntax-v0.1.md` §4.4). The instruction semantic layer and
its read-only register table (`src/lang_cpu_tables.h`, `tools/regs.dat` → `lang_is_register()`)
now exist, but macro authors still cannot state or test what kind of **operand** a parameter
accepts:

- A macro such as `#macro load(dst, src) { mov dst, src }` accepts `load(rax, [rbp - 8])`,
  `load(rax, 5)`, and `load(rax, rbx)` identically; passing a register where a memory operand
  is required, or a memory operand where a register is required, only fails later in
  `lang_asm` with a generic operand diagnostic at the macro-body location. The signature does
  not document which operand form is expected, and the error does not identify the call site
  contraction (only the expansion-chain notes added by ADR-0242).
- There is no compile-time way to branch on the shape of a token parameter in `#if` / `#expr`.
  Generic templates that want to wrap an immediate in `[...]`, choose a different encoding
  form, or reject registers cannot inspect whether a `tokens` argument is a register, a memory
  operand, or an immediate expression.
- `docs/syntax-v0.1.md` §4.4 explicitly deferred operand categories until the instruction
  semantic layer existed; `docs/macro-system.md` Decision 10 recorded the same deferral. P27-M3
  in `docs/plan/roadmap.md` §17 is the planned batch for closing that gap using the read-only
  `lang_cpu_tables` interface rather than a second register-name list.

The classification must stay at the **macro layer** and remain syntactic: `lang_exec` runs
before assembly/layout, has no `Asm` state, and must not duplicate encoder operand parsing.
The register table is read-only data already shared with the assembler and theme classifier.

## 2. Decision

Add three operand semantic parameter categories (`reg`, `mem`, `imm`) to `#macro` parameters
and three compile-time predicates (`is_reg`, `is_mem`, `is_imm`) to expressions, both backed by
one token-shape classifier that reuses the read-only `lang_cpu_tables` register table.

### D1 Parameter categories `reg` / `mem` / `imm` (macro-only)

Extend the closed category set in `docs/syntax-v0.1.md` §4.4 from four to seven:

| Category | Invocation-site check | Substitution semantics |
| --- | --- | --- |
| `tokens` (default) | None | Any token sequence substituted verbatim |
| `ident` | Exactly one identifier | Name passed at the call site |
| `value` | One expression | Evaluated at the call site, bound as integer |
| `stmt` | Exactly one statement | Substituted by statement structure |
| `reg` | One operand classified `reg` (D2) | Substituted verbatim as token sequence |
| `mem` | One operand classified `mem` (D2) | Substituted verbatim as token sequence |
| `imm` | One operand classified `imm` (D2) | Substituted verbatim as token sequence |

- **Syntax**: `#macro NAME(p: reg, m: mem, i: imm) { ... }`; `reg`/`mem`/`imm` are added to
  `LANG_PARAM_TOKENS`/`IDENT`/`VALUE`/`STMT` in `src/lang_ast.h` and to `param_class()` in
  `src/lang_parser.c`. Unknown class names still report `PA017`.
- **Macro-only**: operand categories describe statement/operand substitution, which `#expr`
  (value-only expressions) cannot express. Using `reg`/`mem`/`imm` on an `#expr` definition
  reports the new parse error `PA026` at the class token (rather than silently accepting a
  dead category or reusing the misleading `PA017`). `parse_params()` takes a flag for whether
  operand classes are allowed (`parse_macro_def` true, `parse_expr_def` false).
- **Invocation check**: in `bind_macro_arg()` (`src/lang_exec_macro.c`), the argument token
  slice is first substituted through the caller scope with the same `subst_tokens()` pass as
  `tokens` (so forwarding a parameter from an outer macro works), then classified by D2. On a
  match the validated token list is bound as `LVAL_TOKENS` (`toks_owned = true`), exactly like
  a `tokens` parameter, so inside the body substitution is verbatim and the same tokens are
  emitted. On mismatch report `EX064` (`reg`), `EX065` (`mem`) or `EX066` (`imm`) at the macro
  call statement's `line`/`col`, naming the parameter; the message templates are
  `parameter '<name>' expects a register`, `parameter '<name>' expects a memory operand`, and
  `parameter '<name>' expects an immediate operand`.
- **Defaults**: `name: reg = rax`, `name: mem = [rbp]`, `name: imm = 0` follow the existing
  default rules (`docs/syntax-v0.1.md` §4.4): defaults remain token sequences, are contiguous
  at the tail, are substituted in the caller scope when the argument is omitted, and are then
  validated by the same classifier (a mismatching default reports the same `EX064`–`EX066` at
  the call site). Variadic parameters still cannot carry a category or default.
- **No evaluation**: `reg`/`mem`/`imm` never evaluate their argument. `value` remains the way
  to obtain a compile-time integer; `imm` preserves symbols, `$`, relocatable expressions, and
  raw expression text for the assembler.
- **Argument splitting**: operand categories are fixed parameters and use the existing
  top-level comma split, except that `stmt` remains the only category with the trailing
  "swallow all remaining tokens" rule.

### D2 Shared classifier: `lang_operand_classify()`

Define one internal classifier (declared in `src/lang_exec_internal.h`, implemented in
`src/lang_exec_macro.c`) returning `NONE` / `REG` / `MEM` / `IMM` from a `(const LangTok *v,
size_t n)` token slice:

```c
typedef enum {
    LANG_OPERAND_NONE = 0,
    LANG_OPERAND_REG,
    LANG_OPERAND_MEM,
    LANG_OPERAND_IMM
} LangOperandClass;
```

Rules applied in order:

1. **`REG`**: exactly one token, `kind == LANG_TOK_IDENT`, and `lang_is_register(text)` is
   true. `lang_is_register()` is the existing read-only binary search over
   `lang_cpu_tables.h` `REGS[]` (`lang_asm_names.c`); matching is ASCII case-insensitive as
   the table intends. No second register list is introduced.
2. **`MEM`**: optional segment override then a bracketed address operand:
   - optionally one leading identifier that names a segment register (`es`/`cs`/`ss`/`ds`/`fs`/
     `gs` per `lang_cpu_tables`; add a read-only helper `lang_is_segment_register()` to
     `src/lang_asm.h` / `src/lang_asm_names.c` using `reg_lookup()` + `RegDef.sreg`) followed by
     the punctuation token `:`;
   - then the next token must be `[`; brackets must nest by `[`/`]` and the match for the first
     `[` must be the **last** token of the slice; the interior must contain at least one token.
   - No leading size/environment prefixes (`byte`, `word`, `far`, `strict`, `ptr`), trailing
     decorators, or dialect alternate memory spellings (`es:foo`, `sym[reg]`,
     `(type PTR [mem]).field`) are part of `mem`; those are rejected as `NONE` (use `tokens`
     for dialect-specific forms). Canonical `[expr]` and `sreg:[expr]` are accepted.
3. **`IMM`**: non-empty slice that is not `REG` or `MEM`, contains no `[`, `]` or `,` token
   anywhere, and does not begin with a segment-register `:` prefix. This covers numbers,
   character constants, symbols, `$` / `$$`, arithmetic expressions, and parenthesized
   expressions. `imm` is a **shape** check, not an evaluation or full expression-grammar
   check: malformed expressions and out-of-range values are still diagnosed by the assembler
   at the normal assembly stage.
4. **`NONE`**: everything else — empty slice, unbalanced or trailing bracket text, top-level
   comma, a segment-register `:` prefix not followed by `[`, or a malformed segment prefix.

The classifier reads only token kinds/texts and the read-only register table; it allocates
nothing and reports no diagnostics. It is **the single definition** used by both parameter
binding (`EX064`–`EX066`) and predicates (`D3`), so a parameter accepted as `mem` and
`is_mem(x)` will always agree.

### D3 Compile-time predicates `is_reg` / `is_mem` / `is_imm`

Add three reserved built-in predicates alongside `defined()` / `is_macro()`:

```text
is_reg(<operand>)
is_mem(<operand>)
is_imm(<operand>)
```

- **Parsing**: the parser special-cases these three names in expression atom position. After
  `is_reg(` etc. it captures the raw token sequence up to the matching `)` at delimiter depth
  zero, balancing nested `()` and `[]` so operand forms such as `[rax + (1 << 2)]` parse. The
  raw token array is copied into the `LangExpr` call node (new `raw`/`n_raw` fields in the
  call union member; token texts remain borrowed from `LangPool`, array freed by
  `lang_expr_free()`). Unbalanced delimiters use the existing parse diagnostics (`PA004` /
  `PA007` / `PA009`). `defined` / `is_macro` keep their existing identifier-argument parsing
  and `EX024`.
- **Semantics**: evaluated in `lang_exec_expr.c` as special forms before user `#expr` lookup
  (reserved names, same position as `defined()` / `is_macro()`). The captured token sequence is
  passed through the same caller/current-scope token substitution (`subst_tokens()`) that
  macro arguments use — so `src` bound to a `tokens`/`reg`/`mem`/`imm` parameter or a `#local`
  expands to its token text, and `#const`/`#var`/`value` identifiers expand to their decimal
  integer text — and then classified by D2. The predicate returns `1` when the classified
  category equals the requested one and `0` otherwise. It never evaluates the operand or
  resolves assembler symbols; an unknown identifier remains a literal token and therefore
  classifies as `imm`.
- **Examples**:

  ```text
  #macro choose(dst: reg, src: tokens) {
      #if (is_mem(src)) {
          mov dst, src
      } #else {
          mov dst, src
          ; is_reg(src) / is_imm(src) select other templates here
      }
  }
  #const a = is_reg(rax)             // 1
  #const b = is_mem([rbp - 8])       // 1
  #const c = is_imm(sym + 4)         // 1
  #if (is_imm(5)) { ... }
  ```

- **Context**: usable in any compile-time expression (`#if` / `#elseif`, `#const`, `#var`,
  assignments, loop conditions, `#expr` bodies). Inside `#expr`, literal register/memory/
  immediate operands work; `#expr` parameters are expression-valued (`LVAL_EXPR`) and are not
  token-substitutable, so applying a predicate to such a parameter follows existing `EX032`
  (document in §4.4/§4.2.1; use `value` parameters or macro-layer predicates instead).
- **Malformed arguments**: empty operand (`is_reg()`) or a top-level comma (`is_reg(a, b)`, or
  a comma produced by a multi-token binding) reports the new error `EX067` at the predicate
  call position (`<name>() expects one operand`). A comma **nested** inside parentheses or
  brackets is part of the raw operand and, since D2 rejects any comma in `imm` and any
  non-bracket shape, classifies according to the resulting token shape (or `NONE`).

### D4 Diagnostics (`src/diag_codes.def`)

| Code | Level | Condition / message |
| --- | --- | --- |
| `PA026` | error | Operand parameter class (`reg` / `mem` / `imm`) used on an `#expr` definition: `operand parameter class '<name>' is only allowed on #macro` |
| `EX064` | error | Argument to a `reg` parameter is not a register: `parameter '<name>' expects a register` |
| `EX065` | error | Argument to a `mem` parameter is not a memory operand: `parameter '<name>' expects a memory operand` |
| `EX066` | error | Argument to an `imm` parameter is not an immediate operand: `parameter '<name>' expects an immediate operand` |
| `EX067` | error | `is_reg()` / `is_mem()` / `is_imm()` argument is empty or contains a top-level comma: `<name>() expects one operand` |

- Existing `PA017` (unknown class), `EX024` (`defined`/`is_macro` argument), `EX025` (missing
  argument), `EX026` (`ident` mismatch), `EX027` (`stmt` in expression) are unchanged.
- Expected diagnostic inventory: 578 → **583** codes; coverage 1545/1545 → **1550/1550 (100%)**
  (one literal call site per new code; `docs/diagnostics.md` and
  `src/diag_codes_table.h` regenerated by `tests/gen_diag_codes.py`).

### D5 Verification and compatibility

- **Unit tests**: `test_lang_parser` — new classes parse into `LANG_PARAM_REG` / `_MEM` / `_IMM`;
  `#expr` with an operand class reports `PA026`; predicate call AST captures raw tokens.
  `test_lang_exec` — positive binding/substitution for `reg` (`rax`, `R15`), `mem`
  (`[rbp - 8]`, `es:[bx]`), `imm` (`17`, `sym + 4`, `$ - $$`), defaults, forwarding through
  outer macro parameters, and shared tokens between uses; negative `EX064`–`EX066` for every
  wrong shape (register vs memory vs immediate, malformed brackets, top-level comma), and
  `EX067` for empty/comma predicate arguments; predicate results for literal operands,
  parameter bindings, `#const`/`#if`, and `#expr` contexts, including nested parentheses and
  `NONE` shapes.
- **Black-box tests**: new `TestLangOperandCategories` in `tests/unit_tests.py` covering a
  compiled macro using `reg`/`mem`/`imm` parameters (bytes verified) and diagnostics `PA026`,
  `EX064`–`EX067` with source locations and `EX015` expansion-chain notes from ADR-0242.
- **Gates**: Debug/Release `ctest -E "^web_demo_smoke$"` remains 308/308; `gen_diag_codes.py
  --check`; `check_docs.py`; `doc_version.py --check`; `gen_ai_index.py --check`;
  `check_context_budget.py`; `format.py --check`; `git diff --check`.

**Compatibility**: existing four parameter categories and all existing programs behave
identically; `tokens` remains the unchecked escape hatch. `LangParamClass` and the private
`LangExpr` call struct are internal headers (public `include/tatum/tatum.h` untouched). Token
ownership follows ADR-0037/ADR-0038: predicate raw arrays are AST-owned copies with texts
borrowed from `LangPool`; operand bindings own their substituted token array like `tokens`.
No emitted bytes, listings, debug info, CLI options, or `--frontend=asm` behaviour change.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Keep only `tokens` and validate inside macro bodies with `#if (is_...)` | Signatures do not state contracts; every macro repeats guards; invocation errors lose the parameter name/code and become generic assembly errors |
| Add one generic `operand` class with runtime subtype checks | Callers cannot ask for a specific operand form; error messages cannot name register/memory/immediate without a second predicate layer, and defaults cannot be validated against a declared contract |
| Evaluate `imm` at invocation time like `value` | Rejects address symbols, `$`, `$$`, and relocatable expressions, and changes substitution from verbatim text to an integer; `value` already covers evaluated constants |
| Reuse the full `lang_asm_parse` operand parser at macro-call time | Requires `Asm` layout/section/cpu state, emits assembly-stage diagnostics (`AS*`) before the assembler runs, and couples `lang_exec` to encoder internals; classification needs only the read-only register table and bracket shape |
| Hard-code GPR/vector register names or add a second register list in `lang_exec` | Duplicates data and violates the table-driven invariant (INV-03 / ADR-0029); `lang_is_register()` already binary-searches `REGS[]` |
| Recognize `reg` via `lang_is_register` only on single identifiers but parse predicates as identifier-only arguments | `is_mem([rax])` and `is_imm(5 + 1)` could not be written; users would need a temporary macro parameter just to test an operand shape |
| Reuse `EX026` for all operand-category mismatches | `EX026` is the `ident` contract and its message names an identifier; separate `EX064`–`EX066` keep published codes stable and identify the exact contract |
| Allow operand categories on `#expr` parameters | `#expr` evaluates values and cannot substitute statement operands; `mem` cannot even be spelled in expression argument grammar, so acceptance would create dead semantics; rejecting at definition time with `PA026` is explicit |
| Full expression validation for `imm` at macro expansion | Duplicates parser/assembler expression grammar, changes diagnostic ownership, and would reject symbols/`$`/relocatable forms that are legal assembly immediates; `imm` is a syntactic category guard |

## 4. Consequences

**Positive**

- Macro signatures can declare operand intent (`reg`, `mem`, `imm`), giving call-site errors
  that name the parameter and category before assembly, with the ADR-0242 expansion chain.
- Generic macros can branch on operand shape through `is_reg()` / `is_mem()` / `is_imm()`
  using the same classifier as parameter binding, with no duplicate register data.
- Reusing `lang_cpu_tables` and `lang_is_register()` keeps register support data-driven:
  adding a register to `tools/regs.dat` requires no C change in this layer.
- `tokens`/`ident`/`value`/`stmt` and all existing `--frontend=asm`/encoder behaviour remain
  unchanged; `--emit-asm`/object bytes are unchanged.

**Negative**

- Operand categories are syntactic and conservative: x87 `st`/`st(i)` and dialect-specific
  operand spellings (`dword ptr [...]`, ASM86 `es:sym`, `sym[reg]`) are not recognized as
  `reg`/`mem` and must use `tokens`; `imm` accepts any non-bracket expression-shaped token
  list, leaving expression validity to the assembler.
- The parser gains raw-operand capture and a special-case name list for three predicates;
  `LangExpr`'s call member grows two fields (private AST only).
- Five new diagnostic codes and corresponding docs/coverage entries; every new category
  needs negative tests to keep the 100% call-site coverage gate satisfied.
- `is_reg`/`is_mem`/`is_imm` names become reserved compile-time builtins (like `defined` and
  `is_macro`), so a user `#expr` with that name is shadowed by the builtin.
- `#expr` token parameters (expression-valued) cannot be fed to predicates through token
  substitution and report existing `EX032`; macro-layer predicates are the supported path.

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- Real-world macros need operand categories beyond `reg`/`mem`/`imm` (e.g. `rm`, `moffs`,
  `sreg`, width-qualified operands, immediate-value predicates such as `is_u8`) — extend the
  closed set and classifier with a new ADR rather than adding ad-hoc `#if` logic.
- Users need `reg` to match x87 `st(i)` or dialect-specific operand spellings; then expose a
  read-only x87 helper (currently local to `lang_asm_parse.c`) and widen D2 with explicit
  forms instead of duplicating names.
- `imm` calls need compile-time numeric range checks or constant evaluation; consider a
  separate `value`-like category or predicate rather than turning `imm` into an evaluator.
- `#expr` parameters need operand-shape introspection (requests to classify expression ASTs);
  revisit whether predicates should also accept parsed `LangExpr` values.
- The raw-token capture conflicts with a future expression syntax extension inside predicate
  operands (e.g. ternary/function-call expressions), or predicate raw arrays become a memory
  concern in loop-heavy macros; then adopt a parsed operand AST node or pool representation.

## 6. Basis

- `docs/plan/roadmap.md` §17 P27-M3 row: "Operand semantic parameter categories (`reg` / `mem` /
  `imm`) and compile-time predicates (`is_reg` / `is_mem` / `is_imm`) reusing read-only
  `lang_cpu_tables`".
- `docs/syntax-v0.1.md` §4.2.1 (expression grammar, `defined`/`is_macro` special forms), §4.4
  (closed category set and the explicit deferral of operand categories until the instruction
  semantic layer exists), §4.3 (`#macro` invocation and expansion); `docs/macro-system.md`
  Decision 9/10 (parameter model and deferred operand categories).
- `src/lang_ast.h` (`LangParamClass`, `LangParam`, `LangExpr` call node,
  `lang_expr_free`); `src/lang_parser.c` (`param_class`, `parse_params`, `parse_call_args`,
  `parse_atom` postfix calls); `src/lang_exec_internal.h` (`LVal`, `LValKind`, `Scope`,
  `subst_tokens`, `define_value`, `binding_as_value`); `src/lang_exec_macro.c`
  (`bind_macro_arg`, `call_macro`, `subst_tokens`); `src/lang_exec_expr.c`
  (`eval_special_form`, `eval_call`, `bind_expr_param`).
- `src/lang_cpu_tables.h` (`RegDef`, `REGS[]`, flags `sreg`, generated by
  `tools/gen_cpu_tables.py` from `tools/regs.dat`); `src/lang_asm.h`
  (`lang_is_register`); `src/lang_asm_names.c` (`reg_lookup`, `lang_is_register`,
  `prefix_kind` segment-register check); ADR-0029 (register-name binary search and
  read-only table sharing).
- `src/diag_codes.def` / `tests/gen_diag_codes.py` (diagnostic registry and coverage gate),
  ADR-0056 (diagnostic code contract), ADR-0242 (macro expansion chains shown in errors).
