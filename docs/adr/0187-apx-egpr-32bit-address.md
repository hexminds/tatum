---
title: "APX batch fourteen: 32-bit EGPR addresses (`r16d`–`r31d` and `0x67`)"
adr_id: ADR-0187
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0187 APX batch fourteen: 32-bit EGPR addresses (`r16d`–`r31d` and `0x67`)

- **Status**: Accepted (2026-12-02 the user asked to "continue development"; the
  scope follows item 1 under "Next steps" in
  [`development-status.md`](../development-status.md) and the existing gap in ADR-0186 §5–§6 = D1–D4 of this ADR and TC-249)
- **Date**: 2026-12-02
- **Affected scope (after confirmation)**: `tools/regs.dat`, `src/lang_cpu_tables.h`
  (regenerated), `src/lang_disasm.c`, `tests/`, `docs/`; the assembler is **not** changed
- **Related**: ADR-0186 §5 (gap list), ADR-0185 D5, ADR-0184
  D2/D6, ADR-0023 (address size follows the operand), ADR-0177 D5
  (REX2 trigger and `R2OK`), ADR-0172 D1 (EGPR names), ADR-0002 (row order)

## 1. Background and problem

ADR-0184 D6, ADR-0185 D5 and ADR-0186 §5 repeatedly left "32-bit EGPR
addresses under `0x67`" open, always on the grounds that `tools/regs.dat` had
no `r16d`-style name. A comment in that file claims "NASM rejects
`r16d`/`r16w`/`r16b` in this family" — which does not hold on NASM 3.02 (see §2):
NASM accepts `r16d` both as a general-purpose register and as a 32-bit address register.

Current behaviour:

- `mov eax, [r16d]` reports `AS012` (`r16d` is treated as an undefined symbol);
- the disassembler can only fall back to `db` for `67 D5 10 8B 00`; `render_reg_apx()`
  admits only `width == 8`, so the EGPR base/index of a 32-bit address cannot be rendered.

## 2. Upstream basis and measured bytes (NASM 3.02, `-f bin`, `bits 64`)

Probe `temp/probe_addr*.asm` (not committed). Payload bit order:
`M0=0x80 | R4=0x40 | X4=0x20 | B4=0x10 | W=0x08 | R3=0x04 | X3=0x02 | B3=0x01`.

| Source | Bytes | Note |
| --- | --- | --- |
| `mov eax, [r16d]` | `67 D5 10 8B 00` | `0x67` precedes `D5`; B4 |
| `mov rax, [r16d]` | `67 D5 18 8B 00` | 32-bit address, 64-bit data (W=1) |
| `mov eax, [r17d]` | `67 D5 10 8B 01` | B4 + low 3 bits = 1 |
| `mov eax, [r20d]` | `67 D5 10 8B 04 24` | low 3 bits = 4, SIB |
| `mov eax, [r21d]` | `67 D5 10 8B 45 00` | low 3 bits = 5, forced disp8=0 |
| `mov eax, [r16d+8]` | `67 D5 10 8B 40 08` | disp8 |
| `mov eax, [r16d+r17d*2]` | `67 D5 30 8B 04 48` | B4+X4 |
| `mov eax, [r16d+r20d*2]` | `67 D5 30 8B 04 60` | index low 3 bits = 4 and X4 |
| `mov eax, [r31d]` | `67 D5 11 8B 07` | B4+B3 |
| `mov eax, [r16d*4]` | `67 D5 20 8B 04 85 00 00 00 00` | no-base SIB with disp32 |
| `mov [r16d], eax` | `67 D5 10 89 00` | store |
| `mov qword [r16d], 1` | `67 D5 18 C7 00 01 00 00 00` | memory immediate |
| `inc dword [r16d]` | `67 D5 10 FF 00` | unary |
| `shl dword [r16d], 1` | `67 D5 10 D1 20` | implicit 1 |
| `lea eax, [r16d]` | `67 D5 10 8D 00` | `lea` |
| `test dword [r16d], 1` | `67 D5 10 F7 00 01 00 00 00` | immediate |
| `mov r16d, eax` | `D5 10 89 C0` | register operand (no `0x67`) |
| `mov eax, r16d` | `D5 40 89 C0` | R4 |
| `add r16d, eax` | `D5 10 01 C0` | arithmetic |
| `mov r16d, 1` | `D5 10 B8 01 00 00 00` | `B8+rd id`, W=0 |
| `mov r16d, [r16d]` | `67 D5 50 8B 00` | R4 + B4 + `0x67` |
| `lea r16d, [r16d]` | `67 D5 50 8D 00` | same as above |
| `{rex2} mov eax, [ebx]` | `67 D5 00 8B 03` | explicit `{rex2}` + 32-bit address |
| `mov eax, [r16d]` under `bits 32` | rejected (invalid operands in 32-bit mode) | APX is long mode only; this repo reports `AS270` |
| `mov eax, [r16w]` | rejected (impossible combination of address sizes) | no 16-bit addressing in long mode |
| `push2 r16d, r17d` / `pushp r16d` | rejected (invalid combination) | the stack family takes only r64 names (ADR-0172 D1) |
| `mov r16w, ax` / `mov r16b, al` | accepted | this batch does not introduce those two names |

Conclusion: a 32-bit EGPR address is "the same legacy form + `0x67` + the REX2
prefix"; the split between B4/X4 and the low 3 bits, `[reg*s]` compression and the
forced disp8 when the base's low 3 bits = 5 are all reused unchanged; the address
size follows the width of the base/index (4 bytes) and is independent of the data width.

## 3. Decisions

**D1 — `tools/regs.dat` gains `r16d`–`r31d` (width 4, encoding 16–31, cpu `apx`).**
`src/lang_cpu_tables.h` is regenerated and no C source is changed. The comment is
rewritten accordingly: NASM 3.02 accepts these names as general-purpose registers; the
stack family (`push2`/`pushp`/`popp`) still rejects them, and form matching (r64 only)
covers that without extra code. `r16w`/`r16b` are not added: long mode has no 16-bit
addressing, 8/16-bit register operands are not a goal of this batch, and the gap is recorded in D4.

**D2 — zero assembler changes.** The address size already follows operand width
(`mem_addr_bits()`, ADR-0023): when the base/index is a 4-byte register,
`want_addr_prefix()` is true and the statement-level `emit_addr_prefix()` emits
`0x67` after the segment prefix and before `66`/`D5`; at matching time `r16d` is
recognised as a GPR with `code >= 16`, automatically taking the `R2OK` filter and `D5`
emission, with B4/X4 taken from `code & 16`. Hence only data changes, not `lang_asm.c`.

**D3 — the disassembler only widens the APX rendering width.** `render_reg_apx()`
accepts `width == 4` when `bits == 64` and `code 16–31`, rendering `r<code>d` (the
existing `width == 8` renders `r<code>`). The base/index width comes from
`adsz / 8` (4 when `0x67` is present) and the register operand width from the form
declaration; both share this branch. A B4 on `mod=00 rm=101`/SIB `base=101` is still
refused — in a 32-bit address that is an absolute `disp32` with no base to carry the bit.

**D4 — left open.** The APX EVEX/NF shapes of the `bt`
family; combining `{rex2}` with `{vex}`/`{evex}`; the
`r16w`/`r16b` names and 8/16-bit EGPR operands. Each gets a separate ADR/TC.

## 4. Rejected alternatives and reasons

| Alternative | Reason rejected |
| --- | --- |
| Teach the assembler to recognise `[r16d]` without registering the register names | Lexing and operand parsing share the register table; without registration `r16d` could only be treated as a symbol, and address evaluation would be confused with symbol displacements. |
| Register `r16w`/`r16b` in the same batch | Long mode has no 16-bit addressing, and 8/16-bit register operands would widen the byte and diagnostic surface (high-byte conflicts, `66` placement), unrelated to this batch's "32-bit address" goal. |
| Give 32-bit EGPR addresses separate data rows | Same opcode and same operands, differing only in the prefix; duplication would change the form count and lose row-order reuse (same as ADR-0177 D1). |
| Keep the disassembler falling back to `db` for these bytes | The assembler already emits them, and falling back to `db` breaks the "output can be re-encoded" round-trip criterion. |
| Render in `render_reg_apx()` by `adsz` instead of by width | Register operands and addresses share that function, and width is already the correct input for each of the two paths; guessing from the mode would miss cases such as `lea r16d, [r16d]` where one instruction has both widths. |

## 5. Consequences

**Positive**

- `[r16d]`–`[r31d]` and the `r16d`–`r31d` register
  operands work on every `R2OK` row, byte-identical to NASM 3.02;
- zero assembler changes, so the risk surface is limited to register data and one rendering branch;
- the disassembler decodes the EGPR addresses of `67 D5 …`
  into re-encodable text, with `0x67` implied by the `r16d` name.

**Negative**

- The old comment in `regs.dat` ("NASM rejects r16d") is now invalid and must be rewritten;
- registering `r16d` automatically opens 32-bit EGPR register operands
  (`mov r16d, eax` and the like), a wider acceptance surface than "addresses
  only" — but that is NASM's existing behaviour and takes the same REX2 path;
- `r16w`/`r16b` are still missing, so `mov r16w, ax` and the
  like still report an undefined symbol, a visible gap against NASM.

## 6. Review triggers

- A later SDM/NASM version changes the names of APX
  32-bit registers or the placement of `0x67` relative to REX2;
- `r16w`/`r16b` or 8/16-bit EGPR operands need to be introduced;
- the candidate filtering or rendering rules for `67 D5 …` change;
- the APX EVEX/NF shapes of the `bt` family get their own batch.

## 7. Basis

- Gaps: ADR-0186 §5, ADR-0185 D5, ADR-0184 D6.
- Mechanism: `tools/regs.dat` and `tools/gen_cpu_tables.py`
  (register table), `mem_addr_bits()` / `emit_addr_prefix()`
  / `emit_gpr_form()` in `src/lang_asm.c`,
  `render_reg_apx()` / `render_mem()` / `parse_rex2()` in `src/lang_disasm.c`.
- Address size: ADR-0023 D1/D2.
- REX2: ADR-0171, ADR-0177 D2/D5, ADR-0184 D2.
- Evidence: NASM 3.02 `-f bin` measurements (`temp/probe_addr*.asm`, not committed).
