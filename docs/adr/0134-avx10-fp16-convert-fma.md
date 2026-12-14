---
title: P20 Batch 14: AVX512-FP16 vector conversion and FMA family
adr_id: ADR-0134
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0134 P20 Batch 14: AVX512-FP16 vector conversion and FMA family

- **Status**: Accepted (2026-11-30, user confirmed the "two cards" plan: TC-190 vector conversion, TC-191 FMA; scalar conversion not done this round)
- **Date**: 2026-11-30
- **Scope**: `tools/insns.dat` (180 new forms), `tools/xref_access.dat` (52 memory-access classifications), `src/lang_insn_tables.h` (regenerated), `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/design-insn-tables.md`, `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`, `docs/reference/sources.md`, audit report (`--check`), `.ai/bug-log.md` (BUG-041)
- **Related**: ADR-0133 (map 5/6, `m16bcst`, `avx512fp16` foundation), ADR-0115 D5 (candidate gap-fill requires a separate ADR/TC), ADR-0053 (assembler and disassembler share the data table), ADR-0125 (capability mask 128-bit)

## 1. Background and problem

TC-189 / ADR-0133 has opened up EVEX map 5/6, the 2-byte broadcast type word `m16bcst`, and the `avx512fp16` capability key, but only filled FP16's add/sub/mul/div/min/max/sqrt and BF16 dot-product. In the audit report, FP16's two large families are still not landed:

- **Conversion family**: `vcvtph2*`, `vcvt*2ph`, `vcvttph2*` — 22 vector mnemonics in total;
- **FMA family**: `ph`/`sh` of `vfmadd/vfmsub/vfnmadd/vfnmsub` and `ph` of `vfmaddsub/vfmsubadd` — 30 mnemonics in total.

The encoding foundation of both families is already ready, and this batch is **pure data gap-fill + tests**, requiring no changes to the generator, encoder, or disassembler's judgment logic. But the conversion family's destination/source width is no longer always equal to the vector width (widening/narrowing), and the FMA family's broadcast and ER permissions must be pinned down one by one, not guessed by "same family, same shape".

Measured baseline: NASM 3.02, iced-x86 1.22, `bits 64`. Typical encodings:

| Source | NASM 3.02 bytes | iced-x86 1.22 |
| --- | --- | --- |
| `vcvtph2psx zmm0, ymm1` | `62 F6 7D 48 13 C1` | `EVEX.512.66.MAP6.W0 13 /r` |
| `vcvtps2phx ymm0, zmm1` | `62 F5 7D 48 1D C1` | `EVEX.512.66.MAP5.W0 1D /r` |
| `vcvtph2dq zmm0, ymm1, {rn-sae}` | `62 F5 7D 18 5B C1` | `...MAP5.W0 5B /r` (ER) |
| `vcvttph2dq zmm0, ymm1, {sae}` | `62 F5 7E 18 5B C1` | `...F3.MAP5.W0 5B /r` (SAE) |
| `vcvtph2pd zmm0, xmm1` | `62 F5 7C 48 5A C1` | `EVEX.512.MAP5.W0 5A /r` |
| `vcvtdq2ph ymm0, zmm1` | `62 F5 7C 48 5B C1` | `EVEX.512.MAP5.W0 5B /r` |
| `vcvtqq2ph xmm0, zmm1` | `62 F5 FC 48 5B C1` | `EVEX.512.MAP5.W1 5B /r` |
| `vfmadd132ph zmm0, zmm1, zmm2` | `62 F6 75 48 98 C2` | `EVEX.512.66.MAP6.W0 98 /r` |
| `vfmadd132ph zmm0, zmm1, word [rax]{1to32}` | `62 F6 75 58 98 00` | same as left, broadcast |
| `vfmadd132sh xmm0, xmm1, xmm2, {rn-sae}` | `62 F6 75 18 99 C2` | `EVEX.LIG.66.MAP6.W0 99 /r` |

Four conventions that must be pinned down first:

1. **The conversion width combinations split into five shapes** (see the D1 table): when widening, the destination is the full vector and the source is 1/2 or 1/4 width; when narrowing, the source is the full vector and the destination is 1/2 or 1/4 width. So each mnemonic needs three L0/L1/L2 rows, not a single `vzx` row; the tuple is taken by the **actual width of the memory side**, and the broadcast row is taken by the element width.
2. **Broadcast count belongs to the matching condition**: under the same operand signature of a narrowing/widening conversion, the L0/L1/L2 broadcast rows differ only by `{1toN}`, and must be distinguished with the existing `BC2/BC4/BC8/BC16` and the new `BC32` marks, not by row order (INV-04). `BC32` only serves the 512-bit packed forms of `m16bcst` (`{1to32}` of `vcvtph2w`/`vcvtph2uw`/`vcvtw2ph`/`vcvtuw2ph`); the generator and runtime fields both store it as an integer, with no need to change the matching algorithm.
3. **ER and SAE division of labor**: the rounding conversions that can lose precision (the non-truncating forms of `vcvt*2*`, `vcvt*2ph`) use `ER`; the truncating-only `vcvttph2*` and the exact conversions `vcvtph2psx`/`vcvtph2pd` use bare `SAE`; both only hold on the 512-bit form and require a register source, following the existing rule.
4. **The FMA family is map 6 + 66 + W0**, with opcodes identical to ps/pd's FMA3 (`98/9A/9C/9E/96/97` etc.), packed `ph` carrying `m16bcst` (`T2`) broadcast and `ER`, scalar `sh` being `LIG` + `m16` + `ER`; `addsub/subadd` has no scalar.

**NASM 3.02 gap (newly recorded BUG-041)**: `vcvtudq2ph ymm0, zmm1, {rn-sae}` and `vcvtuqq2ph xmm0, zmm1, {rn-sae}` are rejected by NASM, while iced 1.22's encoder produces `62 F5 7F 18 7A C1` and `62 F5 FF 18 7A C1`, consistent with SDM's `EVEX.512.F2.MAP5.W0 7A /r` + ER. Following the BUG-038 precedent, tatum implements per SDM/iced, and the matrix only makes a one-sided assertion on these two and registers the defect, without changing the criteria.

## 2. Decision

### D1 Vector conversion family (22 mnemonics / 132 forms)

Each "shape" corresponds to a fixed operand width and tuple; each mnemonic expands by shape into 3 non-broadcast rows + 3 broadcast rows, 6 rows in total.

| Shape | L0 | L1 | L2 | Broadcast (tuple/count) |
| --- | --- | --- | --- | --- |
| A widen 1/2 source | `xmm,xmm/m64` T8 | `ymm,xmm/m128` T16 | `zmm,ymm/m256` T32 | `m16bcst` T2: BC4/BC8/BC16 |
| B widen 1/4 source | `xmm,xmm/m32` T4 | `ymm,xmm/m64` T8 | `zmm,xmm/m128` T16 | `m16bcst` T2: BC2/BC4/BC8 |
| C same width | `xmm,xmm/m128` T16 | `ymm,ymm/m256` T32 | `zmm,zmm/m512` T64 | `m16bcst` T2: BC8/BC16/BC32 |
| D narrow 1/2 destination | `xmm,xmm/m128` T16 | `xmm,ymm/m256` T32 | `ymm,zmm/m512` T64 | `m32bcst` T4: BC4/BC8/BC16 |
| E narrow 1/4 destination | `xmm,xmm/m128` T16 | `xmm,ymm/m256` T32 | `xmm,zmm/m512` T64 | `m64bcst` T8: BC2/BC4/BC8 |

Mnemonics, encodings, and decorators:

| Mnemonic | EVEX encoding | Shape | 512-bit decorator |
| --- | --- | --- | --- |
| `vcvtph2psx` | `EVEX.66.M6.W0 13` | A | SAE |
| `vcvtph2dq` | `EVEX.66.M5.W0 5B` | A | ER |
| `vcvtph2udq` | `EVEX.NP.M5.W0 79` | A | ER |
| `vcvttph2dq` | `EVEX.F3.M5.W0 5B` | A | SAE |
| `vcvttph2udq` | `EVEX.NP.M5.W0 78` | A | SAE |
| `vcvtph2pd` | `EVEX.NP.M5.W0 5A` | B | SAE |
| `vcvtph2qq` | `EVEX.66.M5.W0 7B` | B | ER |
| `vcvtph2uqq` | `EVEX.66.M5.W0 79` | B | ER |
| `vcvttph2qq` | `EVEX.66.M5.W0 7A` | B | SAE |
| `vcvttph2uqq` | `EVEX.66.M5.W0 78` | B | SAE |
| `vcvtph2w` | `EVEX.66.M5.W0 7D` | C | ER |
| `vcvtph2uw` | `EVEX.NP.M5.W0 7D` | C | ER |
| `vcvtw2ph` | `EVEX.F3.M5.W0 7D` | C | ER |
| `vcvtuw2ph` | `EVEX.F2.M5.W0 7D` | C | ER |
| `vcvttph2w` | `EVEX.66.M5.W0 7C` | C | SAE |
| `vcvttph2uw` | `EVEX.NP.M5.W0 7C` | C | SAE |
| `vcvtps2phx` | `EVEX.66.M5.W0 1D` | D | ER |
| `vcvtdq2ph` | `EVEX.NP.M5.W0 5B` | D | ER |
| `vcvtudq2ph` | `EVEX.F2.M5.W0 7A` | D | ER |
| `vcvtpd2ph` | `EVEX.66.M5.W1 5A` | E | ER |
| `vcvtqq2ph` | `EVEX.NP.M5.W1 5B` | E | ER |
| `vcvtuqq2ph` | `EVEX.F2.M5.W1 7A` | E | ER |

- Non-broadcast rows only write `.ER` or `.SAE` on the L2 row; L0/L1 rows carry no decorator.
- All rows are `avx512fp16`; 128/256-bit is gated by the existing "EVEX width additionally requires `avx512vl`" logic, and the data rows do not redeclare it.
- All use `/r` (destination in `ModRM.reg`, source in `ModRM.rm`), with no `/s` store form; the narrowing results of `vcvtps2phx`/`vcvtpd2ph`/`vcvtdq2ph`/`vcvtqq2ph` still write back to a register.
- **Source-side reachability limitation**: tatum's instruction width prefixes only go up to `tword` (`byte/word/dword/qword/tword`), and vector memory width is inferred from the destination register width. So in the D/E shapes, the L1/L2 non-broadcast memory forms whose "destination is always `xmm`" (e.g. `vcvtqq2ph xmm, [rax]`) cannot be uniquely selected by a source width word, and can only be reached by the disassembler and broadcast rows with `BC`; the assembler tests cover forms whose destination width or broadcast count can be uniquely determined. This is consistent with the existing `vcvtpd2ps xmm, ymm/m256` precedent, not a new dialect gap introduced by this batch.

### D2 FMA family (30 mnemonics / 48 forms)

Compress the data rows with 6 `$group`s (following the D1 FMA3 style):

```
$group fma132ph {vfmadd132ph:98, vfmsub132ph:9A, vfnmadd132ph:9C, vfnmsub132ph:9E, vfmaddsub132ph:96, vfmsubadd132ph:97}
$fma132ph vzx,vzx,vzx/mvzx  EVEX.NDS.ER.66.M6:{p}/r.TFV avx512fp16
$fma132ph vzx,vzx,m16bcst   EVEX.NDS.66.M6:{p}/r.T2     avx512fp16
$group fma213ph {...A8/AA/AC/AE/A6/A7...}
$group fma231ph {...B8/BA/BC/BE/B6/B7...}
$group fma132sh {vfmadd132sh:99, vfmsub132sh:9B, vfnmadd132sh:9D, vfnmsub132sh:9F}
$fma132sh xmm,xmm,xmm/m16  EVEX.NDS.LIG.ER.66.M6:{p}/r.T2 avx512fp16
$group fma213sh {...A9/AB/AD/AF...}
$group fma231sh {...B9/BB/BD/BF...}
```

- `ph` group: 6 members × 2 templates = 36 forms; `sh` group: 4 members × 1 template = 12 forms; total **48 forms / 30 mnemonics**.
- `ph`'s broadcast is `m16bcst` + `T2`, counts `{1to8/16/32}`; `sh` has no broadcast.
- `ER` only holds on packed 512-bit and scalar `LIG`, and requires a register source; bare `{sae}` is always rejected, same rule as the existing FMA3.
- All `avx512fp16` (existing key); no new CPUID key, type word, or diagnostic code.

### D3 Memory-access classification and generated artifacts

Append 52 entries to `tools/xref_access.dat` (22 conversions + 30 FMAs); two-operand conversions use `- r`, three-operand FMAs use `- - r`, same shape as existing vector families. `tools/gen_insn_tables.py`'s `BCST_FLAGS` adds `BC32` (value 32), with the rest of the generation logic unchanged. The data rows are appended after the FP16 block at the end of `tools/insns.dat`, arranged consecutively with "conversion family first, FMA family last". Regenerate `src/lang_insn_tables.h`, do not hand-edit the generated artifact.

### D4 Not done in this batch

- **FP16 scalar conversion** (`vcvtsh2ss`/`vcvtss2sh`/`vcvtsh2sd`/`vcvtsd2sh`, `vcvtsh2si`/`vcvtsh2usi`/`vcvttsh2si`/`vcvttsh2usi`, `vcvtsi2sh`/`vcvtusi2sh`): the encoding and `LIG`/`W` combinations are independent, a separate card.
- **BF16 conversion** (`vcvtneps2bf16`/`vcvtne2ps2bf16`) and AVX-NE-CONVERT (`vcvtneebf162ps` etc.): belong to `avx512bf16`/`avx-ne-convert`, and iced 1.22 has no complete coverage of NE-CONVERT, a separate case.
- **AVX10.2-specific items** (`vcvtph2bf8/hf8/ibs/iubs`, saturating truncation): iced 1.22 decodes as `(bad)`, the second baseline is missing, a separate ADR.
- Comparison, miscellaneous (`vcmpph`, `vreduce*`, `vgetexp*`, `vrcp*` etc.): gap-filled later by family.

### D5 Criteria

- `nasm_syntax_matrix`: about 60 conversions, about 45 FMAs; everything NASM accepts is byte-for-byte `same`. Only the two 512-bit `{rn-sae}` cases of `vcvtudq2ph`/`vcvtuqq2ph` make a "tatum accepts + iced bytes" one-sided assertion per BUG-041, and are not written as `same`.
- `test_lang_asm`: the 132 forms of D1 and the 48 forms of D2 each covered at least once; also test high registers (`xmm16`/`ymm31`/`zmm31`), broadcast disp8 (`T2`: `[rax+2]`→`01`, `[rax+4]`→`02`; one case each of `T4`/`T8`/`T64`), ER/SAE positive and negative cases, width/broadcast count/gating negative cases.
- `test_lang_disasm`: at least one DecCase per mnemonic (including L0/L1/L2 and a broadcast representative), full-segment round-trip; the memory size words and register widths of narrowing/widening forms must reassemble to identical bytes.
- `check_insn_tables.py`, audit `--check`, Debug/Release CTest all green, build with zero warnings.

## 3. Alternatives and reasons for rejection

| Alternative | Reason for rejection |
| --- | --- |
| Use one `vzx` row to cover three widths for the conversion family | When widening/narrowing, source width ≠ destination width, `vzx` only expresses same width; it would fail to match or encode the wrong tuple |
| Broadcast rows without `BC2/BC4/BC8/BC16/BC32` | The L0/L1/L2 broadcast rows have the same operand signature and differ only by `{1toN}`, so row order cannot distinguish them |
| Reuse F16C's "tuple by narrow side" for narrowing conversions | The memory of `vcvtps2phx` etc. is always on the source side and full width; taking by destination would make `T64` wrong as `T16/T32` |
| Also compress conversions into `$group` | Mnemonics of the same shape differ in pp/map/W, and `{p}` only replaces the opcode byte, so it cannot compress |
| Combine FMA and conversion into one card | 180 forms, 52 mnemonics, too large a verification surface; splitting into conversion and FMA cards is easier to localize |
| Give up two unsigned ER forms just because NASM rejects them | Conflicts with SDM/iced; BUG-038 already established "NASM defects do not change this project's design" |
| Also do scalar conversion and BF16 in this batch | The encoding combinations and capability keys differ, and iced 1.22 coverage is incomplete; split into cards by family |
| Add another "half-width source" type word for `m16bcst` | The existing explicit widths like `xmm/m64` are sufficient; a new type word would change the type-word enum and the generated artifact contract, with insufficient benefit |

## 4. Consequences

- `insns.dat` grows by 180 rows; the conversion family's 6 rows per mnemonic are highly repetitive. When the row order or `BC` mark is wrong, the symptom is "one width encoded as another width" or "broadcast count mismatch", requiring table-driven tests as a safety net.
- All 132 forms of the conversion family depend on explicit-width writing; the matrix and user source are more verbose than NASM (e.g. `qword [rax]`), continuing the existing "explicit over implicit" deviation.
- After this batch FP16 still lacks scalar conversion, BF16 conversion, and AVX10.2-specific items; the audit candidates will not clear to zero. The docs must make clear that "FP16 vector conversion + FMA is done, not the whole family".
- NASM 3.02's defect on the two unsigned ER forms will create two exceptions in the comparison matrix; when NASM is later fixed, the labels must be changed, otherwise a spurious "known gap" will appear.
- The disassembler adds text paths for 52 new mnemonics; if narrowing/widening rendering has gaps, the round-trip tests will expose them, but the first round may need to fix rendering details in `lang_disasm.c` (if so, record as a deviation and rerun full verification).

## 5. Review triggers

- A later NASM 3.02 version starts accepting `{rn-sae}` of `vcvtudq2ph`/`vcvtuqq2ph` (BUG-041 closed, the matrix's two one-sided assertions become `same`).
- After an iced-x86 upgrade covers AVX-NE-CONVERT or AVX10.2 saturating conversion (start the corresponding batch).
- An SDM revision changes FP16 conversion's ER/SAE permissions, broadcast element width, or map assignment.
- The audit `TEMPLATE_VERSION` is bumped, adding templates covering narrowing/widening conversions and FP16 FMA, then re-evaluate candidate counts.
- When adding models that support AVX512-FP16 (Zen 5, Granite Rapids, etc.), only change the `cpus.dat` model rows, not this batch's data rows.
