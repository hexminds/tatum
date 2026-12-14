---
title: P20 Batch 15: AVX512-FP16 scalar conversion
adr_id: ADR-0135
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0135 P20 Batch 15: AVX512-FP16 scalar conversion

- **Status**: Accepted (2026-11-30, user confirmed the "all 10" scope)
- **Date**: 2026-11-30
- **Scope**: `tools/insns.dat` (20 new forms), `tools/xref_access.dat` (10 entries), `src/lang_insn_tables.h` (regenerated), `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/design-insn-tables.md`, `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`, audit report (`--check`), `.ai/sessions/`
- **Related**: ADR-0133 (map 5/6), ADR-0134 (FP16 vector conversion and FMA, this batch's direct predecessor), ADR-0115 D5 (candidate gap-fill requires a separate ADR/TC)

## 1. Background and problem

TC-190/TC-191 already filled FP16's 22 vector conversions and 30 FMAs, but AVX512-FP16's **scalar conversion** is still not landed. They are 10 mnemonics / 20 forms:

- Half-precision interconversion with other floats: `vcvtsh2ss`, `vcvtss2sh`, `vcvtsh2sd`, `vcvtsd2sh`;
- Half-precision interconversion with general-purpose registers: `vcvtsh2si`, `vcvtsh2usi`, `vcvttsh2si`, `vcvttsh2usi`, `vcvtsi2sh`, `vcvtusi2sh`.

These forms are all `EVEX.LIG`, with no 128/256/512 width distinction; the W bit selects 32/64-bit integers; the result is written back to the low half of `xmm` or a GPR. The encoding foundation (map 5/6) is already in place from TC-189, and this batch is still **pure data gap-fill + tests**, without changing the generator, encoder, or disassembler's judgment logic.

Measured baseline: NASM 3.02, iced-x86 1.22, `bits 64`. Typical bytes:

| Source | Bytes | iced encoding |
| --- | --- | --- |
| `vcvtsh2ss xmm0, xmm1, xmm2` | `62 F6 74 08 13 C2` | `EVEX.LIG.MAP6.W0 13 /r` |
| `vcvtss2sh xmm0, xmm1, xmm2, {rn-sae}` | `62 F5 74 18 1D C2` | `EVEX.LIG.MAP5.W0 1D /r` |
| `vcvtsh2sd xmm0, xmm1, xmm2, {sae}` | `62 F5 76 18 5A C2` | `EVEX.LIG.F3.MAP5.W0 5A /r` |
| `vcvtsd2sh xmm0, xmm1, xmm2, {rn-sae}` | `62 F5 F7 18 5A C2` | `EVEX.LIG.F2.MAP5.W1 5A /r` |
| `vcvtsh2si eax, xmm1, {rn-sae}` | `62 F5 7E 18 2D C1` | `EVEX.LIG.F3.MAP5.W0 2D /r` |
| `vcvtsh2usi rax, xmm1, {rn-sae}` | `62 F5 FE 18 79 C1` | `EVEX.LIG.F3.MAP5.W1 79 /r` |
| `vcvttsh2si eax, xmm1, {sae}` | `62 F5 7E 18 2C C1` | `EVEX.LIG.F3.MAP5.W0 2C /r` |
| `vcvttsh2usi rax, xmm1, {sae}` | `62 F5 FE 18 78 C1` | `EVEX.LIG.F3.MAP5.W1 78 /r` |
| `vcvtsi2sh xmm0, xmm1, eax` | `62 F5 76 08 2A C0` | `EVEX.NDS.LIG.F3.MAP5.W0 2A /r` |
| `vcvtusi2sh xmm0, xmm1, rax, {rn-sae}` | `62 F5 F6 18 7B C0` | `EVEX.NDS.LIG.F3.MAP5.W1 7B /r` |

Three conventions:

1. **Integer destination/source has no mask**: `vcvtsh2si/usi`, `vcvttsh2si/usi`, `vcvtsi2sh`/`vcvtusi2sh` have no `_K1Z` in the iced names, and the data rows add `.NM`; the four float-destination conversions allow masking and do not add `.NM`.
2. **ER/SAE divided by whether truncating**: rounding conversions (`vcvtss2sh`, `vcvtsd2sh`, `vcvtsh2si/usi`, `vcvtsi2sh/usi2sh`) use `ER`; exact or truncating conversions (`vcvtsh2ss`, `vcvtsh2sd`, `vcvttsh2si/usi`) use bare `SAE`. Both require a register source, and a memory source is always rejected (following the existing rule).
3. **Integer source split into two rows following the existing `vcvtsi2ss` precedent**: the memory forms `m32!`/`m64!` and register forms `r32`/`r64` of `vcvtsi2sh`/`vcvtusi2sh` are split into separate rows, with the memory rows carrying `.T4`/`.T8` and the register rows carrying no tuple; this way `ER` only lands on the register row. The other conversions use `xmm/m16`, `xmm/m32`, `xmm/m64` to combine register and memory.

## 2. Decision

### D1 Data rows (10 mnemonics / 20 forms)

All `EVEX.LIG`, all with `/r` unless noted:

| Mnemonic | Operands | Encoding | Decorator | Tuple | Note |
| --- | --- | --- | --- | --- | --- |
| `vcvtsh2ss` | `xmm,xmm,xmm/m16` | `NDS.MAP6.W0 13` | SAE | T2 | no pp |
| `vcvtss2sh` | `xmm,xmm,xmm/m32` | `NDS.MAP5.W0 1D` | ER | T4 | no pp |
| `vcvtsh2sd` | `xmm,xmm,xmm/m16` | `NDS.F3.MAP5.W0 5A` | SAE | T2 | |
| `vcvtsd2sh` | `xmm,xmm,xmm/m64` | `NDS.F2.MAP5.W1 5A` | ER | T8 | |
| `vcvtsh2si` | `r32,xmm/m16` | `F3.MAP5.W0 2D` | ER | T2 | `NM` |
| `vcvtsh2si` | `r64,xmm/m16` | `F3.MAP5.W1 2D` | ER | T2 | `NM` |
| `vcvtsh2usi` | `r32,xmm/m16` | `F3.MAP5.W0 79` | ER | T2 | `NM` |
| `vcvtsh2usi` | `r64,xmm/m16` | `F3.MAP5.W1 79` | ER | T2 | `NM` |
| `vcvttsh2si` | `r32,xmm/m16` | `F3.MAP5.W0 2C` | SAE | T2 | `NM` |
| `vcvttsh2si` | `r64,xmm/m16` | `F3.MAP5.W1 2C` | SAE | T2 | `NM` |
| `vcvttsh2usi` | `r32,xmm/m16` | `F3.MAP5.W0 78` | SAE | T2 | `NM` |
| `vcvttsh2usi` | `r64,xmm/m16` | `F3.MAP5.W1 78` | SAE | T2 | `NM` |
| `vcvtsi2sh` | `xmm,xmm,m32!` | `NDS.F3.MAP5.W0 2A` | ER | T4 | `NM` |
| `vcvtsi2sh` | `xmm,xmm,r32` | `NDS.F3.MAP5.W0 2A` | ER | — | `NM` |
| `vcvtsi2sh` | `xmm,xmm,m64!` | `NDS.W.F3.MAP5.W1 2A` | ER | T8 | `NM` |
| `vcvtsi2sh` | `xmm,xmm,r64` | `NDS.W.F3.MAP5.W1 2A` | ER | — | `NM` |
| `vcvtusi2sh` | `xmm,xmm,m32!` | `NDS.F3.MAP5.W0 7B` | ER | T4 | `NM` |
| `vcvtusi2sh` | `xmm,xmm,r32` | `NDS.F3.MAP5.W0 7B` | ER | — | `NM` |
| `vcvtusi2sh` | `xmm,xmm,m64!` | `NDS.W.F3.MAP5.W1 7B` | ER | T8 | `NM` |
| `vcvtusi2sh` | `xmm,xmm,r64` | `NDS.W.F3.MAP5.W1 7B` | ER | — | `NM` |

- The four float interconversions are `NDS` three-operand: the second `xmm` source is passed through `vvvv`, and the data rows must write `NDS`; missing it would set `vvvv` to a reserved value, with the byte difference at P1's bit3. Integer interconversions have no `vvvv` source.
- All `avx512fp16`; `LIG` means no width bits, and no additional `avx512vl` is required.
- No new type word, CPUID key, `BC` mark, or diagnostic code; `vcvtsh2ss` uses map 6, the rest use map 5.
- Data rows are appended after the FMA family, arranged "float interconversion first, integer interconversion last".

### D2 Memory-access classification and generated artifacts

Append 10 entries to `tools/xref_access.dat`: the two-operand integer-result conversions use `- r`; `vcvtsi2sh`/`vcvtusi2sh` and the four float interconversions use `- - r`, same shape as the existing `vcvtss2si`/`vcvtsi2ss`. Regenerate `src/lang_insn_tables.h`, do not hand-edit the generated artifact.

### D3 Not done in this batch

- BF16 conversion and AVX-NE-CONVERT (requires iced coverage confirmation).
- AVX10.2 saturating conversion and rounding/reduction-specific items (iced 1.22 decodes as bad).
- FP16 comparison and miscellaneous family (`vcmpsh`, `vreduce*` etc.).

### D4 Criteria

- `nasm_syntax_matrix`: about 20 entries, everything NASM accepts is byte-for-byte `same`; no NASM 3.02 gap was found in this batch's measurement.
- `test_lang_asm`: at least one expected-byte entry for each of the 20 forms; W0/W1, `xmm/m16`/`m32`/`m64`, `m32!`/`m64!` and `r32`/`r64`, `NM`, ER/SAE positive and negative cases, memory-source ER/SAE rejection, capability gating and negative cases.
- `test_lang_disasm`: at least one DecCase per mnemonic (covering W0/W1, register/memory, decorator representative) + full-segment round-trip.
- `check_insn_tables.py`, audit `--check`, Debug/Release CTest all green, build with zero warnings.

## 3. Alternatives and reasons for rejection

| Alternative | Reason for rejection |
| --- | --- |
| `vcvtsi2sh` uses `r32/m32` combined into one row | ER can only pair with a register source; combining would make it impossible to separate the decorator permission of the memory row from the register row, and the existing `vcvtsi2ss` already uses the split-row precedent |
| Integer-result conversions without `.NM` | These forms have no mask bit; omitting it would let the `k1` mask be wrongly accepted |
| All conversions uniformly use `SAE` | Rounding conversions must carry a rounding mode, and the SDM says ER; uniform use would lose `{rn-sae}` |
| Merge scalar conversion into TC-190/TC-191 | Completed batches should keep their boundary; a separate ADR/TC makes it easier to locate and roll back |
| Add a `m16!`-like scalar memory type word | The existing `xmm/m16` is sufficient; a new type word would change the generated artifact contract, with insufficient benefit |

## 4. Consequences

- 20 new data rows and 10 new mnemonics; the instruction table keeps growing. The `r32`/`r64` and `m32!`/`m64!` split-row writing of scalar conversion differs from the vector family, and readers need to refer to the `vcvtsi2ss` precedent.
- Integer results write to a GPR, and the disassembly text has no mask; if the existing rendering has a path gap for GPR destinations, the round-trip test will expose it (if it happens, record as a deviation and rerun full verification).
- After this batch FP16 still lacks BF16, NE-CONVERT, and AVX10.2-specific items; the audit candidates only shrink by the shapes this batch covers.
- Scalar conversion's ER/SAE only allows a register source, so a user writing `word [rax], {rn-sae}` gets a diagnostic; this is a rule, not a defect.

## 5. Review triggers

- A later NASM 3.02 version changes behavior for any form in this batch.
- An iced-x86 upgrade covers BF16/NE-CONVERT/AVX10.2-specific items.
- The SDM revises scalar FP16 conversion's W/ER/SAE permissions or tuple.
- The audit template adds scalar conversion coverage shapes, changing candidate counts.
