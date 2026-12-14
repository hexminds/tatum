---
title: NASM `[absolute]` space supported under --syntax=nasm (constant-based implementation)
adr_id: ADR-0209
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: false
---

# ADR-0209 NASM `[absolute]` space under `--syntax=nasm` (constant-based implementation)

- **Status**: Accepted (2026-12-10, in "continue clearing the NASM dialect gaps" the user picked
  `[absolute]` as the next item)
- **Date**: 2026-12-10
- **Impact**: `src/lang_asm.c` (statement dispatch and emission interception),
  `src/lang_asm_directive.c` (new `asm_absolute`, `asm_section` leaving the absolute
  space, `asm_org` ignored inside it), `src/lang_asm_symbol.c`
  (`define_label`/`asm_labels`), `src/lang_asm_data.c`
  (`asm_res`/`asm_align_ex`), `src/lang_asm_eval.c` (`$`/`$$`),
  `src/lang_asm_output.c` (initialisation and per-pass reset), `src/diag_codes.def`
  (new `AS278`/`AS279`), the generated `docs/diagnostics.md`,
  `tests/unit/test_lang_asm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`,
  `docs/adr/0074-nasm-syntax-mode.md` §4.2
- **Related**: ADR-0074 (NASM dialect), ADR-0208 (first 7 bracket directives),
  ADR-0085 D3 (`equ` constants), TC-294 (gap registration), TC-297 (this card)

## 1. Background and problem

After TC-294 promoted the seven mapping bracket directives `[bits]`/`[org]`/`[section]`/`[global]`/`[extern]`/`[cpu]`/
`[default]`, `[absolute]` was still rejected as `AS277`, pinned by the
`bracket-gap-absolute` matrix row with `gap:AS277`. `[absolute]` is
NASM's absolute space: names defined inside it are **absolute constants**, `res*` only advances the offset and
emits no bytes, and data and instructions cannot live in the absolute space. It is also the
foundation of NASM's standard `struc` macro (`struc NAME` expands to `[absolute 0]`).

NASM 3.02 measurement (2026-12-10, `nasm -f bin`):

| Spelling | NASM behaviour |
| --- | --- |
| `[absolute 0x100]` + `foo: resb 4` + `bar: resw 2` + `[section .text]` + `dd foo, bar` | `foo=0x100`, `bar=0x104`, bytes `00 01 00 00 04 01 00 00` |
| `[absolute 0]` + `resb 1` | accepted, 0 bytes |
| `[absolute 0]` + `dd 1` / `nop` | `attempt to assemble code in [ABSOLUTE] space` |
| `[absolute]` (no base) | `expression syntax error` |
| `[absolute NOPE]` (undefined name) | `symbol 'NOPE' not defined before use` |
| `[absolute 0]` + `[absolute 4]` + `x: resb 1` | base reset: `x=4` (not accumulated) |
| `org 0x100` + `[absolute 0]` + `x: resb 1` | `x=0`: the absolute base is unaffected by `org` |
| `[absolute 0]` + `org 0x300` + `x: resb 1` | accepted; `x=0`, `org` has no effect inside the absolute space |
| `[absolute 0]` + `x: resb 1` + `align 8` | reports `attempt to assemble code ...` when padding is needed |
| `[absolute 0]` + `x: resb 1` + `alignb 8` + `y: resb 1` | accepted; `y=8` (`alignb` advances the offset like `resb`) |
| `[absolute 0x100]` + `x: resb 4` + `y equ $` | `y=0x104` (`$` is the absolute position) |
| `absolute 0` (unbracketed) | equivalent to `[absolute 0]` |
| `x resb 4` (colon-less label inside the absolute space) | accepted |

## 2. Decision

### D1 Recognised only under `--syntax=nasm`, bracket and bare spellings

`[absolute expr]` joins ADR-0208's bracket whitelist and recurses into the new handler
`asm_absolute()`; at the same time `asm_body` dispatches a bare
`absolute expr` to the same handler under the nasm dialect (the two NASM spellings are equivalent). The default `tatum`
dialect is entirely unchanged.

### D2 A constant-based absolute space

`Asm` gains three fields: `abs_depth`, `abs_base`, `abs_off`. On entry the base is
evaluated (it must be a layout-time constant, so defined `equ` constants and absolute
labels are allowed), then `abs_base = value`, `abs_off = 0`, `abs_depth = 1`; entering again
resets the whole state rather than nesting and accumulating.

Inside the absolute space:

- Labels (including colon-less labels and `.local`) are defined as **`equ` constants** with the value
  `abs_base + abs_off`; they enter no symbol table and produce no relocation. This reuses the `struc`-member
  approach of ADR-0074 D8: an absolute offset only ever takes part in expressions as a plain number.
- `res*` only advances `abs_off` by `count * width`; it does not touch the current section and writes no padding bytes.
- `alignb` advances `abs_off` the way `resb` does; `align` reports
  `AS279` when padding is needed (matching NASM) and does nothing when it is not.
- `$` evaluates to `abs_base + abs_off` and `$$` to `abs_base`.

### D3 No bytes may be emitted inside the absolute space

The data directives (`db`/`dw`/`dd`/`dq`/`dt`/`ddq`/`do`/`dy`/`dz` and so on, including wide-data spellings
with operands), `float`/`double`, `incbin`, instructions, and standalone `o16`/`o32` lines
(only when they actually emit `0x66`) all report `AS279`. Empty data declarations (`db` with no
operands) and `res*` are unaffected — they produce no bytes. `times` inherits the same rule naturally
through recursive dispatch.

### D4 Leaving and boundaries

- A successful `section` or `[section]` switch clears the absolute-space state (NASM semantics:
  entering a named section leaves the absolute space).
- `org` is accepted inside the absolute space but has no effect (measured against NASM) and does not trigger `AS142`.
- `[absolute]` nested inside a `struc` definition reports `AS278`: tatum's `struc` is a separate
  absolute-offset context, and another layer on top would confuse label ownership and `endstruc`'s restore semantics.
- Non-nasm dialects do not recognise it and still report `AS165`/`AS121` along the original path.

### D5 Diagnostics

Two new diagnostic codes:

- `AS278`: `illegal absolute-space declaration (missing or non-constant base, or nested inside struc)`.
  A missing base, a base naming an undefined/forward symbol, and entry inside `struc` all use this code, naming the
  symbol that could not be evaluated.
- `AS279`: `cannot emit data or instructions inside the absolute space`. Data/instructions/`incbin`/
  an `align` that needs padding/a standalone `o16`/`o32` that would emit a prefix all use this code.

Neither reuses `AS277`: `AS277` says the bracket spelling itself is illegal, a different fix
from "illegal use of the absolute space" (ADR-0056 D8).

### D6 Known deviation: no symbol-table entry

Absolute labels are treated as `equ` constants and do not appear in the `-l` symbol area, the ELF/COFF/Mach-O
symbol tables or the relocation tables. `global`/`type` pointing at an absolute label reports the existing
`AS162`/`AS164`. Numeric use (expressions, data initialisers, immediates) is byte-identical
to the bin output; SHN_ABS symbols and relocations in object formats are not promised. This follows the same
line as the existing `struc`-member deviation and is registered in ADR-0074 §4.2.

### D7 Two-pass consistency

The absolute-space state is initialised in `asm_init` and reset together with the other location-class state
before the second pass. Labels inside the absolute space are redefined in both passes (`asm_labels` gains
`abs_depth > 0` as a definition condition), and `res*`/`alignb` advance the same offset in both passes, so `$` and
label values do not drift between passes.

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Build a real absolute segment (pseudo-section + object symbol) | Requires changing the section model, the symbol table and three object writers (SHN_ABS / IMAGE_SYM_ABSOLUTE / N_ABS); the change and verification surface far exceeds this goal, and numeric use needs no symbol |
| Implement only `res*` and skip the rest (labels/`$`/`equ`) | The main use of the absolute space is defining offset constants; without labels nothing is implemented, and `struc`'s actual expansion would not work either |
| Silently drop data/instructions inside the absolute space | More dangerous than rejecting: the user thinks bytes were written but the output lacks them (the `diff:` lesson in ADR-0074 §5) |
| Support the bin format only | NASM accepts `[absolute]` in object formats too, and the numeric semantics do not depend on format; rejecting per format would invent a gap |
| Reuse `AS277` for every error | "Illegal spelling" and "illegal use of the space" need different fixes; one code weakens diagnostic resolution (ADR-0056 D8) |

## 4. Consequences

**Positive**

- `[absolute]` sections in NASM source assemble directly, and the offset constants are byte-identical
  to the bin output; the standard `struc` macro's expansion also gets a language-level home.
- The bracket gap narrows from 4 items to 3 (`[map]`/`[list]`/`[warning]`).

**Negative**

- Absolute labels are not object symbols; `global`/`type` pointing at them still fails (D6).
- Two new diagnostic codes, so `docs/diagnostics.md`, the coverage gate and the matrix counts need syncing.
- `[absolute]` and `struc` cannot nest, which is narrower than NASM (D4).

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- A real need appears for absolute symbols in an object format (`global` on an
  `[absolute]` label);
- `[absolute]` must be allowed to nest with tatum's `struc`;
- a later NASM version changes the absolute space's base/`align`/`org` semantics.

## 6. Grounds

- NASM 3.02 measurement (2026-12-10): the table in §1 and `nasm -f bin` return codes;
  under ELF64 an absolute label is a `*ABS*` symbol, and this repo deviates as D6 says.
- ADR-0208 (bracket-directive recognition and diagnostic boundaries).
- ADR-0074 D8 (the existing practice of modelling absolute offsets with `equ` constants for `struc`).
- ADR-0056 D8 (diagnostic resolution).
