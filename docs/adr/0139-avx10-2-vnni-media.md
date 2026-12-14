---
title: P20 Batch 19: AVX10.2 integer VNNI and media instructions
adr_id: ADR-0139
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0139 P20 Batch 19: AVX10.2 integer VNNI and media instructions

- **Status**: Accepted (2026-11-30, user confirmed "proceed as planned": 14 mnemonics / 29 forms, two new keys `avx10vnniint8`/`avx10vnniint16`, `vmpsadbw` VEX and EVEX coexist)
- **Date**: 2026-11-30
- **Scope**: `tools/cpus.dat` (`[isa]` appends 2 capability keys), `src/lang_cpu_tables.h` (regenerated), `tools/insns.dat` (29 forms), `tools/xref_access.dat` (14 entries), `src/lang_insn_tables.h` (regenerated), `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`, audit report, `.ai/sessions/`
- **Related**: ADR-0115 D5 (candidate gap-fill requires a separate ADR/TC), ADR-0133 (EVEX map 5/6 and `m32bcst`), ADR-0137 (how to build AVX10-specific keys), ADR-0138 (AVX10.2 floating-point non-conversion, the `avx10-2` criteria)

## 1. Background and problem

The audit candidates still have AVX-VNNI-INT8's 6 instructions (`vpdpbssd/ssds/sud/suds/uud/uuds`) and `vmpsadbw`; NASM 3.02's manual Appendix F.1.111 also lists AVX10.2's EVEX versions:

1. **AVX10.2 integer VNNI** (12 mnemonics / 24 forms): INT8's `vpdpbssd`, `vpdpbssds`, `vpdpbsud`, `vpdpbsuds`, `vpdpbuud`, `vpdpbuuds`; INT16's `vpdpwsud`, `vpdpwsuds`, `vpdpwusd`, `vpdpwusds`, `vpdpwuud`, `vpdpwuuds`. EVEX, `{k}{z}`, `m32bcst` broadcast, no ER/SAE.
2. **VDPPHPS** (1 / 2): AVX10.2 media instruction, EVEX, mask, `m32bcst` broadcast, no ER/SAE.
3. **VMPSADBW** (1 / 3): AVX2's VEX forms (xmm/ymm, no mask) are not registered in tatum; AVX10.2 adds the EVEX form (mask, no broadcast). NASM defaults xmm/ymm to the shorter VEX, and only uses EVEX with a mask or zmm.

This batch does **not** do the AVX-VNNI-INT8/16 VEX forms (12 mnemonics / 24 forms, a different family that needs separate VEX capability keys); nor AMX, KeyLocker, etc.

CPUID basis (clang `cpuid.h`, same source as ADR-0137): AVX-VNNI-INT8 = `CPUID.(EAX=7,ECX=1):EDX[4]`, AVX-VNNI-INT16 = `CPUID.(EAX=7,ECX=1):EDX[10]`; the EVEX forms also require the AVX10.2 version bit. NASM's manual uses the two tokens `AVX10_2,AVX10_VNNIINT`, showing the version and VNNI bits are independent.

NASM 3.02 measured baseline (`bits 64`, register forms):

| Source | Bytes | EVEX/VEX fields |
| --- | --- | --- |
| `vpdpbssd zmm0, zmm1, zmm2` | `62 F2 77 48 50 C2` | `NDS.F2.0F38.W0 50 /r` |
| `vpdpbssds zmm0, zmm1, zmm2` | `62 F2 77 48 51 C2` | `NDS.F2.0F38.W0 51 /r` |
| `vpdpbsud zmm0, zmm1, zmm2` | `62 F2 76 48 50 C2` | `NDS.F3.0F38.W0 50 /r` |
| `vpdpbsuds zmm0, zmm1, zmm2` | `62 F2 76 48 51 C2` | `NDS.F3.0F38.W0 51 /r` |
| `vpdpbuud zmm0, zmm1, zmm2` | `62 F2 74 48 50 C2` | `NDS.NP.0F38.W0 50 /r` |
| `vpdpbuuds zmm0, zmm1, zmm2` | `62 F2 74 48 51 C2` | `NDS.NP.0F38.W0 51 /r` |
| `vpdpwsud zmm0, zmm1, zmm2` | `62 F2 76 48 D2 C2` | `NDS.F3.0F38.W0 D2 /r` |
| `vpdpwsuds zmm0, zmm1, zmm2` | `62 F2 76 48 D3 C2` | `NDS.F3.0F38.W0 D3 /r` |
| `vpdpwusd zmm0, zmm1, zmm2` | `62 F2 75 48 D2 C2` | `NDS.66.0F38.W0 D2 /r` |
| `vpdpwusds zmm0, zmm1, zmm2` | `62 F2 75 48 D3 C2` | `NDS.66.0F38.W0 D3 /r` |
| `vpdpwuud zmm0, zmm1, zmm2` | `62 F2 74 48 D2 C2` | `NDS.NP.0F38.W0 D2 /r` |
| `vpdpwuuds zmm0, zmm1, zmm2` | `62 F2 74 48 D3 C2` | `NDS.NP.0F38.W0 D3 /r` |
| `vdpphps zmm0, zmm1, zmm2` | `62 F2 74 48 52 C2` | `NDS.NP.0F38.W0 52 /r` |
| `vdpphps zmm0, zmm1, [rax]{1to16}` | `62 F2 74 58 52 00` | `b=1`, `T4` |
| `vmpsadbw xmm0, xmm1, xmm2, 1` | `C4 E3 71 42 C2 01` | `VEX.NDS.66.0F3A 42 /r ib` |
| `vmpsadbw ymm0, ymm1, ymm2, 1` | `C4 E3 75 42 C2 01` | `VEX.NDS.L1.66.0F3A 42 /r ib` |
| `vmpsadbw zmm0, zmm1, zmm2, 1` | `62 F3 76 48 42 C2 01` | `NDS.F3.0F3A.W0 42 /r ib` |
| `vmpsadbw ymm0{k1}, ymm1, ymm2, 1` | `62 F3 76 29 42 C2 01` | EVEX (mask forced) |

Key measured conclusions:

- VPDPB*'s pp is distinguished by element combination: INT8 `ss=F2`, `su=F3`, `uu=NP`; INT16 `wsud=F3`, `wusd=66`, `wuud=NP`. The saturation prefix `s` only changes the opcode (50→51, D2→D3), not pp.
- All three **reject ER/SAE**; VDPPHPS's broadcast element is 32-bit (`T4`).
- VMPSADBW's EVEX form **does not allow broadcast**; the VEX form has no mask, the EVEX form has a mask.
- NASM defaults `vmpsadbw xmm/ymm` to VEX (shorter), and only chooses EVEX with `{k}` or zmm; tatum must register the VEX row first in the same order to be byte-for-byte consistent.
- `iced-x86` 1.22 can decode VEX `vmpsadbw`, but the AVX10.2 EVEX bytes in this batch are still `(bad)`.

## 2. Decision

### D1 Two new capability keys

`tools/cpus.dat`'s `[isa]` **appends at the end**:

```
avx10vnniint8   AVX10.2-VNNI-INT8   avx10-2   ortho  64
avx10vnniint16  AVX10.2-VNNI-INT16  avx10-2   ortho  64
```

- Parent is `avx10-2`: the EVEX forms require both the AVX10.2 version and the corresponding VNNI bit.
- The CPUID bits are shared with the VEX AVX-VNNI-INT8/16 (`EDX[4]`/`[10]`), but this batch only registers EVEX forms, so the key names carry the `avx10` prefix; when the VEX family is filled later, separate `avxvnniint8`/`avxvnniint16` (parent `avx`) will be created without changing this key's semantics.
- `[isa]` 74 → **76**; no new CPU model presets (the model table has no verified AVX10.2 VNNI model), users explicitly write `cpu avx10vnniint8` etc. to enable.
- `avx10-2` does not imply VNNI: these two CPUID bits can independently be 0, consistent with ADR-0137's treatment of `avxneconvert`.

### D2 Data rows (14 mnemonics / 29 forms)

| Group | Mnemonic | Operands | Encoding | Key |
| --- | --- | --- | --- | --- |
| VNNI-INT8 | `vpdpbssd` / `vpdpbssds` | `vzx,vzx,vzx/mvzx` + `vzx,vzx,m32bcst` (T4) | `NDS.F2.0F38:50/51` | avx10vnniint8 |
| | `vpdpbsud` / `vpdpbsuds` | same as left | `NDS.F3.0F38:50/51` | avx10vnniint8 |
| | `vpdpbuud` / `vpdpbuuds` | same as left | `NDS.NP.0F38:50/51` | avx10vnniint8 |
| VNNI-INT16 | `vpdpwsud` / `vpdpwsuds` | same as left | `NDS.F3.0F38:D2/D3` | avx10vnniint16 |
| | `vpdpwusd` / `vpdpwusds` | same as left | `NDS.66.0F38:D2/D3` | avx10vnniint16 |
| | `vpdpwuud` / `vpdpwuuds` | same as left | `NDS.NP.0F38:D2/D3` | avx10vnniint16 |
| Media | `vdpphps` | `vzx,vzx,vzx/mvzx` + `vzx,vzx,m32bcst` (T4) | `NDS.NP.0F38:52` | avx10-2 |
| | `vmpsadbw` | `xmm,xmm,xmm/m128,imm8`; `ymm,ymm,ymm/m256,imm8` | `VEX.NDS.66.0F3A:42/r+ib` | avx / avx2 |
| | `vmpsadbw` | `vzx,vzx,vzx/mvzx,imm8` | `EVEX.NDS.F3.0F3A:42/r+ib` | avx10-2 |

- All EVEX rows allow `{k}{z}`; VPDPB* and VDPPHPS allow `m32bcst` (`T4`); VMPSADBW EVEX **does not allow broadcast**.
- `vmpsadbw`'s VEX row must come before the EVEX row: xmm/ymm without a mask hits VEX, matching NASM's default choice; with `{k}` or zmm it falls to EVEX.
- No new type word, `BC` mark or diagnostic code, and no change to the encoder/disassembler core logic.

### D3 Memory-access classification and generated artifacts

`tools/xref_access.dat` appends 14 entries: 12 VPDPB* and `vdpphps` are `- - r`, `vmpsadbw` is `- - r -`. Regenerate `src/lang_cpu_tables.h` and `src/lang_insn_tables.h`, do not hand-edit the generated artifacts.

### D4 Criteria

- VEX `vmpsadbw` uses NASM + iced-x86 dual criteria; the AVX10.2 EVEX bytes are `(bad)` in iced-x86 1.22, so following the ADR-0136/0138 precedent use NASM 3.02 + SDM field/tuple rules.
- `nasm_syntax_matrix`: at least 1 representative per each of the 14 mnemonics, about 29 entries; VPDPB* broadcast uses zero displacement; `vmpsadbw` covers the xmm/ymm (VEX) and zmm (EVEX) three byte kinds.
- `test_lang_asm`: at least one expected byte per each of the 29 forms; mask and three-tier broadcast, SAE negative cases, `vmpsadbw` broadcast negative cases, `vmpsadbw` mask negative cases under `cpu avx2`; gating (`cpu avx10vnniint8` only encodes INT8, `cpu avx10vnniint16` only encodes INT16, `cpu avx10-2` cannot encode VPDPB*, `sapphirerapids` rejects all).
- `test_lang_disasm`: 14 mnemonic DecCases (including both VEX/EVEX `vmpsadbw`, mask, broadcast, `imm8`) + full-segment round-trip.
- `check_insn_tables.py`, audit regenerated with `--check`, Debug/Release full CTest, build with zero warnings.

### D5 Disassembly

The disassembler shares `insns.dat` (ADR-0053). The VEX/EVEX two `vmpsadbw` rows are selected automatically by encoding; the data-row order does not affect decoding.

## 3. Alternatives and reasons for rejection

| Alternative | Reason for rejection |
| --- | --- |
| Attach VPDPB* directly to `avx10-2` | The CPUID VNNI bit can independently be 0; attaching the version key would let a CPU lacking VNNI encode illegal instructions |
| Reuse `avx512vnni` | AVX512-VNNI and VNNI-INT8/16 are different CPUID bits and operand semantics |
| Name `avxvnniint8` (parent `avx10-2`) | When the VEX family is filled later it cannot express "VEX does not require AVX10.2"; the key name would mislead |
| Only register VMPSADBW EVEX | xmm/ymm would encode EVEX, inconsistent with NASM's default VEX bytes, and the matrix could only avoid them |
| Also merge the VEX AVX-VNNI-INT8/16 | It needs two separate VEX keys and the VEX row placed before the EVEX row; the user has confirmed this batch only does AVX10.2 + VMPSADBW VEX |
| Add `{sae}` or broadcast to this batch | Neither NASM nor the SDM supports it; it would let illegal bytes through |

## 4. Consequences

- `[isa]` grows to 76 keys, continuing to approach the 128-bit mask limit.
- The 29 new rows change the instruction table row count and the disassembly candidate buckets; the existing 2995 forms and bytes are unaffected.
- Audit counts unchanged: the six `vpdpbssd`, `vmpsadbw` and `vdpphps` were originally "undetermined"; the fixed templates only have two/three-operand shapes and cannot cover the three-operand broadcast or `vmpsadbw`'s four-operand `+imm8`; both-side success 1104, candidate 174, undetermined 599 are all unchanged (`--check` reproduces).
- `vmpsadbw`'s xmm/ymm bytes depend on the VEX-row-first order; if someone later adjusts the row order it will silently change the artifacts, and the matrix must back it up.

## 5. Review triggers

- iced-x86 upgrades and covers AVX10.2: add the EVEX representative bytes into the iced cross-check.
- The model table adds a model verified to support AVX10.2 + VNNI-INT, backfill the keys per the facts.
- NASM's default width choice for `vmpsadbw` changes.
- Intel revises VNNI-INT's CPUID bits or the mnemonic table.
