---
title: "Extend lang-frontend introspection: symbol metadata, mnemonic and segment-register queries, `__CPU__` and section attributes (L2)"
adr_id: ADR-0255
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-20
category: decision
source_of_truth: false
---

# ADR-0255 Extend lang-frontend introspection: symbol metadata, mnemonic and segment-register queries, `__CPU__` and section attributes (L2)

- **Status**: Accepted (2026-12-20)
- **Date**: 2026-12-20
- **Scope**: `--frontend=lang`, default tatum dialect only: `src/lang_exec_expr.c`,
  `src/lang_asm_eval.c`, `src/lang_parser.c` (reserved-name list), `src/diag_codes.def`, docs and
  tests. `src/lang_asm_names.c` is reused without modification (its read-only name predicates are
  already exposed via `lang_asm.h`). No
  change to `--frontend=asm`/`preproc`, to `--syntax nasm|masm|asm86`, to the encoder, to the
  CLI, or to emitted bytes when no new builtin is used.
- **Related**: ADR-0250 (three-tier evaluation discipline), ADR-0243 (operand predicates),
  ADR-0103 D6 (read-only name predicates `lang_is_register`/`lang_is_mnemonic`/
  `lang_is_segment_register`), ADR-0046 D4 (`LangSymType` `STT_*` alignment), ADR-0093 D4
  (`LangSymBind`/`LangSymVis` `STB_*`/`STV_*` alignment), ADR-0082 (bin section alignment),
  ADR-0031 D6 (natural alignment of data widths).

## 1. Background and problem

ADR-0250 established three introspection tiers and deliberately stopped at a minimal set. It left
out four families for which the lang frontend already holds the data, so adding them is a
zero-inflation extension (no new table, no new pass, no byte change when unused):

1. **Symbol metadata** — `type` (ADR-0046) and `global sym:type`/`weak`/`hidden`/… (ADR-0089,
   ADR-0093) already write `sym_type`/`bind`/`vis`/`global` into the assembler's final symbol
   records (`Asm.sym_order`, a `LangObjSym[]`). A macro cannot currently read them back.
2. **Mnemonic and segment-register shape queries** — `lang_is_mnemonic` and
   `lang_is_segment_register` already exist as read-only name predicates for the syntax highlighter
   (ADR-0103 D6). They are not exposed as Tier A builtins.
3. **Current CPU name** — `Asm.cpu_name` holds the active `cpu` directive's name (or `"all"`), but
   only `cpu_has(name)` exposes the numeric capability set, not the name itself.
4. **Section attributes** — the current section's flags and final alignment are computed and
   emitted (`sh_addralign`), but a `#assert` cannot state them.

The binding risk is unchanged from ADR-0250: a value that depends on data/instruction emission
*must not* be allowed to steer a `#if` or a data operand, or the assembler can oscillate (`AS238`
class). The three tiers already encode that discipline; this ADR only assigns each new name to the
correct tier and fixes its value semantics.

## 2. Decision

Add nine builtins to the default tatum dialect of `--frontend=lang`, each in exactly one ADR-0250
tier. `is_mnemonic`/`is_segment_register` are Tier A; `__CPU__`/`__SECTION_FLAGS__` are Tier B;
`sym_type`/`sym_bind`/`sym_vis`/`sym_global`/`__SECTION_ALIGN__` are Tier C.

### D1 Tier A — mnemonic and segment-register shape queries

Follow the existing `query_kind`/`eval_query_builtin` path (`src/lang_exec_expr.c`), taking one
operand slice exactly like `is_label`/`op_size`.

| Builtin | Meaning | Basis |
| --- | --- | --- |
| `is_mnemonic(name)` | `1` when `name` is one identifier that names an instruction mnemonic in the shared table; `0` otherwise. Case-insensitive, no CPU-capability check, no diagnostic. A non-identifier operand yields `0` | `lang_is_mnemonic()` |
| `is_segment_register(name)` | `1` when `name` is one identifier naming a segment register (`RegDef.sreg`); `0` otherwise. Non-identifier yields `0` | `lang_is_segment_register()` |

Both reuse the read-only name predicates, so no second mnemonic/register list is introduced. In an
assembly operand they keep the existing `AS013` ("function calls are not supported") behavior, the
same as `is_reg`/`op_size`.

### D2 Tier B — `__CPU__` and `__SECTION_FLAGS__`

| Builtin | Meaning | Basis |
| --- | --- | --- |
| `__CPU__` | string-valued: the current `cpu` directive's name, or `"all"` when unrestricted. Usable only in `#assert` `==`/`!=` string comparisons, exactly like `__SECTION__`; any numeric context reports `EX070` | `Asm.cpu_name` |
| `__SECTION_FLAGS__` | numeric: the current section's flag bits in the frontend's canonical ELF64 `SHF_*` vocabulary (`SHF_WRITE`=0x1, `SHF_ALLOC`=0x2, `SHF_EXECINSTR`=0x4). Usable in assembly expressions and `#assert` | `Section.flags` |

`__SECTION_FLAGS__` is Tier B because section flags are set once at section creation or at the
`section` directive that declares attributes, and are never modified by `align`/`sectalign`/data/
instruction directives inside the section. A statement therefore observes a stable value. The
internal ELF64 `SHF_*` vocabulary is the canonical representation across all writers (COFF/Mach-O
translate it on output), so exposing it directly avoids a format-specific flag set.

`__CPU__` is string-valued because the human-facing value is a name, not a bitmask; the numeric
question is already `cpu_has(name)`.

### D3 Tier C — symbol metadata and `__SECTION_ALIGN__`

Evaluated only inside `#assert` after the final layout pass, at the same point as
`sym_kind`/`section_of`.

| Builtin | Meaning |
| --- | --- |
| `sym_type(name)` | `LangSymType`: `0` NOTYPE, `1` OBJECT, `2` FUNC, `10` IFUNC (ELF64 `STT_*`-aligned) |
| `sym_bind(name)` | `LangSymBind`: `0` LOCAL, `1` GLOBAL, `2` WEAK (ELF `STB_*`-aligned) |
| `sym_vis(name)` | `LangSymVis`: `0` DEFAULT, `1` INTERNAL, `2` HIDDEN, `3` PROTECTED (ELF `STV_*`-aligned) |
| `sym_global(name)` | `1` when the symbol is in the global/exported group (`LangObjSym.global`), else `0` |
| `__SECTION_ALIGN__` | numeric: the current section's output alignment, with the same value `asm_finalize_obj` writes as `os->align` |

Value semantics for the metadata family:

- The data source is the final symbol records in `Asm.sym_order` (a `LangObjSym[]`), the same
  records `asm_finalize_obj` copies into the object, so the introspection value equals the emitted
  object's symbol metadata. By assert-evaluation time the records are fully applied:
  `define_label` fills `global`/`section`/`offset`, `extern`/`common` append records with
  `global = true`, and the `global`/`type` application loops (`src/lang_asm.c`, after pass 1) set
  `global`, `sym_type`, `bind`, `vis`, `private_extern`.
- `sym_type`, `sym_vis`, and `sym_global` report the corresponding `LangObjSym` fields verbatim.
- `sym_bind` reports the *derived* binding, the same value `asm_finalize_obj` writes via
  `lang_obj_add_sym` (ADR-0093 D4): the record's `bind` when it is non-LOCAL (a `weak`
  declaration), otherwise `GLOBAL` when `global` is set and `LOCAL` when it is not. This derivation
  is mandatory — `sym_order[i].bind` itself stores only the *explicit* binding (memset default
  LOCAL; a `weak` declaration writes WEAK), so reading the field alone would misreport a plain
  `global foo` symbol as LOCAL.
- An undefined name (no definition, no `extern`, no `equ`) and an `equ` constant return `0` for all
  four functions (they have no `LangObjSym` record). An `extern` symbol has a record with
  `global = true`, so `sym_global` and the derived `sym_bind` are `1`; `sym_type`/`sym_vis` default
  to `0` unless a `type` declaration overrides them.

`__SECTION_ALIGN__` is **Tier C, not Tier B**, because the section alignment is not final until the
section is fully assembled: `align`/`alignb` and data-width directives raise `max_align`, and
`sectalign` raises `attr_align` (`src/lang_asm_data.c`), all of which can occur *after* an earlier
statement inside the section. Its value is defined to match the emitted `sh_addralign`
(`asm_finalize_obj`): `attr_align` for NASM `-f bin` (`bin_section_align`), otherwise
`max(attr_align, max_align)`.

### D4 Diagnostic precedence

The ADR-0250 D4 table extends unchanged in shape:

| Position | Tier A | Tier B | Tier C |
| --- | --- | --- | --- |
| Expansion-time (`#if`, `#const`, `#var`, `#expr`, macro bodies) | allowed | `EX069` | `EX069` |
| Assembly-time expression (`db` operand, instruction operand, `equ`) | `AS013` (not a call) | numeric only; `__CPU__` `EX070` | `EX070` |
| `#assert` | allowed | allowed | allowed |

The new names are added to `introspect_assembly_context` so expansion-time use of Tier B/C names
reports `EX069` as before.

### D5 Default behavior and scope

Introspection is observation only. With no new builtin and no `#assert`, output bytes are unchanged
for every format and dialect. All names are scoped to the default tatum dialect of
`--frontend=lang`; other frontends and dialects keep their existing behavior.

## 3. Alternatives and reasons for rejection

| Option | Why it was rejected |
| --- | --- |
| Make `__SECTION_ALIGN__` a Tier B name usable in data operands | `attr_align`/`max_align` are raised by later `align`/`sectalign`/data-width directives, so a mid-section value is not final; letting it steer an operand or `#if` reintroduces the `AS238` oscillation class ADR-0250 §1 already guards. |
| Expose `sym_type`/`sym_bind`/`sym_vis`/`sym_global` at expansion time (Tier A) | Final type/bind/vis are only known after layout; a forward label has no record yet. Expansion-time would need a placeholder and would silently mis-assert (ADR-0250 §3). |
| Make `__CPU__` numeric (the capability bitmask) | The bitmask question is already `cpu_has(name)`; a second numeric spelling for the same question is redundant. The string name is the value a `#assert` actually wants to compare, symmetric with `__SECTION__`. |
| Fold `sym_global` into `sym_bind` (report `sym_bind == GLOBAL`) | `global` (export grouping, COFF StorageClass) and `bind` (ELF binding, including `weak`) are distinct fields in `LangObjSym`; conflating them loses the `weak` distinction and the LOCAL/non-LOCAL grouping fact. |
| Expose `__SECTION_FLAGS__` as a format-normalized flag set | The frontend's canonical vocabulary is already the ELF64 `SHF_*` bits and every writer translates them; a per-format set would fork the meaning of the same section attribute and break the "same value in every format" property ADR-0251 values. |
| Add `is_segment_register` and tell users to write `reg_class(name) == 5` instead | `reg_class == 5` already answers segment-ness, but the direct predicate matches the existing `is_reg`/`is_label` shape-predicate family and reads as an intent, not a magic number. The redundancy is accepted for symmetry. |
| Check CPU capability inside `is_mnemonic` | `lang_is_mnemonic` is a pure name-shape predicate (ADR-0103 D6) with no capability check and no diagnostic; capability gating is `cpu_has`/`has_isa`'s job. |

## 4. Consequences

**Positive**

- Macros and `#assert` can now state symbol type/bind/vis/export and current-section
  flags/alignment without a second name table or a new pass: every value comes from the
  `Asm.sym_order` records, the section state, or the read-only name predicates already in hand.
- `__SECTION_ALIGN__` reports the exact `sh_addralign` the object will carry, so an assertion can
  catch a section whose natural alignment drifted below a caller's requirement.
- `is_mnemonic`/`is_segment_register` reuse the highlighter's predicates, so the macro layer and
  the syntax layer share one source of truth for "is this a mnemonic / segment register".

**Negative**

- Nine names enlarge the documented builtin surface; each must state its tier in
  `docs/syntax-v0.1.md` and its value source in tests.
- `is_segment_register` is a thin convenience over `reg_class(name) == 5`; the redundancy is
  intentional but adds one more name to remember.
- `sym_global` and `sym_bind` are adjacent but distinct; users must read the D3 table to avoid
  treating them as synonyms.
- `__SECTION_FLAGS__` exposes raw ELF64 `SHF_*` bits; readers must know the internal vocabulary,
  which is only documented here and in `lang_obj.h`, not in the user-facing syntax doc today.

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- A consumer wants symbol metadata at expansion time (for example, branching on a symbol's
  declared type before it is defined); then define a Tier A *declaration* query over `TypeDecl`/
  `global_decls` in a separate ADR, not a re-tiering of `sym_type`.
- A consumer asks for `__SECTION_ALIGN__` in a data operand or `#if` more than once; then
  reconsider a guarded fixed-point model under the same trigger ADR-0250 already lists.
- A second architecture or a non-ELF format needs a flag vocabulary that does not map to the ELF64
  `SHF_*` bits; then introduce a normalized flag set and deprecate the raw-bits form.
- A consumer needs to compare `__CPU__` numerically or against a feature name; then add an explicit
  string-equality helper or extend `cpu_has`, rather than overloading `__CPU__`.

## 6. Basis

- ADR-0250 §D1–D5: tier definitions, diagnostic precedence, scope and the zero-inflation contract.
- ADR-0103 D6 / `src/lang_asm_names.c` `lang_is_mnemonic`/`lang_is_segment_register`: read-only name
  predicates, case-insensitive, no capability check.
- ADR-0046 D4 / ADR-0093 D4 / `src/lang_obj.h` `LangSymType`/`LangSymBind`/`LangSymVis`: enumeration
  alignment with ELF `STT_*`/`STB_*`/`STV_*`, and the `global` bool vs `bind` distinction.
- `src/lang_asm_internal.h` `Asm.sym_order`/`Asm.cpu_name`/`Section.flags`/`attr_align`/`max_align`:
  the data sources for the metadata family, `__CPU__`, `__SECTION_FLAGS__` and `__SECTION_ALIGN__`.
- `src/lang_asm_data.c` `asm_align_ex`/`asm_sectalign`/`asm_data`: `max_align`/`attr_align` are raised
  during assembly, the reason `__SECTION_ALIGN__` is Tier C.
- `src/lang_obj.c` `lang_obj_add_sym`: `bind` is derived from `global` (GLOBAL/LOCAL) and only
  overridden by an explicit non-LOCAL `bind` — the exact derivation `sym_bind` must reproduce.
- `src/lang_asm_output.c` `asm_finalize_obj`: `os->align = attr_align` (bin) vs
  `max(attr_align, max_align)` (object formats), the value `__SECTION_ALIGN__` mirrors.
- `src/lang_asm_eval.c` `intro_eval_ident`/`intro_eval_call`/`assert_string_value`,
  `src/lang_exec_expr.c` `query_kind`/`eval_query_builtin`/`introspect_assembly_context`, and
  `src/lang_parser.c` `is_operand_predicate`: the mount points for the new Tier A/B/C names.
