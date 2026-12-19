---
title: "Opt-in runtime introspection metadata sections (L2)"
adr_id: ADR-0251
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-19
category: decision
source_of_truth: false
---

# ADR-0251 Opt-in runtime introspection metadata sections (L2)

- **Status**: Accepted (2026-12-19; 0.3 replaces `reflect_proc <name>` with the label-pair
  directive `reflect start, end`, makes `start`/`end` relocatable, defines linker-aware
  `.tatum.strtab` merging, retires `emit_layout`, and keeps four boundary symbols).
- **Date**: 2026-12-19
- **Scope**: `--frontend=lang`, default tatum dialect: `src/lang_asm_directive.c`,
  `src/lang_asm_data.c`, `src/lang_asm_output.c`, `src/lang_asm.c`, `src/lang_ir.*`,
  `src/link/link_merge.c` and related linker files, `src/diag_codes.def`,
  `docs/design-object-files.md`, `docs/syntax-v0.1.md`, new unit and e2e tests. No new CLI
  option; no byte change to any existing output when the directive is absent.
- **Related**: ADR-0245 (fixed boundary-symbol set and `PROVIDE` semantics), ADR-0246 §D5
  (`--keep-section` deferred), ADR-0247 (`-g`/`--emit-symtab` is ELF64-only and independent),
  ADR-0250 (assembly-time introspection tiers), TC-402 (implementation card, to be revised).
  Consumer context: Atalanta ADR-0004 §4 rejects in-kernel DWARF/CodeView parsing and needs a
  PC→function map for panic stack traces.

## 1. Background and problem

A bare-metal kernel cannot call a host debugger and cannot parse ELF/DWARF at runtime. Atalanta's
boot panic protocol therefore prints a raw `RIP` and explicitly rejects in-kernel DWARF/CodeView
parsing. The missing piece is a *format-independent, fixed-record* metadata table that the
assembler emits only when asked, and that the linker can expose through plain symbols.

The lang frontend has labels, sections, `equ`/`extern` symbols and `-f bin`/ELF/PE/Mach-O output.
It has no user-visible procedure or struct type, so the metadata must be expressed in terms of
**label ranges**, not MASM `PROC` or `MasmType`. The existing pieces are: custom sections with
attributes (`section`), a fixed set of linker-synthesized boundary symbols (ADR-0245), the
two-pass assembler with relocations, and `-g`/`--emit-symtab` as an independent ELF64-only debug
path (ADR-0247). What does not exist is a directive that turns a label range into a deterministic
read-only section plus boundary symbols usable without any host support.

The default-zero-inflation requirement is hard: a consumer that writes no `reflect` directive
must get byte-identical output, including golden images, flat-binary layouts and NASM matrices.

## 2. Decision

### D1 `reflect start, end` emits one label-range record

`reflect` is a **bare directive** (it emits bytes, unlike `#`-prefixed meta-statements) with two
label operands:

```text
reflect start, end
```

- Operands follow the label reference rules of `docs/syntax-v0.1.md` §9.1, so local labels
  (`.name`) are accepted and resolve against the current ownership base.
- Both labels must be **defined in this object** and in the **same section**. `end` is one past
  the last byte of the range. `start == end` is allowed (empty range); `end < start`, an extern
  operand, or a cross-section pair reports a new `AS` diagnostic.
- The record's name is the `start` label's name.

The directive appends one fixed 24-byte record to a new read-only, allocatable section
`.tatum.symtab`:

| Offset | Size | Meaning |
| --- | --- | --- |
| 0 | 8 | `start` VMA |
| 8 | 8 | `end` VMA (one past the last byte) |
| 16 | 4 | offset of the name in `.tatum.strtab` |
| 20 | 4 | flags (0 today; reserved) |

The name is written once into a companion `.tatum.strtab` (NUL-terminated, deduplicated within
one object). `reflect` always appends to `.tatum.symtab`; it does not switch or write into the
current section.

**Pass behavior**: pass 1 reserves 24 bytes in `.tatum.symtab` and interns the name in
`.tatum.strtab` so section sizes are stable; pass 2 writes `start`/`end` through the normal
symbol-relocation path and fills the name offset. `start`/`end` values are therefore final after
layout in flat binary and are resolved by the linker in object output. A proc defined in a
different object emits its own record; the linker concatenates sections as it already does for
`.text`.

A consumer walks the table with `__tatum_symtab_start` and `__tatum_symtab_end` and compares a
runtime RIP to `[start, end)`. No ELF/PE parsing is involved.

### D2 No type-layout descriptor in this decision

`emit_layout <Type>` and `.tatum.layout` are **retired**. The default tatum dialect has no type
system, so the assembler has no trustworthy layout source; reading MASM's `MasmType` registry
would couple two dialects and create a second source of truth.

If a producer (Matum/Atalanta) needs a struct-layout descriptor, it emits the descriptor bytes
itself with `db`/`dw`/`dd`/`dq` into a fixed section. Tatum's contribution is the section,
alignment and boundary-symbol mechanism, not type reflection. A future lang type-system ADR may
add a dedicated layout directive; this ADR does not.

### D3 Boundary symbols use the ADR-0245 mechanism

Extend the ADR-0245 `PROVIDE` set with exactly four names:

`__tatum_symtab_start` / `__tatum_symtab_end`, `__tatum_strtab_start` / `__tatum_strtab_end`.

They are synthesized only when referenced and not defined (ADR-0245 §D2), resolve to final VMAs
in static ELF64 and PE32+ output, and work with `--oformat=binary` because ADR-0246 already
resolves boundary symbols before byte emission. A user definition wins with no duplicate error.
No CLI option and no arbitrary-name synthesis: generic `--keep-section` stays deferred per
ADR-0246 §D5.

### D4 Default zero inflation

Both sections are emitted **only** when at least one `reflect` directive requests them. With no
directive, the assembler takes the current path unchanged; the linker's new names are inert
because ADR-0245 synthesis requires a reference. Default outputs, golden image hashes, NASM
matrices and disassembly round trips must be byte-identical.

### D5 Format scope

Supported: `-f bin`, static ELF64 (`-f elf64`) and static PE32+ (`-f win64`). Mach-O, OMF,
dynamic ELF (`-l`) and all 32-bit object formats reject `reflect` with a new `AS` diagnostic
naming the unsupported format; they are not silently dropped. 32-bit formats need a
width-specific record variant and are deferred. `-g`/`--emit-symtab` remains independent
(ADR-0247); using both is allowed and produces both kinds of metadata without sharing strings.

### D6 Relocations and cross-object string-table merging

The 0.2 text claimed that records need no relocation because values are final after layout. That
is true only for `-f bin`; object formats determine final VMAs at link time. 0.3 corrects this:

- `start` and `end` are written as **standard symbol relocations** in object output: ELF64
  `R_X86_64_64` and COFF AMD64 `ADDR64`. In `-f bin` the assembler resolves them directly.
- `name_off` is a section-relative offset into `.tatum.strtab`. When the linker concatenates
  `.tatum.strtab` from several input objects, the offset of a record's source string changes.
  `tatum-link` therefore performs a **linker-aware merge**: it recognizes `.tatum.symtab` and
  `.tatum.strtab`, concatenates the string tables in input order, and rewrites each record's
  `name_off` by adding the source object's `.tatum.strtab` base in the merged section.
- Records are not deduplicated across objects; string deduplication remains per-object only.
  The record order in `.tatum.symtab` follows section concatenation order.
- The merge pass must use the same input-object order as section concatenation; otherwise a
  record can be adjusted with the wrong string-table base.

This makes the record layout part of the assembler/linker contract, documented in
`docs/design-object-files.md`.

### D7 What is explicitly not in this decision

- No in-kernel parser, runtime library, panic-stack implementation or debugger protocol: this ADR
  only defines the data contract consumed by such code.
- No `file:line` records. Source lines require a separate mapping from `lang_ir_debug_line` and a
  new ADR.
- No compression, no cross-object name interning, no type/layout descriptors.
- No 32-bit record variant and no Mach-O/OMF support.

## 3. Alternatives and reasons for rejection

| Option | Why it was rejected |
| --- | --- |
| Always emit the metadata sections | Violates the default-zero-inflation contract; changes every golden image and object layout for consumers that never asked. |
| Reuse ELF `.symtab`/DWARF emitted by `-g` (ADR-0247) | PE has no equivalent, the kernel would need an ELF parser, and `-g` is ELF64-only; Atalanta ADR-0004 §4 rejects exactly this coupling. |
| Add generic `--keep-section <name>` for arbitrary sections | ADR-0246 §D5 deferred it because it needs arbitrary-name boundary synthesis; this use needs four fixed names, so the smaller extension keeps the CLI unchanged. |
| Store names inline in fixed-width record fields | Either truncates names or makes records variable-length, which breaks O(1) `RIP` lookup; a string table with offsets keeps the record fixed at 24 bytes. |
| Emit metadata from `tatum-link` instead of the assembler | Label ranges are available in the object's symbol table, but reconstructing per-range records at link time would duplicate the frontend's source-level pairing and lose the opt-in directive. |
| Support only a single object / only `-f bin` | Atalanta links several objects; metadata that disappears or becomes wrong after the link is not a runtime contract. |
| Keep `name_off` as a plain constant and ignore multi-object links | String-table bases shift when inputs are concatenated, so names would silently point at the wrong string. |
| Use `reflect_proc <name>` and MASM `PROC` extents | The default tatum dialect has no `PROC`; a single label has no end. The label-pair form works in every dialect-independent source and makes the extent explicit. |
| Implement `emit_layout` over the MASM type registry | Same coupling problem as ADR-0250 §3; layout belongs to the producer, not the assembler. |

## 4. Consequences

**Positive**

- A kernel can implement a PC→label panic trace with four boundary symbols and one stride-24
  loop.
- The data contract is identical in PE and ELF and in flat binary, so it does not couple the
  kernel to an object-file format.
- Opt-in emission makes the change measurable: default-byte equality can be asserted directly.
- The label-pair form needs no proc construct and no type registry.

**Negative**

- Two new sections, four new boundary names, standard relocations and a linker-aware string-table
  merge enlarge the object/link contract and the documentation surface.
- Records consume image space; a large label count with long names can approach a consumer's load
  window. This must be measured in the e2e test.
- Cross-repo work is needed before a consumer benefits: Matum/Atalanta must emit the directive or
  hand-write it in `.ttm` sources.
- Type/layout descriptors are not available from the assembler; consumers must emit them as data.

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- A consumer needs source `file:line` in a panic report (Atalanta ADR-0004 §5 trigger); then define
  a separate line-mapping section rather than extending these records.
- A consumer needs type/layout descriptors; then define either a lang type system or a
  producer-emitted descriptor contract in a new ADR.
- A kernel links 32-bit images and needs the table; then define a width-specific record variant.
- A consumer needs Mach-O or OMF metadata; then extend the linker's boundary-symbol and merge
  support in a separate ADR.
- More than two consumers request arbitrary named-section boundaries; then revisit ADR-0246 §D5
  and generic `--keep-section`.
- The metadata pushes a consumer image past its load window; then revisit record density or add an
  opt-in filter by label visibility.

## 6. Basis

- ADR-0245 §D1–D4: boundary-symbol set and `PROVIDE` resolution; this ADR extends the set only.
- ADR-0246 §D5: `--keep-section` deferred, no arbitrary-name synthesis.
- ADR-0247: opt-in `-g` path proves default bytes can remain unchanged.
- `docs/syntax-v0.1.md` §9.1 (label names and local labels), §9.4 (two-pass resolution,
  relocations and same-section label differences), §9.5 (output formats).
- `src/lang_asm_directive.c` / `src/lang_asm_data.c` / `src/lang_asm_output.c`: section creation,
  data emission and relocation paths.
- `src/link/link_merge.c`: section concatenation and boundary-symbol resolution.
- Atalanta `docs/adr/0004-boot-panic-protocol.md` §2/§4 (read-only consumer context): format-
  independent, fixed-shape, testable panic data; in-kernel DWARF parsing rejected.

## 7. Revision — label-pair directive and relocatable records (0.3)

The 0.2 decision assumed a MASM `PROC` extent and claimed records need no relocations. Both
assumptions are corrected:

- **`reflect_proc <name>` → `reflect start, end`**: the default tatum dialect has no procedure
  construct; an explicit label pair defines the extent in every source. The name is the `start`
  label's name.
- **Relocations**: `start`/`end` are written through standard symbol relocations (ELF64
  `R_X86_64_64`, COFF AMD64 `ADDR64`), because object-format VMAs are not final until link time.
  Only `-f bin` resolves them at assembly.
- **Linker-aware string-table merge**: `tatum-link` recognizes `.tatum.symtab`/`.tatum.strtab`,
  concatenates string tables in input order and rewrites each record's `name_off` by the source
  object's base. Cross-object deduplication is not performed.
- **`emit_layout` and `.tatum.layout` are retired**: the lang frontend has no type system;
  type-layout descriptors are producer-emitted data. The boundary set shrinks from six names to
  four.
- **Format scope** is limited to `-f bin`, static ELF64 and static PE32+; Mach-O, OMF, dynamic ELF
  and 32-bit formats reject `reflect` explicitly.
- **Card impact**: TC-402 must implement the label-pair form, relocations, the linker merge pass
  and the four symbols; it no longer implements `emit_layout`.
