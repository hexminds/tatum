---
title: `push imm` operand-size expression and disassembly round-trip
adr_id: ADR-0215
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: true
---

# ADR-0215 `push imm` operand-size expression and disassembly round-trip

- **Status**: Accepted (2026-12-10, the user confirmed and started TC-303)
- **Date**: 2026-12-10
- **Impact**: `src/lang_asm_parse.c` (the default dialect admits the `push imm` width
  prefix), `src/lang_asm_internal.h` (a statement-level flag on `Asm`),
  `src/lang_asm_encode.c` (`insn_imm_selectable()` / `emit_gpr_form()`),
  `src/lang_disasm_render.c` (`render_imm()`), `tests/`, `docs/`
- **Related**: ADR-0214 D1/D5 (this ADR closes its D5 blank), ADR-0181 D6
  (registration of the same gap), ADR-0025 D2/D3 (`iz`/`strict` policy),
  ADR-0054 D8 (`imm_short` and `strict` rendering rule), ADR-0074 D3 (NASM's immediate
  width declarations), INV-01/02/03/07

## 1. Background and problem

TC-302 / ADR-0214 closed the **assembly side** of `push imm`: under the NASM dialect
`push word/dword/qword <imm>` encodes by operand size, and `push dword` at `bits 16` or
`push word` at `bits 32/64` emit the right `0x66`. tatum can now produce bytes it could not
produce before, yet disassembly still cannot express them, so the round-trip breaks:

| Bytes | Current disassembly text | Re-assembled | Difference |
| --- | --- | --- | --- |
| `66 6A 01` (bits 64) | `push 0x1` | `6A 01` | loses `66` |
| `66 68 34 12` (bits 64) | `push 0x1234` | `68 34 12 00 00` | loses `66`, field becomes 4 bytes |
| `66 6A 01` (bits 16) | `push 0x1` | `6A 01` | loses `66` |

There are two root causes:

1. **The default dialect has no operand-size spelling**: the width prefix accepts only memory
   operands, so `push word 1` reports `AS055`; `strict word` matches no form on `push`
   (`iz`'s field width is only 2/4 and `6A` is 1), so `66 68 …` cannot be expressed.
2. **Disassembly does not render the size**: `66 6A/68`'s `w = opsz/8` already yields 2 (bits
   32/64) or 4 (bits 16), but `render_imm()` writes `strict <w>` only when the `imm_short`
   range condition holds; there is no "operand size" layer in the output.

ADR-0214 D5 registered the gap as "needs a tatum syntax design first, as a separate ADR/TC";
this ADR is that design.

## 2. Evidence

### 2.1 NASM 3.02 (`-f bin`, 2026-12-10)

| Source | Bytes | Note |
| --- | --- | --- |
| `bits 64` `push word 1` | `66 6A 01` | bare width = operand size, best form takes `6A` |
| `bits 64` `push strict word 1` | `66 68 01 00` | `strict` pins the `iw` field |
| `bits 32` `push strict word 1` | `66 68 01 00` | same |
| `bits 16` `push strict dword 1` | `66 68 01 00 00 00` | `strict` pins the `id` field |
| `bits 64` `push strict dword 1` | `68 01 00 00 00` | 4-byte field, no `66` (NASM does not read it as an operand size) |

### 2.2 tatum status quo (`build/bin/Debug/tatum.exe`, 2026-12-10)

| Source | Result |
| --- | --- |
| `bits 64` `push word 1` | `AS055` (the width prefix accepts only memory) |
| `bits 64` `push word 0x1234` | `AS055` |
| `bits 64` `push strict word 33` | `AS105` (`iz` field width 4, `6A` field width 1) |
| `bits 64` `push strict dword 33` | `68 21 00 00 00` (existing legal behaviour) |
| `bits 64` `push strict qword 33` | `AS105` |

Disassembly: `66 6A 01` → `push 0x1`, `66 68 34 12` → `push 0x1234`
(the same at bits 16/32/64).

## 3. Decision

### D1 The bare width prefix is an **operand size** on `push imm` (both dialects)

The default and NASM dialects agree: the width word in `push word/dword/qword <imm>` is the
stack-slot size, not the immediate field width. Semantics follow ADR-0214 D1's size table; the
implementing flag is still the data row's `STK` (INV-03), never a mnemonic special case in C.

| Declaration | bits 16 | bits 32 | bits 64 |
| --- | --- | --- | --- |
| `byte` | `6A ib` | `6A ib` | `6A ib` |
| `word` | `68 iw` | `66 6A/68 iw` | `66 6A/68 iw` |
| `dword` | `66 6A/68 id` | `68 id` | reports `AS281` |
| `qword` | reports `AS185` | reports `AS185` | `6A/68 id` (no `REX.W`) |

### D2 `strict <w>` stays "immediate field width", opened on the STK `iz` forms

`strict` keeps its existing definition (pin the immediate field width, ADR-0025 D3). On the
`push imm` `iz` form it opens three declarations:

| `strict` declaration | Meaning | Encoding |
| --- | --- | --- |
| `strict byte` | 1-byte field | `6A ib` (existing) |
| `strict word` | `iw` field | `66 68 iw` (no `66` at bits 16) |
| `strict dword` | `id` field | `68 id`; `66` added at bits 16 |
| `strict qword` | operand 8, the field is still `id` | `68 id` (no `REX.W`); reports `AS185` outside 64-bit |

The key point: `strict dword` **stays legal** at `bits 64` (`68 id` is a 4-byte field on a
qword stack operand), so D1's `AS281` is not applied; `AS281` constrains only the **operand-size
declaration** (bare width / NASM's `decl_w`).

`strict word` is the only spelling for `66 68 iw`: when the value fits in `int8`, a bare
`word` takes `6A` and the bytes differ from `68 iw`.

### D3 Disassembly output rules

`render_imm()` for forms with `f->stk`:

1. If `0x66` is present, write the operand size word first (`n == 2` → `word`, `n == 4` →
   `dword`); `0x66` is the only trigger for "not the mode default size", so `bits 64`'s
   `68 id` (operand default 4) and `bits 16`'s `68 iw` (default 2) are never written as
   `dword`/`word`.
2. The existing `imm_short` rule (long immediate whose value fits in `int8`) still emits
   `strict <w>`; when both hold, `strict word/dword` is written once, never stacked as
   `word strict word`.

Examples: `66 6A 01` → `push word 0x1`; `66 68 01 00` →
`push strict word 0x1`; `66 68 34 12` → `push word 0x1234`.

### D4 Parser admission is decided from data

In the default dialect an immediate width prefix is admitted only when **that mnemonic has an
STK form**; other mnemonics (e.g. `add eax, word 1`) still report `AS055`. The test scans the
mnemonic's form table with `insn_db_lookup()` instead of special-casing `push`.
A width prefix on a register operand is still rejected (existing `AS055`/`AS059`).

Implementation-wise, `asm_body()` sets a statement-level flag (an `Asm` field) before
`parse_operands()` and `parse_operand()` reads it; the flag never enters the operand model and
does not change the dialect meaning of `Operand.decl_w`.

### D5 The encoder branches only on `f->stk`

- `insn_imm_selectable()`:
  - `iz` + an operand-size declaration (`decl_w`, or the default dialect's `width`):
    `byte` is blocked, `word` takes field width 2, `dword`/`qword` take 4;
  - `iz` + `strict`: field widths 2/4 admitted; 8 only in 64-bit mode;
  - `ibs` + an operand-size declaration: `imm8_ext_fits()`' target width is
    `1/2/4` (`qword` still 4, since `68`'s field tops out at 32 bits).
- `emit_gpr_form()`: the operand-size declaration decides `width` (`qword` is recorded as 4
  internally, avoiding `REX.W`), non-64-bit `qword` reports `AS185`, 64-bit `dword` reports
  `AS281`; `strict` decides only the field width (2/4/8→4), and `strict qword` outside 64-bit
  reports `AS185`. `0x66` is still emitted by `want_size_prefix()` from the final width.

### D6 No new diagnostics

Reuse `AS055` (the width prefix accepts only memory or immediates), `AS185`, `AS281`,
`AS023` and `AS105`. No new diagnostic code, no copy change.

## 4. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Express the size only with `strict <w>`, and disassemble as `push strict word …` | It muddles `strict`'s field-width meaning: `strict dword` at 64-bit is a 4-byte field, not a 32-bit stack operand; ADR-0214 D5 already recorded that `strict` does not produce `0x66`, so the same word would change meaning on `push`. |
| Emit NASM-only text from disassembly and rely on `--syntax nasm` to re-assemble | The default dialect's round-trip contract is "tatum source re-assembles to the same bytes"; making output depend on a dialect option breaks it and leaves `tatum-dbg`'s `U` text unusable. |
| Admit immediate width prefixes everywhere in the default dialect (NASM style) | It would turn `add eax, word 1` from `AS055` into silent acceptance, changing language behaviour unrelated to `push`; this batch needs only the STK forms. |
| Restore the `B16`/`B32`/`B64` `iw`/`id`/`is` rows | ADR-0025 D3 rejected it: rows sharing a signature and operand are ambiguous, and `is` also goes wrong for `0x80000000`. |
| Always print `strict word` for `66 68` regardless of value range | Workable but duplicates the existing `imm_short` rule and adds noise to long immediates that need no `strict`; keep "the range decides whether `strict` is required". |

## 5. Consequences

**Positive**

- `66 6A/68` can be expressed in tatum's default dialect, and the disassembly text re-assembles
  byte for byte; the ADR-0214 D5 / ADR-0181 D6 gap closes and the "4 rip-rel" boundary in
  §8.1 no longer widens.
- The default and NASM dialects agree on `push imm` size semantics, so the docs need one
  size table only.
- Parser admission comes from the data table, so new forms of the same kind need no C change.

**Negative**

- `Asm` gains a statement-level flag; `insn_imm_selectable()` and `emit_gpr_form()` each add
  one more width-source test in the STK branch.
- `push strict word` moves from `AS105` to legal (new capability, not a regression).
- Disassembly now adds a size word when `0x66` is present, so `--disasm` text goldens and
  `tatum-dbg`'s `U` output have to follow.

## 6. Review triggers

- A later SDM / NASM revision changes `push imm` size semantics or the `0x66` behaviour.
- `STK` gets reused by a mnemonic other than `push` (then revisit D4's admission scope and
  D2's `strict` mapping).
- The default dialect admits immediate width prefixes everywhere (then D4's local admission is superseded).

## 7. Grounds

- Gap registration: ADR-0214 D5, ADR-0181 D6, the NASM dialect row in
  `docs/development-status.md`'s "open items".
- Existing machinery: `STK` in `tools/insns.dat`, `insn_imm_selectable()` /
  `emit_gpr_form()` in `src/lang_asm_encode.c`, `render_imm()` in
  `src/lang_disasm_render.c`, width-prefix parsing in `src/lang_asm_parse.c`.
- Evidence: NASM 3.02 `-f bin` and `tatum --disasm` measurements (2026-12-10,
  throwaway probes not committed).
