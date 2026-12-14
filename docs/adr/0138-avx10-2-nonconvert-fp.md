---
title: P20 Batch 18: AVX10.2 floating-point non-conversion items
adr_id: ADR-0138
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0138 P20 Batch 18: AVX10.2 floating-point non-conversion items

- **Status**: Accepted (2026-11-30, user confirmed "proceed as planned": 42 mnemonics / 76 forms, all gated by `avx10-2`, no new capability keys)
- **Date**: 2026-11-30
- **Scope**: `tools/insns.dat` (76 forms), `tools/xref_access.dat` (42 entries), `src/lang_insn_tables.h` (regenerated), `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`, `.ai/bug-log.md`, audit report, `.ai/sessions/`
- **Related**: ADR-0115 D5 (candidate gap-fill requires a separate ADR/TC), ADR-0133 (EVEX map 5/6 and `m16bcst`), ADR-0134 (the `$group` writing of FP16 FMA and `BC32`), ADR-0136 (the `avx10-1`/`avx10-2` keys and the AVX10.2 criteria), ADR-0137 (BF16 conversion)

## 1. Background and problem

The first seventeen P20 batches have filled in AVX512-FP16's arithmetic/conversion/FMA, AVX512-BF16 conversion and AVX-NE-CONVERT, and AVX10.1/10.2's FP8 and saturating integer conversion. Both the audit candidates and NASM 3.02's manual Appendix F show that AVX10.2 still has a whole block of **floating-point non-conversion** instructions, all rejected by tatum:

1. **BF16 instructions** (NASM manual F.1.108, 30 mnemonics): binary arithmetic `vaddbf16`/`vsubbf16`/`vmulbf16`/`vdivbf16`/`vmaxbf16`/ `vminbf16`, `vminmaxbf16`, unary `vsqrtbf16`/`vgetexpbf16`/ `vrcpbf16`/`vrsqrtbf16`, the imm8-taking `vgetmantbf16`/ `vreducebf16`/`vrndscalebf16`, `vscalefbf16`, k-destination `vfpclassbf16`/`vcmpbf16`, scalar `vcomisbf16`, and 12 `vfmadd{132,213,231}bf16`/`vfmsub*`/`vfnmadd*`/`vfnmsub*`.
2. **VCOMX/VUCOMX** (F.1.109, 6 mnemonics): `vcomxss`/`vcomxsd`/ `vcomxsh` and `vucomx*`, scalar, no mask, may carry `{sae}`.
3. **VMINMAX** (F.1.112, 6 mnemonics / 9 forms): `vminmaxps`/`pd`/`ph`/ `ss`/`sd`/`sh`, two-source + imm8, the packed 512-bit and scalar forms may carry `{sae}`.

This batch does **not** do the other families that also belong to AVX10.2: the integer VNNI and media family (`vdpdphps`, `vmpsadbw`, 12 `vpdpb*`), zero-extending partial vector copy (`vmovd`/`vmovw`); nor the AVX512-FP16 leftovers `vcomish`/`vucomish`/ `vreduceph`/`vrndscaleph`/`vgetexpph` etc. (not AVX10.2), nor AVX512BMM's `vbitrev`. Each of these opens a separate ADR/TC.

NASM 3.02 measured baseline (`bits 64`, register forms):

| Source | Bytes | EVEX fields |
| --- | --- | --- |
| `vaddbf16 zmm0, zmm1, zmm2` | `62 F5 75 48 58 C2` | `NDS.66.M5.W0 58 /r` |
| `vsubbf16 zmm0, zmm1, zmm2` | `62 F5 75 48 5C C2` | `NDS.66.M5.W0 5C /r` |
| `vmulbf16 zmm0, zmm1, zmm2` | `62 F5 75 48 59 C2` | `NDS.66.M5.W0 59 /r` |
| `vdivbf16 zmm0, zmm1, zmm2` | `62 F5 75 48 5E C2` | `NDS.66.M5.W0 5E /r` |
| `vmaxbf16 zmm0, zmm1, zmm2` | `62 F5 75 48 5F C2` | `NDS.66.M5.W0 5F /r` |
| `vminbf16 zmm0, zmm1, zmm2` | `62 F5 75 48 5D C2` | `NDS.66.M5.W0 5D /r` |
| `vsqrtbf16 zmm0, zmm1` | `62 F5 7D 48 51 C1` | `66.M5.W0 51 /r` |
| `vminmaxbf16 zmm0, zmm1, zmm2, 1` | `62 F3 77 48 52 C2 01` | `NDS.F2.0F3A.W0 52 /r ib` |
| `vscalefbf16 zmm0, zmm1, zmm2` | `62 F6 74 48 2C C2` | `NDS.NP.M6.W0 2C /r` |
| `vgetexpbf16 zmm0, zmm1` | `62 F6 7C 48 42 C1` | `NP.M6.W0 42 /r` |
| `vgetmantbf16 zmm0, zmm1, 1` | `62 F3 7F 48 26 C1 01` | `F2.0F3A.W0 26 /r ib` |
| `vrcpbf16 zmm0, zmm1` | `62 F6 7C 48 4C C1` | `NP.M6.W0 4C /r` |
| `vrsqrtbf16 zmm0, zmm1` | `62 F6 7C 48 4E C1` | `NP.M6.W0 4E /r` |
| `vreducebf16 zmm0, zmm1, 1` | `62 F3 7F 48 56 C1 01` | `F2.0F3A.W0 56 /r ib` |
| `vrndscalebf16 zmm0, zmm1, 1` | `62 F3 7F 48 08 C1 01` | `F2.0F3A.W0 08 /r ib` |
| `vfpclassbf16 k1, zmm0, 1` | `62 F3 7F 48 66 C8 01` | `F2.0F3A.W0 66 /r ib` |
| `vcmpbf16 k1, zmm0, zmm1, 0` | `62 F3 7F 48 C2 C9 00` | `NDS.F2.0F3A.W0 C2 /r ib` |
| `vcomisbf16 xmm0, xmm1` | `62 F5 7D 08 2F C1` | `LIG.NM.66.M5.W0 2F /r` |
| `vfmadd132bf16 zmm0, zmm1, zmm2` | `62 F6 75 48 98 C2` | `NDS.NP.M6.W0 98 /r` |
| `vminmaxps zmm0, zmm1, zmm2, 1` | `62 F3 75 48 52 C2 01` | `NDS.66.0F3A.W0 52 /r ib` |
| `vminmaxpd zmm0, zmm1, zmm2, 1` | `62 F3 F5 48 52 C2 01` | `NDS.W.66.0F3A 52 /r ib` |
| `vminmaxph zmm0, zmm1, zmm2, 1` | `62 F3 74 48 52 C2 01` | `NDS.NP.0F3A.W0 52 /r ib` |
| `vminmaxss xmm0, xmm1, xmm2, 1` | `62 F3 75 08 53 C2 01` | `NDS.LIG.66.0F3A.W0 53 /r ib` |
| `vminmaxsd xmm0, xmm1, xmm2, 1` | `62 F3 F5 08 53 C2 01` | `NDS.W.LIG.66.0F3A 53 /r ib` |
| `vminmaxsh xmm0, xmm1, xmm2, 1` | `62 F3 74 08 53 C2 01` | `NDS.LIG.NP.0F3A.W0 53 /r ib` |
| `vcomxss xmm0, xmm1` | `62 F1 7E 08 2F C1` | `LIG.NM.F3.0F.W0 2F /r` |
| `vucomxss xmm0, xmm1` | `62 F1 7E 08 2E C1` | `LIG.NM.F3.0F.W0 2E /r` |
| `vcomxsd xmm0, xmm1` | `62 F1 FF 08 2F C1` | `W.LIG.NM.F2.0F 2F /r` |
| `vucomxsd xmm0, xmm1` | `62 F1 FF 08 2E C1` | `W.LIG.NM.F2.0F 2E /r` |
| `vcomxsh xmm0, xmm1` | `62 F5 7E 08 2F C1` | `LIG.NM.F3.M5.W0 2F /r` |
| `vucomxsh xmm0, xmm1` | `62 F5 7E 08 2E C1` | `LIG.NM.F3.M5.W0 2E /r` |

Key measured conclusions:

- **The entire BF16 family rejects ER/SAE** (NASM reports `unsupported mode decorator` for any `{sae}`/`{rn-sae}`), but accepts `{k}{z}` and `{1to8}`/`{1to16}`/`{1to32}` broadcast; the broadcast element is **16-bit**.
- **VMINMAX only accepts bare `{sae}`** (not `{rn-sae}`): only the 512-bit packed forms may carry it, the scalar `.LIG.` forms are not width-limited; broadcast forms cannot be used with `{sae}`. BF16's `vminmaxbf16` does not accept `{sae}`.
- **VCOMX/VUCOMX are two-operand, no mask**, `{sae}` only allows a register source; `ss` uses `F3`, `sd` uses `F2+W1`, `sh` uses `F3+M5` — not the same encoding as AVX512-FP16's `vcomish` (`NP`).
- The two-operand shorthand like `vaddbf16 xmm0, xmm1` is not accepted by NASM; tatum's `--syntax nasm` already has the existing "omit the middle to take the destination" behavior for NDS forms, so this batch registers no extra data row and does not change the matching logic.
- **iced-x86 1.22 decodes all the above bytes as `(bad)`** (same as ADR-0136), so this batch has no second baseline; byte-for-byte takes NASM 3.02 + SDM field/tuple rules as the basis.
- NASM 3.02 still compresses the disp8 of **16-bit scalar and 16-bit broadcast** at a 4-byte scale (`vaddbf16 zmm0, zmm1, [rax+0x08]{1to32}` encodes disp8=02, while the SDM/tuple rule should be 04). This is BUG-040's same-source defect on AVX10.2; this batch uses `.T2` per the SDM, and records a new BUG-042.

## 2. Decision

### D1 Scope and gating: 42 mnemonics / 76 forms, all `avx10-2`

- Reuse the existing capability key `avx10-2` (parent `avx10-1` → `avx512f,avx512vl`): this batch is all AVX10.2-new instructions, not attached to `avx512bf16`/`avx512fp16`, and no new capability key. `[isa]` stays **74**, `tools/cpus.dat` unchanged.
- No new CPU model preset: the model table has no verified AVX10.2 model, users explicitly write `cpu avx10-2` to enable it; `cpu sapphirerapids` must not encode any instruction in this batch.
- No new type word, `BC` mark, diagnostic code, or encoder/disassembler core logic.

### D2 Data-row overview table

All W0, allow `{k}{z}`, no ER/SAE unless noted; `TFV` means the full-vector tuple (16/32/64 bytes following L), `T2/T4/T8` are element widths.

| Group | Mnemonic | Operands | Encoding | Broadcast tuple |
| --- | --- | --- | --- | --- |
| BF16 binary | `vaddbf16` `vsubbf16` `vmulbf16` `vdivbf16` `vmaxbf16` `vminbf16` | `vzx,vzx,vzx/mvzx` + `vzx,vzx,m16bcst` | `NDS.66.M5:58/5C/59/5E/5F/5D` | T2 |
| BF16 MINMAX | `vminmaxbf16` | `vzx,vzx,vzx/mvzx,imm8` + `vzx,vzx,m16bcst,imm8` | `NDS.F2.0F3A:52` | T2 |
| BF16 unary | `vsqrtbf16` | `vzx,vzx/mvzx` + `vzx,m16bcst` | `66.M5:51` | T2 |
| | `vgetexpbf16` | same as left | `NP.M6:42` | T2 |
| | `vrcpbf16` | same as left | `NP.M6:4C` | T2 |
| | `vrsqrtbf16` | same as left | `NP.M6:4E` | T2 |
| BF16 imm8 | `vgetmantbf16` | `vzx,vzx/mvzx,imm8` + `vzx,m16bcst,imm8` | `F2.0F3A:26` | T2 |
| | `vreducebf16` | same as left | `F2.0F3A:56` | T2 |
| | `vrndscalebf16` | same as left | `F2.0F3A:08` | T2 |
| BF16 three-source | `vscalefbf16` | `vzx,vzx,vzx/mvzx` + `vzx,vzx,m16bcst` | `NDS.NP.M6:2C` | T2 |
| BF16 k-destination | `vcmpbf16` | `k,vzx,vzx/mvzx,imm8` + `k,vzx,m16bcst,imm8` | `NDS.F2.0F3A:C2` | T2 |
| | `vfpclassbf16` | `k,vzx/mvzx,imm8`; broadcast split by width into `L2/BC32`, `L1/BC16`, `L0/BC8` | `F2.0F3A:66` | T2 |
| BF16 scalar compare | `vcomisbf16` | `xmm,xmm/m16` | `LIG.NM.66.M5:2F` | T2 |
| BF16 FMA | 12 `v{f,fn}m{add,sub}{132,213,231}bf16` | `vzx,vzx,vzx/mvzx` + `vzx,vzx,m16bcst` | `NDS.NP.M6:98/A8/B8` (add), `9A/AA/BA` (sub), `9C/AC/BC` (nmadd), `9E/AE/BE` (nmsub) | T2 |
| MINMAX packed | `vminmaxps` | `vzx,vzx,vzx/mvzx,imm8` + `vzx,vzx,m32bcst,imm8` | `NDS.SAE.66.0F3A:52` | T4 |
| | `vminmaxpd` | same as left (W1) | `NDS.W.SAE.66.0F3A:52` | T8 |
| | `vminmaxph` | same as left | `NDS.SAE.NP.0F3A:52` | T2 |
| MINMAX scalar | `vminmaxss` | `xmm,xmm,xmm/m32,imm8` | `NDS.LIG.SAE.66.0F3A:53` | — |
| | `vminmaxsd` | `xmm,xmm,xmm/m64,imm8` | `NDS.W.LIG.SAE.66.0F3A:53` | — |
| | `vminmaxsh` | `xmm,xmm,xmm/m16,imm8` | `NDS.LIG.SAE.NP.0F3A:53` | — |
| Enhanced compare | `vcomxss`/`vucomxss` | `xmm,xmm/m32` | `LIG.NM.SAE.F3.0F:2F/2E` | — |
| | `vcomxsd`/`vucomxsd` | `xmm,xmm/m64` | `W.LIG.NM.SAE.F2.0F:2F/2E` | — |
| | `vcomxsh`/`vucomxsh` | `xmm,xmm/m16` | `LIG.NM.SAE.F3.M5:2F/2E` | — |

- `SAE` is only declared in the register rows' form marks; a memory source writing `{sae}` is rejected by the existing `AS225`, and packed 128/256-bit writing `{sae}` is rejected by `AS224`.
- `vfpclassbf16`'s broadcast has no vector source from which to infer width, so following the `vfpclassps` precedent it is split into three rows `L2/BC32`, `L1/BC16`, `L0/BC8`.
- BF16 broadcast rows uniformly use `m16bcst` + `.T2`, not following NASM's 4-byte scale (BUG-040/BUG-042); non-broadcast memory uses `.TFV`.

### D3 Memory-access classification and generated artifacts

Append 42 entries to `tools/xref_access.dat` (one per mnemonic; forms of the same mnemonic have the same operand count):

- binary/unary/three-source/FMA/MINMAX/`vminmaxbf16`: `- - r` (`vminmax*` and the imm8-taking family are `- - r -`);
- `vcmpbf16`: `- - r -`; `vfpclassbf16`: `- r -`;
- `vcomisbf16`, `vcomx*`/`vucomx*`: `- r`.

Regenerate `src/lang_insn_tables.h`, do not hand-edit the generated artifact.

### D4 Criteria

- **NASM 3.02 measured** is the only byte baseline; `iced-x86` 1.22 is `(bad)` for all bytes in this batch, and ADR-0136 has already established the "without a second baseline, byte-for-byte takes NASM + SDM field/tuple rules as the basis" precedent.
- Unit tests cover the 76 forms' representative bytes, masking, the three broadcast tiers, `{sae}` positive/negative cases, `NM` (VCOMX mask/broadcast rejection), gating (`cpu avx10-2` usable; `cpu avx10-1`, `cpu avx512bf16`, `cpu sapphirerapids` not usable).
- `nasm_syntax_matrix` has at least 1 register/memory representative for each of the 42 mnemonics, broadcast uniformly uses zero displacement; **do not register non-zero 16-bit displacement**, to avoid mixing with NASM's known disp8 defect (new BUG-042 records it).
- Disassemble the 42 mnemonics' DecCases (including masking, broadcast, `{sae}` representatives) and full-segment round-trip.
- `check_insn_tables.py`, audit regenerated with `--check`, Debug/Release full CTest, build with zero warnings.

### D5 Disassembly

The disassembler and assembler share `insns.dat` (ADR-0053), so this batch only adds data rows to obtain decoding and text rendering; the `NM` rows' `{sae}` rendering follows the existing `vcomiss` path.

## 3. Alternatives and reasons for rejection

| Alternative | Reason for rejection |
| --- | --- |
| Attach BF16 arithmetic to `avx512bf16` | Sapphire Rapids does not have AVX10.2 BF16 arithmetic; reuse would make the wrong CPU encode illegal bytes (same principle as ADR-0136) |
| Attach VMINMAX/VCOMX to `avx512fp16` | The instructions are new in AVX10.2, and their CPUID is unrelated to FP16; attaching the wrong key breaks capability causation |
| Add a key like `avx10-bf16` for BF16 | The SDM merges BF16 arithmetic into AVX10.2 with no separate CPUID bit; a new key would still leave users unable to encode legal instructions under `cpu avx10-2` |
| Do the integer VNNI/media together with the `vmovd`/`vmovw` zero-extension | It requires new VNNI-INT etc. capability keys, and `vmovd` crosses the existing row order; splitting by family is more controllable (the user has confirmed this batch only does floating-point non-conversion) |
| BF16 broadcast follows NASM's 4-byte scale | It contradicts the SDM Tuple1 Scalar and BUG-040's attribution conclusion, freezing a third-party defect into tatum bytes |
| Add `SAE` to the BF16 forms to "align with other floats" | Neither NASM nor the SDM supports it; it would let illegal bytes through |
| Also fill the FP16 leftovers `vcomish`/`vrndscaleph` etc. | They are not AVX10.2, and mixing batches would blur gating and the verification baseline |

## 4. Consequences

- The 76 new rows change the instruction table row count and the disassembly candidate buckets; the existing 2919 forms and bytes are unaffected.
- Audit candidates drop by 14 (188 → 174); mnemonics like `vaddbf16` that were originally "undetermined" will turn into "both-side success" as the template hits, with the exact counts subject to regeneration.
- This batch's bytes cannot be cross-checked with iced-x86; the non-zero disp8 of 16-bit broadcast/scalar has a known byte difference from NASM, so the matrix can only cover zero displacement, with weaker verification than the FP16 batches.
- There is no AVX10.2 model preset, so users must explicitly write `cpu avx10-2`; `sapphirerapids` users cannot encode this batch's instructions by default — this is a conservative choice from an unverified model table, not an omission.

## 5. Review triggers

- `iced-x86` upgrades and covers AVX10.2: add the 42 mnemonics' typical bytes into the iced cross-check, and add the non-zero disp8 assertions for 16-bit broadcast/scalar.
- NASM fixes the 16-bit broadcast disp8 scale (BUG-042): the matrix can add back the non-zero displacement cases, and the avoidance comment can be removed.
- Intel SDM revises AVX10.2 BF16's decorators (e.g., adding SAE/ER) or VMINMAX/VCOMX's width restrictions.
- The model table adds Granite Rapids / Diamond Rapids etc. verified to support AVX10.2, requiring `avx10-2` to be backfilled per the facts.
