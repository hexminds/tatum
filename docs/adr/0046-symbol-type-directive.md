---
title: The symbol `type` directive (STT_FUNC / STT_OBJECT)
adr_id: ADR-0046
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0046 The symbol `type` directive: marking functions and objects in the symbol table

- **Status**: Accepted (the user chose the recommended option on all three forks on 2026-11-19: a standalone `type` directive, win64 accepts `object` writing 0, and it may act on any symbol; see card TC-054)
- **Date**: 2026-11-19
- **Scope**: `src/lang_asm.c` (new directive + validation), `src/lang_obj.{c,h}` (symbol record gains a type, one place in each of the two writers), `docs/syntax-v0.1.md`, `docs/design-object-files.md`; language-visible behavior: a new directive
- **Related**: `roadmap` §12 P9 remainder (the other branch besides Mach-O); ADR-0045 (the win64 writer)

## 1. Background and problem

Currently every symbol is written as `STT_NOTYPE` (`design-object-files.md` §3.1 verbatim: "all symbols type=STT_NOTYPE (the first version does not do a `type` directive)"). The consequence is not "looks unprofessional" but three concrete things:

1. **The linker loses a layer of information**. `--gc-sections`, `--print-gc-sections`, the merging of `-ffunction-sections`, and lld's `--icf` all decide by `STT_FUNC` whether they can process at function granularity; NOTYPE is uniformly treated as "unknown".
2. **The COFF-side `Type` is always 0**, so the linker and PDB generator cannot tell function entries apart.
3. **Disassembler/debugger tools degrade**: `objdump -t` and `readelf -s` show all `NOTYPE`, so manual symbol-table checks cannot tell which are functions and which are data.

After `-f win64` (TC-053) lands, "one source, two object formats" is already a product promise, and the type information should be expressed on both sides too.

### Measured baseline (NASM 3.02)

| Source | `st_info` under `-f elf64` | `Type` under `-f win64` |
| --- | --- | --- |
| `global a1:function` | `0x12` (GLOBAL + FUNC) | `0x0020` |
| `global a1:object` | `0x11` (GLOBAL + OBJECT) | **errors**: `unrecognised symbol type 'object'` |
| `global a1:data` | `0x11` (GLOBAL + OBJECT) | same error |
| `extern baz:function` | `0x12` + `SHN_UNDEF` | `0x0020` + `SectionNumber 0` |
| Undeclared type | `0x10` (GLOBAL + NOTYPE) | `0x0000` |

Two attached facts: NASM only allows the type **on the `global`/`extern` line**, and a bare label-level `loc: function` reports `instruction expected`; `data` and `object` are synonymous on the ELF side (both write OBJECT), and the COFF side accepts neither.

## 2. Decision

### D1 A standalone `type <name> <kind>` directive, not a `:kind` suffix on `global`/`extern`

```asm
type add function
type counter object
```

Rationale:

- The existing `global a, b, c` is a **comma-separated pure name list**, and `split_operands` and `merge_local_refs` (the `.name` ownership) are both hard-coded to "one identifier per item". Adding a `:kind` suffix requires splitting each item one level further, and in `global a, b:function` there is no intuitive answer to whether `function` modifies only `b` or the whole list.
- This project prefers "explicit over implicit": the type is an attribute declaration of the symbol, which is a different thing from "making the symbol visible" (`global`), so expressing each with its own directive is clearer.
- NASM's `:kind` spelling is a product of its syntax host (the text after `global` is already a `name[:type]` list); we do not carry that baggage.

The name operand also goes through `merge_local_refs`, so the `.name` form works (`type .loop function` belongs to the current ownership base), consistent with `global`/`extern`.

### D2 The `kind` vocabulary has only `function` and `object`

NASM's `data` alias is not accepted (two words for one meaning would let "the same thing written two ways" into the spec); `notype` is not accepted either (it is the default, writing it out is only noise). An illegal word reports:

```text
a.asm:3:12: error: unknown symbol type 'data'; expected 'function' or 'object'
```

The vocabulary is case-insensitive (`FUNCTION` is also accepted), consistent with the existing handling of directives like `global`/`EXTERN`.

### D3 May act on any symbol, not required to be `global`

`type` then validates "the symbol has a definition in the file, or has been declared `extern`"; if neither, it reports at the end of the first pass `type symbol 'x' is not defined` (same timing as `global symbol 'x' is
not defined`, same wording style).

- **Not requiring global**: local symbols also go into `.symtab` (LOCAL in ELF), and `STT_FUNC` is legal and useful for LOCAL (debuggers want it). NASM rejects local-symbol types only because its syntax has no place to write them, not because of a format limit.
- **Forward references allowed**: `type` may be written before the definition, in the same class as `global` forward declarations.
- **extern allowed**: an `extern` symbol carrying FUNC is meaningful at link time (PLT/stub decisions).

### D4 Mapping table

| kind | ELF64 `st_info` type | COFF `Type` |
| --- | --- | --- |
| Undeclared | `STT_NOTYPE`(0) | `0x0000` |
| `function` | `STT_FUNC`(2) | `0x0020` (`DTYPE_FUNCTION << 4`) |
| `object` | `STT_OBJECT`(1) | `0x0000` |

COFF's `object` writes 0 rather than some `T_*` type code: `IMAGE_SYM_TYPE_CHAR/
SHORT/INT/…` are the basic type descriptions of **debug symbols**; object symbols (data) are also 0 in MSVC's
output, the linker does not read it. So "`object` has nothing writable in COFF" matches the spec and toolchain reality, not laziness.

**Deliberate difference from NASM**: NASM's win64 backend directly rejects `object`/`data`. We accept and write 0, on the grounds that "one source should be able to compile `-f elf64` and `-f win64` at the same time", and NASM's restriction is its backend not being implemented, not a COFF requirement. This difference is recorded in `syntax-v0.1.md`'s format-difference list.

### D5 Idempotence and conflicts

- Repeating the **same** type for the same symbol → idempotent, allowed (consistent with repeating `global x`).
- Declaring a **different** type → reports `symbol 'x' already has type 'function'` (reported at the second declaration, with line/column).
- `type` under flat binary reports `'type' requires an object format (elf64 or
  win64)`, handled the same as `global`/`extern` (D4's `org` criterion).

### D6 No `st_size` change, no function body size

`st_size` stays always 0 (`design-object-files.md` §5 status quo). The `function` type does not require a non-zero size — ELF allows a FUNC symbol with `st_size = 0`, and the linker does not depend on it. Computing size needs "next label/section end − symbol value", and cross-section, alignment padding, and multiple entries all make the semantics ambiguous; that is a separate decision, and this ADR explicitly does not do it.

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| `global foo:function` (NASM's spelling) | Requires changing `split_operands` and each item's `.name` ownership; `global a, b:function` is semantically ambiguous |
| Label-level `foo: function` | Conflicts with the label-colon syntax of `foo: dq 0`, and parsing must first look at whether what follows is a type word or a directive |
| Only allow `global`/`extern` symbols to carry a type | Local symbols also go into `.symtab` in ELF, rejecting them has no format basis; it also ties the `type` and `global` write order together |
| Reject `object` on the COFF side like NASM | One source cannot cross formats; the rejection reason is NASM's backend not being implemented, not the COFF spec |
| COFF's `object` writes `T_DWORD`(15) or the like | That is a debug symbol's basic type code, the linker does not read it, and writing it would diverge from MSVC's output |
| Also compute `st_size` while at it | Cross-section/alignment/multiple-entry semantics need a separate decision; mixing it in would make this card's acceptance criteria undecidable |

## 4. Consequences

- `LangObjSym` gains a `sym_type` field (an internal enum whose values align with ELF `STT_*` numbers: 0/1/2), and `asm_finalize_obj()` carries it into `LangObj` as-is.
- `lang_obj_add_sym()` is changed to return the new symbol index (existing call sites may ignore the return value, tests unaffected), to make "build the record first, set the type after" convenient.
- The ELF writer's `st_info` and the COFF writer's `Type` each change in one place; section symbols (`STT_SECTION`) are unaffected.
- Three new diagnostics: `unknown symbol type '…'`, `type symbol '…' is not defined`, `symbol '…' already has type '…'`, plus `'type' requires an object format` under flat binary.
- Docs: `syntax-v0.1.md`'s directive list and format differences, `design-object-files.md` §3.1 (symbol table), §5 (ELF symbols), §7.4 (COFF symbols).
- **Not done**: no `st_size` computation, no `tls`/`common` types, no support for one directive with multiple symbol names (deliberately keeping "one declaration per symbol"; adding a list later would not break the existing spelling).

## 5. Review triggers

1. When `st_size` is needed (function body size, `/Gy` folding, `--icf` equivalence).
2. When more symbol attributes like `tls`/`common`/`weak` are needed — that should be merged into one "symbol attribute table" refactor rather than adding directives one by one.
3. When NASM's win64 backend starts accepting `object`/`data` (the baseline behavior changed, §2 D4's difference note must be rewritten).
