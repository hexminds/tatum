---
title: "Assembly-time introspection primitives with a three-tier evaluation discipline (L2)"
adr_id: ADR-0250
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-19
category: decision
source_of_truth: false
---

# ADR-0250 Assembly-time introspection primitives with a three-tier evaluation discipline (L2)

- **Status**: Accepted (2026-12-19, owner approved the draft after review; 0.3 renames the
  context constants from `@`-prefixed to the `__UPPER__` family — see §7)
- **Date**: 2026-12-19
- **Scope**: `--frontend=lang` expression evaluation (`src/lang_exec_expr.c`,
  `src/lang_parser.c`, `src/lang_asm_eval.c`, `src/lang_asm_directive.c`),
  `src/diag_codes.def`, `docs/syntax-v0.1.md`, new unit tests. No CLI option, no encoder change,
  no output-byte change when no new builtin is used.
- **Related**: ADR-0243 (`is_reg`/`is_mem`/`is_imm` and the shared token classifier), ADR-0080 D2
  (`__FILE__`/`__LINE__` call-site semantics), ADR-0241 (`#import` namespaces), ADR-0242 (macro
  expansion chain), ADR-0229/ADR-0231 (MASM type registry), ADR-0246 §D5 (no linker script),
  TC-400/TC-401 (implementation cards, Confirmed 2026-12-19). Consumer context: Atalanta ADR-0004 reports
  panic location as bare `RIP` because no assembly-time symbol/source primitive exists today.

## 1. Background and problem

Assembly macros cannot inspect their arguments beyond shape: ADR-0243 added `is_reg`/`is_mem`/
`is_imm` backed by `lang_operand_classify()`, and `defined()`/`is_macro()` query compile-time
bindings only (`docs/syntax-v0.1.md` §599). The read-only tables already contain everything else a
macro might want: `RegDef.width` and its flags encode size and register class
(`tools/regs.dat` → `src/lang_cpu_tables.h`), `MasmType`/`MasmField` encode struct layout
(`src/lang_asm_internal.h` §MASM type registry), `Asm.bits`/`Asm.cur`/`Asm.proc[]` encode the
current mode, section and procedure, and `cpu_has()` encodes ISA capability. None of that is
reachable from an expression today.

The requested additions fall into two groups with **different evaluation times**, and mixing them
is the central risk:

1. Token-shape and immutable-target queries can be answered during macro expansion (`lang_exec`),
   before any bytes exist.
2. Layout-dependent queries (`sizeof`, `offsetof`, `sym_kind`, `section_of`, `code_size`) need the
   assembler's symbol/section state. If such a query is allowed to steer a `#if` that changes an
   instruction's size, the assembler can oscillate: the condition changes the length, the length
   changes a label, the label changes the condition. This is the same non-convergence class already
   guarded for branch relaxation (`AS238`, `src/lang_asm.c` §`relax_step`).

A single flat "all builtins available everywhere" model would therefore be unsound. The project's
取证层级 and INV-01 also require that a builtin's value be documented and testable, not inferred
from whichever pass happens to answer first.

## 2. Decision

Adopt three explicitly named tiers. A builtin belongs to exactly one tier; using it in the wrong
context is a diagnostic, not a silent re-evaluation.

### D1 Tier A — expansion-time (evaluated in `lang_exec`)

Available in `#if`, `#expr`, `#var` and macro bodies. Dependencies: argument token slice plus
immutable CLI/target configuration only; never `Asm` state.

| Builtin | Meaning | Basis |
| --- | --- | --- |
| `is_reg`, `is_mem`, `is_imm` | existing shape predicates | ADR-0243 D2 |
| `is_label(op)` | `1` when the operand is exactly one identifier that is not a register name (declaration is not checked) | `lang_is_register()` |
| `op_size(op)` | byte width from `RegDef.width` for a register operand, `0` otherwise | `tools/regs.dat` |
| `reg_class(op)` | integer class: `1` GPR, `2` vector, `3` x87/MMX, `4` mask, `5` segment, `6` control/debug/test/tile, `0` other | `RegDef` flags |
| `reg_id(op)` | stable numeric id (`code` plus class discriminator) for comparing two registers; `0` for non-registers | `RegDef.code` |
| `defined(name)`, `is_macro(name)` | existing compile-time binding queries | `docs/syntax-v0.1.md` §334 |
| `__FILE__`, `__LINE__` | call-site source position; same values as the preprocessor builtins of the same name (ADR-0080 D2) | ADR-0080 D2 |
| `__ARCH__`, `__ENDIAN__`, `__ABI__` | immutable strings: `x86`, `little`, and `win64`/`sysv`/`baremetal` derived from output format and dynamic-linker setting | CLI config |
| `has_isa(name)` | `1` when `name` is in the CPU capability set selected by the CLI (`--cpu` or format baseline); mid-file `cpu` directives do **not** affect this value | `tools/cpus.dat`, `CpuFeat` |

`is_label` is deliberately a *shape* predicate: a forward label is still a label. Existence checks
belong to Tier C (`sym_kind`), which avoids the "is it defined yet?" ordering trap.

### D2 Tier B — assembly-time (evaluated in `lang_asm` data/expression positions)

Available where an `Asm` instance exists. Values reflect state at that statement, in both passes.

| Builtin | Meaning | Basis |
| --- | --- | --- |
| `__BITS__` | current `a->bits` (16/32/64) | `Asm.bits` |
| `__SECTION__` | current section name (`".text"` when unnamed) | `Asm.cur` |
| `__PROC__` | name of the innermost active MASM `PROC`, empty string otherwise | `Asm.proc[]` |
| `has_isa(name)` | current `a->cpu_feat` capability set (the `cpu` directive is visible) | `cpu_has()` |
| `sizeof(T)`, `alignof(T)`, `offsetof(T, field)` | values from the `MasmType` registry | `MasmType`/`MasmField` |

These depend only on state established by *earlier* directives (or by type definitions, whose
layout is fixed when declared). They cannot oscillate. Using a Tier B builtin in a Tier A context
(e.g. `#if __BITS__ == 64`) reports a new diagnostic `EX069` at the use site: "builtin requires
assembly context".

### D3 Tier C — layout-dependent (evaluated after the final layout pass)

`sym_kind(name)` (`Undefined`/`Label`/`Equ`/`Extern`/`Proc`), `section_of(name)` and `code_size {
... }` are **not** usable in `#if` and are **not** usable in any size-affecting position. They are
valid only in:

- a new zero-byte statement `#static_assert(expr, "message")`, evaluated once after the final
  layout pass; and
- the metadata directives of ADR-0251 (which emit into dedicated sections and do not change the
  size of `.text`).

A Tier C builtin in any other position reports `EX070` ("layout-dependent introspection is not
allowed here"). `#static_assert` emits no bytes and cannot affect encoding; on failure it reports
`EX071` with the source position of the assertion (INV-06). This is the anti-oscillation rule:
layout queries observe the final layout but can never participate in producing it.

### D4 Default behavior

Introspection is observation only. With no new builtin, no `#static_assert` and no metadata
directive, output bytes are unchanged for every format and dialect. Existing NASM byte matrices,
golden images and disassembly round trips are unaffected.

## 3. Alternatives and reasons for rejection

| Option | Why it was rejected |
| --- | --- |
| Evaluate every builtin at macro expansion and let forward labels resolve to a placeholder | `sizeof`/`section_of`/`code_size` genuinely do not exist before layout; a placeholder makes INV-01 descriptions false and would silently mis-assert. |
| Allow layout-dependent builtins in `#if` and iterate to a fixed point | The condition can change instruction length, which changes label addresses, which changes the condition; `AS238` shows the project already needs explicit non-convergence guards. A general fixed point would enlarge the assembler contract without a consumer. |
| Expose the assembler state through new `#const` bindings instead of builtins | Would make state snapshots mutable and order-dependent in the compile-time namespace, breaking the documented separation of compile-time and assembler symbols (`docs/syntax-v0.1.md` §599). |
| Add a linker-script expression language (`-T`) | Explicitly out of scope per ADR-0240 §5 and ADR-0246 §D5; no consumer has requested arbitrary section control. |

## 4. Consequences

**Positive**

- Macros gain operand size/class/id and target-context queries without a second register-name
  table: all values come from the generated tables (`tools/regs.dat`, `tools/cpus.dat`).
- Static checks on layout and section placement become possible without waiting for link time.
- The tier rule makes forward-reference behavior predictable and testable; oscillation is
  structurally impossible rather than detected after the fact.

**Negative**

- Three tiers are more than one flat builtin set; documentation, tests and diagnostics must state
  the tier of every name. This is a real maintenance cost.
- `has_isa` has context-dependent inputs (CLI baseline in Tier A, current `cpu` directive in Tier
  B); users must read the tier table. Mismatches are diagnosable but not intuitive.
- `#static_assert` is a new statement form with its own parser and diagnostic surface.
- Only `--frontend=lang` gains these builtins; `--frontend=asm`/`preproc` and the NASM/MASM
  dialects keep their existing behavior unless a later ADR extends them.

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- A consumer writes `#if` against a Tier B or Tier C builtin more than once, or asks for
  `code_size` to select an encoding form; then reconsider a guarded fixed-point model.
- Atalanta (or another kernel consumer) requires `file:line` rather than `RIP` in a panic report;
  then `__FILE__`/`__LINE__` must be carried into emitted debug metadata, not just macro expansion.
- A second architecture or a big-endian target is added; then `__ARCH__`/`__ENDIAN__` stop being
  constants.
- A downstream corpus shows a real need for these builtins in `--syntax=nasm`/`--syntax=masm`;
  then open a separate ADR for dialect parity.

## 6. Basis

- ADR-0243 §D1–D2: existing predicates and the shared token classifier; no second name table.
- `docs/syntax-v0.1.md` §334, §474, §599: `defined()`/`is_macro()` semantics and the
  compile-time vs assembler namespace split.
- `src/lang_cpu_tables.h` §`RegDef` / `src/lang_asm_internal.h` §`MasmType`: the data this
  decision exposes.
- `src/lang_asm.c` §`relax_step` / `AS238`: existing non-convergence guard for layout iteration.
- Atalanta `docs/adr/0004-boot-panic-protocol.md` §4 (read-only consumer context): panic source
  location is `RIP` only because no assembly-time symbol primitive exists.

## 7. Revision — context constant naming (0.3)

`@file`/`@line`/`@arch`/`@endian`/`@abi` (Tier A) and `@bits`/`@section`/`@proc` (Tier B) are
renamed to `__FILE__`, `__LINE__`, `__ARCH__`, `__ENDIAN__`, `__ABI__`, `__BITS__`, `__SECTION__`
and `__PROC__`. Tier semantics and values are unchanged; only the spelling changes.

Reason: the default tatum dialect's identifier start set (`is_id_start` in `src/lang_lexer.c`)
excludes `@`, so the `@` forms produce `LX004` and cannot be parsed without changing the lexer and
its NASM/MASM dialect boundary. The `__UPPER__` family matches the existing preprocessor builtins
`__FILE__`/`__LINE__`/`__COUNTER__` (`src/macro.h`), needs no lexer change, and makes an
assembly-time constant visually distinct from a function-style builtin such as `op_size()`.
Decision owner: funnyddq, 2026-12-19. Implementation follows this spelling under TC-400/TC-401.
