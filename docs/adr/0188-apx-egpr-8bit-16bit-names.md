---
title: "APX batch fifteen: 8/16-bit EGPR names (`r16w`–`r31w`, `r16b`–`r31b`)"
adr_id: ADR-0188
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0188 APX batch fifteen: 8/16-bit EGPR names (`r16w`–`r31w`, `r16b`–`r31b`)

- **Status**: Accepted (2026-12-02 the user asked to "continue development";
  the scope follows "Next steps" in
  [`development-status.md`](../development-status.md) and the existing gap in ADR-0187 D4 = D1–D4 of this ADR and TC-250)
- **Date**: 2026-12-02
- **Affected scope (after confirmation)**: `tools/regs.dat`, `src/lang_cpu_tables.h`
  (regenerated), `src/lang_disasm.c`, `tests/`, `docs/`; the assembler is **not** changed
- **Related**: ADR-0187 D4 (gap), ADR-0172 D1 (EGPR names),
  ADR-0177 D5 (REX2 trigger and `R2OK`), ADR-0020 D1 (the
  `0x66` criterion), ADR-0023 (address size), ADR-0002 (row order)

## 1. Background and problem

ADR-0187 registered the 32-bit EGPR names `r16d`–`r31d` while leaving `r16w`/`r16b`
open (D4). The reason given then was "long mode has no 16-bit addressing, and 8/16-bit
register operands belong to another batch" — the first half holds, and the second half
is exactly what this batch fills: NASM 3.02 accepts `r16w`/`r16b` as general-purpose
register operands, whereas this repo reports `mov r16w, ax` as `undefined symbol 'r16w'`.

Current behaviour (measured before the change):

- `mov r16w, ax` reports `AS105` (operand type mismatch) — `r16w` is not recognised as a
  register, falls through as an expression and then does not match the form table of `mov`;
- the disassembler decodes `66 D5 10 89 C0` as `{rex2} mov r16d, eax`: the first
  pass fails because `render_reg_apx()` admits only `width == 8` / `4`, and the
  second pass drops `66` and renders 32-bit successfully — the text re-encodes to
  `D5 10 89 C0`, **silently losing the `66` byte**, which breaks the round-trip
  criterion (subtler than falling back to `db`; registered as [BUG-051](../../.ai/bug-log.md));
- `D5 10 88 C0` (8-bit) likewise only reaches the second pass or `db`.

## 2. Upstream basis and measured bytes (NASM 3.02, `-f bin`, `bits 64`)

Probe `temp/nasmprobe/*.asm` (not committed). Payload bit order:
`M0=0x80 | R4=0x40 | X4=0x20 | B4=0x10 | W=0x08 | R3=0x04 | X3=0x02 | B3=0x01`.

| Source | Bytes | Note |
| --- | --- | --- |
| `mov r16w, ax` | `66 D5 10 89 C0` | `66` precedes `D5`; B4 from the r/m |
| `mov ax, r16w` | `66 D5 40 89 C0` | R4 from the reg field |
| `mov r16w, 1` | `66 D5 10 B8 01 00` | `B8+rd iw`, W=0 |
| `mov r16w, 0x1234` | `66 D5 10 B8 34 12` | same as above |
| `mov r16b, al` | `D5 10 88 C0` | 8-bit, no `66` |
| `mov al, r16b` | `D5 40 88 C0` | R4 |
| `mov r16b, 1` | `D5 10 B0 01` | `B0+rb ib` |
| `mov r16b, 0xFF` | `D5 10 B0 FF` | same as above |
| `add r16w, ax` | `66 D5 10 01 C0` | arithmetic |
| `add ax, r16w` | `66 D5 40 01 C0` | opposite direction |
| `add r16b, al` | `D5 10 00 C0` | 8-bit arithmetic |
| `add r16w, 0x1234` | `66 D5 10 81 C0 34 12` | `81 /0 iw` |
| `add r16b, 1` | `D5 10 80 C0 01` | `80 /0 ib` |
| `inc r16w` | `66 D5 10 FF C0` | unary |
| `inc r16b` | `D5 10 FE C0` | 8-bit unary |
| `mov [rax], r16w` | `66 D5 40 89 00` | store |
| `mov r16w, [rax]` | `66 D5 40 8B 00` | load |
| `mov [rax], r16b` | `D5 40 88 00` | 8-bit store |
| `mov r16b, [rax]` | `D5 40 8A 00` | 8-bit load |
| `mov r31w, ax` | `66 D5 11 89 C7` | B4+B3 |
| `mov ax, r31w` | `66 D5 44 89 F8` | R4+R3 |
| `mov r31b, al` | `D5 11 88 C7` | same as above (8-bit) |
| `mov r16w, r17w` | `66 D5 50 89 C8` | R4+B4 |
| `mov r16w, [r16d+4]` | `67 66 D5 50 8B 40 04` | 32-bit EGPR address with 16-bit data |
| `mov r16b, spl` | `D5 10 88 E0` | `force_rex` names still work |
| `mov spl, r16b` | `D5 40 88 C4` | same as above |
| `lea r16w, [rax]` | `66 D5 40 8D 00` | `lea` |
| `bt r16w, ax` | `66 D5 90 A3 C0` | M0=1 (0F map) |
| `test r16b, al` | `D5 10 84 C0` | `test` |
| `cmp r16w, 0x7FFF` | `66 D5 10 81 F8 FF 7F` | immediate |
| `xchg r16w, ax` | `66 D5 10 90` | NASM accepts; this repo's `xchg` rows are not marked `R2OK` and still report `AS269` (out of scope) |
| `shl r16w, 1` | `66 D5 10 D1 E0` | implicit 1 |
| `push r16w` | `66 D5 10 50` | the legacy `push gpr16` row takes it |
| `push r16` | `D5 10 50` | control group (no `66`) |
| `mov ah, r16b` | rejected (`cannot use high byte register in this instruction`) | REX2 takes ah away |
| `mov r16b, ah` | rejected (same as above) | same as above |
| `mov eax, r16w` / `mov ax, r16b` | rejected (`invalid combination`) | width mismatch |
| `mov r16w, ax` under `bits 32` | rejected (`invalid operands in 32-bit mode`) | APX is long mode only |
| `mov [r16w], eax` | rejected (`impossible combination of address sizes`) | no 16-bit addressing in long mode |
| `push2 r16w, r17w` / `pushp r16b` | rejected (`invalid combination`) | the stack family takes only r64 names |

Conclusion: an 8/16-bit EGPR is "the same legacy form + the existing width-prefix
rules + the REX2 prefix". 16-bit is carried by `0x66` (emitted before `D5`) and
8-bit needs no extra prefix; the payload W bit is 0 for both. The existing
criterion that high-byte registers and REX2 are mutually exclusive (`AS166`) still applies.

This batch makes these names available only on legacy rows
**already marked `R2OK`**; rows such as `xchg` that are not marked still report `AS269`
(consistent with the acceptance surface of ADR-0177 — registering names does not widen it).

## 3. Decisions

**D1 — `tools/regs.dat` gains `r16w`–`r31w` and `r16b`–`r31b`.**
Widths 2 and 1, encodings 16–31, cpu `apx`, 32 rows in total;
`src/lang_cpu_tables.h` is regenerated (registers 244 → **276**) and no C source
changes. The comment wording merges with the `r16d` paragraph of ADR-0187: the stack
family (`push2`/`pushp`/`popp`) still takes only r64 names, covered by form matching.

**D2 — zero assembler changes.** The width prefix is already decided by
`want_size_prefix()` (ADR-0020 D1) on "width ≠ the mode's default operand size":
width 2 emits `0x66` under `bits 64`, width 1 emits nothing. The REX2 trigger, the
`R2OK` filter, the payload B3/B4/R3/R4 split and the low 3 bits follow ADR-0177 /
ADR-0187; the payload of `emit_gpr_form()` sets W only when `width == 8`, so 8/16-bit
is naturally W=0. The check that REX2 and high-byte registers are mutually exclusive
(`AS166`) already exists in both `emit_gpr_form()` and `build_rex()`, so nothing is added.

**D3 — the disassembler only widens the APX rendering width.** `render_reg_apx()`
additionally accepts `width == 2` and `width == 1` when `bits == 64` and
`code 16–31`, rendering `r<code>w` and `r<code>b` respectively (the existing
`width == 8` → `r<code>` and `width == 4` → `r<code>d`). The register operand width comes
from the form declaration, and the 16-bit `0x66` path and the 8-bit path share this branch.

**D4 — left open.** The APX EVEX/NF shapes of the `bt` family; combining `{rex2}`
with `{vex}`/`{evex}`. Each gets a separate ADR/TC. Address registers still do not
accept 8/16-bit EGPR (long mode has no 16-bit addressing; `AS040`/`AS041` are unchanged).

## 4. Rejected alternatives and reasons

| Alternative | Reason rejected |
| --- | --- |
| Register `r16w` only, not `r16b` | 8-bit uses the same REX2 mechanism; filling only half would leave unexplained differences in the NASM comparison matrix, and the disassembler would still need both widths to guarantee round trips. |
| Also open `r16w`/`r16b` as address registers in this batch | Long mode has no 16-bit addressing and 8-bit was never an address register; opening it would push `[r16w]` into a wrong address-size path. |
| Give 8/16-bit EGPR separate data rows or a new encoding kind | Same opcode and same operands, differing only in `66` and the register name; duplication would change the form count and break row-order reuse (same as ADR-0177 D1). |
| Guess the width in `render_reg_apx()` from `c->has66` | The width of an 8/16-bit operand comes from the form declaration; guessing from the prefix would mix in `66` cases other than `push r16w` (such as 16-bit addresses). |
| Keep the disassembler falling back to `db` for these bytes | The assembler already emits them, and falling back to `db` breaks the "output can be re-encoded" round-trip criterion. |

## 5. Consequences

**Positive**

- `r16w`–`r31w` and `r16b`–`r31b` work on every
  legacy `R2OK` row, byte-identical to NASM 3.02;
- zero assembler changes, so the risk surface is limited to register data and one rendering branch;
- the disassembler decodes REX2 bytes carrying 8/16-bit EGPR into re-encodable text.

**Negative**

- The acceptance surface widens: `mov r16w, ax` and the like move from "undefined symbol" to
  legal, and the trigger surface of `AS166` (high byte + REX2) extends to more source combinations;
- the register table grows to 276 entries, slightly enlarging the generated table;
- address registers still reject 16-bit EGPR, so `[r16w]`
  errors like NASM, but the text is `AS040` ("16-bit addressing
  is not available in 64-bit mode") rather than "undefined symbol".

## 6. Review triggers

- A later SDM/NASM version changes the names of 8/16-bit EGPR,
  the placement of `0x66` relative to REX2, or the W-bit rule;
- 8/16-bit EGPR need to be used as address registers (which would conflict with long-mode addressing rules);
- the candidate filtering or rendering rules for 8/16-bit REX2 change;
- the APX EVEX/NF shapes of the `bt` family get their own batch.

## 7. Basis

- Gaps: ADR-0187 D4.
- Mechanism: `tools/regs.dat` and
  `tools/gen_cpu_tables.py` (register table),
  `want_size_prefix()` / `emit_gpr_form()` / `build_rex()` in
  `src/lang_asm.c`, `render_reg_apx()` / `render_kind4()` in `src/lang_disasm.c`.
- Width prefix: ADR-0020 D1; REX2:
  ADR-0171, ADR-0177 D2/D5, ADR-0184 D2, ADR-0187 D2.
- Evidence: NASM 3.02 `-f bin` measurements (`temp/nasmprobe/*.asm`, not committed).
