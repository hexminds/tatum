---
title: "NASM dialect: the k-destination forms of `vcmpeq_oq*` (closing an acceptance gap)"
adr_id: ADR-0191
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0191 NASM dialect: the k-destination forms of `vcmpeq_oq*` (closing an acceptance gap)

- **Status**: Accepted (2026-12-02 the user asked to "continue development"; scope = D1–D4 of this ADR and
  TC-254; supersedes both the `eq_oq` exclusion note in ADR-0118 D3 and the matching row in ADR-0074 §4.2)
- **Date**: 2026-12-02
- **Impact (after confirmation)**: `src/lang_asm.c`, `tests/`, `docs/`; **unchanged**:
  `tools/insns.dat`, `tools/regs.dat`, any generated table and any existing encoding byte
- **Related**: ADR-0118 D3 (the whole `eq_oq` family stays out of the table and is registered as an acceptance gap),
  ADR-0074 §4.2 (how the deviation list is written), ADR-0115 (acceptance-surface differences recorded one by one)

## 1. Background and problem

The predicate-compare aliases (ADR-0118) put 45 of the 46 tokens except
`eq_oq` into `CMP_PRED_TOKENS`, on the grounds that `eq_oq`'s VEX form (xmm/ymm
destination) is rejected by NASM 3.02, so tatum rejecting it too would be
enough to align. But NASM also accepts its **k-destination (EVEX)** form:

| Source (`bits 64`, `--syntax nasm`) | tatum before | NASM 3.02 |
| --- | --- | --- |
| `vcmpeq_oqps k1, xmm0, xmm1` | `AS121` | `62 F1 7C 08 C2 C9 00` |
| `vcmpeq_oqps k1, ymm0, ymm1` | `AS121` | `62 F1 7C 28 C2 C9 00` |
| `vcmpeq_oqpd k2, zmm0, zmm1` | `AS121` | `62 F1 FD 48 C2 D1 00` |
| `vcmpeq_oqss k1, xmm0, xmm1` | `AS121` | `62 F1 7E 08 C2 C9 00` |
| `vcmpeq_oqsd k3, xmm0, xmm1` | `AS121` | `62 F1 FF 08 C2 D9 00` |
| `vcmpeq_oqps xmm0, xmm1, xmm2` (VEX) | `AS121` | rejected (`invalid combination of opcode and operands`) |

The k-destination forms of the other 45 tokens have long been available automatically with the EVEX form
of the base `vcmpps` (ADR-0118 §1 fact 4), so this is an acceptance gap for **only 4 names**, not an
encoding-capability gap. The gap was registered in ADR-0118 D3 and ADR-0074 §4.2 and stayed open for a long time.

## 2. Evidence

**NASM 3.02 (`-f bin`, `bits 64`)**:

1. the k-destination forms are accepted, with the encodings of the §1 table; all four types (`ps`/`pd`/`ss`/`sd`) agree;
2. the VEX three-operand form is rejected: `error:
  invalid combination of opcode and operands`;
3. the operand count is fixed at 3: both `vcmpeq_oqps k1, xmm1` (middle operand omitted) and
  `vcmpeq_oqps k1, xmm0, xmm1, 0` (explicit immediate) are rejected with the same error.

**This repo measured before the change** (`tatum --syntax nasm`, `bits 64`): all five k-destination
spellings above report `AS121 unsupported instruction` (`eq_oq` is not in the predicate table).

So what this alias needs is exactly one **acceptance-surface constraint**, "accept a k destination only"; the
encoding can still take the EVEX form of the base `vcmpps`, and no new encoding path or data-table row is needed.

## 3. Decision

**D1 — Put `eq_oq` in the predicate table with a k-only flag.**
Add `CMP_TOK_KONLY` (alongside `CMP_TOK_VEX`) and register
`{"eq_oq", 0, CMP_TOK_VEX | CMP_TOK_KONLY}`. It does not
set `CMP_TOK_LEGACY`, so the legacy SSE `cmpeq_oqps` stays
unavailable (consistent with the existing eight short names).

**D2 — Add `k_only` to `InsnAlias`.** `cmp_alias_parse()` sets it
from the token's `CMP_TOK_KONLY`; `pclmul_alias_parse()` sets it
explicitly to `false`. Only `eq_oq` is true in the alias table.

**D3 — Validate the k destination at dispatch.** After an alias hits and before
the imm8 is injected: if `ca.k_only`, require exactly 3 operands and that the
first is a mask register (the same criterion as `OPK_KREG`: `OP_REG`, `width
== 0`, not `mmx`, not `tmm`, `code <= 7`); when that fails, still report the
existing `AS121 unsupported instruction`. This keeps the VEX form (xmm/ymm
destination) rejected exactly as before, without a new diagnostic code or text.

**D4 — Close the gap.** The k-destination forms of `eq_oq` close with this ADR: the "whole `eq_oq`
family stays out of the table" note in ADR-0118 D3 and the matching row in ADR-0074 §4.2 are superseded,
and `syntax-v0.1.md`, `design-insn-tables.md`, `development-status.md` are synced. The encoding reuses
the EVEX form of the base `vcmpps`; `insns.dat`, the generator and the disassembler are untouched.

## 4. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Give `eq_oq` only `CMP_TOK_VEX` and treat it like the other 45 tokens | Would accept VEX spellings such as `vcmpeq_oqps xmm0, xmm1, xmm2`, which NASM rejects; that silently widens the acceptance surface. |
| Build a separate static alias table for the 4 k-destination names | Forks from the parsing entry point of ADR-0118 while still needing a destination-class check at dispatch; one more table only adds another drift point. |
| Add an "implicit immediate + k destination" form in `insns.dat` | Same rejection reason as ADR-0116/0118: widening the encoding spec for an alias touches every form and adds ambiguity to disassembly. |
| Make k-only hold only under `--syntax=nasm` | The k-destination forms of the other 45 tokens work in both dialects; gating only `eq_oq` by dialect would make one family's acceptance surface flap with the dialect, with no semantic basis. |
| Report a new dedicated diagnostic for the VEX destination (e.g. "mask destination only") | Would need a new diagnostic code and text, Golden and docs, while NASM merely rejects generically; keeping the existing `AS121` avoids widening the user-visible interface. |

## 5. Consequences

**Positive**

- The k-destination forms of the 4 `vcmpeq_oq*` names are byte-identical
  to NASM, closing the known acceptance gap in ADR-0118 D3;
- No data table, generated table or existing encoding byte changes;
  the regression surface is one conditional branch in alias dispatch;
- The VEX-form rejection behaviour and diagnostic code are unchanged (still `AS121`), and no new code is introduced.

**Negative**

- The predicate table now holds its first token whose acceptance surface depends on the destination register class,
  and the parse result grows a `k_only` field, so adding a similar token later must consider this branch too;
- The k-destination form's operand count is fixed at 3; the NASM spelling that omits
  the middle operand (`vcmpeq_oqps k1, xmm1`) is rejected as NASM rejects it, but this
  repo reports an operand-count mismatch rather than NASM's `invalid combination`;
- The tatum dialect gains this k-destination form as well (consistent with the other 45
  tokens), a language-visible behaviour change handled via an ADR and task card under L2.

## 6. Review triggers

- The EVEX form or the predicate-immediate semantics of the base `vcmpps` change;
- A later NASM version accepts the VEX form of `vcmpeq_oq*`;
- The predicate alias table gains another "k destination only" token
  and `k_only` must grow into a more general operand-class constraint;
- The `OPK_KREG` mask-register criterion is adjusted.

## 7. Grounds

- Status quo: `CMP_PRED_TOKENS`, `cmp_alias_parse()` and the k-destination check
  at alias dispatch in `src/lang_asm.c`; the mask-register criterion of `OPK_KREG`.
- Evidence: NASM 3.02 `-f bin` (`temp/tc254/*.asm`, not committed) gives
  the §1 bytes for the five k-destination spellings and reports `invalid
  combination of opcode and operands` for the VEX form and for the two wrong
  operand counts; before the change this repo reported `AS121` for all of them.
- Objects closed: the `eq_oq` exclusion note in ADR-0118 D3 and the
  "k-destination form of `vcmpeq_oq{ps,pd,ss,sd}`" row in ADR-0074 §4.2.
