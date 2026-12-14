---
title: "APX batch twelve: REX2 expansion for `lea` and the `shld`/`shrd`/`bt` families"
adr_id: ADR-0185
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0185 APX batch twelve: REX2 expansion for `lea` and the `shld`/`shrd`/`bt` families

- **Status**: Accepted (2026-12-02 the user asked to "continue
  development"; the scope follows items 1–2 under "Next steps" in
  [`development-status.md`](../development-status.md) = D1–D5 of this ADR and TC-247)
- **Date**: 2026-12-02
- **Affected scope (after confirmation)**: `tools/insns.dat`, `src/lang_insn_tables.h`
  (regenerated), `tests/`, `docs/`; the assembler and disassembler are **not** changed
- **Related**: ADR-0184 D6 (gap list), ADR-0183 D5, ADR-0182 D2/D3
  (the M0=1 0F map), ADR-0177 D2/D4 (`R2OK` and matching filter),
  ADR-0002 (row order), ADR-0032 D2 (`[reg*s]` address compression)

## 1. Background and problem

ADR-0184 D6 left the EGPR forms of `lea`, `shld`/`shrd` and
`bt`/`bts`/`btr`/`btc` open. Their operand shapes differ from the
already opened `mov`/arith/unary/shift families, and the current behaviour is:

- `{rex2} lea rax, [rbx]` reports `AS267` (`lea` has no `R2OK`
  form with the same operand count); `lea rax, [r16]` reports `AS264`;
- `{rex2} bt rax, rax` reports `AS267`; `bt qword [r16], rax` reports `AS264`;
  `bt qword [rax], r16` reports `AS269` (the register EGPR misses an `R2OK` row);
- `{rex2} shld rax, rbx, cl` reports `AS267`;
  `shld qword [r16], rax, cl` reports `AS264`;
- the disassembler can only fall back to `db` for bytes such as `D5 18 8D 00` and `D5 98 A3 00`.

NASM 3.02 accepts all of them, and the bytes are exactly "the same legacy form with the REX2 prefix replaced".

## 2. Upstream basis and measured bytes (NASM 3.02, `-f bin`, `bits 64`)

Probe `temp/egpr_probe_bt*.asm` (not committed). Payload bit order:
`M0=0x80 | R4=0x40 | X4=0x20 | B4=0x10 | W=0x08 | R3=0x04 | X3=0x02 | B3=0x01`.

| Source | Bytes | Note |
| --- | --- | --- |
| `{rex2} lea rax, [rbx]` | `D5 08 8D 03` | W=1, no extension bit |
| `{rex2} lea eax, [rbx]` | `D5 00 8D 03` | W=0 |
| `{rex2} lea rax, [r16]` | `D5 18 8D 00` | B4 |
| `lea rax, [r16+r17*2+8]` | `D5 38 8D 44 48 08` | B4+X4+disp8 |
| `{rex2} lea r16, [rax]` | `D5 48 8D 00` | R4 |
| `lea r16, [r31]` | `D5 59 8D 07` | R4+B4+B3 |
| `{rex2} lea r16, [r16]` | `D5 58 8D 00` | R4+B4 |
| `lea r31, [r16]` | `D5 5C 8D 38` | R4+R3+B4 |
| `lea eax, [r16]` | `D5 10 8D 00` | W=0 + B4 |
| `lea ax, [r16]` | `66 D5 10 8D 00` | `66` precedes `D5` |
| `{rex2} bt rax, rbx` | `D5 88 A3 D8` | M0+W |
| `{rex2} bt rax, r16` | `D5 C8 A3 C0` | M0+R4+W |
| `bt r16, rax` | `D5 98 A3 C0` | M0+B4+W |
| `{rex2} bt r16, rbx` | `D5 98 A3 D8` | B4 |
| `bt r16, 3` | `D5 98 BA E0 03` | `BA/4+ib`, B4 |
| `bt qword [r16], 3` | `D5 98 BA 20 03` | `BA/4+ib`, memory B4 |
| `bt qword [r16], rax` | `D5 98 A3 00` | `A3/s`, memory B4 |
| `bt qword [rax], r16` | `D5 C8 A3 00` | `A3/s`, register R4 |
| `bt word [r16], ax` | `66 D5 90 A3 00` | `66` + B4, W=0 |
| `bt dword [r16], eax` | `D5 90 A3 00` | B4, W=0 |
| `bt qword [r16+r17*2], rax` | `D5 B8 A3 04 48` | B4+X4 |
| `bts qword [r16], rax` | `D5 98 AB 00` | `AB/s` |
| `bts qword [rbx+r16*2], r16` | `D5 E8 AB 04 43` | R4+X4 |
| `btr qword [rax], r16` | `D5 C8 B3 00` | `B3/s`, register R4 |
| `btr r16, r16` | `D5 D8 B3 C0` | R4+B4 |
| `btc qword [r16], r16` | `D5 D8 BB 00` | R4+B4 |
| `btc r16, 3` | `D5 98 BA F8 03` | `BA/7+ib` |
| `{rex2} shld rax, rbx, cl` | `D5 88 A5 D8` | `A5/s` |
| `shld rax, r16, cl` | `D5 C8 A5 C0` | source R4 |
| `shld r16, rax, cl` | `D5 98 A5 C0` | destination B4 |
| `shld qword [r16], rax, cl` | `D5 98 A5 00` | memory destination B4 |
| `shld qword [r16], rax, 3` | `D5 98 A4 00 03` | `A4/s+ib` |
| `shld rax, r16, 3` | `D5 C8 A4 C0 03` | source R4 |
| `shld r16, rax, 3` | `D5 98 A4 C0 03` | destination B4 |
| `{rex2} shld ax, bx, 3` | `66 D5 80 A4 D8 03` | `66` + W=0 |
| `{rex2} shrd rax, rbx, 3` | `D5 88 AC D8 03` | `AC/s+ib` |
| `shrd r16, rax, cl` | `D5 98 AD C0` | `AD/s` |
| `shrd qword [rax], r16, cl` | `D5 C8 AD 00` | source R4 |
| `shrd qword [r16], rax, 3` | `D5 98 AC 00 03` | memory destination B4 |
| `shrd rax, r16, 3` | `D5 C8 AC C0 03` | source R4 |

Conclusion: all four families are existing `kind 4` (GPR) forms in map0
or map1, and the existing contracts of `/s`, `/r`, `/4`–`/7`, `cl` and
imm8 hold unchanged; EGPR only places the number's bit4 into payload R4/B4/X4.

## 3. Decisions

**D1 — mark 13 rows `R2OK`.**
`lea gprW,memg` (1 row), `bt`/`bts`/`btr`/`btc` 2 rows each
(`0F A3/AB/B3/BB` and `0F BA/4..7+ib`, 8 rows in total) and `shld`/`shrd` 2
rows each (`0F A5/AD` and `0F A4/AC+ib`, 4 rows in total). The `R2OK` form
count goes 188 → **201**, the total form count stays 3853 and mnemonics stay 1713.

**D2 — zero encoder changes.**
All four families are legacy GPR forms with `kind == 4` and go through the generic
REX2 branch of `emit_gpr_form()`: `mem_egpr_reg()` already recognises an EGPR memory
base/index (ADR-0184 D2), the payload emits R3/B3/R4/B4 from `code & 8` /
`code & 16`, and the `/s`, `/r`, `/4`–`/7`, `imm8` and `cl` emission paths already exist.
The matching-phase filter "a memory EGPR admits only kind 4 with `r2ok`" (ADR-0184 D3)
holds for this batch too, and a register EGPR is admitted by the `r2ok` filter of ADR-0177 D4.

**D3 — zero disassembler changes.**
`parse_rex2()`/`decode_modrm()` already decode M0=0/1 and B4/X4 (ADR-0182, ADR-0184);
candidate filtering only requires `f->r2ok`. The `/4`–`/7` of the `bt` family and the
`cl`/imm branches of `shld`/`shrd` are existing paths of `render_kind4()`, and the
shared `memg` width of `lea` is unchanged (`lea rax, qword [rbx]` could already be re-encoded).

**D4 — semantics unchanged.**
REX2 only replaces the prefix: `66` still precedes `D5`, W follows operand width (EGPR has only
64-bit names, so a register EGPR is always W=1), the low 3 bits stay in ModRM/SIB, and `[reg*s]`
compression plus the forced disp8 when the base's low 3 bits = 5 are reused as-is (ADR-0032 D2). The
existing contract that the `cl` and immediate operands of `shld`/`shrd` do not enter ModRM is unchanged.

**D5 — left open.**
The segment registers of `push`/`pop`; the APX EVEX/NF shapes of the `bt`
family; 32-bit EGPR addresses under `0x67` (the data table has no `r16d`-style
name); and combining `{rex2}` with `{vex}`/`{evex}`. Each gets a separate ADR/TC.

## 4. Rejected alternatives and reasons

| Alternative | Reason rejected |
| --- | --- |
| Do memory EGPR only, not register EGPR | `R2OK` is a row-level flag and the same row carries both the register and memory forms; splitting them would need new machinery, whereas NASM uses the same prefix for both. |
| Do the APX EVEX/NF shapes of the `bt` family in the same batch | NF involves flag-suppression semantics and a new encoding kind, which is a separate trade-off; mixing it in would make the red-phase failure layer hard to localise. |
| Do the segment-register `push`/`pop` in the same batch | Those operands are `FIXED` shapes gated by mode (only fs/gs remain in long mode) and do not take the same path as GPR rows. |
| Duplicate REX2-specific data rows for the four families | Same opcode and same operands, differing only in the prefix; duplication would change the form count and lose row-order reuse (same as ADR-0177 D1). |
| Keep the disassembler falling back to `db` for these bytes | The assembler already emits them, and falling back to `db` breaks the "output can be re-encoded" round-trip criterion. |

## 5. Consequences

**Positive**

- `lea`, `bt`/`bts`/`btr`/`btc` and `shld`/`shrd` all accept `{rex2}`
  and EGPR (register and memory base/index); NASM source assembles directly;
- zero changes to the encoder and disassembler, so the risk surface is limited to data rows and tests;
- the disassembler decodes these `D5` bytes into re-encodable text.

**Negative**

- The `R2OK` row-level rule is coarse: forms without EGPR such as
  `{rex2} lea rax, [rbx]` are opened as well (consistent with NASM, but a wider acceptance surface);
- with wider disassembler coverage, `D5 0F A3/A4/A5/AC/AD/BA` and `D5 8D` bytes previously emitted as `db`
  become instruction text, so existing Golden files or tests that registered those `db` outputs must be updated;
- the `bt` family still has no APX EVEX/NF shapes, so coverage falls short of the full APX manual.

## 6. Review triggers

- A later SDM/NASM version changes the B4/X4 semantics of REX2 or the encoding of the `bt` family;
- the APX EVEX/NF shapes of the `bt` family get their own batch;
- 32-bit EGPR addresses under `0x67` gain register-name support;
- the segment registers of `push`/`pop` get their own batch;
- the candidate filtering or rendering rules for these bytes change.

## 7. Basis

- Gaps: ADR-0184 D6, ADR-0183 D5, ADR-0177 D8.
- Mechanism: the GPR specification flags and `R2OK`
  in `tools/insns.dat`; `mem_egpr_reg()` /
  `emit_gpr_form()` in `src/lang_asm.c`; `parse_rex2()` /
  `decode_modrm()` / `render_kind4()` in `src/lang_disasm.c`.
- Address compression: ADR-0032 D2; the M0=1 0F map: ADR-0182 D2/D3.
- Evidence: NASM 3.02 `-f bin` measurements (`temp/egpr_probe_bt*.asm`, not committed).
