---
title: "Complete the lang-frontend introspection surface: output format, org base, section type/bits/size, and remaining symbol metadata (L2)"
adr_id: ADR-0256
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-28
category: decision
source_of_truth: false
---

# ADR-0256 Complete the lang-frontend introspection surface: output format, org base, section type/bits/size, and remaining symbol metadata (L2)

- **Status**: Accepted (2026-12-27)
- **Date**: 2026-12-21
- **Scope**: `--frontend=lang`, default tatum dialect only: `src/lang_exec_expr.c`, `src/lang_asm_eval.c`, `src/lang_parser.c` (reserved-name list), docs and tests. No change to `--frontend=asm`/`preproc`, to `--syntax nasm|masm|asm86`, to the encoder, to the CLI, or to emitted bytes when no new builtin is used.
- **Related**: ADR-0250 (three-tier evaluation discipline), ADR-0255 (the first completion batch: symbol metadata, mnemonic/segment-register queries, `__CPU__`, section attributes), ADR-0243 (operand predicates), ADR-0048 (32-bit object formats), ADR-0223 D11 (OMF `common` COMDEF), ADR-0224 (per-section bits for OMF), ADR-0093 D4 (`private_extern` and the `LangSymBind`/ `LangSymVis` alignment), ADR-0046 D4 (`LangSymType` alignment).

## 1. Background and problem

ADR-0250 established the three introspection tiers and ADR-0255 filled the first gap family (symbol `type`/`bind`/`vis`/`global`, `is_mnemonic`/`is_segment_register`, `__CPU__`, `__SECTION_FLAGS__`/`__SECTION_ALIGN__`). Two families remain where the lang frontend already holds the data but a macro or `#assert` cannot read it back, so completing them is again a zero-inflation extension (no new table, no new pass, no byte change when unused):

1. **Output format name** — `Asm.format` (`LangAsmFormat`) is fixed at CLI/config time and never changes during assembly, but only `__ABI__` (a derived reduction) is exposed. There is no way for a macro to branch on the actual output format (`bin` vs `elf64` vs `omf` …), which forces writers to infer it indirectly through `__ABI__`/`__BITS__`.
2. **Org base** — `Asm.org_base` (set by the `org` directive, tracked by `Asm.seen_org`) is the flat-output base address, but an `#assert` cannot state it.
3. **Remaining section attributes** — the current section's type (`PROGBITS`/`NOBITS`), per-section bits (16/32, ADR-0224), and final size are all held in `Section`/`LangObjSection`, but only flags and alignment were exposed in ADR-0255.
4. **Remaining symbol metadata** — `LangObjSym.offset`, `common_size`/`common_align` (ADR-0223 D11), and `private_extern` (ADR-0093) are written into the final symbol records, but the metadata family added in ADR-0255 stopped at `type`/`bind`/`vis`/`global`.

The binding risk is unchanged from ADR-0250: a value that depends on data/instruction emission *must not* steer a `#if` or a data operand (`AS238` oscillation class). This ADR only assigns each new name to the correct tier and fixes its value semantics.

## 2. Decision

Add nine builtins to the default tatum dialect of `--frontend=lang`, each in exactly one ADR-0250 tier. `__FORMAT__` is Tier A; `__SECTION_TYPE__`/`__SECTION_BITS__`/`__ORG__` are Tier B; `__SECTION_SIZE__`/`sym_offset`/`sym_common_size`/`sym_common_align`/`sym_private_extern` are Tier C.

### D1 Tier A — `__FORMAT__`

Follows the existing string-constant path of `__ARCH__`/`__ENDIAN__`/`__ABI__` (Tier A, immutable CLI config, usable in `#assert` string comparisons).

| Builtin | Meaning | Basis |
| --- | --- | --- |
| `__FORMAT__` | string-valued: the active output format's CLI `-f` name — `"bin"`, `"elf64"`, `"win64"`, `"macho64"`, `"elf32"`, `"win32"`, `"macho32"`, or `"omf"`. Usable only in `#assert` `==`/`!=` string comparisons; any numeric context reports `EX070` | `Asm.format` (`LangAsmFormat`) |

The string spellings are the same names the CLI `-f` switch accepts (ADR-0045/0047/0048, ADR-0223), so the value is stable, format-independent, and needs no translation table beyond an 8-entry `LangAsmFormat` → string map.

### D2 Tier B — `__SECTION_TYPE__`, `__SECTION_BITS__`, `__ORG__`

All three are set by a directive at most once per observable span and are never modified by `align`/`sectalign`/data/instruction emission, so a statement observes a stable value (the same argument that made `__SECTION_FLAGS__` Tier B in ADR-0255).

| Builtin | Meaning | Basis |
| --- | --- | --- |
| `__SECTION_TYPE__` | numeric: the current section's type in the frontend vocabulary — `0` PROGBITS, `1` NOBITS (`LangSecType`) | `Section.type` |
| `__SECTION_BITS__` | numeric: the current section's per-section bits — `16` or `32` (ADR-0224; the `bits` directive fixes the section at creation, so this can differ from `__BITS__` when a later `bits` directive changes the code width) | `Section.bits` |
| `__ORG__` | numeric: the current org base, the value most recently set by the `org` directive (default `0`). Primarily meaningful for flat output (`bin`/`omf`); object formats carry it as `0` on output | `Asm.org_base` / `Asm.seen_org` |

`__SECTION_TYPE__` is numeric (`0`/`1`), not string-valued, because `LangSecType` is a two-value enum with no human-facing spelling in the source text — the `#assert` comparison is against the numeric, symmetric with `sym_type`. `__SECTION_BITS__` is distinct from `__BITS__` (code width, 16/32/64, ADR-0250): the section bits are fixed at section creation and only vary in OMF where a section can outlive a `bits` change.

### D3 Tier C — `__SECTION_SIZE__` and the remaining symbol metadata

Evaluated only inside `#assert` after the final layout pass, at the same point as `sym_kind`/`section_of`/`sym_type` (ADR-0250/0255).

| Builtin | Meaning |
| --- | --- |
| `__SECTION_SIZE__` | numeric: the current section's final size in bytes, matching the `size` the object writer emits (`sh_size`/`SizeOfRawData`; for NOBITS sections the count includes the `resb`/`align` padding) |
| `sym_offset(name)` | numeric: the symbol's final offset within its section (`LangObjSym.offset`) |
| `sym_common_size(name)` | numeric: the symbol's OMF common size (`LangObjSym.common_size`); `0` for non-common symbols |
| `sym_common_align(name)` | numeric: the symbol's OMF common alignment (`LangObjSym.common_align`); `0` for non-common symbols |
| `sym_private_extern(name)` | numeric `0`/`1`: the symbol's Mach-O private-extern flag (`LangObjSym.private_extern`) |

Value semantics for the metadata family, identical in shape to ADR-0255 D3:

- The data source is the final symbol records in `Asm.sym_order` (a `LangObjSym[]`), the same records `asm_finalize_obj` copies into the object, so the introspection value equals the emitted object's metadata.
- `sym_offset` reports `LangObjSym.offset` verbatim (the section-relative offset, not an absolute address). An `extern` symbol (section `-1`) reports `0`.
- `sym_common_size`/`sym_common_align` report the fields verbatim; only 16-bit OMF `common name size[:align]` declarations set them (ADR-0223 D11), every other symbol reports `0`.
- `sym_private_extern` reports `LangObjSym.private_extern` verbatim (`0`/`1`); only Mach-O writers consume it, and only `private_extern` declarations set it (ADR-0093).
- An undefined name (no definition, no `extern`, no `equ`) and an `equ` constant return `0` for all four functions (they have no `LangObjSym` record).

`__SECTION_SIZE__` is **Tier C, not Tier B**, for the same reason as `__SECTION_ALIGN__` (ADR-0255 D3): the size is not final until the section is fully assembled. Its value matches the emitted `LangObjSection.size` (the same `size` `asm_finalize_obj` writes).

### D4 Diagnostic precedence

The ADR-0250 D4 / ADR-0255 D4 table extends unchanged in shape:

| Position | Tier A | Tier B | Tier C |
| --- | --- | --- | --- |
| Expansion-time (`#if`, `#const`, `#var`, `#expr`, macro bodies) | allowed | `EX069` | `EX069` |
| Assembly-time expression (`db` operand, instruction operand, `equ`) | string-only; `__FORMAT__` numeric use `EX070` | numeric only | `EX070` |
| `#assert` | allowed | allowed | allowed |

The new Tier B/C names are added to `introspect_assembly_context` so expansion-time use reports `EX069` as before.

### D5 Default behavior and scope

Introspection is observation only. With no new builtin and no `#assert`, output bytes are unchanged for every format and dialect. All names are scoped to the default tatum dialect of `--frontend=lang`; other frontends and dialects keep their existing behavior.

## 3. Alternatives and reasons for rejection

| Option | Why it was rejected |
| --- | --- |
| Add `sym_size(name)` reading a symbol size | `LangObjSym` has no `size` field (only `common_size`); symbol size is not tracked for ordinary symbols and is emitted as `st_size = 0`. Adding it requires a new symbol-table field plus a declaration surface, which is **not** zero-inflation. Deferred to a separate ADR that introduces symbol-size tracking. |
| Add `reg_min_cpu(op)` reading `RegDef.cpu` | It reports a register's *minimum* capability requirement, which is easily misread as "currently available" (that question is `cpu_has`/`has_isa`). The value is marginal and the name invites misuse. |
| Make `__SECTION_TYPE__` string-valued (`"progbits"`/`"nobits"`) | `LangSecType` has no source-text spelling and the numeric is the stable, format-independent fact; a string spelling would add an 2-entry name map for no comparison benefit. |
| Make `__ORG__` a Tier C value | `org_base` is directive-driven (changes only at an `org` directive), not emission-driven, so a mid-section read is stable. Tier B is correct and symmetric with `__BITS__`. |
| Fold `__SECTION_BITS__` into `__BITS__` | They answer different questions: `__BITS__` is the *code* width (16/32/64) that can change mid-file, `__SECTION_BITS__` is the per-section width fixed at section creation (16/32, OMF `P` bit). Conflating them would misreport a section declared under `bits 16` after a later `bits 32`. |
| Expose `sym_offset` as an absolute address | The absolute address is `__ORG__ + section.file_off + offset` and depends on the writer's section concatenation, which is not a property of the symbol record. The section-relative `offset` is the stable, verifiable fact; absolute addressing is already available through the symbol's own value. |

## 4. Consequences

**Positive**

- The introspection surface now covers every `LangObjSym`/`Section`/`Asm` field a macro could reasonably want to assert, with no second name table and no new pass — every value comes from the final symbol records, the section state, or the immutable CLI config already in hand.
- `__FORMAT__` closes the largest remaining blind spot: format-specific macro dispatch no longer needs to infer the format through `__ABI__`/`__BITS__`.
- `__SECTION_SIZE__`/`sym_offset` enable the "must fit in a bank/page/segment" class of static assertion (`#assert __SECTION_SIZE__ <= 510`, `#assert sym_offset(entry) < 0x10000`).

**Negative**

- Nine more names enlarge the documented builtin surface; each must state its tier in `docs/syntax-v0.1.md` and its value source in tests.
- `__SECTION_TYPE__`/`__SECTION_BITS__`/`sym_common_*`/`sym_private_extern` are only meaningful for specific formats (OMF/Mach-O); in other formats they report the neutral `0`, which readers must not mistake for an error.
- `sym_offset` is section-relative, not absolute; a user who expects an address must add `__ORG__ + section.file_off`, which the builtin deliberately does not provide.

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- A consumer wants a symbol's size; then introduce symbol-size tracking (a `size` field plus a declaration surface) in a separate ADR and add `sym_size` there, rather than extending this batch.
- A consumer asks for `__SECTION_SIZE__` or `sym_offset` in a data operand or `#if`; then reconsider a guarded fixed-point model under the same trigger ADR-0250 already lists.
- A non-ELF format needs a section-type or per-section-bits vocabulary that does not map to the existing `LangSecType`/16/32 values; then extend the enums rather than adding a parallel spelling.
- A consumer needs to compare `__FORMAT__` against an architecture or bits simultaneously; then prefer `__ARCH__`/`__BITS__` (already Tier A/B) or add a dedicated helper, rather than overloading `__FORMAT__`.

## 6. Basis

- ADR-0250 §D1–D5: tier definitions, diagnostic precedence, scope and the zero-inflation contract.
- ADR-0255 D1–D5: the first completion batch and the exact mounting points for Tier A/B/C names.
- `src/lang_obj.h` `LangAsmFormat`/`LangSecType`/`LangObjSym`/`LangObjSection`: the `LANG_FMT_*` enum (bin/elf64/win64/macho64/elf32/win32/macho32/omf), the `LANG_SEC_PROGBITS`/`NOBITS` enum, and the `offset`/`private_extern`/`common_size`/`common_align`/`type`/`bits`/`size` fields that are the data sources for this batch.
- `src/lang_asm_internal.h` `Asm.format`/`org_base`/`seen_org` and `Section.type`/`bits`/`size`: the assembly-time state backing `__FORMAT__`, `__ORG__`, `__SECTION_TYPE__`, `__SECTION_BITS__` and `__SECTION_SIZE__`.
- `src/lang_asm_symbol.c` (ADR-0224): a new section inherits the current bits, the reason `__SECTION_BITS__` can differ from `__BITS__`.
- ADR-0223 D11 (`common` COMDEF), ADR-0093 D4 (`private_extern`): the OMF/Mach-O-specific metadata fields this batch exposes.
- ADR-0045/0047/0048/0223: the `-f` format names whose spellings `__FORMAT__` reproduces.
- `src/lang_asm_eval.c` `intro_eval_ident`/`intro_eval_call`/`assert_string_value`, `src/lang_exec_expr.c` `query_kind`/`eval_query_builtin`/`introspect_assembly_context`, and `src/lang_parser.c` `is_operand_predicate`: the mount points for the new Tier A/B/C names.
- Delivery: the nine names landed in commit `2e87a7d7` (TC-408); their normative text is `docs/syntax-v0.1.md` §4.2.1 (semantics) and §4.2.2 (applications).
