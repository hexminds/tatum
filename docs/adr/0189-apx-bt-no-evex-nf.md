---
title: "APX batch sixteen: the `bt` family has no EVEX/NF shapes (closing a gap)"
adr_id: ADR-0189
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0189 APX batch sixteen: the `bt` family has no EVEX/NF shapes (closing a gap)

- **Status**: Accepted (2026-12-02 the user asked to "continue
  development"; the object being disproved is "the APX EVEX/NF shapes of
  the `bt` family" as recorded in ADR-0183 D5, ADR-0185 D5, ADR-0187 D4 and
  the "not started" list of [`development-status.md`](../development-status.md))
- **Date**: 2026-12-02
- **Affected scope (after confirmation)**: the ADR index, `tests/`, `docs/`;
  `tools/insns.dat`, `tools/regs.dat`, `src/` and every generated artefact are **not** changed
- **Related**: ADR-0185 D5 (REX2 expansion for the `bt` family), ADR-0183 D5,
  ADR-0187 D4, ADR-0177 D6 (the acceptance surface is limited to `R2OK` rows)

## 1. Background and problem

ADR-0183 / ADR-0185 / ADR-0187 listed "the APX EVEX/NF shapes of the `bt` family" among the
gaps, and `development-status.md` carried it as "not started" together with the requirement to
"take the SDM as authoritative and define a byte-level criterion". That gap never had evidence
behind it: NASM 3.02 rejects `{evex} bt`, and the project has no bytes that could be checked against it.

This batch first answers a prerequisite question: **does this shape exist at all?** If
it does not, keeping it on "Next steps" will keep generating fake work and will leave
the suspicion of "inconsistent with this repo's rejection behaviour" impossible to settle.

## 2. Upstream basis

**Source**: Intel® Advanced Performance Extensions (Intel® APX)
Architecture Specification, Document Number **355828-007US**,
Revision **7.0** (July 2025). Downloaded locally and converted to
text (`pdftotext -layout`, used for searching only and not committed).

1. **§3.1.5 List of EVEX-Promoted Intel® APX Instructions** (from p. 62)
  lists every EVEX-promoted instruction and states that "the following table
  lists **all** EVEX-promoted Intel APX instructions". The header explains
  `FROM` / `ND` / `NF` / `PP` / `OPC` / `REG` / `MOD` / `ICLASS` / `OPERANDS`.
2. Searching the `ICLASS` column of that table finds no `BT`, `BTS`, `BTR` or `BTC`.
3. A case-insensitive whole-word search of the full text for
  `\bbt\b`, `\bbts\b`, `\bbtr\b`, `\bbtc\b`, `0F A3`, `0F AB`,
  `0F B3`, `0F BB` and `Bit Test` yields **zero hits** in every case.
4. NASM 3.02 (`-f bin`, `bits 64`) reports a
  `parser: instruction expected`-class error for `{evex} bt rax, rbx`, so it does not accept the shape either.

Conclusion: APX provides EVEX promotion (including ND/NF and the rest) only for a
**fixed list** of legacy instructions, and `bt`/`bts`/`btr`/`btc` are not on it. The only
APX support for the `bt` family is the REX2 path (already implemented and verified in ADR-0185).

## 3. Decisions

**D1 — confirm that no APX EVEX/NF shape exists for the `bt` family.**
This repo adds no `insns.dat` row, no EVEX encoding kind, and no
`{evex}` / `{nf}` acceptance surface for `bt`/`bts`/`btr`/`btc`.

**D2 — keep the current rejection behaviour.** `{evex} bt …`,
`bt {nf} …` and `{nf} bt …` continue to be rejected with `AS266`
("`'{evex}'` requires an EVEX-encoded form of `'bt'`"), and `{rex2} bt …`
continues to encode through the REX2 rows of ADR-0185. This batch changes no source code.

**D3 — close the gap.** The "APX EVEX/NF shapes of the `bt` family" entries in
ADR-0183 D5, ADR-0185 D5, ADR-0187 D4 and the "not started" list of
`development-status.md` are superseded by this ADR; the gap lists in `syntax-v0.1.md` §9.7 and
`design-insn-tables.md` drop that item and say "the `bt` family is REX2 only (ADR-0189)" instead.

**D4 — lock it with tests.** Add negative cases to `test_lang_asm` and `tc251-*` cases
to the NASM comparison matrix (`nasm_err`: both sides reject). This does not implement
new behaviour; it prevents a baseless acceptance surface from being added in the future.

## 4. Rejected alternatives and reasons

| Alternative | Reason rejected |
| --- | --- |
| Wait for NASM to support it, following NASM's `{evex}` rejection message | The specification already gives the complete promotion list; waiting for a shape that will never appear is pointless. |
| Invent a "quasi-EVEX" `bt` encoding of our own | There is no architectural basis; the output could not execute on hardware, violating "implement per the SDM/specification" and INV-03. |
| Keep the gap but downgrade it from "not started" to "not doing", without an ADR | The gap spans three Accepted ADRs, so it must be superseded by a new decision record; otherwise INV-01 cannot be closed. |
| Also push unmarked rows such as `xchg` into this batch | Unrelated to this batch's "disprove and lock the rejection"; it would widen the scope into acceptance-surface design. |

## 5. Consequences

**Positive**

- "The `bt` family APX EVEX/NF" disappears from the to-do list,
  and status / syntax / design now agree with the specification;
- the rejection behaviour is double-guarded by unit tests and the comparison matrix, so it will not be mistaken for a gap again;
- zero code changes and zero generated-artefact changes, so the regression surface is minimal.

**Negative**

- If a future APX revision really does add the `bt` family, a new ADR and
  byte-level criteria will be needed; the review triggers of this ADR already say so.

## 6. Review triggers

- A new revision of the Intel APX specification
  adds `BT`/`BTS`/`BTR`/`BTC` to the EVEX-promoted list;
- NASM / iced-x86 start accepting the corresponding `{evex}` form;
- this repo changes the criterion for extending the EVEX promotion list (for example, switching to SDM volume 2 instruction by instruction).

## 7. Basis

- Evidence: Intel APX Architecture Specification, 355828-007US Rev 7.0, §3.1.5
  (from p. 62) and the full-text searches (local `temp/apx-spec.txt`, not committed).
- Current state: the REX2 byte table of ADR-0185; this repo's `AS266`
  rejection path (the explicit-prefix conflict check in `src/lang_asm.c`).
- Objects being closed: ADR-0183 D5, ADR-0185 D5, ADR-0187 D4.
