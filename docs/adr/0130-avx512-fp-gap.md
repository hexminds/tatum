---
title: AVX-512 floating-point gap-fill (vinsert/vextract lane family, vfixupimmps/pd, scalar vrcp14/vrsqrt14)
adr_id: ADR-0130
version: 1.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0130 AVX-512 floating-point gap-fill

- **Status**: Accepted (2026-11-30, user selected "confirm and start implementation" on the plan-confirmation card)
- **Date**: 2026-11-30
- **Scope**: `tools/insns.dat` (24 data rows), `tools/xref_access.dat` (20 memory-access classifications), `src/lang_insn_tables.h` (generated artifact), `tests/compare_nasm/nasm_syntax_matrix.py`, `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `docs/design-insn-tables.md`, audit report
- **Related**: ADR-0129 (previous batch, integer gap-fill), ADR-0124 (P20 gap-fill batching), ADR-0115 (audit criteria and "candidate does not equal defect"), ADR-0074 D3 (NASM omitted middle operand), ADR-0053 (assembler and disassembler share the data table)

## 1. Background and problem

After the P20 ninth batch (TC-185 / ADR-0129), the candidate list of the audit report `comparison/nasm-insn-coverage-audit-2026-11.md` still has whole-family gaps on the AVX-512 floating-point side. After merging by family, this batch fills **20 mnemonics, 24 data rows**:

| Family | Mnemonics | Rows |
| --- | --- | ---: |
| Lane insert | `vinsertf32x4`, `vinsertf32x8`, `vinsertf64x4`, `vinserti32x4`, `vinserti32x8`, `vinserti64x2`, `vinserti64x4` | 8 |
| Lane extract | `vextractf32x4`, `vextractf32x8`, `vextractf64x4`, `vextracti32x4`, `vextracti32x8`, `vextracti64x2`, `vextracti64x4` | 8 |
| Fix-up | `vfixupimmps`, `vfixupimmpd` | 4 |
| Scalar approximate reciprocal | `vrcp14ss`, `vrcp14sd`, `vrsqrt14ss`, `vrsqrt14sd` | 4 |

The four L1/L2 rows of `vinsertf64x2`/`vextractf64x2` are already in the table and are this batch's encoding template; the remaining **7 insert + 7 extract mnemonics hit zero rows across the whole table**, so it is a missing family rather than a too-narrow form. `vfixupimmss`/`vfixupimmsd` and the scalar `vrcp14ss/sd` belong to different families (the former is a three-source scalar fix-up with imm8, the latter is a two-source approximate reciprocal); this batch only does the latter, see D7.

Measured bytes from NASM 3.02 and iced-x86 (`bits 64`):

| Source | NASM 3.02 bytes | iced-x86 readback |
| --- | --- | --- |
| `vinsertf32x4 zmm0, zmm1, xmm2, 1` | `62 F3 75 48 18 C2 01` | same-name readback |
| `vinsertf32x4 zmm0, zmm1, [rax+16], 1` | `62 F3 75 48 18 40 01 01` | same as left |
| `vinsertf32x4 zmm0, zmm1, [rax+64], 1` | `62 F3 75 48 18 40 04 01` | same as left |
| `vinsertf32x4 zmm0{k3}{z}, zmm1, xmm2, 1` | `62 F3 75 CB 18 C2 01` | same as left |
| `vinsertf32x8 zmm0, zmm1, ymm2, 2` | `62 F3 75 48 1A C2 02` | same as left |
| `vinsertf32x8 zmm0, zmm1, [rax+32], 2` | `62 F3 75 48 1A 40 01 02` | same as left |
| `vinsertf32x8 zmm0, zmm1, [rax+64], 2` | `62 F3 75 48 1A 40 02 02` | same as left |
| `vinsertf64x4 zmm0, zmm1, [rax+32], 2` | `62 F3 F5 48 1A 40 01 02` | same as left |
| `vinserti32x4 zmm0, zmm1, [rax+16], 3` | `62 F3 75 48 38 40 01 03` | same as left |
| `vinserti32x8 zmm0, zmm1, [rax+32], 3` | `62 F3 75 48 3A 40 01 03` | same as left |
| `vinserti64x2 ymm0, ymm1, xmm2, 1` | `62 F3 F5 28 38 C2 01` | same as left |
| `vinserti64x2 zmm0, zmm1, [rax+16], 1` | `62 F3 F5 48 38 40 01 01` | same as left |
| `vinserti64x4 zmm0, zmm1, [rax+32], 1` | `62 F3 F5 48 3A 40 01 01` | same as left |
| `vextractf32x4 xmm0, zmm1, 1` | `62 F3 7D 48 19 C8 01` | same as left |
| `vextractf32x4 [rax+16], zmm1, 1` | `62 F3 7D 48 19 48 01 01` | same as left |
| `vextractf32x4 [rax+64], zmm1, 1` | `62 F3 7D 48 19 48 04 01` | same as left |
| `vextractf32x8 ymm0, zmm1, 1` | `62 F3 7D 48 1B C8 01` | same as left |
| `vextractf32x8 [rax+32], zmm1, 1` | `62 F3 7D 48 1B 48 01 01` | same as left |
| `vextractf64x4 [rax+32], zmm1, 1` | `62 F3 FD 48 1B 48 01 01` | same as left |
| `vextracti32x4 [rax+16], zmm1, 1` | `62 F3 7D 48 39 48 01 01` | same as left |
| `vextracti32x8 [rax+32], zmm1, 1` | `62 F3 7D 48 3B 48 01 01` | same as left |
| `vextracti64x2 xmm0, ymm1, 1` | `62 F3 FD 28 39 C8 01` | same as left |
| `vextracti64x2 [rax+16], zmm1, 1` | `62 F3 FD 48 39 48 01 01` | same as left |
| `vextracti64x4 [rax+32], zmm1, 1` | `62 F3 FD 48 3B 48 01 01` | same as left |
| `vfixupimmps zmm0, zmm1, zmm2, 3` | `62 F3 75 48 54 C2 03` | same as left |
| `vfixupimmps zmm0, zmm1, [rax+64], 3` | `62 F3 75 48 54 40 01 03` | same as left |
| `vfixupimmps zmm0, zmm1, [rax+64]{1to16}, 3` | `62 F3 75 58 54 40 10 03` | same as left |
| `vfixupimmpd zmm0, zmm1, [rax+64]{1to8}, 3` | `62 F3 F5 58 54 40 08 03` | same as left |
| `vrcp14ss xmm0, xmm1, [rax+4]` | `62 F2 75 08 4D 40 01` | same as left |
| `vrcp14ss xmm0, xmm1, [rax+64]` | `62 F2 75 08 4D 40 10` | same as left |
| `vrcp14sd xmm0, xmm1, [rax+8]` | `62 F2 F5 08 4D 40 01` | same as left |
| `vrcp14sd xmm0, xmm1, [rax+64]` | `62 F2 F5 08 4D 40 08` | same as left |
| `vrsqrt14ss xmm0, xmm1, [rax+64]` | `62 F2 75 08 4F 40 10` | same as left |
| `vrsqrt14sd xmm0, xmm1, [rax+64]` | `62 F2 F5 08 4F 40 08` | same as left |
| `vinsertf32x4 zmm16, zmm17, xmm18, 1` | `62 A3 75 40 18 C2 01` | same as left |

Four conventions that must be pinned down:

1. **Lane width determines the tuple**: a 128-bit lane source (`xmm/m128`) is **`T16`** (`[rax+16]`→`01`, `[rax+64]`→`04`); a 256-bit lane source (`ymm/m256`) is **`T32`** (`[rax+32]`→`01`, `[rax+64]`→`02`). Using the wrong tuple shifts the whole scale by one tier; the byte count stays the same but the `disp8` value differs.
2. **The W bit is split by element width**: `ps`/`f32x*`/`i32x*` are **W0**, `pd`/`f64x*`/`i64x*` are **W1**. Omitting `W` silently encodes `vinsertf32x*` into the other W1 form; the length is the same and hard to tell by eye.
3. **`i64x2` has both L1 and L2 tiers, the other new forms only L2**: `vinserti64x2` and `vextracti64x2` each have a ymm (`L1`) and zmm (`L2`) carrier; `f32x4/
   f32x8/f64x4/i32x4/i32x8/i64x4` insert/extract are EVEX.512-only, with no
   128/256-bit forms (NASM also only accepts zmm). Unlike the existing `f64x2` (L1/L2).
4. **Only packed `vfixupimm` has broadcast**: the `TFV` full-vector row's `[rax+64]`→`01`; `m32bcst` is `T4` (`{1to16}`'s `[rax+64]`→`10`), `m64bcst` is `T8` (`{1to8}`'s `[rax+64]`→`08`). Insert/extract and the scalar `vrcp14`/`vrsqrt14` have no broadcast; the scalar `disp8` compresses by element byte (ss→`T4`, sd→`T8`, consistent with the existing `vaddss/sd`), **no `T1` needed**.

Judged as an **omission rather than intentional deviation**: all 20 mnemonics are independent instructions defined by the SDM, and NASM and iced-x86 agree byte-for-byte.

## 2. Decision

### D1 Data rows (24 rows)

Append to `tools/insns.dat`, written consecutively by family:

```
vinsertf32x4 zmm,zmm,xmm/m128,imm8 EVEX.L2.NDS.66.0F3A:18/r+ib.T16    avx512f
vinsertf32x8 zmm,zmm,ymm/m256,imm8 EVEX.L2.NDS.66.0F3A:1A/r+ib.T32    avx512f
vinsertf64x4 zmm,zmm,ymm/m256,imm8 EVEX.L2.NDS.W.66.0F3A:1A/r+ib.T32  avx512f
vinserti32x4 zmm,zmm,xmm/m128,imm8 EVEX.L2.NDS.66.0F3A:38/r+ib.T16    avx512f
vinserti32x8 zmm,zmm,ymm/m256,imm8 EVEX.L2.NDS.66.0F3A:3A/r+ib.T32    avx512f
vinserti64x2 ymm,ymm,xmm/m128,imm8 EVEX.L1.NDS.W.66.0F3A:38/r+ib.T16  avx512dq
vinserti64x2 zmm,zmm,xmm/m128,imm8 EVEX.L2.NDS.W.66.0F3A:38/r+ib.T16  avx512dq
vinserti64x4 zmm,zmm,ymm/m256,imm8 EVEX.L2.NDS.W.66.0F3A:3A/r+ib.T32  avx512f
vextractf32x4 xmm/m128,zmm,imm8    EVEX.L2.66.0F3A:19/s+ib.T16        avx512f
vextractf32x8 ymm/m256,zmm,imm8    EVEX.L2.66.0F3A:1B/s+ib.T32        avx512f
vextractf64x4 ymm/m256,zmm,imm8    EVEX.L2.W.66.0F3A:1B/s+ib.T32      avx512f
vextracti32x4 xmm/m128,zmm,imm8    EVEX.L2.66.0F3A:39/s+ib.T16        avx512f
vextracti32x8 ymm/m256,zmm,imm8    EVEX.L2.66.0F3A:3B/s+ib.T32        avx512f
vextracti64x2 xmm/m128,ymm,imm8    EVEX.L1.W.66.0F3A:39/s+ib.T16      avx512dq
vextracti64x2 xmm/m128,zmm,imm8    EVEX.L2.W.66.0F3A:39/s+ib.T16      avx512dq
vextracti64x4 ymm/m256,zmm,imm8    EVEX.L2.W.66.0F3A:3B/s+ib.T32      avx512f
vfixupimmps   vzx,vzx,vzx/mvzx,imm8 EVEX.NDS.66.0F3A:54/r+ib.TFV      avx512f
vfixupimmps   vzx,vzx,m32bcst,imm8  EVEX.NDS.66.0F3A:54/r+ib.T4       avx512f
vfixupimmpd   vzx,vzx,vzx/mvzx,imm8 EVEX.NDS.W.66.0F3A:54/r+ib.TFV    avx512f
vfixupimmpd   vzx,vzx,m64bcst,imm8  EVEX.NDS.W.66.0F3A:54/r+ib.T8     avx512f
vrcp14ss      xmm,xmm,xmm/m32       EVEX.NDS.LIG.66.0F38:4D/r.T4      avx512f
vrcp14sd      xmm,xmm,xmm/m64       EVEX.NDS.W.LIG.66.0F38:4D/r.T8    avx512f
vrsqrt14ss    xmm,xmm,xmm/m32       EVEX.NDS.LIG.66.0F38:4F/r.T4      avx512f
vrsqrt14sd    xmm,xmm,xmm/m64       EVEX.NDS.W.LIG.66.0F38:4F/r.T8    avx512f
```

- `L1`/`L2` are explicit width qualifiers, reusing the existing `EVEX.L1/L2` words and the `vinsertf64x2` spelling; `vzx` is not used, to avoid pulling in 128-bit carriers that the SDM does not define (see §3).
- Broadcast only for `vfixupimmps/pd`: `m32bcst`→`T4`, `m64bcst`→`T8`, same shape as the `vrcp14ps/pd` broadcast rows.
- `vrcp14ss/sd` and `vrsqrt14ss/sd` use `LIG` (scalar, LL ignored), the tuple takes the element byte count (`T4`/`T8`), consistent with the existing `vaddss/sd` scalar rows.
- The two `i64x2` rows are gated on `avx512dq`; the rest `avx512f`. The L1 rows additionally require `avx512vl` on hardware, caught automatically by the existing gate (the segment in `lang_asm.c` after the `f->lig` check: when `kind == 6 && !lig && form_ll < 2` it requires `CPU_FEAT_AVX512VL`); the data rows do not register it again.

### D2 Memory-access classification

`tools/xref_access.dat` appends 20 entries (destination first):

```
vinsertf32x4/f32x8/f64x4/i32x4/i32x8/i64x2/i64x4   - - r -
vextractf32x4/f32x8/f64x4/i32x4/i32x8/i64x2/i64x4  w - -
vfixupimmps/vfixupimmpd                            - - r -
vrcp14ss/sd, vrsqrt14ss/sd                         - - r
```

Insert and `vfixupimm` are four-operand "destination, source 1, source 2/memory, imm8"; extract is three-operand "memory/xmm/ymm, source, imm8" (memory destination writes `w`); scalar approximate reciprocal is three-operand "destination, source 1, source 2/memory".

### D3 Generator, encoder, and disassembler unchanged

- The tuples `T16`/`T32`/`T4`/`T8`/`TFV`, `EVEX.L1/L2`, `/s`, and `+ib` all already exist; `tools/gen_insn_tables.py` is unchanged.
- No new extension keys, no new type words, no CPU-table changes.
- The disassembler shares the same data table (ADR-0053); this batch does not change `src/lang_disasm.c`; the `disp8` de-scaling for `T16/T32` is handled by the existing multiplication.
- Only regenerate `src/lang_insn_tables.h` (forms 2558 → **2582**, mnemonics 1270 → **1290**); `src/lang_cpu_tables.h` unchanged.

### D4 NASM omitted middle operand

In the audit template, the first acceptable shape of insert/fix-up/scalar is the middle-omitted spelling such as `zmm0, [eax], 1` / `xmm0, [eax]`. The existing rule (ADR-0074 D3) copies the destination to the vvvv bit under `--syntax nasm`; this batch **does not need to change the matcher**: after the new rows are added, the 13 candidate mnemonics automatically turn to "both sides succeed".

### D5 Criteria

- `nasm_syntax_matrix` adds about 30 entries (register, `disp8×16/32`, broadcast, masking/zeroing, high registers, three-operand shorthand, L1/L2 two tiers), all `same`.
- Unit tests cover byte-for-byte the 24 rows of D1 and the four conventions of §1; negative cases include: writing a ymm destination for a 512-bit-only form, writing an xmm source for `vinsertf32x8`, omitting imm8 on `vfixupimmps`, and scalar forms with the wrong memory width.
- Disassembly unit tests: rendering assertions for the new encodings and full round-trip (byte-for-byte identical after re-assembly).
- Audit re-run: candidates 272 → **259** (13 mnemonics turn successful), both-sides-success 1006 → **1019**; undetermined 599 unchanged (7 extract mnemonics are outside the template coverage, see §3's trade-off); report and `--check` reproduce byte-for-byte.
- `check_insn_tables.py` passes; Debug/Release CTest all green, build zero warnings.

### D6 Not done this batch

- `vfixupimmss`/`vfixupimmsd`: three-source scalar form, different type words and gating from packed `vfixupimm`, left for the scalar floating-point gap-fill to define its own criteria.
- AVX10.2's BF16/FP16 family, AMX, Key Locker, AMD XOP/TBM, APX.
- Audit template extension (see §3).

## 3. Alternatives and reasons for rejection

| Alternative | Reason for rejection |
| --- | --- |
| Write insert/extract uniformly as a single `vzx` + `LIG` row | LL determines the lane count and legal width, and the 512-bit-only forms and `i64x2`'s L1/L2 cannot share one row; `vzx` would pull in 128/256-bit carriers that the SDM does not define, inconsistent with NASM |
| Add 128/256-bit rows for the 512-bit-only forms | Neither the SDM nor NASM has these forms; adding them is inventing encodings |
| Use the `T1` tuple for the scalar `vrcp14ss/sd` (reusing TC-185's new word) | NASM measured `[rax+4]`→`01`, `[rax+64]`→`10` (N=4), and the existing `vaddss/sd` also uses `T4/T8`; using `T1` would encode a different `disp8` |
| Add `vfixupimmss/sd` in the same batch | The scalar operand shape (`xmm/m32`, `LIG`, `T4/T8`) differs from packed `vfixupimm`, belonging to another family's criteria; mixing them blurs the "20 mnemonics same-family pure data" boundary and muddies the audit signal |
| Change the audit template to cover `vextract*` memory-destination shapes | Template changes require bumping `TEMPLATE_VERSION` and re-running the full suite, an ADR-0115 criteria adjustment that should be decided separately; this batch first gives the extract family evidence via the matrix and unit tests |
| Special-case imm8 omission for `vinsert` in the matcher | Violates INV-03; NASM does not omit imm8 either, so a mistake should report `AS081` |

## 4. Consequences

- The 7 extract mnemonics still remain "undetermined" in the audit report; the audit can only prove the insert family turned successful, and the extract family's evidence relies on `nasm_syntax_matrix` and unit tests, so the audit report's persuasiveness is incomplete on this dimension.
- The explicit `L2` rows make SDM-nonexistent spellings such as `vinsertf32x4 ymm, ...` report an operand-width error directly; it is a visible behavior difference for those used to "auto-fit width", but it is consistent with NASM.
- The `i64x2` two-tier + `f64x2` two-tier explicit rows make the insert/extract family appear in duplicated pairs in the data table (8 rows → 16 rows); a later L-dependent named tuple word could compress this, but not this batch.

## 5. Review triggers

- After a NASM or iced-x86 upgrade, any byte, tuple, or W-bit difference in any D1 row.
- Audit `TEMPLATE_VERSION` bump, or a new template covering `vextract*` memory destinations.
- AVX10/APX batches introduce 256-bit EVEX forms of the same insert/extract type.
- An SDM revision changes `vfixupimm`'s broadcast or the `vrcp14` scalar tuple definition.
