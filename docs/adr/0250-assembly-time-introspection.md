---
title: "Assembly-time introspection primitives with a three-tier evaluation discipline (L2)"
adr_id: ADR-0250
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-19
category: decision
source_of_truth: false
---

# ADR-0250 Assembly-time introspection primitives with a three-tier evaluation discipline (L2)

- **Status**: Accepted (2026-12-19; 0.3 renamed the context constants to the `__UPPER__` family;
  0.4 narrowed the decision to the default tatum dialect of `--frontend=lang`, changed `op_size`
  to bits, split `has_isa`/`cpu_has`, introduced `#assert`, and retired type/layout queries and
  `code_size`; 0.5 corrects the `op_size` examples so x87 `st(i)` and zero-width table entries
  return 0).
- **Date**: 2026-12-19
- **Scope**: `--frontend=lang`, default tatum dialect only: `src/lang_parser.c`,
  `src/lang_exec*.c`, `src/lang_asm_eval.c`, `src/lang_asm.c`, `src/lang_ir.*`,
  `src/diag_codes.def`, docs and tests. No change to `--frontend=asm`/`preproc`, to
  `--syntax nasm|masm|asm86`, to the encoder, to the CLI, or to emitted bytes when no new
  builtin is used.
- **Related**: ADR-0243 (operand predicates and the shared token classifier), ADR-0080 D2
  (`__FILE__`/`__LINE__` semantics), ADR-0241 (imports), ADR-0242 (expansion chains),
  `docs/design-assembler-passes.md` (pass structure), TC-400 (Tier A implementation),
  TC-401/TC-402 (to be revised under this ADR), TC-403 (Tier A corrections). Consumer context:
  Atalanta ADR-0004 reports panic location as bare `RIP` because no symbol/source primitive
  exists today.

## 1. Background and problem

`--frontend=lang` macros can already inspect operand shape: ADR-0243 added
`is_reg`/`is_mem`/`is_imm`, and `defined()`/`is_macro()` answer compile-time binding questions
(`docs/syntax-v0.1.md` §4.2.1). TC-400 added register metadata and target constants. The next
questions a macro or a static check wants to ask are:

1. what the current assembler state is (`bits`, current section, current `cpu`);
2. what the final symbol/section layout is (does a symbol exist, which section is it in).

The lang frontend's data sources are limited and already read-only: the generated register table
(`tools/regs.dat` → `RegDef`), `Asm` state (`bits`, `cur`, `cpu_feat`, section table), the final
symbol table, and immutable CLI configuration. The frontend has **no user-visible type system**
and **no procedure construct**; `MasmType`/`MasmField` and `PROC` belong to the MASM dialect and
are not part of the default tatum language. A design that exposes them would either make the
default dialect depend on a different dialect or invent a parallel type system, both of which
violate INV-01/INV-03.

The central risk is evaluation time. Token-shape and immutable-target queries can be answered
during macro expansion (`lang_exec`), before any bytes exist. Layout-dependent queries need the
assembler's final state. If such a query is allowed to steer a `#if` that changes an
instruction's size, the assembler can oscillate: the condition changes the length, the length
changes a label, the label changes the condition. This is the same non-convergence class already
guarded for branch relaxation (`AS238`, `src/lang_asm.c` §`relax_step`).

## 2. Decision

Adopt three explicitly named tiers plus one zero-byte assertion statement. A builtin belongs to
exactly one tier; using it in the wrong context is a diagnostic, not a silent re-evaluation.

### D1 Tier A — expansion-time (evaluated in `lang_exec`)

Available in `#if`, `#expr`, `#var`, `#const` and macro bodies. Dependencies: argument token
slice plus immutable CLI/target configuration only; never `Asm` state.

| Builtin | Meaning | Basis |
| --- | --- | --- |
| `is_reg`, `is_mem`, `is_imm` | operand shape predicates | ADR-0243 D2 |
| `is_label(op)` | `1` when the operand is exactly one identifier that is not a register name (declaration is not checked) | `lang_is_register()` |
| `op_size(op)` | operand width **in bits** from `RegDef.width * 8` (`rax`→64, `al`→8, `xmm0`→128); `0` for non-registers, zero-width table entries (mask/MMX) and x87 `st(i)`, which is parsed locally and is not in the generated table | `tools/regs.dat` |
| `reg_class(op)` | integer class: `1` GPR, `2` vector, `3` x87/MMX, `4` mask, `5` segment, `6` control/debug/test/tile, `0` other | `RegDef` flags |
| `reg_id(op)` | stable numeric id (`code` plus a class discriminator) for comparing two registers; `0` for non-registers. `reg_id` comparisons are meaningful only after an `is_reg` guard, because two non-registers also compare equal at `0` | `RegDef.code` |
| `defined(name)`, `is_macro(name)` | compile-time binding queries (not assembler symbols) | `docs/syntax-v0.1.md` §9.1 |
| `__FILE__`, `__LINE__` | call-site source position; same values as the preprocessor builtins of the same name (ADR-0080 D2) | ADR-0080 D2 |
| `__ARCH__`, `__ENDIAN__`, `__ABI__` | immutable strings: `x86`, `little`, and `win64`/`sysv`/`baremetal` derived from output format and dynamic-linker setting | CLI config |
| `has_isa(name)` | `1` when `name` is in the CPU capability set selected by the CLI (`--cpu` or format baseline); mid-file `cpu` directives do **not** affect this value. For the current `cpu` directive use Tier B `cpu_has` | `tools/cpus.dat`, `CpuFeat` |

`is_label` is deliberately a *shape* predicate: a forward label is still a label. Existence checks
belong to Tier C (`sym_kind`), which avoids the "is it defined yet?" ordering trap.

### D2 Tier B — assembly-time (evaluated in `lang_asm` expression positions)

Available where an `Asm` instance exists. Values reflect state at that statement, in both passes.

| Builtin | Meaning | Basis |
| --- | --- | --- |
| `__BITS__` | current `a->bits` (16/32/64) | `Asm.bits` |
| `__SECTION__` | current section name (`".text"` when unnamed); string-valued and therefore usable only in `#assert` string comparisons | `Asm.cur` |
| `cpu_has(name)` | `1` when `name` is in the current `a->cpu_feat` capability set (the `cpu` directive is visible) | `cpu_has()` |

These depend only on state established by *earlier* directives, so they cannot oscillate. Tier B
numeric names may appear in data pseudo-op operands and `#assert`; the string-valued
`__SECTION__` may appear only in `#assert` equality/inequality comparisons. Using a Tier B name
in an expansion-time expression reports `EX069` ("builtin requires assembly context").

### D3 Tier C — layout-dependent (evaluated after the final layout pass)

| Builtin | Meaning |
| --- | --- |
| `sym_kind(name)` | `0` Undefined, `1` Label, `2` Equ (`equ`/MASM `=`), `3` Extern |
| `section_of(name)` | final section name as a string; `""` for undefined, `equ` and `extern` symbols |

`section_of` is string-valued and participates only in `#assert` `==`/`!=` comparisons.
`sym_kind` is the existence query: `sym_kind(x) != 0`. `defined()` remains compile-time-only and
must not be used as an assembler-symbol existence test.

Tier C names are valid **only** inside the new zero-byte statement:

```text
#assert (cond, "message")
```

- It is a meta-statement (`#` prefix, emits no bytes), parsed at statement position, allowed at
  top level, inside blocks, inside macro bodies (one assertion per expansion, at the call-site
  position) and in `#import` declaration files.
- Expansion substitutes `#const`/`#var`/parameter bindings into the condition, then lowers the
  residual expression to the IR. It is evaluated once after the second pass, when final symbol
  values and section names exist.
- `$`/`$$` inside an assertion use the position recorded for the assertion statement in pass 1.
- On failure it reports `EX071` with the assertion's source position and the message (INV-06).
- Tier C names in any other position report `EX070` ("layout-dependent introspection is not
  allowed here"); `code_size` is intentionally not introduced, because lang expressions have no
  statement-block atom. Short-jump range, cache-line alignment and SMC patch length are expressed
  with existing labels plus `#assert` (for example `#assert (end - start <= 127, "...")`).

### D4 Diagnostic precedence

| Position | Tier B | Tier C |
| --- | --- | --- |
| Expansion-time (`#if`, `#const`, `#var`, `#expr`, macro bodies) | `EX069` | `EX069` |
| Assembly-time expression (`db` operand, instruction operand, `equ`) | allowed (numeric only) | `EX070` |
| `#assert` | allowed | allowed |

### D5 Default behavior and scope

Introspection is observation only. With no new builtin and no `#assert`, output bytes are
unchanged for every format and dialect. All new names and `#assert` are scoped to the default
tatum dialect of `--frontend=lang`; `--frontend=asm`/`preproc` and `--syntax nasm|masm|asm86`
keep their existing behavior. Extending any of them is a separate ADR.

## 3. Alternatives and reasons for rejection

| Option | Why it was rejected |
| --- | --- |
| Expose one flat builtin set usable everywhere | `sym_kind`/`section_of` genuinely do not exist before layout; a flat set makes forward-reference behavior depend on which pass answers first and breaks INV-01. |
| Evaluate every builtin at macro expansion and let forward labels resolve to a placeholder | A placeholder makes documented assertions false and silently mis-asserts. |
| Allow layout-dependent builtins in `#if` and iterate to a fixed point | The condition can change instruction length, which changes label addresses, which changes the condition; `AS238` shows the project already needs explicit non-convergence guards. |
| Expose assembler state through new `#const` bindings instead of builtins | Would make state snapshots mutable and order-dependent in the compile-time namespace, breaking the documented compile-time/assembler symbol separation. |
| Add a linker-script expression language (`-T`) | Out of scope per ADR-0240 §5 and ADR-0246 §D5; no consumer has requested arbitrary section control. |
| Implement `sizeof`/`alignof`/`offsetof` over the MASM `MasmType` registry | The default tatum dialect has no type system; exposing the MASM registry would couple two dialects and create a second source of truth. Type layout is the producer's job (see ADR-0251 §D2). |
| Implement `code_size { ... }` as an expression atom | Lang expressions have no statement-block atom; a block-in-expression changes the grammar and duplicates layout measurement. Existing labels plus `#assert` cover short-jump range, alignment and SMC patch length. |
| Extend `defined()` to answer assembler-symbol existence | `defined()` runs at expansion time and cannot see forward labels; changing its value would also change existing programs. `sym_kind` is the explicit Tier C query. |
| Name the post-layout statement `#static_assert` | The lang frontend uses short meta names (`#if`, `#for`, `#repeat`); `#assert` states the same contract without borrowing C++ spelling. |

## 4. Consequences

**Positive**

- Macros gain operand size/class/id and target-context queries without a second register-name
  table: all values come from the generated tables.
- Static checks on final symbol existence and section placement become possible without waiting
  for link time.
- The tier rule makes forward-reference behavior predictable and testable; oscillation is
  structurally impossible rather than detected after the fact.
- The default dialect stays self-contained: no MASM type registry, no invented struct/proc
  constructs, no new `sizeof`-style language feature.

**Negative**

- Three tiers plus an assertion statement are more than one flat builtin set; documentation,
  tests and diagnostics must state the tier of every name.
- `has_isa` (CLI baseline) and `cpu_has` (current `cpu`) are two names for related questions;
  users must read the tier table.
- `section_of` requires string comparison support in the assertion evaluator.
- There is no layout/type introspection for struct-like data; that capability is deferred to a
  future lang type-system ADR or to producer-emitted metadata.
- Only `--frontend=lang` and the default tatum dialect gain these names.

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- A consumer needs `sizeof`/`offsetof`/`alignof` or type layout descriptors; then define a lang
  layout construct (or a producer-emitted descriptor contract) in a separate ADR rather than
  exposing MASM's registry.
- A consumer needs to measure an anonymous statement block; then design an explicit `#measure`
  meta-statement, not a block-in-expression.
- A consumer writes `#if` against a Tier B or Tier C name more than once, or asks for a
  layout-dependent value to select an encoding form; then reconsider a guarded fixed-point model.
- Atalanta (or another kernel consumer) requires `file:line` rather than `RIP` in a panic report;
  then source positions must be carried into emitted debug metadata, not just macro expansion.
- A second architecture or a big-endian target is added; then `__ARCH__`/`__ENDIAN__` stop being
  constants.
- `--syntax=nasm`/`masm` gains a real consumer for these names; then open a separate ADR for
  dialect parity.

## 6. Basis

- ADR-0243 §D1–D2: existing predicates and the shared token classifier; no second name table.
- `docs/syntax-v0.1.md` §4.2.1, §4.4, §8.3, §9.1, §9.4: expression grammar, parameter
  categories, int64 compile-time values, symbol namespaces and two-pass resolution.
- `src/lang_cpu_tables.h` §`RegDef` / `src/lang_asm_names.c`: register metadata and the
  read-only `REGS[]` table.
- `src/lang_asm_eval.c`: assembler expression evaluation; `src/lang_ir.h`: statement IR and
  source positions; `docs/design-assembler-passes.md`: first/second pass and relaxation.
- `src/lang_asm.c` §`relax_step` / `AS238`: existing non-convergence guard.
- Atalanta `docs/adr/0004-boot-panic-protocol.md` §4 (read-only consumer context).

## 7. Revision — context constant naming (0.3)

`@file`/`@line`/`@arch`/`@endian`/`@abi` (Tier A) and `@bits`/`@section`/`@proc` (Tier B) are
renamed to `__FILE__`, `__LINE__`, `__ARCH__`, `__ENDIAN__`, `__ABI__`, `__BITS__`, `__SECTION__`
and `__PROC__`. Tier semantics and values are unchanged; only the spelling changes.

Reason: the default tatum dialect's identifier start set (`is_id_start` in `src/lang_lexer.c`)
excludes `@`, so the `@` forms produce `LX004` and cannot be parsed without changing the lexer and
the NASM/MASM dialect boundary. The `__UPPER__` family matches the existing preprocessor builtins
`__FILE__`/`__LINE__`/`__COUNTER__` (`src/macro.h`), needs no lexer change, and makes an
assembly-time constant visually distinct from a function-style builtin such as `op_size()`.
Decision owner: funnyddq, 2026-12-19.

## 8. Revision — language-frontend scope correction (0.4)

The 0.2/0.3 decision was written before the lang frontend's type/proc boundary was checked
closely. 0.4 corrects the scope and the builtin set:

- **Scope**: only the default tatum dialect of `--frontend=lang`. Other frontends
  (`--frontend=asm`/`preproc`) and other dialects (`--syntax nasm|masm|asm86`) are explicitly out.
- **`op_size` is in bits**, not bytes: `rax`→64, `al`→8, `xmm0`→128, non-register→0;
  zero-width table entries (mask/MMX) and x87 `st(i)` also return 0 because they are outside the
  width-bearing `REGS[]` rows. Byte values are `op_size(x) / 8`.
- **`has_isa` / `cpu_has` split**: `has_isa(name)` remains the immutable CLI/format baseline
  (Tier A); the current `cpu` directive is queried with `cpu_has(name)` (Tier B). The same name
  no longer means two different things in two tiers.
- **Tier B retires** `sizeof`, `alignof`, `offsetof` and `__PROC__`. The lang frontend has no
  type registry and no procedure construct; exposing MASM's `MasmType`/`PROC` would couple
  dialects and create a second source of truth.
- **Tier C retires** `code_size`. Lang expressions have no statement-block atom; `#assert` over
  existing labels covers short-jump, alignment and SMC checks.
- **`#assert` replaces `#static_assert`**, with `#assert (cond, "message")` as a zero-byte
  post-layout statement. `sym_kind` returns `0` Undefined, `1` Label, `2` Equ, `3` Extern;
  `section_of` returns a string and is compared in `#assert`.
- **Diagnostic precedence** is fixed: expansion-time Tier B/C uses `EX069`; assembly-time Tier C
  outside `#assert` uses `EX070`; a failing assertion uses `EX071`.
- **Card impact**: TC-400's `op_size` value is corrected under TC-403; TC-401 drops the type and
  `code_size` work and implements Tier B/C plus `#assert`; TC-402 is revised separately by
  ADR-0251 0.3. No emitted bytes change when the new names and `#assert` are not used.

## 9. Revision — `op_size` table coverage (0.5)

TC-403's red phase showed that `st0` is not a `tools/regs.dat` row: x87 registers are parsed
locally in `lang_asm_parse.c`, and MMX entries (`mm0`–`mm7`) deliberately carry `width = 0`
because they share the encoding domain with mask registers. Therefore `op_size` cannot report
80 for `st0` or 64 for `mm0` without changing the register table's meaning. 0.5 removes the
incorrect `st0`→80 example: `op_size` returns 0 for non-registers, zero-width table entries and
x87 `st(i)`. The value is still `RegDef.width * 8` for every width-bearing row.
