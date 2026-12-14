---
title: "APX batch seven: REX2 expansion for `mov`/`jmp`/`call`"
adr_id: ADR-0180
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0180 APX batch seven: REX2 expansion for `mov`/`jmp`/`call`

- **Status**: Accepted (drafted and confirmed 2026-12-02; authorisation scope = D1–D5 and TC-242)
- **Date**: 2026-12-02
- **Affected scope (after confirmation)**: `tools/insns.dat`, `src/lang_asm.c`,
  `src/lang_disasm.c`, `src/lang_insn_tables.h` (regenerated), `tests/`, `docs/`
- **Related**: ADR-0177 (`R2OK`, `{rex2}`, generic REX2 decoding), ADR-0171/0172 (REX2
  payload and EGPR), ADR-0176 (`rN/mN!`), ADR-0032 (`mov r64, imm32` zero-extending short
  form), ADR-0002/0003 (row order and generated artefacts), ADR-0054 (evidence hierarchy)

## 1. Background and problem

Batch four (ADR-0177) made REX2 a "REX prefix replacement for the same legacy form" and used
the data-row flag `R2OK` to restrict which forms are reachable. Batch five (ADR-0178) extended
`R2OK` from `add` to seven `arith` families, 77 legacy rows in total; batch six (ADR-0179) did
not touch REX2 again. Since then the legacy rows of `mov`, `jmp` and `call` still carry no `R2OK`:

- `{rex2} mov rax, rbx` reports `AS267` and `mov rax, r16` reports
  `AS269`, while NASM 3.02 encodes them as `D5 08 89 D8` and `D5 48 89 C0`;
- `jmp r16` / `call r16` likewise report `AS269`,
  while NASM encodes `D5 10 FF E0` / `D5 10 FF D0`;
- the disassembler already restricts generic REX2 to `r2ok` forms, but as
  long as these rows stay unmarked the `D5` bytes can only fall back to `db`.

This batch is the per-family expansion of item 1 under "Next steps" in
`development-status.md`; it adds no encoding kind, no decorator and no diagnostic code.

## 2. Decisions

**D1 — add only the data-row flag `R2OK`, no new forms.**
The 14 legacy GPR rows of `insns.dat` are rewritten as `GPR.R2OK...`:

| Row | Encoding | Coverage |
| --- | --- | --- |
| `mov gprm8,gpr8` / `mov gprmW,gprW` | `88/s`, `89/s` | register and memory destination |
| `mov gpr8,gprm8` / `mov gprW,gprmW` | `8A/r`, `8B/r` | register destination |
| `mov gpr8,imm` / `gpr16,imm` / `gpr32,imm` | `B0/o+ib`, `B8/o+iw`, `B8/o+id` | 8/16/32-bit immediate |
| `mov gpr64,imm` (three rows) | `B8/o+idz`, `C7/0+iz`, `B8/o+io` | 64-bit immediate, three tiers |
| `mov gprm8,imm` / `gprmW,imm` | `C6/0+ib`, `C7/0+iz` | memory-destination immediate |
| `jmp rm64` / `call rm64` | `FF/4`, `FF/2` | near indirect branch |

Form count, mnemonic count and capability-key count all stay unchanged. The segment, control and debug register rows
and the `moffs` rows of `mov` do not enter this batch, nor do the `imm` (`BR` rows) and `far` forms of `jmp`/`call`.

**D2 — encoding keeps reusing the REX2 branch of `emit_gpr_form()`.**
For `/o` forms the register number already lives in `rmop`, and payload `B3/B4` are
taken from it; the `idz` shape of `mov` keeps "no `REX.W` emitted". The only path
needing a new test is the elf64 `mov r64, sym` special case (`emit_gpr_form()` emits
`0x48|B, B8+rd, imm64 + relocation` directly before entering the generic path): when
`{rex2}` is present or the register `code >= 16`, emit `D5 <0x08|B3|B4>` + `B8+rd` +
the same 8-byte field with the same relocation type (NASM measurement: `mov rax, sym` =
`48 B8 …`, `mov r16, sym` = `D5 18 B8 …`). The bytes of the generic path are untouched.

**D3 — two disassembler fixes; generic REX2 decoding unchanged.**
1. The bit4 of the `/o` opcode register is currently taken only
  from `rex_b()` (bit3), so `D5 10 B8 …` decodes as `rax`;
  change it to `(opc & 7) | rex_b() | (rex2 ? payload & 0x10 : 0)`.
2. The `idz` zero-extending form (`B8+rd id`: W=0, 64-bit destination, value
  0..0xFFFFFFFF) becomes decodable under REX2: `imm_len(10) = 4`; when `f->imm == 10`
  and `c->rex2`, skip `width_ok(8)` and instead require "no `0x66` and no `REX.W`",
  then render the 64-bit register name (EGPR registers only `r16`–`r31` as r64 names).
  Re-encoding lands on the same `idz` row with identical bytes. A non-REX2 `B8` is still
  hit first by the `gpr32,imm` row, so the existing output of `mov eax, 1` is unchanged.

**D4 — no new diagnostics.**
`mov rax, [r16]` still reports `AS264` (EGPR as memory base/index is left open); `mov r16, ds` and
`mov ds, r16` report `AS106`/`AS105` (operand-shape class; NASM accepts them, see D5); `{rex2} jmp rel` no
longer reports `AS267` because `jmp` now has an `r2ok` form with the same operand count, and falls to the
existing multi-match diagnostic for a shape mismatch (measured `AS105`), registered as `gap` in the matrix.

**D5 — left open.**
REX2 for the `M0=1` 0F map (`test`/`imul`/`mul`/`div`/`idiv`, `mov cr/dr`);
EGPR as memory base/index (`AS264`); the segment-register rows of `mov`
(`mov ds, r16`) and its `moffs` rows; REX2 for the legacy `push`/`pop` rows
(NASM's `push r16` = `D5 10 50` differs from this repo's `pushp` = `D5 18 50`, hence
another batch); combining `{rex2}` with `{vex}`. Each gets a separate ADR/TC per family.

## 3. Rejected alternatives and reasons

| Alternative | Reason rejected |
| --- | --- |
| Duplicate a set of REX2 data rows for `mov`/`jmp`/`call` | REX2 shares the opcode and immediate shape with REX, so duplicating rows would change the form count, the audit and the generated diff, and the 14 × width shapes would have to be aligned again; prefix replacement reuses row order and selection rules automatically. |
| Leave `idz` undecoded and let `mov r16, 1` go through `C7/iz` | This repo emits `D5 10 B8 …` (same as NASM), but its own bytes would not decode back to re-encodable text, breaking the round-trip constraint of ADR-0174 D6; switching to `C7` would add 3 bytes per instruction and differ from NASM. |
| Register `r16b`/`r16w`/`r16d` names to decode `idz` | `tools/regs.dat` explicitly rejects those three names, and adding them would make other instructions accept high GPRs; this batch decodes only the `idz` shape where the text names r16 and the bytes carry a 32-bit destination. |
| Mark the segment-register rows `R2OK` in this batch | NASM accepts `mov ds, r16` / `mov r16, ds`, but the shared width of `r64/m16` and the expressibility of `mov r16, ds` need their own definition; mixing them in would make this batch change matching and width rules at once. |
| Take `push`/`pop` along in this batch | NASM's legacy `push`/`pop` REX2 (`D5 10 50`) has a different shape from this repo's `pushp`/`popp` (`D5 18 50`, W=1), so the relation between the two paths must be decided first, which is a separate decision. |

## 4. Consequences

**Positive**

- `mov` (register, memory and every immediate shape), `jmp` and `call` accept `{rex2}` and
  automatic EGPR selection like `arith`, and `mov rax, r16` no longer errors or silently truncates.
- Data rows are the main change: the encoder gains one movabs
  special case and the disassembler two positioning/width tests.
- `mov r16, 1` is byte-identical to NASM (`D5 10 B8 01 00 00 00`).

**Negative**

- The number of forms with `InsnForm`'s `r2ok` set rises from 88 to 102 (+14 here),
  widening the generated-table diff; the "77 rows in total" wording in ADR-0178 missed `add`'s
  11 rows, so the real baseline is 88 and this batch takes the measured generated-table count.
- The disassembler gains an `idz`-specific width path, so width decisions move from a
  single `width_ok` to two definitions that must be kept in sync when `idz` changes later.
- `mov r16, ds`, `mov [r16], rax` and `{rex2} jmp rel` still differ from
  NASM and must be registered in `syntax-v0.1.md` §9.7 and in the matrix labels.

## 5. Review triggers

- A later SDM / NASM version changes the `mov r64, imm32` zero-extending
  form or the REX2 `idz` encoding (then change D2/D3 and the matrix labels).
- The REX2 definition for segment registers or `push`/`pop` is settled (then move it out of D5 into its own card).
- The trade-off between the disassembler `idz` path and the `r16b/w/d` names changes.

## 6. Basis

- Current state and gaps: `docs/adr/0177-apx-rex2-egpr-auto.md`
  D6–D8, item 1 under "Next steps" in `docs/development-status.md`.
- Existing mechanism: `emit_gpr_form()` in `src/lang_asm.c` (REX2 prefix branch
  and movabs special case), `parse_rex2()` / `render_kind4()` in `src/lang_disasm.c`.
- Evidence: NASM 3.02 `-f bin` / `-f elf64` measurements
  (`temp/probe_rex2_mov*.py`, not committed); the byte table is in TC-242.
