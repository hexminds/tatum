---
title: The double-immediate form of `enter` (`imm16` + `imm8`)
adr_id: ADR-0019
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0019 The double-immediate form of `enter` (`imm16` + `imm8`)

- **Status**: Accepted (approved by the user 2026-11-18, with D1–D6 all implemented the same day under card TC-019)
- **Date**: 2026-11-18
- **Scope**: `tools/insns.dat` (1 new row), `tools/gen_insn_tables.py` (new `ENTER.` encoding regex and `kind=9`), `src/lang_insn_tables.h` (generated: forms 2213 → 2214, mnemonics 1042 → 1043), `src/lang_asm.c` (`emit_enter_form` and the `emit_insn_form` dispatch), `tests/unit/test_lang_asm.c`, `tests/compare_nasm/nasm_diff.py`, `docs/syntax-v0.1.md` §9.6/§9.7, `docs/design-insn-tables.md` §5
- **Related**: ADR-0012 (8086 completeness, whose §4 lists `enter` as uncovered), ADR-0010 (`FIXED` and `o16`/`o32`), ADR-0016 (fixed-length across both passes for `moffs`, the same policy reused here)

## 1. Context and problem

At the close of this round, ADR-0012 §4's "known gaps" was down to two items: `bits 32` (large, scheduled separately) and `enter`. `esc` (the 8087 escape) is also missing, but NASM does not accept a bare `esc` spelling either, so its value is lowest and it is out of scope here.

Current behaviour (measured in `temp/build-v2`, 2026-11-18):

```
$ tatum --no-config --frontend lang -f bin -o t.bin t.asm
t.asm:2:1: error: unsupported instruction 'enter'
```

`enter` is the procedure-frame setup instruction introduced by the 80186, encoded `C8 iw ib` — **a 16-bit immediate (frame size) plus an 8-bit immediate (nesting level)**. That differs from every immediate form the project already has:

| Existing form | Immediate shape |
| --- | --- |
| `GPR...:+ib` | one trailing imm8 (`ib2` is two imm8s, SSE4a's EXTRQ/INSERTQ) |
| `FIXED.C9` (`leave`) | no operands, pure fixed bytes |
| `FAR.<opc>` | the two-part split of one `ptr1616` operand |
| `MOFFS.<opc>` | the 16-bit offset of one `moffs` operand |

### 1.1 Measured with NASM 3.02 (separate directory per case)

| Source | `bits 16` | `bits 64` |
| --- | --- | --- |
| `enter 16, 0` | `C8 10 00 00` | `C8 10 00 00` |
| `enter 0, 0` | `C8 00 00 00` | same |
| `enter 16, 4` | `C8 10 00 04` | same |
| `enter 0x1000, 1` | `C8 00 10 01` | same |
| `enter -16, 0` | `C8 F0 FF 00` | — |
| `enter 16` (one operand) | `C8 10 00 00` (second operand defaults to 0) | same |
| `enter 16, 256` | `C8 10 00 00` + `warning: unsigned byte exceeds bounds` | — |
| `enter ax, 0` | error | — |

Two facts determine this ADR's shape:

1. **The encoding is mode-independent**: `bits 16` and `bits 64` produce identical bytes, `C8` is always followed by 2 + 1 bytes, and `0x66` has no effect. So no mode qualifier such as `B16`/`B64` is needed, and neither is `o16`/`o32`.
2. **Out of range, NASM only warns and truncates**. This project's existing policy is to **error** (`moffs`' disp16 and `FAR.`'s off16/seg16 all error), and this ADR follows the error.

### 1.2 The existing treatment of `leave` is the reference

```text
leave       void              FIXED.C9                 i80186
```

- `FIXED` is pure fixed bytes with a `void` operand — **it cannot express `enter`'s two immediates**: the generator explicitly validates that a `FIXED` row has "at most one operand, and it must be `ax`/`es`/`cs`/`ss`/`ds`/`fs`/`gs`" (`fail(lineno, "FIXED forms accept only ...")` in `gen_insn_tables.py`).
- The `i80186` CPU gating is proven to work: under `cpu 8086`, `leave` reports `instruction 'leave' requires 80186, which is not enabled`. `enter` is likewise an 80186 introduction and must follow the same policy.

## 2. Decision

### D1 Add encoding kind=9: `ENTER.<opc>`

The data row:

```text
enter       imm,imm8          ENTER.C8                 i80186
```

- `ENTER.<opc>` means: emit `<opc>` + the first operand (16-bit little-endian) + the second operand (8 bits), 3 bytes in total.
- Why a new kind rather than reuse:
  - **Not through `FIXED`**: by definition `FIXED` accepts no immediate operand (see §1.2).
  - **Not through the GPR immediate path**: a GPR form's immediate is "**one at the end**", described by a single `InsnForm.imm` code, and `insn_imm_selectable()` only checks `ol->ops[f->nops - 1]`; `enter` has two immediates, the first 16 bits wide, which a single code cannot express. Reusing it would mean rewriting both immediate selection and same-signature ordering, costing more than adding a kind.
  - The dispatch point for `kind` is `emit_insn_form()`, and a new branch sits alongside `FAR.` (kind=7) / `MOFFS.` (kind=8), so the change stays local.
- **Relationship to INV-03**: INV-03 requires "instruction behaviour is driven by the data tables, not hard-coded in C". `kind` is a **class of encoding shape** ("opcode + two immediates"), not per-instruction hard-coding — which shape to use is still decided by the row's encoding field, and C implements only the shape itself. `FAR.`/`MOFFS.` are already treated this way and accepted (ADR-0012/ADR-0016).

### D2 Operand order and widths are fixed

- First operand: frame size, 16 bits (the `imm` type word; the width is decided by the kind).
- Second operand: nesting level, 8 bits (the `imm8` type word).
- Emission order: `opc` → `le16(v1)` → `u8(v2)`. This matches the source order, unlike `FAR.`, which needs the inversion "source `seg:off`, encoding `off` first".

### D3 Value ranges: out of range errors, no silent truncation

| Operand | Range | Basis |
| --- | --- | --- |
| Frame size (imm16) | `-0x8000 .. 0xFFFF` | The same policy as disp16 in `emit_moffs_form` |
| Level (imm8) | `-0x80 .. 0xFF` | Reusing `sse_imm8_operand` → `value_fits(v, 8, false)`, that is `-128..255` |

Reason: the imm16 after `C8` is a 16-bit bit pattern, and the negative spelling (`enter -16, 0`) produces `F0 FF` in NASM, semantically equivalent to `0xFFF0`; allowing `-0x8000..0xFFFF` covers both spellings without letting genuinely out-of-range values through. Out of range **errors** rather than warning and truncating as NASM does — the policy for every displacement and immediate field in this project.

### D4 Symbol references: imm16 allows them, imm8 keeps the existing imm8 criterion

- **imm16 allows symbols**: the length is always 3 bytes across both passes (`eval_maybe_symbol` takes 0 on the first pass to fix the length, and the second pass takes the true value and checks the range), exactly isomorphic to `moffs` in ADR-0016.
- **imm8 keeps `sse_imm8_operand()`'s existing criterion**: that function rejects symbol references under ELF64 (`symbol reference is not allowed in an 8-bit immediate`), and under `-f bin` evaluates on the second pass and applies the 8-bit range check. This ADR **adds no new policy**, matching every existing imm8 form. Measured (during implementation): `bits 16` + `enter 16, lbl` (with `lbl` a label at offset 4) = `C8 10 00 04`; the same source under `-f elf64` reports the symbol error above.

### D5 CPU gating `i80186`

The fourth column of the data row is `i80186`, matching `leave`. Under `cpu 8086` it reports `instruction 'enter' requires 80186, which is not enabled`, produced by the existing `d->feat` mechanism with no new code.

### D6 Both operands must be written

NASM's single-operand shorthand (`enter 16` equivalent to `enter 16, 0`) is not supported. The lang front end is our own language and prefers explicitness, and the SDM defines two operands; when matching fails the existing operand-count diagnostic tells the user immediately that two are expected.

## 3. What is not done

- **No single-operand shorthand**: see D6.
- **No `esc`**: NASM does not accept a bare `esc` either (`esc` is the 8087 escape prefix, with no natural spelling in the lang front end), left for a future unified evaluation if the full 8087 instruction set is ever supported.
- **`leave` is untouched**: it is already correct (`C9` + `i80186`).
- **No `bits 32`**: a separate subject, the same size as G1, scheduled separately.
- **`FIXED` gains no immediate capability**: `FIXED`'s value is precisely "minimal, pure bytes", and adding immediates would turn it into a second GPR path.

## 4. Consequences

**Positive**

- ADR-0012 §4's "known gaps" narrows from two items to one (only `bits 32` remains), and the 8086/80186 instruction set is essentially complete.
- `enter`/`leave`, the pair of procedure-frame instructions, now come as a set under one CPU gate (`i80186`).

**Costs**

- One more kind branch and one more encoding regex; one more item in `InsnForm.kind`'s semantic comment.
- Forms 2213 → 2214, mnemonics 1042 → 1043 (the key numbers in `check_insn_tables.py` and `docs/development-status.md` must be synced).

**Risks**

- **Low mis-match risk**: `enter` is the only mnemonic of its shape, with no competing same-signature form, so there is no path that "falls through to another row" (that was BUG-019's cause, and it does not apply here).
- **Readability of the `imm, imm8` signature**: both are immediates, and the signature carries no width information — the width is implied by the kind. This is stated in the data-row comment and the syntax document so later readers do not misjudge the width from the signature.

## 5. Verification criteria

| Surface | Criterion |
| --- | --- |
| Unit tests | `enter 16, 0` = `C8 10 00 00`, `enter 0, 0` = `C8 00 00 00`, `enter 16, 4` = `C8 10 00 04`, `enter 0x1000, 1` = `C8 00 10 01`, `enter -16, 0` = `C8 F0 FF 00`; the same four bytes hold under `bits 64` |
| Negative cases | `enter 16` reports an operand-count error; `enter ax, 0` reports a type error; `enter 0x10000, 0` (frame size out of range), `enter 16, 256` and `enter 16, -129` (level out of range) report range errors; `enter frame, 4` (with `frame` a defined label) assembles and agrees across both passes; `cpu 8086` + `enter 16, 0` reports 80186 gating |
| `nasm_diff_8086` | **no new positive cases**: the matrix's HEADER fixes `bits 16` + `cpu 8086`, and NASM's CPU name is `186` (it does not recognise `80186`), so one source cannot put both sides into 80186 mode. The existing `enter 4, 0` stays `both_err`, verifying that the 8086 gating agrees on both sides (the same treatment as `leave`) |
| `iced_check_8086` | **no new cases** (it reuses `nasm_diff.CASES`, so there is no output to decode). One-off check (during implementation): `C8 10 00 00` → `enter 10h,0` (`Code` 408/410), `C8 00 10 01` → `enter 1000h,1`, `C8 F0 FF 00` → `enter 0FFF0h,0` |
| `check_insn_tables.py` | passes; 2214 forms, 1043 mnemonics |
| ctest | fully passing in Debug and Release |
| Documents | `syntax-v0.1.md` §9.6 gains the `enter` entry and §9.7 drops `enter` from the gap table; one implementation record in `design-insn-tables.md` §5; ADR-0012 §4 narrows; the key numbers and the unfinished table in `development-status.md` |

## 6. Landing order

1. `tools/insns.dat`: add `enter imm,imm8 ENTER.C8 i80186` with a comment;
2. `tools/gen_insn_tables.py`: `ENC_ENTER_RE` + `kind=9` + operand validation (`ops == ["imm", "imm8"]`) + the `InsnForm.kind` comment;
3. regenerate `src/lang_insn_tables.h`;
4. `src/lang_asm.c`: `emit_enter_form()` + the `emit_insn_form()` dispatch;
5. unit tests (10 positive + 6 negative);
6. document sync and four-surface verification, then commit.

## Rejected alternatives

| Alternative | Reason for rejection |
| --- | --- |
| Extend `FIXED` to support immediates | `FIXED` means "emit a fixed byte sequence in order", and adding immediates would grow a second operand semantic on it; `FIXED` also has many rows (`pushf`/`cbw`/`pause` and others), so the change surface would be unnecessarily enlarged |
| Add two type words `imm16`/`imm8` and reuse the GPR path | A GPR immediate is a single trailing one described by one `InsnForm.imm` code; two immediates would require rewriting `insn_imm_selectable` and same-signature ordering, costing more than a new kind, and would saddle every GPR form with a "maybe two immediates" branch |
| Cover the common constants with two `FIXED` rows | `enter`'s two operands are supplied by the user; enumerating constants cannot cover them |
| Support the single-operand shorthand | Inconsistent with the SDM and introduces an implicit default value; the lang front end prefers explicitness |
| Warn and truncate out of range, as NASM does | Conflicts with the existing policy for every field in the repository (`moffs`/`FAR.` both error), and truncation is a silent miscompilation |
