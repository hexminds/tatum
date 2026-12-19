---
title: "Opt-in runtime introspection metadata sections (L2)"
adr_id: ADR-0251
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-19
category: decision
source_of_truth: false
---

# ADR-0251 Opt-in runtime introspection metadata sections (L2)

- **Status**: Accepted (2026-12-19, owner approved the draft after review)
- **Date**: 2026-12-19
- **Scope**: `src/lang_asm_directive.c` / `src/lang_asm_data.c` / `src/lang_asm_output.c` (new
  directives and section emission), `src/link/*` (boundary symbols for the new sections),
  `src/diag_codes.def`, `docs/syntax-v0.1.md`, `docs/design-object-files.md`, new unit and e2e
  tests. No new CLI option; no byte change to any existing output when the directives are absent.
- **Related**: ADR-0245 (fixed boundary-symbol set and `PROVIDE` semantics), ADR-0246 §D5
  (`--keep-section` deferred), ADR-0247 (ELF64 `.symtab` is opt-in and ELF-only), ADR-0250
  (assembly-time introspection tiers), TC-402 (implementation card, Confirmed 2026-12-19). Consumer context:
  Atalanta ADR-0004 §4 rejects in-kernel DWARF/CodeView parsing and needs a PC→function map for
  panic stack traces; Atalanta roadmap P5 lists an interactive debugger protocol as a candidate.

## 1. Background and problem

A bare-metal kernel cannot call a host debugger and cannot parse ELF/DWARF at runtime. Atalanta's
boot panic protocol therefore prints a raw `RIP` and an ADR explicitly lists "embed a symbol table
and parse CodeView/DWARF in-kernel" as rejected for complexity and format coupling. The missing
piece is a *format-independent, fixed-record* metadata table that the assembler emits only when
asked, and that the linker can expose through plain symbols.

tatum already has the pieces but not the pairing: custom sections with attributes exist
(`asm_section()`), a fixed set of linker-synthesized boundary symbols exists (ADR-0245), struct
layouts exist (`MasmType`/`MasmField`), and `-g`/`--emit-symtab` proves that an opt-in debug path can
leave default bytes unchanged (ADR-0247). What does not exist is a directive that turns proc and
type metadata into a deterministic read-only section plus boundary symbols usable by code running
without any host support.

The default-zero-inflation requirement is hard: a consumer that writes no new directive must get
byte-identical output, including golden images, PE32+/ELF64/flat-binary layouts and NASM matrices.

## 2. Decision

### D1 `.reflect_proc` emits a PC→function record

`reflect_proc <name>` (English keyword; NASM dialect spelling `reflect_proc` as well, with the
leading-dot form accepted where the parser already permits it) appends one fixed 24-byte record to
a new read-only, allocatable section `.tatum.symtab`:

| Offset | Size | Meaning |
| --- | --- | --- |
| 0 | 8 | `start` VMA of the proc |
| 8 | 8 | `end` VMA (one past the last byte) |
| 16 | 4 | offset of the proc name in `.tatum.strtab` |
| 20 | 4 | flags (0 today; reserved) |

The name is written once into a companion `.tatum.strtab` (NUL-terminated, deduplicated). Only the
final layout pass emits the record, so `start`/`end` are final VMAs and no relocation is needed in
the metadata itself; ADR-0250 §D3 Tier C guarantees the values exist only after layout. A proc
defined in a different object emits its record in that object; the linker concatenates sections as
it already does for `.text`.

A consumer walks the table with `__tatum_symtab_start` and `__tatum_symtab_end` and compares a
runtime RIP to `[start, end)`. No ELF/PE parsing is involved.

### D2 `.emit_layout` emits a struct descriptor

`emit_layout <Type>` appends a compact descriptor to `.tatum.layout` built from the existing
`MasmType`/`MasmField` registry (ADR-0231 B4), with a fixed header (version, field count, total
size, name offset) followed by one fixed field entry per field (name offset, byte offset, size,
alignment). Field names go into `.tatum.strtab`. The descriptor is read-only and has no relocations;
a debug/log routine can format a memory dump from a pointer plus the descriptor address.

Only `MASM_TY_STRUCT` and `MASM_TY_UNION` are accepted initially. `RECORD` (bit fields) and
`TYPEDEF` report a new `AS` diagnostic because their layout needs bit-level or alias semantics that
the descriptor format does not express.

### D3 Boundary symbols use the ADR-0245 mechanism

Extend the ADR-0245 `PROVIDE` set with exactly six names:

`__tatum_symtab_start` / `__tatum_symtab_end`, `__tatum_strtab_start` / `__tatum_strtab_end`,
`__tatum_layout_start` / `__tatum_layout_end`.

They are synthesized only when referenced and not defined (ADR-0245 §D2), resolve to final VMAs in
static ELF32/ELF64 and PE32/PE32+ output, and work with `--oformat=binary` because ADR-0246 already
resolves boundary symbols before byte emission. No CLI option and no arbitrary-name synthesis:
generic `--keep-section` stays deferred per ADR-0246 §D5. A user definition wins with no duplicate
error.

### D4 Default zero inflation

All three sections are emitted **only** when at least one directive requests them. With no
directive, the assembler takes the current path unchanged; the linker's new names are inert because
ADR-0245 synthesis requires a reference. Default outputs, golden image hashes, NASM matrices and
disassembly round trips must be byte-identical.

### D5 Format scope

Supported: ELF32/ELF64 static, PE32/PE32+, and flat binary via `--oformat=binary`. Mach-O, OMF and
dynamic ELF (`-l`) reject the new directives with a new `AS` diagnostic naming the unsupported
format; they are not silently dropped. `-g`/`--emit-symtab` remains independent (ADR-0247 is
ELF64-only); using both is allowed and produces both kinds of metadata without sharing strings.

### D6 What is explicitly not in this decision

- No in-kernel parser, no runtime library, no panic-stack implementation: this ADR only defines the
  data contract consumed by such code.
- No `file:line` records. Source lines require a separate mapping from `lang_ir_debug_line` and a
  new ADR.
- No compression, no name interning across objects beyond per-object `.tatum.strtab` deduplication.

## 3. Alternatives and reasons for rejection

| Option | Why it was rejected |
| --- | --- |
| Always emit the metadata sections | Violates the default-zero-inflation contract; changes every golden image and PE/ELF layout for consumers that never asked. |
| Reuse ELF `.symtab`/DWARF emitted by `-g` (ADR-0247) | PE has no symbol table, the kernel would need an ELF parser, and `-g` is ELF64-only; Atalanta ADR-0004 §4 rejects exactly this coupling. |
| Add generic `--keep-section <name>` for arbitrary sections | ADR-0246 §D5 deferred it because it needs arbitrary-name boundary synthesis; this use needs six fixed names, so the smaller extension is sufficient and keeps the CLI unchanged. |
| Store names inline in fixed-width record fields | Either truncates names or makes records variable-length, which breaks O(1) `RIP` lookup; a string table with offsets keeps the record fixed at 24 bytes. |
| Emit metadata from `tatum-link` instead of the assembler | The proc/type information is discarded before link time; reconstructing it would duplicate the frontend's type registry (INV-03/INV-01). |

## 4. Consequences

**Positive**

- A kernel can implement a PC→function panic trace with six boundary symbols and one stride-24 loop.
- The data contract is identical in PE and ELF and in flat binary, so it does not couple the kernel
  to an object-file format.
- Opt-in emission makes the change measurable: default-byte equality can be asserted directly.

**Negative**

- Three new sections and six new boundary names enlarge the object/link contract and the
  documentation surface (`design-object-files.md`, `syntax-v0.1.md`, ADR-0245's canonical set).
- Metadata consumes image space: Atalanta's PE64 kernel is ~48 KiB inside a 64 KiB load window, so
  a large proc count plus names could approach that limit; the limit is an Atalanta-side concern but
  must be measured in the e2e test.
- Cross-repo work is needed before a consumer benefits: Matum/Atalanta must emit the directives or
  hand-write them in `.ttm` sources. Owner approval on 2026-12-19 authorizes the tatum side under
  TC-402; cross-repo emission by Matum/Atalanta still needs their own authorization.

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- A consumer needs source `file:line` in a panic report (Atalanta ADR-0004 §5 trigger); then define a
  separate line-mapping section rather than extending these records.
- A kernel needs symbol lookup for more than 4 GiB of code or for 32-bit flat binaries where 8-byte
  fields waste space; then define a width-specific record variant in a new ADR.
- More than two consumers request arbitrary named-section boundaries; then revisit ADR-0246 §D5
  and generic `--keep-section`.
- The metadata pushes a consumer image past its load window; then revisit the record density or add
  an opt-in filter by proc visibility.

## 6. Basis

- ADR-0245 §D1–D4: boundary-symbol set and `PROVIDE` resolution; this ADR extends the set only.
- ADR-0246 §D5: `--keep-section` deferred, no arbitrary-name synthesis.
- ADR-0247: opt-in `-g` path proves default bytes can remain unchanged.
- ADR-0231 B4 / `src/lang_asm_internal.h` §`MasmType`: the layout source for `.emit_layout`.
- ADR-0250 §D3: layout-dependent values are only readable after final layout, which is why the
  records need no relocations.
- Atalanta `docs/adr/0004-boot-panic-protocol.md` §2/§4 (read-only consumer context): format-
  independent, fixed-shape, testable panic data; in-kernel DWARF parsing rejected.
