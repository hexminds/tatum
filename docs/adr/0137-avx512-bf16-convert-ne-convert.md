---
title: P20 Batch 17: AVX512-BF16 conversion and AVX-NE-CONVERT
adr_id: ADR-0137
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0137 P20 Batch 17: AVX512-BF16 conversion and AVX-NE-CONVERT

- **Status**: Accepted (2026-11-30, user confirmed "proceed as planned": 8 mnemonics / 18 forms, including the new key `avxneconvert`)
- **Date**: 2026-11-30
- **Scope**: `tools/cpus.dat` (appending 1 capability key to `[isa]`), `src/lang_cpu_tables.h` (regenerated), `tools/insns.dat` (18 forms), `tools/xref_access.dat` (8 entries), `src/lang_insn_tables.h` (regenerated), `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/keywords.md`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`, audit report, `.ai/sessions/`
- **Related**: ADR-0115 D5 (candidate gap-fill requires a separate ADR/TC), ADR-0133 (the `avx512bf16` key and map 5/6), ADR-0134/0135/0136 (the preceding conversion batches)

## 1. Background and problem

Of the audit candidates (`comparison/nasm-insn-coverage-audit-2026-11.md`, 196 entries), 9 entries belong to the BF16 conversion family, all rejected by tatum. Cross-checking against the SDM confirms this batch is **two independent extensions**:

1. **AVX512-BF16 conversion instructions** (EVEX, already has the `avx512bf16` key): `vcvtne2ps2bf16` (two-source, three-operand) and `vcvtneps2bf16` (single-source, narrowing by half).
2. **AVX-NE-CONVERT** (VEX, 128/256-bit, no mask): `vcvtne{e,o}bf162ps`, `vcvtne{e,o}ph2ps`, `vbcstnebf162ps`, `vbcstnesh2ps`. This is the only family in the audit candidates that has no reusable tatum capability key — it is neither `avx512bf16` (VEX encoding, no mask, no 512-bit) nor `avx512fp16` (not limited to FP16 arithmetic).

NASM 3.02 measured baseline (`bits 64`):

| Source | Bytes | Fields |
| --- | --- | --- |
| `vcvtne2ps2bf16 zmm0, zmm1, zmm2` | `62 F2 77 48 72 C2` | `NDS.F2.0F38.W0 72 /r` |
| `vcvtne2ps2bf16 zmm0, zmm1, [eax+0x40]` | `67 62 F2 77 48 72 40 01` | disp8×64 (Full tuple) |
| `vcvtne2ps2bf16 zmm0, zmm1, [eax+0x40]{1to16}` | `67 62 F2 77 58 72 40 10` | `b=1`, disp8×4 |
| `vcvtneps2bf16 xmm0, xmm1` | `62 F2 7E 08 72 C1` | `F3.0F38.W0 72 /r` |
| `vcvtneps2bf16 xmm0, [eax+0x40]` | `67 62 F2 7E 08 72 40 04` | disp8×16 |
| `vcvtneps2bf16 ymm0, [eax+0x40]` | `67 62 F2 7E 48 72 40 01` | disp8×64 |
| `vcvtneebf162ps xmm0, [eax]` | `67 C4 E2 7A B0 00` | `VEX.F3.0F38.W0 B0 /r` |
| `vcvtneobf162ps ymm0, [eax]` | `67 C4 E2 7F B0 00` | `VEX.F2.0F38.W0 B0 /r` |
| `vcvtneeph2ps xmm0, [eax]` | `67 C4 E2 79 B0 00` | `VEX.66.0F38.W0 B0 /r` |
| `vcvtneoph2ps ymm0, [eax]` | `67 C4 E2 7C B0 00` | `VEX.NP.0F38.W0 B0 /r` |
| `vbcstnebf162ps xmm0, [eax]` | `67 C4 E2 7A B1 00` | `VEX.F3.0F38.W0 B1 /r` |
| `vbcstnesh2ps ymm0, [eax]` | `67 C4 E2 7D B1 00` | `VEX.66.0F38.W0 B1 /r` |

(`F2`/`F3` are tatum data-row token names, corresponding to pp=11/10 respectively; NASM bytes `7A`/`7B` are pp=10/11, so even BF16 writes `F3` and odd BF16 writes `F2`.)

Key measured conclusions:

- `vcvtne2ps2bf16`/`vcvtneps2bf16` support `{k}{z}` masking and `{1toN}` broadcast, and **do not** support `{sae}`/`{rn-sae}` (NASM rejects them);
- `vcvtneps2bf16`'s destination width changes with LL (xmm/xmm/ymm), and the source is the full vector (m128/m256/m512), not half of the register source;
- AVX-NE-CONVERT's **source can only be memory** (a register source is always `invalid combination of opcode and operands` in NASM), no mask, no broadcast, no `{sae}`, and VEX has no disp8 compression (`[eax+0x80]` is a direct 4-byte disp32);
- `vbcstnebf16ps` is **NASM 3.02's proprietary spelling**: SDM Vol.2C and iced-x86 1.22 only have `VBCSTNEBF162PS`, and NASM encodes both spellings to the same byte sequence. This batch does **not register** `vbcstnebf16ps`; see D2 for the reason.

## 2. Decision

### D1 Add capability key `avxneconvert`

Append to the **end** of `tools/cpus.dat`'s `[isa]` (bit order is declaration order):

```
avxneconvert  AVX-NE-CONVERT  avx  ortho  32
```

- Parent is `avx`: this batch's instructions are VEX-encoded and depend on AVX registers and the VEX prefix, homogeneous with `gfni` (parent `avx`, `ortho`); not `avx512f` — the instructions have no EVEX form, and attaching to `avx512f` would block the 32-bit VEX scenario and make "has AVX512F therefore has NE-CONVERT" a wrong inference.
- CPUID source: `CPUID.(EAX=7,ECX=1):EDX[5]` (AVX_NE_CONVERT). `avx512bf16` keeps the existing key (`CPUID.(EAX=7,ECX=1):EAX[5]`), no new one.
- `[cpu]` only appends `avxneconvert` to `sapphirerapids`: it is the only confirmed model in this repo's table with this extension. Emerald Rapids / Granite Rapids and Zen 5 are not yet in the model table, **no speculative backfill**; users can still turn it on directly with `cpu avxneconvert`.
- `[isa]` 73 → **74**; existing key bit order and masks unchanged.

### D2 Data rows (8 mnemonics / 18 forms)

All W0 unless noted. EVEX forms allow masking and broadcast, and reject ER/SAE; VEX forms have no mask.

| Mnemonic | Operands | Encoding | Tuple | Key |
| --- | --- | --- | --- | --- |
| `vcvtne2ps2bf16` | `xmm,xmm,xmm/m128` / `ymm,ymm,ymm/m256` / `zmm,zmm,zmm/m512` | `EVEX.NDS.L{0,1,2}.F2.0F38:72/r` | TFV | avx512bf16 |
| `vcvtne2ps2bf16` | `xmm,xmm,m32bcst` (BC4) / `ymm,ymm,m32bcst` (BC8) / `zmm,zmm,m32bcst` (BC16) | `EVEX.NDS.L{0,1,2}.BC{4,8,16}.F2.0F38:72/r` | T4 | avx512bf16 |
| `vcvtneps2bf16` | `xmm,xmm/m128` / `xmm,ymm/m256` / `ymm,zmm/m512` | `EVEX.L{0,1,2}.F3.0F38:72/r` | TFV | avx512bf16 |
| `vcvtneps2bf16` | `xmm,m32bcst` (BC4/BC8) / `ymm,m32bcst` (BC16) | `EVEX.L{0,1,2}.BC{4,8,16}.F3.0F38:72/r` | T4 | avx512bf16 |
| `vcvtneebf162ps` | `vx,mvx` | `VEX.F3.0F38:B0/r` | — | avxneconvert |
| `vcvtneobf162ps` | `vx,mvx` | `VEX.F2.0F38:B0/r` | — | avxneconvert |
| `vcvtneeph2ps` | `vx,mvx` | `VEX.66.0F38:B0/r` | — | avxneconvert |
| `vcvtneoph2ps` | `vx,mvx` | `VEX.NP.0F38:B0/r` | — | avxneconvert |
| `vbcstnebf162ps` | `vx,m16` | `VEX.F3.0F38:B1/r` | — | avxneconvert |
| `vbcstnesh2ps` | `vx,m16` | `VEX.66.0F38:B1/r` | — | avxneconvert |

- `vcvtneps2bf16`'s L1 row still has `xmm` as destination (source m256), and the L2 row has `ymm` as destination (source m512); same shape as the FP8 narrowing conversion (ADR-0136), relying on `L0/L1/L2` to declare LL explicitly rather than inferring from operand width.
- Broadcast rows use `BC4/BC8/BC16` to bring `{1toN}` into matching, with tuple fixed at `T4` (4-byte elements); non-broadcast rows use `TFV` (16/32/64).
- AVX-NE-CONVERT uses two row shapes `vx,mvx` / `vx,m16`, one row each covering 128/256-bit, with `VEX.L` determined by the `vx` width; the source is memory, so `vx/mvx` is not used (that would allow a register source, contradicting the SDM).
- **`vbcstnebf16ps` is not registered**: the SDM has no such mnemonic, and iced also decodes it as `vbcstnebf162ps`; registering it would freeze NASM's spelling mistake into language behavior. The audit candidate keeps this entry, and the report and batch log state the reason.
- **No extra row needed for the two-operand shorthand**: `vcvtne2ps2bf16 xmm0, xmm1` is naturally supported by the existing NDS matching path (`dest=src1`, measured bytes `62 F2 7F 08 72 C1` same as NASM), so this batch does not register it again and does not change the matching logic.
- No new type word (`vx`/`mvx`/`m16`/`m32bcst` all already exist), no new `BC` mark or diagnostic code, no change to encoder/disassembler core code.

### D3 Memory-access classification and generated artifacts

Append 8 entries to `tools/xref_access.dat`: `vcvtne2ps2bf16` is `- - r`, the other 7 are `- r`. Regenerate `src/lang_cpu_tables.h` and `src/lang_insn_tables.h`, do not hand-edit the generated artifacts.

### D4 Criteria

- **iced-x86 1.22 can decode all representative bytes of this batch** (unlike TC-193), so this batch restores the dual criterion of "NASM 3.02 bytes + iced decode name/operands"; `vcvtneps2bf16`/`vcvtne2ps2bf16`'s `{k}{z}` and broadcast representatives must also pass iced.
- `nasm_syntax_matrix`: at least 1 register/memory representative per mnemonic among the 8, about 18 entries; everything NASM accepts is `same`.
- `test_lang_asm`: at least one expected-byte entry for each of the 18 forms; masking, wrong broadcast N, VEX source written as register, `{sae}` negative cases; `cpu avx512bf16` can encode the two EVEX conversions but not NE-CONVERT; `cpu avxneconvert` the opposite; `sapphirerapids` both.
- `test_lang_disasm`: DecCase for each of the 8 mnemonics (including broadcast and masking representatives) + full-segment round-trip.
- `check_insn_tables.py`, audit `--check`, Debug/Release CTest all green, build with zero warnings.

## 3. Alternatives and reasons for rejection

| Alternative | Reason for rejection |
| --- | --- |
| NE-CONVERT reuses `avx512bf16` / `avx512fp16` | Hardware-wise there is no necessary relationship beyond SPR, and it would make `zen4` (which only reports BF16) encode VEX instructions it does not have |
| NE-CONVERT reuses `avx2` | The instructions only depend on VEX; attaching to `avx2` would reject the legal AVX-level 32-bit scenario and also misstate the capability causation |
| Add `avxneconvert` to `zen4`/`icelake` | There is no evidence in the table; a wrong model capability is worse than not writing it (same principle as ADR-0136) |
| Register NASM's `vbcstnebf16ps` spelling | Neither the SDM nor iced has this mnemonic; it would freeze a third-party spelling into a language contract |
| Add a dedicated data row for the two-operand shorthand | The existing NDS matching path already supports `dest=src1`; duplicate registration would break the row-order first-match semantics |
| Use `vx/mvx` to cover the NE-CONVERT source | It would accept the register source that the SDM does not allow; NASM errors out on a register source |

## 4. Consequences

- `[isa]` grows to 74 keys, continuing to approach the 128-bit mask limit; later batches still need to proceed per ADR-0125's capacity planning.
- Audit candidates drop by 8 (196 → 188), both-side success 1082 → 1090: only `vbcstnebf16ps` is kept by design.
- AVX-NE-CONVERT's 32-bit availability is only expressed by `min_bits 32`; the model table has no 32-bit NE-CONVERT model, and `cpu avxneconvert` is usable under `bits 32` — this is an explicit language-side switch, not model inference.
- The 18 new rows change the instruction table row count and the disassembly candidate buckets; existing bytes are unaffected.

## 5. Review triggers

- The SDM adds `VBCSTNEBF16PS` or revises the AVX-NE-CONVERT mnemonic table.
- The model table adds Emerald Rapids / Granite Rapids / Zen 5 etc., requiring `avxneconvert` to be backfilled per the facts.
- NASM after 3.02 changes the bytes or syntax (especially broadcast and masking) of this batch's instructions.
- The audit template covers the 256-bit form of AVX-NE-CONVERT, changing candidate counts.
