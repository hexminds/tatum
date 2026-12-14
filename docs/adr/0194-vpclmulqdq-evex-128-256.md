---
title: "Complete the EVEX 128/256-bit forms of VPCLMULQDQ"
adr_id: ADR-0194
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0194 Complete the EVEX 128/256-bit forms of VPCLMULQDQ

- **Status**: Accepted (2026-12-02 the user asked to
  "continue development"; scope = this ADR and TC-257)
- **Date**: 2026-12-02
- **Impact (after confirmation)**: `tools/insns.dat`, `src/lang_insn_tables.h` (regenerated),
  `tests/`, `docs/`; only one EVEX data row changes its operand from `zmm` to `vzx`,
  with the encoding spec, capability keys and the VEX row of `pclmulqdq` unchanged
- **Related**: ADR-0121 (the PCLMULQDQ alias family), TC-135 (first
  registration of the EVEX 512-bit `vpclmulqdq`), ADR-0074 (NASM
  dialect), ADR-0026 §6 (table lookup precedes hand-written dispatch)

## 1. Background and problem

`vpclmulqdq` currently registers two forms:

```
vpclmulqdq  vx,vx,vx/mvx,imm8        VEX.NDS.66.0F3A:44/r+ib            avx
vpclmulqdq  zmm,zmm,zmm/m512,imm8    EVEX.NDS.NM.66.0F3A:44/r+ib.TFV   vpclmulqdq+avx512f
```

The EVEX row hard-codes `zmm`, with a comment explaining that this is "to keep 128/256-bit first
matches from landing on this row". The consequence is that the EVEX 128/256-bit forms cannot be encoded:

| Source (`bits 64`) | NASM 3.02 | tatum before |
| --- | --- | --- |
| `vpclmulqdq xmm0, xmm1, xmm2, 3` | `C4 E3 71 44 C2 03` (VEX) | same as NASM (VEX) |
| `{evex} vpclmulqdq xmm0, xmm1, xmm2, 3` | `62 F3 75 08 44 C2 03` | **rejected** |
| `{evex} vpclmulqdq ymm0, ymm1, ymm2, 3` | `62 F3 75 28 44 C2 03` | **rejected** |
| `vpclmulqdq zmm0, zmm1, zmm2, 3` | `62 F3 75 48 44 C2 03` | same as NASM |

The SDM's `VPCLMULQDQ` EVEX form covers 128/256/512 bits; the 128/256-bit forms
need `AVX512VL` while 512 bits needs only `AVX512F`. The sibling VAES already
covers all three widths with a single EVEX row of `vzx,vzx,vzx/mvzx`, relying on
"the VEX row comes first" so that the default 128/256 goes through VEX and the
`{evex}` decorator selects EVEX; `vpclmulqdq`'s modelling is inconsistent with that.

## 2. Decision

**D1 — Change the EVEX row's operands to `vzx,vzx,vzx/mvzx,imm8`.** The
encoding spec stays `EVEX.NDS.NM.66.0F3A:44/r+ib.TFV` and the capability keys
stay `vpclmulqdq+avx512f`. The `AVX512VL` gating for the 128/256-bit widths is
appended automatically by the existing EVEX width check in `lang_asm.c` (`f->kind
== 6 && !f->lig && form_ll(...) < 2`), not declared again in the data row.

**D2 — Row order unchanged: the VEX row stays first.** An undecorated `xmm`/`ymm` input keeps first-matching
the VEX row, with the bytes and the length unchanged; the `{evex}` decorator restricts matching to the EVEX
row, yielding a 128/256-bit EVEX encoding. `zmm` can only match the EVEX row, so its behaviour is unchanged.

**D3 — The disassembler can decode it, but no round-trip promise is added.** After the tables are regenerated
the EVEX 128/256-bit forms decode automatically; the disassembly text equals the VEX version, and reassembling
falls back to VEX by default. This is the boundary already registered in `design-disassembler.md` §8, "one
text maps to two encodings and only the one the default cpu would pick is recognised", and the tests use
`no_rt` to verify decoding only. Making the disassembler emit `{evex}` to preserve byte round-tripping
would require a separate evaluation of its effect on every EVEX short-form text and Golden; this
batch's matrix adds `tc257-*` to pin byte-identity for the `{evex}` three widths and the memory forms.

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Add another EVEX row of `vx,vx,vx/mvx` | Inconsistent with VAES's modelling, and two rows of the same signature under one mnemonic trip the generator's ambiguity check; one `vzx` row already covers three widths. |
| Keep zmm-only and call EVEX 128/256 out of scope | Both NASM and the SDM support it and `{evex}` is a legal encoding; the sibling VAES already supports it, so keeping this is a known gap. |
| Put the EVEX row before the VEX row so the default 128/256 also emits EVEX | Would change existing bytes and instruction lengths, breaking NASM's default choice and every existing Golden; that is not "completing" but "switching encoding". |
| Give the EVEX row an `avx512vl` capability key directly | Would wrongly require VL for the zmm form as well; VL applies only to 128/256 and must be appended dynamically by the width check. |
| Make the disassembler emit `{evex}` for EVEX 128/256 | Would change the decoded text of every EVEX short form and many Goldens, which is a separate text-expressiveness ADR; this batch only completes the assembler acceptance surface, and `no_rt` records the boundary honestly. |

## 4. Consequences

**Positive**

- `{evex} vpclmulqdq`'s 128/256-bit forms are byte-identical to NASM;
- The EVEX modelling matches VAES, with fewer data rows and no new C branch;
- The default VEX bytes are unchanged, so existing sources and Golden are unaffected;
- The aliases `vpclmulhqhqdq` and friends gain the EVEX 128/256 forms through base-instruction dispatch as well.

**Negative**

- Language-visible behaviour grows (only the acceptance surface is added; no old spelling is removed);
- The disassembler can recognise EVEX 128/256, but its text equals the VEX one
  and reassembly will not return to EVEX; existing decoded output is unchanged.

## 5. Review triggers

- The SDM revises the EVEX width or VL requirement of `VPCLMULQDQ`;
- The EVEX modelling of VAES and VPCLMULQDQ diverges;
- The matching rules of the `{evex}` decorator change.

## 6. Grounds

- Status quo: the three `vpclmulqdq` rows (SSE/VEX/EVEX) in `tools/insns.dat` and
  the adjacent comment; the `vzx` EVEX row of VAES as the isomorphic precedent.
- Evidence: NASM 3.02 `-f bin`
  (`%TEMP%/tc257_probe/*.asm`, not committed); bytes in §1.
- Where verified: the TC-045 section of `tests/unit/test_lang_asm.c`,
  the EVEX decoding and round-trip in `tests/unit/test_lang_disasm.c`,
  and the `tc257-*` cases of `tests/compare_nasm/nasm_syntax_matrix.py`.
