---
title: 16-bit operands of descriptor-table instructions must emit 0x66
adr_id: ADR-0011
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0011 16-bit operands of descriptor-table instructions must emit `0x66`

- **Status**: Accepted (confirmed by funnyddq on 2026-11-18; implementation in TC-008)
- **Date**: 2026-11-18
- **Scope**: `src/lang_asm.c` (`enc_desc_rm`), `tests/unit/test_lang_asm.c`, `tests/golden/`, `docs/syntax-v0.1.md` §9.6/§9.7, `docs/design-insn-tables.md` §5
- **Related**: BUG-012, ADR-0001 (three-layer boundary: this family stays on the hand-written second layer), ADR-0009 (16-bit far pointers, same width semantics on the hand-written path)

## 1. Context and problem

`sldt`/`str`/`smsw` have three operand sizes (16/32/64) (`allow_wide = true` in `enc_desc_rm`), yet that function **emits REX.W only when `w == 8` and never emits `0x66` for a 16-bit operand**. The consequence is that 16-bit and 32-bit spellings assemble to the same bytes:

| Source (`bits 64`) | Tatum output | NASM 3.02 | iced-x86 1.22.0 decoding Tatum's bytes |
| --- | --- | --- | --- |
| `sldt ax` | `0F 00 C0` | `66 0F 00 C0` | `sldt eax` (writes EAX, zeroing the upper 48 bits of RAX) |
| `str ax` | `0F 00 C8` | `66 0F 00 C8` | `str eax` |
| `smsw ax` | `0F 01 E0` | `0F 01 E0` | `smsw eax` (NASM also drops `66`) |
| `sldt eax` | `0F 00 C0` | `0F 00 C0` | `sldt eax` ✓ |
| `sldt rax` | `48 0F 00 C0` | `0F 00 C0` | `sldt rax` ✓ (NASM drops REX.W) |

The same function has two more silent miscompiles in the **opposite direction** (`bits 16`):

| Source (`bits 16`) | Tatum output | NASM 3.02 | iced-x86 decoding Tatum's bytes as 16-bit |
| --- | --- | --- | --- |
| `sldt eax` | `0F 00 C0` | `66 0F 00 C0` | `sldt ax` (the 32-bit destination is demoted to 16-bit) |
| `smsw rax` | `0F 01 E0` | `error: instruction not supported in 16-bit mode` | `smsw ax` (the 64-bit destination is demoted to 16-bit) |

These two are not "one prefix too many or too few" style issues: **the destination register width changes**, so code written as `sldt ax` actually writes EAX, and code written as `smsw rax` actually writes only AX. In BIOS-class code `smsw ax` reads CR0 before entering protected mode; if the bytes are off by one, the PE bit never arrives.

`lmsw`/`lldt`/`ltr`/`verr`/`verw` have only the r/m16 form (`allow_wide = false`) and need no `66`; they are correct today and out of scope here.

## 2. Decision

**(1) For a register operand, decide `66` by "is the operand width equal to the current mode's default width".** Default width: 16 bits under `bits 16`, 32 bits under `bits 32`/`bits 64`. So `66` is emitted exactly when `(w == 2 && bits != 16)` or `(w == 4 && bits == 16)` (`bits 32` is not implemented yet; the two conditions are mutually exclusive in the two existing modes, and no further change is needed once `bits 32` lands).

**(2) A memory operand never emits `66`.** The memory access width of `SLDT/STR/SMSW r/m16` is fixed at 16 bits by the opcode, and `66` affects only a register destination; under `bits 64`, `sldt word [rax]` = `0F 00 00` (NASM and iced agree). Adding `66` would change nothing semantically but would create a pointless byte difference against NASM.

**(3) `smsw ax` deliberately diverges from NASM 3.02: emit `66`.** NASM drops `66` for `smsw ax` (assembling `smsw eax`), whereas iced decodes `66 0F 01 E0` as `smsw ax` and `0F 01 E0` as `smsw eax` — NASM is wrong here. This project's position is that **the bytes must express the operand width the source wrote**, the same principle as "NASM drops REX.W" (`smsw rax`, where Tatum is more correct). The divergence is recorded in the deliberate-deviation list in `syntax-v0.1.md` §9.7.

**(4) Under `bits 16`, 64-bit registers are always rejected.** When `w == 8 && bits != 64`, report `64-bit operand is not available in 16-bit mode` (reusing the existing text from the generic engine in `lang_asm.c`). In 64-bit mode there is no converse problem of "a 16-bit register cannot enter 16-bit mode", and the same guard applies directly when `bits 32` lands.

## 3. Alternatives and why they were rejected

- **(A) Migrate the E2 family to the data tables and express it as `GPR.N66.0F:00/N`**: measured (`design-insn-tables.md` §E2 evaluation) the row parses, but `N66` is a **suppression** switch with no **forced** emission switch, so a migrated `sldt ax` still has `gw=0` and emits no `66`; moreover the `r16/m16` memory branch would record `gw` as 2 (emitting more, not less) while the register branch sets no `gw` at all — the migration target itself cannot express "emit for registers, not for memory". Doing it would first require adding a "force `66`" flag and a "width source" dichotomy to the generic engine, which is an extension of the ADR-0001 three-layer boundary. Rejected: the cost far exceeds the benefit, and the hand-written text (`'smsw' requires a 16-bit register
  or memory operand`) would degrade into the generic format, breaking INV-01's existing commitment on diagnostics.
- **(B) Align with NASM and keep `smsw ax` as `0F 01 E0`**: this amounts to accepting "the source says 16-bit while the bytes say 32-bit". Rejected: it directly contradicts the project goal (the bytes must execute on the target CPU), and within the same function `smsw rax` is already more correct than NASM, so the two would contradict each other.
- **(C) Implement the general rule "non-default width emits 66" in `emit_gpr_form`/the generic path**: the direction is right (`in`/`out` each implemented it separately), but it would also affect every form that goes through `emit_gpr_form` — `push`/`pop`/`jmp`/`call`/`les` and others — which already express the width source precisely with `D16`/`B16`/`NO66`; unifying them at once is a separate refactor (L2, needing its own item). Rejected: this change fixes BUG-012 only and does not carry a drive-by refactor.
- **(D) Emit `66` without adding the 64-bit register guard**: `smsw rax` under `bits 16` would still be silently demoted to 16 bits. Rejected: that leaves a "no error but wrong semantics" path, which would need another card next time.
- **(E) Make `sldt eax` under `bits 16` an error (matching the existing `in`/`out` trade-off)**: this narrows the accepted surface, and `66 0F 00 C0` is genuinely legal in 16-bit mode (NASM assembles it). Rejected: turning it into an error would seal off a form that can be expressed correctly.

## 4. Negative consequences

- Under `bits 64` the bytes of `sldt ax`/`str ax` change (+1 byte, `66`), so Goldens or external scripts that depend on the old bytes break. This is **the unavoidable cost of fixing the bug**.
- `smsw ax` now differs byte-wise from NASM, so cross-assembler comparison scripts must special-case this entry in the deviation list (which already carries several items of the same kind).
- `enc_desc_rm` gains a mode test (`a->bits`), further diverging the hand-written path from the data layer's "width source" rule; if this is later unified into the generic engine, this block must be deleted as part of that migration.

## 5. Re-review triggers

- When someone opens a card for 32-bit operands under `bits 16` (G4) and unifies the general "non-default width emits `66`" rule, decision (1) here should fold into that rule and this ADR becomes `Superseded`.
- When the E2 family is re-evaluated for migration to the data tables (`design-insn-tables.md` §E2), if the generic engine has gained the "force `66`" and "width source" concepts, decisions (1) and (2) here should be rewritten as data rows.
- If NASM fixes the missing `66` for `smsw ax` (release notes or measurement), the deliberate-deviation record in decision (3) must be deleted.

## 6. Evidence

- SDM Vol.2: `0F 00 /0 SLDT r/m16`, `0F 00 /1 STR r/m16`, `0F 01 /4 SMSW r/m16`, and in 64-bit mode `REX.W + 0F 00 /0` is `SLDT r64/m16`; the operand-size prefix `66` makes a register destination 16-bit.
- Measured (2026-11-18, commit `da336ce`, Debug build in `temp/build-v2`): NASM 3.02 byte table and iced-x86 1.22.0 disassembly, in the two "measured bytes" tables of card TC-008.
- `.ai/bug-log.md` **BUG-012** (symptom, root cause, candidate fixes).
- `docs/design-insn-tables.md` §E2 evaluation item 2 (`N66` cannot force emission).
