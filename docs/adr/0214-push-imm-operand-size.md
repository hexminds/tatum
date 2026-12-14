---
title: `push imm` explicit operand size (word/dword/qword)
adr_id: ADR-0214
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: true
---

# ADR-0214 `push imm` explicit operand size (word/dword/qword)

- **Status**: Accepted (2026-12-10, the user confirmed and started TC-302)
- **Date**: 2026-12-10
- **Impact**: `tools/insns.dat` (the two `push imm` rows gain `STK`),
  `tools/gen_insn_tables.py` (the `STK` flag), `src/lang_insn_tables.h`
  (regenerated), `src/lang_asm_encode.c` (`insn_imm_selectable()` and
  `emit_gpr_form()`), `src/diag_codes.def` (new `AS281`) and the generated
  `src/diag_codes_table.h` / `docs/diagnostics.md`, `tests/`, `docs/`
- **Related**: ADR-0025 D2/D3 (`iz` and `ibs` policy), ADR-0074 D3
  (the meaning of `decl_w`), ADR-0181 D6 (where this gap was registered), ADR-0213 §6
  (add `bits 16` `push dword` to the matrix once the `0x66` gap is fixed),
  INV-01/02/03/07

## 1. Background and problem

`push imm` has only two immediate forms today:

```
push imm  GPR.R2OK.NONE:6A/n+ibs  i80186
push imm  GPR.R2OK.NONE:68/n+iz   i80186
```

`iz`'s width is decided by the **mode default** (bits 16 → 2 bytes, bits 32/64 → 4 bytes), while
NASM's width declaration (`push word/dword/qword <imm>`, parsed as `decl_w`) only joins form
filtering as "immediate field width". That leaves three kinds of deviation:

1. **Missing `0x66`**: `push dword 1` at `bits 16` should be `66 6A 01` and is `6A 01`;
   `push word 1` at `bits 32`/`bits 64` should be `66 6A 01`, and here too
   the current output is `6A 01`.
2. **Should be accepted but is rejected**: `push word 0x1234` at `bits 16` (an `iz` field of 2 =
   the declared width 2, so it should match) and `push word 0x1234` at `bits 32`/`bits 64`
   (should be `66 68 34 12`) both land on `AS105`/`AS023`.
3. **Should be rejected but is accepted**: `push qword 1` at `bits 16`/`bits 32` silently encodes
   as `6A 01` (no 64-bit stack operand outside long mode); `push dword 5` at `bits 64` silently
   encodes as `6A 05` (long mode has no 32-bit stack operand, so it was reasoned out as qword).

The root cause is one thing: **for `push imm` the width declaration means the operand
size (stack-slot size), not the immediate field width**. A `word` operand is 2 bytes with
an `iw` field; a `dword` operand is 4 bytes with an `id` field; a `qword` operand is 8 bytes,
but `68` only has an imm32 field (written sign-extended from 32 bits).

## 2. Evidence (NASM 3.02, `-f bin`, 2026-12-10)

Probe `temp/pushprobe/probe*.py` (stdlib; compares `nasm` against
`build/bin/Debug/tatum.exe --syntax nasm` hex directly). The left column below is NASM, the
right column is tatum's behaviour before this ADR.

### 2.1 `bits 16`

| Source | NASM | tatum (status quo) |
| --- | --- | --- |
| `push word 0x1234` | `68 34 12` | `AS105` |
| `push word 0x8000` | `68 00 80` | `AS105` |
| `push dword 1` | `66 6A 01` | `6A 01` (missing `66`) |
| `push dword -1` | `66 6A FF` | `6A FF` (missing `66`) |
| `push dword 0xFFFFFFFF` | `66 6A FF` | `AS023` |
| `push dword 0x12345678` | `66 68 78 56 34 12` | `AS023` |
| `push dword 0x80000000` | `66 68 00 00 00 80` | `AS023` |
| `push qword 1` | error (not supported in 16-bit mode) | `6A 01` (silently accepted) |

### 2.2 `bits 32`

| Source | NASM | tatum (status quo) |
| --- | --- | --- |
| `push word 1` / `push word -1` | `66 6A 01` / `66 6A FF` | `6A 01` / `6A FF` (missing `66`) |
| `push word 0x1234` | `66 68 34 12` | `AS105` |
| `push word 0xFFFF` | `66 6A FF` | `AS105` |
| `push word 0x8000` | `66 68 00 80` | `AS105` |
| `push word 0x12345678` | `66 68 78 56` (truncated) | `AS105` |
| `push qword 1` | error (not supported in 32-bit mode) | `6A 01` (silently accepted) |

### 2.3 `bits 64`

| Source | NASM | tatum (status quo) |
| --- | --- | --- |
| `push word 1` | `66 6A 01` | `6A 01` (missing `66`) |
| `push word 0x1234` | `66 68 34 12` | `AS105` |
| `push word 0x12345678` | `66 68 78 56` (truncated) | `AS105` |
| `push dword 5` | error (illegal 32-bit operand size) | `6A 05` (silently accepted) |
| `push dword 0x7fffffff` | `68 FF FF FF 7F` | same |
| `push dword 0x80000000` | `68 00 00 00 80` (with out-of-range warning) | same |
| `push qword 1` | `6A 01` | same |
| `push qword 0x1234` | `68 34 12 00 00` | `AS105` |
| `push qword 0xFFFF` | `68 FF FF 00 00` | `AS105` |
| `push qword 0xFFFFFFFF` | `6A FF` | same |
| `push qword 0xFFFFFF80` | `6A 80` | same |
| `push qword 0x100000000` | `6A 00` (truncated) | `AS023` (existing strict policy) |

**NASM's own contradiction**: at `bits 64`, `push dword 5` reports "instruction not valid
with 32-bit operand size", yet `push dword 0x7fffffff` / `push dword sym` are accepted and
encoded as `68 id` (the latter even warns `signed dword exceeds bounds`). The same
declaration errors only when "the value fits in imm8", so it hangs the operand-size check
after short-form selection. That is a NASM defect, not copied here (logged as BUG-055).

## 3. Decision

### D1 The width declaration is an **operand size** for `push imm`

| Declaration | Operand size | Immediate field | bits 16 | bits 32 | bits 64 |
| --- | --- | --- | --- | --- | --- |
| `byte` | only an imm8 field | `ibs` (1 byte) | `6A ib` | `6A ib` | `6A ib` |
| `word` | 2 | `iw` (2 bytes) | `68 iw` (no prefix) | `66 68 iw` | `66 68 iw` |
| `dword` | 4 | `id` (4 bytes) | `66 68 id` | `68 id` | reports `AS281` |
| `qword` | 8 | `id` (4 bytes, sign-extended) | reports `AS185` | reports `AS185` | `68 id` (no prefix) |

`6A` short form wins under every declaration (when the value sign-extends from imm8 to the
operand size), and `0x66` is still emitted by the existing `want_size_prefix()` from the final
operand width. `byte` looks only at `6A`, because `68` has no 1-byte field.

### D2 New GPR data flag `STK`

The two `push imm` rows become:

```
push imm  GPR.R2OK.STK.NONE:6A/n+ibs  i80186
push imm  GPR.R2OK.STK.NONE:68/n+iz   i80186
```

`STK`'s meaning is declared by the data row: **that form's immediate width declaration is
the operand size (stack slot), parsed by D1**. The encoder branches only on `f->stk`, never on
mnemonic or opcode in C (INV-03). Form, mnemonic and capability-key counts are unchanged.

### D3 Encoder changes

- `insn_imm_selectable()`: with `f->stk` and `imm == iz`, `decl_w == 1` is blocked outright
  (no 1-byte `68`); a `decl_w == 2` candidate gets field width 2 and `decl_w == 4/8` get 4.
  With `f->stk` and `imm == ibs`, the range target width is
  `decl_w == 1 ? 1 : (decl_w == 2 ? 2 : 4)` (`qword` still judged on imm32, matching
  NASM's `push qword 0xFFFFFFFF` = `6A FF`).
- `emit_gpr_form()`: with `f->stk` and a `decl_w`, set `width` to the declared value
  (`decl_w == 8` becomes 4, avoiding `REX.W`; `68`'s field tops out at 32 bits).
  `decl_w == 8` reports `AS185` outside 64-bit mode; `bits 64` with `decl_w == 4`
  reports the new `AS281`. Without a declaration the status quo holds (`iz` takes the mode
  default, `ibs`' target width takes the mode default).
- Range checks still go through the existing `check_value`: `iz`'s `bits` come from the final
  `width` (2 → 16, 4/8 → 32), and an over-wide constant reports `AS023` — no silent NASM truncation.

### D4 `push dword` at `bits 64` is always rejected

NASM's "error on short values, accept long ones" inconsistency is not copied: long mode has
no 32-bit stack operand, so a `dword` declaration reports `AS281`, matching the SDM. Spellings
like `push dword 0x7fffffff` pass on NASM, but here they must be written `push 0x7fffffff` or
`push qword 0x7fffffff`; the matrix registers them with `gap:`.

### D5 Disassembly and round-trip are out of scope for this batch

Disassembly of `66 6A 01` / `66 68 id` still prints `push 0x1` (`66` is resolved into an
operand size by the `width_free` path, but tatum's syntax has no way to express a `push imm`
operand size: `strict word` only constrains the field width, and `iz` is always 4 bytes in
long-mode fields). That round-trip gap is registered by ADR-0181 D6; fixing it needs a syntax
design first, as a separate ADR/TC. This batch aligns only the **assembled bytes** with NASM.

**Added 2026-12-10**: the round-trip gap is closed by ADR-0215 / TC-303 — the default
dialect's bare width prefix is an operand size for `push imm` too, and `strict word/qword` are
opened on `iz`; disassembly prints a size word for `6A/68` carrying `0x66` (with `strict` when
needed), so `66 6A/68` re-assembles byte for byte. D5's "out of scope" holds for TC-302 only.

### D6 Only `AS281` is added

`AS281`: "this instruction does not support a 32-bit operand size in 64-bit mode". The rest
reuse `AS185` (64-bit operand unusable in this mode), `AS023` (range) and `AS232` (no immediate
form matches the width, e.g. `push byte 0x1234`).

## 4. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Special-case in C on `strcasecmp(d->mn, "push")` | Violates INV-03; it hard-codes instruction semantics in the encoder, so later forms cannot reuse it. |
| Restore the `B16`/`B32`/`B64` `iw`/`id`/`is` rows | ADR-0025 D3 already rejected it: rows sharing a signature and operand are ambiguous; and `is` is signed 32-bit, so `push 0x80000000` would go wrong. |
| Set `width` to 8 directly for `qword` | `build_rex()` emits `REX.W` for `width == 8 && !d64`, turning `push qword 1` into `48 6A 01`, which matches neither NASM nor the hardware. |
| Copy NASM's `dword`-in-64 behaviour | NASM itself vacillates between error and acceptance by value range (BUG-055), which is not a defensible semantics. |
| Do disassembly rendering in this batch too | tatum's syntax has no `push imm` operand-size spelling yet, which needs a new syntax decision; mixing it in would leave the assembly-byte failures untraceable. |
| Use `strict word` to express `0x66` | By contract `strict` only constrains the immediate field width; `iz` is always 4 bytes in 64-bit fields, so `strict word` still misses. |

## 5. Consequences

**Positive**

- `push dword <imm>` at `bits 16` and `push word <imm>` at `bits 32`/`bits 64` now match NASM
  byte for byte, closing the `0x66` gap.
- `push word 0x1234` no longer misreports `AS105`; `push qword` in 16/32-bit mode and
  `push dword` in 64-bit mode no longer silently encode as another size.
- `STK` is a data flag, so two data rows express four declarations; the generated table grows by one field.

**Negative**

- `push dword` at `bits 64` moves from "silently accepted" to `AS281`; sources relying on the
  old behaviour start erroring (this is a fix, not a compatibility promise).
- New matrix entries such as `push dword 0x7fffffff` (bits 64) are registered with `gap:`,
  keeping the difference from NASM's defect visible.
- `InsnForm` gains a `stk` field, widening the generated-table diff; disassembly does not consume it.

## 6. Review triggers

- A later SDM revision changes long-mode `PUSH imm` operand-size rules (then D1/D4 and `AS281`
  change together).
- After NASM fixes BUG-055, rerun `temp/pushprobe/probe*.py` and re-judge every `gap:` label
  in the matrix.
- tatum's syntax gains a `push imm` operand-size spelling (then add disassembly and round-trip per D5).
- `STK` gets reused by a second instruction: revisit whether "width declaration = operand size" holds.

## 7. Grounds

- Status quo and data rows: `tools/insns.dat` lines 2510–2544, ADR-0025 D3,
  ADR-0184 D4 (how `R2OK` is attached).
- `decl_w` semantics: `src/lang_asm_parse.c` (NASM dialect width declarations),
  ADR-0074 D3.
- Evidence: NASM 3.02 `-f bin` measurement, probe `temp/pushprobe/probe*.py`;
  NASM's own contradiction is logged as BUG-055.
- Existing registrations: ADR-0181 D6, ADR-0213 §5/§6, ADR-0074 §4.2.
