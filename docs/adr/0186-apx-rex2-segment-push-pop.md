---
title: "APX batch thirteen: REX2 support for `push`/`pop` of segment registers (fs/gs)"
adr_id: ADR-0186
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0186 APX batch thirteen: REX2 support for `push`/`pop` of segment registers (fs/gs)

- **Status**: Accepted (2026-12-02 the user asked to "continue development"; the
  scope follows item 1 under "Next steps" in
  [`development-status.md`](../development-status.md) and the existing gap in ADR-0185 D5 = D1–D4 of this ADR and TC-248)
- **Date**: 2026-12-02
- **Affected scope (after confirmation)**: `tools/insns.dat`,
  `tools/gen_insn_tables.py`, `src/lang_insn_tables.h`
  (regenerated), `src/lang_asm.c`, `src/lang_disasm.c`, `tests/`, `docs/`
- **Related**: ADR-0185 D5 (gap list), ADR-0181 (REX2 for legacy
  push/pop), ADR-0182 D2/D3 (the M0=1 0F map), ADR-0177 D2/D4 (`R2OK` and
  matching filter), ADR-0017 (push/pop encoding of fs/gs), ADR-0002 (row order)

## 1. Background and problem

ADR-0185 D5 left the segment registers of `push`/`pop` open. Current behaviour:

- `{rex2} push fs` reports `AS105` (the `R2OK` rows of `push` cover only
  gpr16/gpr64/m16/m64, and the `FIXED` segment-register rows have no `r2ok`);
- the disassembler can only fall back to `db` for bytes such as `D5 80 A0`.

NASM 3.02 accepts the REX2 form of fs/gs, and the bytes are exactly "the same
legacy form with the REX2 prefix replaced". es/cs/ss/ds are not encodable in long
mode to begin with, and NASM rejects `{rex2} push es` in both 64-bit and 32-bit modes.

## 2. Upstream basis and measured bytes (NASM 3.02, `-f bin`, `bits 64`)

Payload bit order:
`M0=0x80 | R4=0x40 | X4=0x20 | B4=0x10 | W=0x08 | R3=0x04 | X3=0x02 | B3=0x01`.

| Source | Bytes | Note |
| --- | --- | --- |
| `{rex2} push fs` | `D5 80 A0` | M0=1, W=0 |
| `{rex2} pop fs` | `D5 80 A1` | M0=1, W=0 |
| `{rex2} push gs` | `D5 80 A8` | M0=1, W=0 |
| `{rex2} pop gs` | `D5 80 A9` | M0=1, W=0 |
| `{rex2} push es` | rejected | rejected in both 64-bit and 32-bit mode |

Conclusion: the `FIXED` forms `0F A0/A1/A8/A9` only have their prefix replaced; the 0F map is expressed by
the payload's M0 bit, so `0F` no longer appears in the fixed byte stream; W is always 0 and R/X/B are all 0.

## 3. Decisions

**D1 — mark four rows `R2OK`.**
The encoding specifications of `push fs`/`push gs`/`pop fs`/`pop gs`
become `FIXED.R2OK.0FA0/0FA8/0FA1/0FA9`. The seven rows of es/cs/ss/ds
stay as they are (`n64`, rejected in long mode). The `R2OK` form count
goes 201 → **205**, the total form count stays 3853 and mnemonics stay 1713.

**D2 — the generator extends `R2OK` to a `FIXED` prefix flag.**
`R2OK` joins the prefix set of `ENC_FIXED_RE`, and the FIXED parsing branch sets
`InsnForm.r2ok` accordingly. Validation: the fixed bytes of an `R2OK` row must
start with an opcode and must not start with `0x66`/`0xF2`/`0xF3` or `0x40..0x4F`
(REX) — otherwise the payload's M0 and the "first opcode" decision on the fixed bytes
would be misaligned. The comment on `InsnForm.r2ok` is widened from "kind=4" to "kind=4/2".

**D3 — the assembler adds one REX2 branch to the FIXED emission path.**
The `{rex2}` pre-check and matching filter already guarantee that only an `r2ok`
FIXED form reaches `kind == 2`. The emission order stays "`66` (if any) → `D5` →
payload → fixed bytes": payload = `0x80` (`fix[0] == 0x0F`) or `0x00`, and the
fixed bytes skip the leading `0F`. Both passes use the same code, so lengths agree.

**D4 — the disassembler accepts REX2 in `render_kind2()`.**
`parse_rex2()` already produces `c->rex2`/`c->rex2_payload`/`c->map`, and the
outer candidate filter admits only `f->r2ok`. `render_kind2()` must: allow a
synthesised REX (no longer rejecting on `c->rex >= 0` when `c->rex2`), validate
that the payload is exactly `0x80`/`0x00` against the map from `fixed_split()`, and
prepend `{rex2} ` to the text. The non-REX2 `0F A0` path keeps identical bytes and text.

## 4. Rejected alternatives and reasons

| Alternative | Reason rejected |
| --- | --- |
| Mark es/cs/ss/ds `R2OK` as well | Those four rows are `n64` and already unusable in long mode, and NASM rejects them too; marking them would create an unreachable or illegally accepted surface. |
| Duplicate REX2-specific data rows | Same opcode and same operands, differing only in the prefix; duplication would change the form count and lose row-order reuse (same as ADR-0177 D1). |
| Hand-edit `src/lang_insn_tables.h` | Violates INV-02; generated artefacts may only be regenerated. |
| Keep the disassembler falling back to `db` for these bytes | The assembler already emits them, and falling back to `db` breaks the "output can be re-encoded" round-trip criterion. |
| Treat `R2OK` as a GPR-only flag and invent a separate FIXED flag | The semantics are the same — "this legacy form supports REX2 prefix replacement" — and a second flag would only widen the branching surface in the generator and the C side. |

## 5. Consequences

**Positive**

- The fs/gs forms of `push`/`pop` accept `{rex2}`, so NASM source assembles directly;
- the disassembler decodes `D5 80 A0/A1/A8/A9` into re-encodable text;
- the segment-register gap is closed, leaving only 32-bit EGPR
  addresses and the `bt` family's APX EVEX/NF among the small REX2 shapes.

**Negative**

- `R2OK` widens from "GPR only" to "GPR or FIXED", so the generator and its comments must be
  kept in step; the FIXED `R2OK` also carries the extra "must start with an opcode" validation;
- bytes previously emitted as `db` become instruction text, so
  existing Golden files or tests that registered them must be updated.

## 6. Review triggers

- A later SDM/NASM version changes the REX2 encoding of
  segment-register push/pop or allows REX2 shapes for es/cs/ss/ds;
- 32-bit EGPR addresses under `0x67` or the `bt` family's APX EVEX/NF shapes get their own batch;
- the candidate filtering or rendering rules for bytes such as `D5 80 A0` change.

## 7. Basis

- Gaps: ADR-0185 D5, ADR-0184 D6, ADR-0183 D5.
- Mechanism: the FIXED specification and `R2OK` in
  `tools/insns.dat`; `ENC_FIXED_RE` in
  `tools/gen_insn_tables.py`; `kind == 2` emission in `src/lang_asm.c`;
  `render_kind2()` / `fixed_split()` / `parse_rex2()` in `src/lang_disasm.c`.
- Existing encoding: ADR-0017 (the fs/gs segment
  registers and `0F A0/A8`); the M0=1 0F map: ADR-0182 D2/D3.
- Evidence: NASM 3.02 `-f bin` measurements (`temp/` probes, not committed).
