---
title: "Scalar `vgetexpss`/`vgetexpsd` become the SDM three-operand NDS"
adr_id: ADR-0192
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0192 Scalar `vgetexpss`/`vgetexpsd` become the SDM three-operand NDS

- **Status**: Accepted (2026-12-02 the user asked to "continue development"; scope
  = D1–D4 of this ADR and TC-255; supersedes the part of ADR-0146 D4 that says
  "the two-operand convention of the existing `vgetexpss/sd` stays unchanged")
- **Date**: 2026-12-02
- **Impact (after confirmation)**: `tools/insns.dat`, `tools/xref_access.dat`,
  `src/lang_insn_tables.h` (regenerated), `tests/`, `docs/`; the operand signature and encoding
  of two existing data rows change (the old two-operand spelling no longer produces bytes)
- **Related**: ADR-0146 D4 (`vgetexpsh` as three-operand; the old two rows evaluated
  separately), ADR-0048 (AVX-512 gap-fill, first registration of `vgetexpss/sd`), ADR-0065
  D2 (xref access classification), ADR-0074 §4.2 (NASM acceptance-surface differences)

## 1. Background and problem

`vgetexpss`/`vgetexpsd` were first registered in TC-048 and modelled as **two-operand** instructions:

```
vgetexpss   xmm,xmm/m32   EVEX.LIG.SAE.66.0F38:43/r.T4
vgetexpsd   xmm,xmm/m64   EVEX.LIG.W.SAE.66.0F38:43/r.T8
```

That is, EVEX.vvvv is kept and the source text names only the destination and the source. `syntax-v0.1.md` §9.7 took this
convention as evidence that "this implementation follows the SDM", and it was registered in `comparison/nasm-gap-analysis`
§7 as a difference from NASM. When ADR-0146 D4 reviewed `vgetexpsh` it found that both the SDM and NASM use
three operands, but the two old rows were left as "an already-registered deviation, to be evaluated separately".

This batch's measurements confirm that the old convention is **wrong modelling**, not a deliberate dialect choice:

| Source (`bits 64`) | tatum before | NASM 3.02 |
| --- | --- | --- |
| `vgetexpss xmm0, xmm1, xmm2` | `AS081` (expects 2) | `62 F2 75 08 43 C2` |
| `vgetexpsd xmm3, xmm4, xmm5` | `AS081` (expects 2) | `62 F2 DD 08 43 DD` |
| `vgetexpss xmm0, xmm1` | `62 F2 7D 08 43 C1` | rejected (`invalid combination`) |
| `vgetexpsd xmm0, xmm1` | `62 F2 FD 08 43 C1` | rejected |

The SDM's `VGETEXPSS` is `xmm1, xmm2, xmm3/m32` with `EVEX.NDS.128.66.0F38.W0 43
/r`; `VGETEXPSD` adds W1 and is NDS as well. The old bytes carry vvvv = 1111, which
decodes as source register 0 under NDS: `62 F2 7D 08 43 C1` is decoded by iced-x86 as
`vgetexpss xmm0, xmm0, xmm1`. In other words, the old implementation was only right when
`xmm0` happened to be the expected source register; in every other case it **silently
computed a different operand** — an encoding bug, not a legal variant that "keeps vvvv".

## 2. Evidence

- **SDM**: the operand tables of `VGETEXPSS`/`VGETEXPSD` are both `xmm1,
  xmm2, xmm3/m32|m64`, the encoding carries `NDS`, and the tuple is `T4`/`T8`.
- **NASM 3.02 (`-f bin`, `bits 64`)**: the four three-operand cases give the bytes
  in the table above; the memory forms `vgetexpss xmm0, xmm1, dword [rax]` = `62
  F2 75 08 43 00` and `vgetexpsd xmm3, xmm4, qword [rax]` = `62 F2 DD 08 43 18`;
  two-operand spellings are always `invalid combination of opcode and operands`.
- **iced-x86**: `62 F2 7D 08 43 C1` → `vgetexpss xmm0, xmm0, xmm1`; `62 F2
  75 08 43 C2` → `vgetexpss xmm0, xmm1, xmm2`. The first proves that the old
  byte is not "no third operand" but "the third operand happens to be xmm0".

## 3. Decision

**D1 — Change both data rows to three-operand NDS and mark them NOOPT.** The operand
tables become `xmm,xmm,xmm/m32` / `xmm,xmm,xmm/m64`, and the encoding specs become
`EVEX.NDS.LIG.SAE.NOOPT.66.0F38:43/r.T4` and `EVEX.NDS.LIG.W.SAE.NOOPT.66.0F38:43/r.T8`.
The other fields (capability key `avx512f`, tuple, SAE) are unchanged; `vgetexpsh` already
has the same shape and serves as the reference. `NOOPT` turns off the NASM dialect's "omit
the middle operand" expansion — that expansion generalises on whether `role` is non-zero,
so without the mark `--syntax nasm` would quietly pad `vgetexpss xmm0, xmm1` into `xmm0,
xmm0, xmm1`, while NASM explicitly rejects the two-operand form of this instruction.

**D2 — Reject the old two-operand spelling.** Consistent with NASM/SDM, no compatibility alias is kept. The
two-operand spelling falls into the existing operand-count diagnostic (`AS081`), with no new diagnostic code.

**D3 — Change the xref class to `- - r`.** The second operand is an NDS
register source and can never be memory; the third operand is the position
that can access memory. Consistent with the `- - r` of `vgetexpsh`.

**D4 — The disassembler follows the data row automatically.** The old byte streams still decode
and round-trip: `62 F2 7D 08 43 C1` renders as `vgetexpss xmm0, xmm0, xmm1` and reassembles to the
same bytes. No hand-editing of generated tables; `src/lang_insn_tables.h` is merely regenerated.

## 4. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Keep two operands as a compatibility alias while also accepting three | The two-operand bytes semantically depend on vvvv=0, so a user writing `xmm1` gets `xmm0`; keeping it would fossilise silent wrong code into the contract. Neither the SDM nor NASM accepts it either. |
| Change only the assembler acceptance surface and leave the data rows two-operand | The encoding path must know that the second operand goes into vvvv; without changing the data rows NDS cannot be expressed, and only another hard-coded path could, which violates INV-03. |
| Add a three-operand row and keep the old row behind it | Two rows with different signatures under one mnemonic means default matching hits the old row first and the three-operand spelling is still rejected; disassembly would also be ambiguous. |
| Add a deprecation warning to the two-operand spelling | That spelling never had legal semantics (except the xmm0 coincidence), so it is not existing user code to migrate; a new warning code would widen the user-visible interface for nothing. |

## 5. Consequences

**Positive**

- The two instructions agree with the SDM/NASM three-operand convention and no
  longer produce the wrong code that silently replaces the source register with xmm0;
- They can be compared byte-for-byte with NASM, closing the
  known deviation row in `comparison/nasm-gap-analysis` §7;
- No new mnemonic, capability key, type word, diagnostic code or encoding kind;
  the change touches only two data rows, two xref entries and the generated table.

**Negative**

- The old two-operand spelling changes from accepted to rejected, a language-visible
  behaviour change (already handled via an ADR and task card under L2);
- The old wording in manuals and docs that "the scalar `vgetexp*` forms take two operands" must be
  updated; `vreduce*`/`vrndscale*` are still two-operand and cannot be generalised along with them.

## 6. Review triggers

- The SDM revises the operand tables or NDS attribute of `VGETEXPSS`/`VGETEXPSD`;
- NASM changes the two/three-operand acceptance surface or the bytes;
- `vreduce*`/`vrndscale*` in the same family also need their operand convention rechecked;
- The disassembler's rendering rule for vvvv=0 is adjusted (it affects the text of old bytes).

## 7. Grounds

- Status quo: the two `vgetexpss`/`vgetexpsd` rows in `tools/insns.dat`,
  the two matching entries in `tools/xref_access.dat`,
  and the TC-048 cases in `tests/unit/test_lang_asm.c`.
- Evidence: NASM 3.02 `-f bin` (`temp/tc255/*.asm`, not committed)
  and iced-x86 1.22 readback; the bytes are in §1 and §2.
- Objects closed: "the two-operand convention and bytes of the old `vgetexpss`/`vgetexpsd` stay
  unchanged" in ADR-0146 D4, the matching row in `comparison/nasm-gap-analysis` §7, and the
  "scalar two-operand convention" row among the unfinished items of `development-status.md`.
