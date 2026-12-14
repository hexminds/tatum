---
title: Add a separate --syntax masm MASM compatibility dialect (first batch)
adr_id: ADR-0217
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: true
---

# ADR-0217 Add a separate `--syntax masm` MASM compatibility dialect (first batch)

- **Status**: Accepted (2026-12-10, the user asked to "add a `--syntax masm` compat
  implementation", choosing separate extended dialect / basic batch / 16/32/64-bit)
- **Date**: 2026-12-10
- **Impact**: `include/tatum/tatum.h`, `src/cli_args.c`, `src/cli_run.c`,
  `src/lang_run.c`, `src/lang_lexer.c`, `src/lang_parser.c`,
  `src/lang_asm.c`, `src/lang_asm_directive.c`, `src/lang_asm_data.c`,
  `src/lang_asm_symbol.c`, `src/lang_asm_eval.c`, `src/lang_asm_output.c`,
  `src/diag_codes.def`, `tests/unit/`, `docs/`
- **Related**: ADR-0162 (the `--syntax asm86` precedent and whitelist), ADR-0163
  (`--compat asm86-v2`), ADR-0074 (the `--syntax nasm` shape), ADR-0002
  (first match and data-row order), AGENTS.md §5 (L2 needs an ADR)

## 1. Background and problem

`--syntax asm86` is the **frozen subset** ADR-0162 introduced for the IBM 5150 BIOS: only the
constructs `PCBIOS.ASM` uses, and it requires `-f bin` with 16-bit. It is not a general MASM dialect:

- when the user passes `--syntax masm`, the CLI reports `CL001` outright
  (`expected 'tatum', 'nasm' or 'asm86'`);
- `.MODEL`, macros, conditional assembly, `INCLUDE`, the `SEG`/`TYPE` operators,
  `n DUP(init)`, `ALIGN`/`EVEN` and other common MASM constructs are all unavailable;
- case-insensitive symbol names are ADR-0162 D1's promise, but the implementation only uses
  `strcasecmp` for mnemonics, registers and directives; labels and `EQU` still use `strcmp`.

The user has confirmed: add a **separate dialect** `--syntax masm`, implementing only the "basic
compatibility batch" at first, with 16/32/64-bit support; `asm86` is not renamed to `masm`, and
macros, conditional assembly, `.MODEL` and simplified segments stay out of this batch.

## 2. Decision

### D1 Add a fourth dialect value `masm`

- `TATUM_SYNTAX_MASM = 3`, CLI value `masm`;
  `--syntax <tatum|nasm|asm86|masm>`, default still `tatum`.
- `masm` reuses `asm86`'s lexer / expression / operand and absolute-section semantics core, but
  they are **different dialects**: `asm86`'s behaviour (16-bit, `-f bin`, whitelist, diagnostics) does not change.
- internal flags split into two layers:
  - `Asm.asm86`: dialect-family flag, true for both `asm86` and `masm`, controlling
    `;` comments, numeric suffixes, `OFFSET`/`NOT`, bare data symbols as memory, `SEGMENT AT`
    and other shared semantics;
  - `Asm.masm`: extended-dialect flag, true only under `--syntax masm`, controlling the new
    constructs from D3 and the AS282 diagnostic.
- `--compat asm86|asm86-v2` and `--rom-size/--rom-fill/--rom-checksum` are orthogonal to
  `masm`: the former is allowed, the latter requires `masm + -f bin`.
- `masm` **still allows only `-f bin`** in this batch (`CL006`), same as `asm86`; object
  formats and the linker model of `SEGMENT` without `AT` are left to later batches.

### D2 Bit width: 16/32/64 decided by format and processor directives

`masm` does not force 16-bit. The rules:

| Case | Default width |
| --- | --- |
| `-f bin` | 16 |
| `-f elf32/win32/macho32` | 32 (not allowed in this batch, `CL006`) |
| `-f elf64/win64/macho64` | 64 (not allowed in this batch, `CL006`) |

Switches allowed in the first batch:

- `.8086` / `.186` / `.286`: switch to 16-bit, emitting no bytes;
- `.386` / `.486` / `.586` / `.686`: switch to 32-bit, emitting no bytes;
- `bits 16|32|64`: still available as Tatum extensions, with the same rules as the default
  dialect's `asm_bits()` (the format demand wins, conflicts report the existing diagnostic).

`asm86`'s "force 16-bit" is unchanged; `masm`'s 16-bit default only affects `-f bin` sources
that write no processor directive.

### D3 New constructs in the first batch (whitelist)

On top of the `asm86` whitelist, add the following; every other MASM construct reports `AS282`
with a source location, never silently:

| Category | Added | Semantics |
| --- | --- | --- |
| Symbols | case-insensitive | labels, `EQU` and segment names are looked up with ASCII case folding; a duplicate definition differing only in case reports `SY001`. `asm86` is fixed at the same time (ADR-0162 D1's promise) |
| Declarations | `PUBLIC name[, …]`, `EXTRN/EXTERN name[:type][, …]` | accepted under `-f bin` with no bytes; an unknown external symbol still reports `AS012` when referenced |
| Alignment | `ALIGN n`, `EVEN` | pad the current section to an `n` / 2 boundary; `n` must be a positive power of two; masm mode on `-f bin` pads with `0x00` |
| Listing/title | `TITLE`, `SUBTITLE`, `PAGE`, `ECHO`, `NAME` | accepted, no bytes |
| Block comments | `COMMENT <delimiter>` | comments from that line until a line whose first non-blank character is the `<delimiter>` again; swallowed by the lexer |
| Data | `n DUP(init)` | the initialiser may be `?`, an integer/string expression or a comma list; nested `DUP` is unsupported (`AS282`) |
| Operators | `SEG`, `TYPE`, `LENGTH`, `SIZE` | `SEG sym` returns a paragraph value only for absolute sections; `TYPE` returns the data element width (1/2/4/8), with code label `NEAR`=0xFFFE and `FAR`=0xFFFD; `LENGTH` returns the outermost `DUP` count of the first initialiser (1 without `DUP`); `SIZE = TYPE × LENGTH` |
| Position | `$` | offset within the current section; evaluated by the existing `LANG_EXPR_CURRENT` |
| End | `END [start]` | `start` is accepted and ignored (`-f bin` has no entry-point concept) |

`DUP(init)`, `LENGTH` and `SIZE` need an element width and an outer count recorded per data
label; extend the `asm86_width` table with a length table, leaving the symbol-table layout intact.

### D4 Not in this batch (reports `AS282`)

- `MACRO/ENDM/LOCAL/REPT/IRP/IRPC/WHILE` and `IF/IFE/IFDEF/IFNDEF/IFB/
  IFNB/IFIDN/IFIDNI/ELSE/ELSEIF/ENDIF`;
- `INCLUDE`/`INCLUDELIB`;
- `.MODEL` and the `.CODE/.DATA/.DATA?/.STACK/.CONST/.FARDATA` simplified segments;
- `STRUCT/STRUC/UNION/RECORD/TYPEDEF/MASK/WIDTH`;
- `PROC` parameters, `LOCAL`, `USES`, `INVOKE`;
- `SEGMENT` linker attributes without `AT`, `GROUP`/`DGROUP`;
- floating-point literals, nested `DUP`, `SEG` on non-absolute symbols.

These constructs report `AS282 unsupported MASM construct '<construct>' in the implemented subset`
whenever they appear in `masm` source, instead of falling back to the generic `AS121`/`PA006`.
`asm86`'s diagnostics stay as they are (not unified in this batch).

### D5 Diagnostics and contract

- New `AS282` (error): a statement or modifier outside the MASM subset; regenerate
  `src/diag_codes_table.h`, `docs/diagnostics.md` and the diagnostic-coverage gate.
- The `--syntax` values and the `--compat` / `--rom-*` combinations are part of the public CLI
  contract (INV-07): update usage, the help golden, `syntax-v0.1.md`,
  `keywords.md` and `guide-user-manual.md`.
- Default dialect and `--syntax nasm` bytes, symbol values and diagnostics do not change;
  `asm86` only gains case-insensitive lookup (identical source produces identical output).

## 3. Rejected options and why

| Option | Why rejected |
| --- | --- |
| A Make `masm` an alias of `asm86` | The user explicitly chose a separate extended dialect; an alias cannot carry 32/64-bit or the new constructs, and it would blur the frozen acceptance of `asm86` |
| B Rename and replace `asm86` | Breaks the existing CLI contract, three 5150 BIOS acceptance commands and ADR-0162/0163 |
| C Implement macros, conditional assembly and `.MODEL` in the first batch | That is rebuilding a MASM preprocessor; the scope and risk far exceed a "basic compatibility batch" and belong in a separate ADR/task card |
| D Keep `masm` at 16-bit only | Conflicts with the 16/32/64-bit goal the user chose; a 32-bit MASM source only needs `.386` |
| E Translate MASM macros with `#include`/Tatum macro syntax | It covers a few spellings but cannot take responsibility for `MACRO/ENDM` local labels and expansion semantics |

## 4. Consequences

**Positive**

- `--syntax masm` goes from nonexistent to a usable separate dialect covering the everyday
  16/32/64-bit MASM syntax skeleton; `asm86`'s byte-for-byte acceptance is unaffected.
- Case insensitivity fulfils ADR-0162 D1's promise, removing the spec/implementation drift.
- The new constructs live in `a->masm` branches of `asm86_stmt`, so default/nasm paths do not change.

**Negative / risks**

- `masm` is still not full MASM: macros, conditional assembly, `.MODEL` and the linker model are
  missing and must be labelled "first batch".
- `SEG/TYPE/LENGTH/SIZE` semantics are narrowed by this ADR (`SEG` only for absolute sections),
  differing from full MASM, and must be spelled out in `syntax-v0.1.md`.
- Case insensitivity changes `asm86`'s duplicate-definition decisions; symbols differing only in
  case move from "two symbols" to `SY001`, an intended behaviour fix.
- A new diagnostic code and help text need golden updates and the diagnostic-coverage gate.

## 5. Review triggers

- real source appears that needs `masm` macros, conditional assembly or `.MODEL`;
- `masm` has to emit object files or linker section attributes;
- the three 5150 BIOS acceptances for `asm86` show a byte difference;
- this ADR's `SEG/TYPE/LENGTH/SIZE` semantics conflict with real MASM source.

## 6. Grounds

- The user's 2026-12-10 choice: separate extended dialect, basic compatibility batch, 16/32/64-bit.
- ADR-0162 §D1/D2 (asm86 lexer and whitelist), ADR-0163 (`--compat` orthogonality),
  ADR-0074 (the `--syntax` shape).
- `docs/comparison/masm-matching-model-2026-11.md` (evidence on MASM's size gates and
  operator behaviour).
- AGENTS.md §5 L2 and INV-01/INV-07.
