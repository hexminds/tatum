---
title: P20 Batch 16: AVX10.1/10.2 FP16/FP8 conversion extensions
adr_id: ADR-0136
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0136 P20 Batch 16: AVX10.1/10.2 FP16/FP8 conversion extensions

- **Status**: Accepted (2026-11-30, user confirmed "proceed at full scope": 26 mnemonics / 78 forms, including `vcvt2ps2phx`)
- **Date**: 2026-11-30
- **Scope**: `tools/cpus.dat` (appending 2 capability keys to `[isa]`), `src/lang_cpu_tables.h` (regenerated), `tools/insns.dat` (78 forms), `tools/xref_access.dat` (26 entries), `src/lang_insn_tables.h` (regenerated), `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/keywords.md`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`, audit report, `.ai/sessions/`
- **Related**: ADR-0133 (map 5/6 and capability keys), ADR-0134/0135 (FP16 vector and scalar conversion, this batch's direct predecessor), ADR-0115 D5 (candidate gap-fill requires a separate ADR/TC)

## 1. Background and problem

AVX512-FP16's 22 vector conversions (TC-190), 30 FMAs (TC-191), and 10 scalar conversions (TC-192) have landed. After auditing and cross-checking against SDM, the FP16 conversion family is still missing **the 26 mnemonics / 78 forms introduced by AVX10.1/10.2**:

1. **AVX10.1 two-source PS→PH**: `vcvt2ps2phx` (3 forms).
2. **AVX10.2 FP8 conversion** (13 mnemonics / 39 forms):
   - PH→FP8: `vcvtph2hf8`, `vcvtph2hf8s`, `vcvtph2bf8`, `vcvtph2bf8s`;
   - two-source PH→FP8: `vcvt2ph2hf8`, `vcvt2ph2hf8s`, `vcvt2ph2bf8`, `vcvt2ph2bf8s`;
   - with bias: `vcvtbiasph2hf8`, `vcvtbiasph2hf8s`, `vcvtbiasph2bf8`, `vcvtbiasph2bf8s`;
   - FP8→PH: `vcvthf82ph`.
3. **AVX10.2 saturating integer conversion** (12 mnemonics / 36 forms):
   - PH→int8: `vcvtph2ibs`, `vcvtph2iubs`, `vcvttph2ibs`, `vcvttph2iubs`;
   - PS→int8: `vcvtps2ibs`, `vcvtps2iubs`, `vcvttps2ibs`, `vcvttps2iubs`;
   - BF16→int8: `vcvtbf162ibs`, `vcvtbf162iubs`, `vcvttbf162ibs`, `vcvttbf162iubs`.

The key differences from the existing FP16 conversions:

- **New CPUID gating**: AVX10.2 instructions cannot be attached to `avx512fp16` (Sapphire Rapids does not have these instructions), so a versioned capability key must be added;
- **Destination/source widths are no longer symmetric**: FP8 conversion narrows by half (xmm→xmm lower half, xmm→xmm, etc.), `vcvthf82ph` widens by half;
- **`iced-x86` 1.22 cannot decode any AVX10.2 bytes** (all measured `(bad)`), so this batch's byte-for-byte check can only use NASM 3.02 + SDM as the basis; this is a known verification limitation of this batch.

Measured baseline: NASM 3.02, `bits 64`. Typical bytes:

| Source | Bytes | EVEX fields |
| --- | --- | --- |
| `vcvt2ps2phx xmm0, xmm1, xmm2` | `62 F2 75 08 67 C2` | `NDS.66.0F38.W0 67 /r` |
| `vcvthf82ph xmm0, xmm1` | `62 F5 7F 08 1E C1` | `F2.M5.W0 1E /r` |
| `vcvtph2hf8 xmm0, xmm1` | `62 F5 7E 08 18 C1` | `F3.M5.W0 18 /r` |
| `vcvtph2bf8 xmm0, xmm1` | `62 F2 7E 08 74 C1` | `F3.0F38.W0 74 /r` |
| `vcvt2ph2hf8 xmm0, xmm1, xmm2` | `62 F5 77 08 18 C2` | `NDS.F2.M5.W0 18 /r` |
| `vcvtbiasph2hf8 xmm0, xmm1, xmm2` | `62 F5 74 08 18 C2` | `NDS.NP.M5.W0 18 /r` |
| `vcvtph2ibs xmm0, xmm1` | `62 F5 7C 08 69 C1` | `NP.M5.W0 69 /r` |
| `vcvtps2ibs zmm0, zmm1, {rn-sae}` | `62 F5 7D 18 69 C1` | `66.M5.W0 69 /r` (ER) |
| `vcvttph2ibs zmm0, zmm1, {sae}` | `62 F5 7C 18 68 C1` | `NP.M5.W0 68 /r` (SAE) |
| `vcvtbf162ibs zmm0, zmm1` | `62 F5 7F 48 69 C1` | `F2.M5.W0 69 /r` (no decorator) |

## 2. Decision

### D1 Capability keys: versioned `avx10-1` / `avx10-2`

Append to the **end** of `tools/cpus.dat`'s `[isa]` (bit order is declaration order, cannot be inserted in the middle):

```
avx10-1  AVX10.1  avx512f,avx512vl  ortho  64
avx10-2  AVX10.2  avx10-1           ortho  64
```

- `avx10-1`'s parent is `avx512f,avx512vl`: AVX10.1 provides the AVX-512 instruction set at 128/256-bit, so this batch's L0/L1 forms should not additionally require `avx512vl`; the 512-bit forms are released by `avx512f`.
- `avx10-2` has `avx10-1` as its parent: CPUID reports a version number, and version 2 must include version 1's capabilities.
- **Model simplification**: SDM's AVX10 512-bit support is optional (reported separately by CPUID), and this project's boolean key cannot express "AVX10.1 without 512-bit"; this batch treats it as "the key grants 512-bit", and documents this in `keywords.md`. If precise modeling is needed later, open a separate ADR to add keys like `avx10-1-512`.
- The key ids use `avx10-1`/`avx10-2` (definitions allow only lowercase letters, digits, and `-`); users may write `avx10.1`/`avx10.2` in a `cpu` line, and `.`/`-`/`_` are ignored in comparison, making the two equivalent.
- `[isa]` 71 → **73**; no new CPU model presets (Granite Rapids / Diamond Rapids' AVX10 version and 512-bit support are not verified in this repo, avoid writing wrong model capabilities). `--show-config`'s Golden is unaffected (it only outputs preprocessed config).

### D2 Data rows (26 mnemonics / 78 forms)

Each mnemonic uses three L0/L1/L2 rows; register and memory share one row (the memory width is written in the type word). Unless otherwise noted, all are W0, allow masking (no `NM`), and have no broadcast.

| Mnemonic | Operand (L0 / L1 / L2) | Encoding | Tuple | Decorator | Key |
| --- | --- | --- | --- | --- | --- |
| `vcvt2ps2phx` | `xmm,xmm,xmm/m128` / `ymm,ymm,ymm/m256` / `zmm,zmm,zmm/m512` | `NDS.66.0F38:67` | T16/T32/T64 | none | avx10-1 |
| `vcvthf82ph` | `xmm,xmm/m64` / `ymm,xmm/m128` / `zmm,ymm/m256` | `F2.M5:1E` | T8/T16/T32 | none | avx10-2 |
| `vcvtph2hf8` | `xmm,xmm/m128` / `xmm,ymm/m256` / `ymm,zmm/m512` | `F3.M5:18` | T16/T32/T64 | none | avx10-2 |
| `vcvtph2hf8s` | same as left | `F3.M5:1B` | same as left | none | avx10-2 |
| `vcvtph2bf8` | same as left | `F3.0F38:74` | same as left | none | avx10-2 |
| `vcvtph2bf8s` | same as left | `F3.M5:74` | same as left | none | avx10-2 |
| `vcvt2ph2hf8` | `xmm,xmm,xmm/m128` / `ymm,ymm,ymm/m256` / `zmm,zmm,zmm/m512` | `NDS.F2.M5:18` | T16/T32/T64 | none | avx10-2 |
| `vcvt2ph2hf8s` | same as left | `NDS.F2.M5:1B` | same as left | none | avx10-2 |
| `vcvt2ph2bf8` | same as left | `NDS.F2.0F38:74` | same as left | none | avx10-2 |
| `vcvt2ph2bf8s` | same as left | `NDS.F2.M5:74` | same as left | none | avx10-2 |
| `vcvtbiasph2hf8` | same as left | `NDS.NP.M5:18` | same as left | none | avx10-2 |
| `vcvtbiasph2hf8s` | same as left | `NDS.NP.M5:1B` | same as left | none | avx10-2 |
| `vcvtbiasph2bf8` | same as left | `NDS.NP.0F38:74` | same as left | none | avx10-2 |
| `vcvtbiasph2bf8s` | same as left | `NDS.NP.M5:74` | same as left | none | avx10-2 |
| `vcvtph2ibs` | `xmm,xmm/m128` / `ymm,ymm/m256` / `zmm,zmm/m512` | `NP.M5:69` | T16/T32/T64 | L2 adds `ER` | avx10-2 |
| `vcvtph2iubs` | same as left | `NP.M5:6B` | same as left | L2 adds `ER` | avx10-2 |
| `vcvttph2ibs` | same as left | `NP.M5:68` | same as left | L2 adds `SAE` | avx10-2 |
| `vcvttph2iubs` | same as left | `NP.M5:6A` | same as left | L2 adds `SAE` | avx10-2 |
| `vcvtps2ibs` | same as left | `66.M5:69` | same as left | L2 adds `ER` | avx10-2 |
| `vcvtps2iubs` | same as left | `66.M5:6B` | same as left | L2 adds `ER` | avx10-2 |
| `vcvttps2ibs` | same as left | `66.M5:68` | same as left | L2 adds `SAE` | avx10-2 |
| `vcvttps2iubs` | same as left | `66.M5:6A` | same as left | L2 adds `SAE` | avx10-2 |
| `vcvtbf162ibs` | same as left | `F2.M5:69` | same as left | none | avx10-2 |
| `vcvtbf162iubs` | same as left | `F2.M5:6B` | same as left | none | avx10-2 |
| `vcvttbf162ibs` | same as left | `F2.M5:68` | same as left | none | avx10-2 |
| `vcvttbf162iubs` | same as left | `F2.M5:6A` | same as left | none | avx10-2 |

- **NDS is only used for two-source forms**: `vcvt2ps2phx`, `vcvt2ph2*`, `vcvtbiasph2*` pass the second source through `vvvv`; single-source conversions and saturating conversions have no `vvvv` source.
- **FP8 conversion has no ER/SAE**: NASM 3.02 rejects all `{sae}` or `{rn-sae}` on 512-bit register forms; only masking.
- **Saturating conversion decorators only fall on the L2 register row**: `vcvt*` (non-truncating) uses `ER`, `vcvtt*` (truncating) uses `SAE`; BF16 saturating conversion rejects both, so the data rows carry no decorator. Memory sources and L0/L1 forms do not accept decorators (following the existing rule).
- **Tuple follows the memory side's actual width**: `vcvthf82ph`'s source is 8/16/32 bytes, using T8/T16/T32; the other conversions' source is the full vector, using T16/T32/T64.
- All `min_bits 64`; no new type word (the `xmm/m64`, `xmm/m128`, `ymm/m128`, `ymm/m256`, `zmm/m512` all already exist), no new `BC` mark.

### D3 Memory-access classification and generated artifacts

Append 26 entries to `tools/xref_access.dat`: `vcvthf82ph` is `- r`, the rest are `- - r`. Regenerate `src/lang_cpu_tables.h` and `src/lang_insn_tables.h`, do not hand-edit the generated artifacts.

### D4 Verification limitation and criteria

- **`iced-x86` 1.22 cannot decode AVX10.2**: all 26 mnemonics' typical bytes fall into `(bad)`. This batch does not use iced as a criterion; the byte-for-byte check uses **NASM 3.02 measured bytes + SDM's EVEX field table** as the basis, and this limitation is recorded explicitly in the task card and log. The existing `iced_check_8086` only covers 8086 and is unaffected.
- `nasm_syntax_matrix`: at least 1 register/memory representative per mnemonic, about 30 entries; everything NASM accepts is `same`.
- `test_lang_asm`: each of the 78 forms has at least one expected-byte case; masking, L0/L1/L2, ER/SAE positive/negative cases, memory source rejecting decorators, `cpu avx10-1` cannot encode AVX10.2, `cpu avx10-2` can encode `vcvt2ps2phx`, `avx512fp16`/`sapphirerapids` reject all new instructions.
- `test_lang_disasm`: each of the 26 mnemonics has at least one DecCase (covering width and decorator representatives) + full-segment round-trip.
- `check_insn_tables.py`, audit `--check`, Debug/Release CTest all green, build with zero warnings.

## 3. Alternatives and reasons for rejection

| Alternative | Reason for rejection |
| --- | --- |
| Reuse `avx512fp16`/`avx512bf16` gating | Sapphire Rapids does not have AVX10.2 instructions; reuse would make the wrong CPU encode illegal bytes |
| Add only one `avx10-2` key, and attach `vcvt2ps2phx` to it too | `vcvt2ps2phx` belongs to AVX10.1; unifying would reject a legal AVX10.1 CPU |
| Leave `avx10-1`'s parent empty, relying on core code to exempt the width check | Requires changing the encoder's `avx512vl` judgment, a core behavior change; the data-side parent union can already express it |
| Give `avx10-1` a third "512-bit optional" state | The existing capability mask is boolean; a third state requires changing the generated artifact contract and `cpu` semantics, insufficient benefit |
| Add `graniterapids`/`diamondrapids` models | This repo has not yet verified the two generations' AVX10 version and 512-bit support; writing wrong model capabilities is worse than not writing |
| Use iced 1.22 as the second criterion | All measured `(bad)`; forcing it yields false negatives |

## 4. Consequences

- After adding 2 capability keys, the `[isa]` mask bit order changes; any external code depending on `CPU_FEAT_*` numeric values must be regenerated instead of assuming the old values are unchanged.
- AVX10's 512-bit optionality is simplified in this project to "the key grants it", which may be inconsistent with individual AVX10.1 implementations that only support 256-bit; the docs must state this is a known approximation.
- This batch lacks iced cross-validation, and byte correctness mainly relies on NASM 3.02; if NASM itself has AVX10.2 encoding defects, unit tests will freeze them as expectations (must be tracked in the review triggers).
- The 26 new mnemonics are mostly specialized scenarios that ordinary users will hardly use, but the instruction table and audit report will keep growing.

## 5. Review triggers

- `iced-x86` upgrades and covers AVX10.2: add the 26 mnemonics' typical bytes into the iced cross-check, and handle per the BUG process if inconsistent with NASM.
- NASM after 3.02 changes the bytes or syntax of AVX10.2 FP8/saturating conversion.
- SDM revises AVX10.1/10.2's CPUID version semantics or 512-bit optionality.
- The audit template adds coverage shapes of this batch, changing candidate counts.
