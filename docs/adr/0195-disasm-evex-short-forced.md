---
title: "The disassembler emits `{evex}` for forced EVEX 128/256-bit forms"
adr_id: ADR-0195
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0195 The disassembler emits `{evex}` for forced EVEX 128/256-bit forms

- **Status**: Accepted (2026-12-02 the user asked to
  "continue development"; scope = this ADR and TC-258)
- **Date**: 2026-12-02
- **Impact (after confirmation)**: `src/lang_disasm.c`, `tests/unit/test_lang_disasm.c`,
  `docs/design-disassembler.md`, `docs/`; `tools/insns.dat`, the
  generated tables, the assembler and any encoding byte are not changed
- **Related**: ADR-0053 (the disassembler and the round-trip criterion),
  ADR-0174 D6 (APX uses `{evex}` to preserve round-tripping), ADR-0194 D3
  (TC-257 registered this boundary), `docs/design-disassembler.md` §7.2 / §8

## 1. Background and problem

The root criterion of disassembly is "the output can be reassembled by tatum into **the same
bytes**" (ADR-0053). The forced EVEX 128/256-bit forms have the same operand signature as the
VEX forms, yet the disassembly text omits `{evex}`, so reassembly falls back to VEX by default:

| Bytes (`bits 64`) | Current text | Reassembled |
| --- | --- | --- |
| `62 F1 6C 08 58 CB` | `vaddps xmm1, xmm2, xmm3` | `C5 E8 58 CB` (VEX, 4 bytes) |
| `62 F3 75 08 44 C2 03` | `vpclmulqdq xmm0, xmm1, xmm2, 0x3` | `C4 E3 71 44 C2 03` (VEX, 6 bytes) |
| `62 F1 6E 08 58 CB` | `vaddss xmm1, xmm2, xmm3` | `C5 EA 58 CB` (VEX, 4 bytes) |

Prefixing the text with `{evex}` makes reassembly byte-identical (measured: `62 F1 6C 08 58 CB`, `62
F3 75 08 44 C2 03` and `62 F1 6E 08 58 CB` all come back unchanged). So this is not a question of
intent but of the disassembly output missing one encoding-selection decorator. TC-257 / ADR-0194 D3
registered the boundary in `design-disassembler.md` §8 and agreed that fixing it needs a separate ADR.

## 2. Decision

**D1 — Write `{evex} ` before the mnemonic when all of the following hold:**

1. the decoded form is EVEX (kind 6) and is not the existing APX map4 branch;
2. `EVEX.aaa == 0`, `EVEX.z == 0`, `EVEX.b == 0` — no mask, zero-merging or
  broadcast/rounding decorator; those decorators already pin reassembly to EVEX;
3. `LL ∈ {0,1}` (128/256); `LL = 2` is 512 bits, which VEX cannot encode, so no decorator is needed;
4. a VEX (kind 0) form with a **compatible operand signature** exists
  under the same mnemonic — compatibility judged conservatively per §3;
5. every operand register number is ≤ 15 — high registers (`xmm16`–`zmm31`) can only be
  EVEX-encoded, so the default reassembly already lands on EVEX and the decorator is unnecessary.

**D2 — "Signature compatible" is judged conservatively, allowing `{evex}` to be written more often than strictly needed.**
Compare `INSN_OP_DESCS` operand by operand: same type family, a vector/GPR width that fits, the same fixed register
code, and — when the operand is actually memory — a VEX descriptor that allows memory. A k destination and a VEX vector
destination belong to different type families, so EVEX-only shapes such as `vcmpps k0, xmm1, xmm2, 0` do not get `{evex}`. The
criterion prefers writing too much (slightly longer text, bytes still correct) over writing too little (round-trip failure).

**D3 — The decision is made at run time from derived data; the generator and
generated tables are not changed.** `first_form` / `n_forms` of `InsnDef` already
give all forms of a mnemonic, so scanning them for a kind 0 row is enough;
no `InsnForm` field is added and `src/lang_insn_tables.h` is not regenerated.

**D4 — Change the 3 `no_rt` cases of TC-257 back to round-trip verification** and
delete the "EVEX 128/256 forced forms" boundary note in `design-disassembler.md`
§8.1. `{evex}` is already a legal source-level spelling, so no new syntax is needed.

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Write `{evex}` for every EVEX 128/256 form | `vcmpps k0, …` and `ymm16+` can only encode as EVEX anyway, so the decorator is pure noise; adding a field to every form would reach the same conclusion. |
| Judge only at mnemonic level ("is there a VEX row") | Would tag k destinations and EVEX-only shapes too, visibly distorting the output; the signature check costs only the number of forms of the same def (single digits). |
| Precompute a `need_evex` field per EVEX row in the generator | Needs generator changes, table regeneration and `--check` for a gain of one linear scan; derived information should not be frozen into generated artefacts (contrary to ADR-0003). |
| Change the assembler to prefer EVEX by default | Would change the bytes and length of default sources, breaking NASM consistency and every existing Golden (same as the rejected item in ADR-0194). |
| Keep the status quo and only document the boundary | TC-257 already registered it once; this batch's goal is to remove it, and registering again would mean admitting that the round-trip criterion fails for EVEX short forms. |

## 4. Consequences

**Positive**

- The undecorated EVEX 128/256-bit forms round-trip again, so `--disasm`
  and the `U` output of `tatum-dbg` can be restored by its own assembler;
- The `{evex}` handling now matches APX (ADR-0174 D6);
- Only the disassembly text changes; assembler behaviour, encoding bytes, data tables and generated artefacts are untouched.

**Negative**

- Some existing expected decode texts and the boundary count in `design-disassembler.md` §8.1 change;
- "Signature compatible" is a conservative judgement, so a few texts
  that could omit `{evex}` write one extra decorator (bytes unaffected);
- It relies on the existing default choice "the VEX row of a mnemonic comes first"; if EVEX rows
  were moved ahead, this rule would only make the text more explicit and produce no wrong bytes.

## 5. Review triggers

- The default selection rule for VEX/EVEX (row order or capability gating) changes;
- A mnemonic is added whose EVEX and VEX forms share a signature but differ semantically;
- The acceptance surface or syntax of the `{evex}` decorator changes;
- The disassembly round-trip criterion changes from "same bytes" to something else.

## 6. Grounds

- Status quo: `render_kind6()` in `src/lang_disasm.c` writes `{evex}` only on
  APX map4; the `enc_evex` filter in `src/lang_asm.c` selects only kind 6 forms.
- Evidence: forward and reverse measurement of the three byte groups above with `tatum --disasm` and `--format
  bin` (2026-12-02, temporary directory, not committed); the `{evex}` reassembly bytes match the SDM encoding.
- Where verified: the EVEX decoding and round-trip cases of
  `tests/unit/test_lang_disasm.c` (including the 3 TC-257 cases turned back on)
  and the existing `tc257-*` cases of `tests/compare_nasm/nasm_syntax_matrix.py`.
