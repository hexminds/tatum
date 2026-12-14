---
title: P20 Batch 27: AVX10.2 saturating conversions and AVX-512F unsigned conversion gap-fill
adr_id: ADR-0148
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0148 P20 Batch 27: AVX10.2 saturating conversions and AVX-512F unsigned conversion gap-fill

- **Status**: Accepted (2026-12-01, user confirmed "start work per the plan")
- **Date**: 2026-12-01
- **Scope**: `tools/insns.dat` (44 forms), `tools/xref_access.dat` (14 entries), `src/lang_insn_tables.h` (regenerated), `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/comparison/nasm-insn-coverage-audit-2026-11.md` (regenerated), `docs/syntax-v0.1.md`, `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`, `.ai/sessions/`
- **Related**: ADR-0115 D5 (each candidate gap-fill needs its own ADR/TC), ADR-0133 (EVEX MAP5/MAP6 foundation), ADR-0134/0140/0146/0147 (precedents for FP16 and conversion families), ADR-0125 (128-bit capability mask)

## 1. Background and problem

The candidate table of the audit report (`comparison/nasm-insn-coverage-audit-2026-11.md`, v1.2) lists 14 mnemonics accepted by NASM 3.02 but rejected by `tatum --syntax nasm`, all conversions:

- AVX10.2 saturating truncation: `vcvttpd2dqs`/`vcvttpd2qqs`/`vcvttpd2udqs`/`vcvttpd2uqqs`, `vcvttps2dqs`/`vcvttps2qqs`/`vcvttps2udqs`/`vcvttps2uqqs`, `vcvttsd2sis`/`vcvttsd2usis`/`vcvttss2sis`/`vcvttss2usis` (12).
- AVX-512F unsigned dword conversions: `vcvtps2udq`, `vcvttps2udq` (2).

All 14 currently report `AS121` (`unsupported instruction`) under `bits 64`.

This batch adds **14 mnemonics / 44 forms**: the 12 AVX10.2 mnemonics go under the **existing** `avx10-2` capability key and the two AVX-512F mnemonics under the existing `avx512f`. No new capability key, CPU preset, type word, `BC` marker or diagnostic code; no change to the encoder and disassembler cores.

| # | Mnemonic | Rows | Encoding specification |
| --- | --- | ---: | --- |
| 1 | `vcvttpd2dqs` | 6 | `EVEX.W.L0/L1/L2.NP.M5:6D/r` (`T16/T32/T64`) + three `m64bcst` `T8` steps (`BC2/4/8`) |
| 2 | `vcvttpd2qqs` | 2 | `EVEX.W.SAE.66.M5:6D/r.TFV` + `m64bcst` `T8` |
| 3 | `vcvttpd2udqs` | 6 | `EVEX.W.L0/L1/L2.NP.M5:6C/r` + three `m64bcst` `T8` steps |
| 4 | `vcvttpd2uqqs` | 2 | `EVEX.W.SAE.66.M5:6C/r.TFV` + `m64bcst` `T8` |
| 5 | `vcvttps2dqs` | 2 | `EVEX.SAE.NP.M5:6D/r.TFV` + `m32bcst` `T4` |
| 6 | `vcvttps2qqs` | 6 | `EVEX.L0/L1/L2.66.M5:6D/r` (`T8/T16/T32`) + three `m32bcst` `T4` steps (`BC2/4/8`) |
| 7 | `vcvttps2udqs` | 2 | `EVEX.SAE.NP.M5:6C/r.TFV` + `m32bcst` `T4` |
| 8 | `vcvttps2uqqs` | 6 | `EVEX.L0/L1/L2.66.M5:6C/r` + three `m32bcst` `T4` steps |
| 9 | `vcvttsd2sis` | 2 | `EVEX.[W.]LIG.NM.SAE.F2.M5:6D/r.T8` (`r32`/`r64`) |
| 10 | `vcvttsd2usis` | 2 | `EVEX.[W.]LIG.NM.SAE.F2.M5:6C/r.T8` (`r32`/`r64`) |
| 11 | `vcvttss2sis` | 2 | `EVEX.[W.]LIG.NM.SAE.F3.M5:6D/r.T4` (`r32`/`r64`) |
| 12 | `vcvttss2usis` | 2 | `EVEX.[W.]LIG.NM.SAE.F3.M5:6C/r.T4` (`r32`/`r64`) |
| 13 | `vcvtps2udq` | 2 | `EVEX.ER.NP.0F:79/r.TFV` + `m32bcst` `T4` |
| 14 | `vcvttps2udq` | 2 | `EVEX.SAE.NP.0F:78/r.TFV` + `m32bcst` `T4` |

44 rows in total. Same-width forms reuse `TFV` (LL derived from destination width), while narrowing/widening forms must write explicit `L0/L1/L2` (destination and source widths differ, so a derived LL would be wrong).

## 2. Upstream basis and measured bytes

Opcode constraints in the NASM 3.02 source (`nasm/x86/insns.dat`):

- `VCVTTPD2DQS`: `evex.128/256.np.map5.w1 6d /r`; 128 destination `xmm`, 256 destination `xmm`, 512 destination `ymm`, with `sae` on the 512 form, all `b64`.
- `VCVTTPD2QQS`: same map/opcode with `66` prefix; 512 destination `zmm`.
- `VCVTTPD2UDQS`/`VCVTTPD2UQQS`: opcode `6c`, prefixes `np`/`66`, otherwise as above.
- `VCVTTPS2DQS`/`VCVTTPS2UDQS`: `evex.*.np.map5.w0 6d/6c`, same width; `VCVTTPS2QQS`/`VCVTTPS2UQQS`: `66`, `hv` (half-width source).
- `VCVTTSD2SIS`/`VCVTTSD2USIS`: `evex.lig.f2.map5.w# 6d/6c`, `t1s`, `sae` allowed.
- `VCVTTSS2SIS`/`VCVTTSS2USIS`: `evex.lig.f3.map5.w# 6d/6c`, `t1s`, `sae` allowed.
- `VCVTPS2UDQ`/`VCVTTPS2UDQ`: `evex.*.np.0f.w0 79/78 /r`, with `er`/`sae` on the 512 form.

Measured with NASM 3.02 (`bits 64`, `-f bin`; the sole byte source for all comparisons in this batch):

| Source | Bytes | Key fields |
| --- | --- | --- |
| `vcvttpd2dqs xmm0, xmm1` | `62 F5 FC 08 6D C1` | `W`, `NP`, `6D`, `L0` |
| `vcvttpd2dqs xmm0, ymm1` | `62 F5 FC 28 6D C1` | `L1` (narrowing) |
| `vcvttpd2dqs ymm0, zmm1` | `62 F5 FC 48 6D C1` | `L2` (narrowing) |
| `vcvttpd2dqs ymm0, zmm1, {sae}` | `62 F5 FC 18 6D C1` | `b=1`, LL used for SAE |
| `vcvttpd2dqs xmm0, [rax]{1to2}` | `62 F5 FC 18 6D 00` | `b=1`, `BC2` |
| `vcvttpd2dqs ymm0, [rax]{1to8}` | `62 F5 FC 58 6D 00` | `L2`, `BC8` |
| `vcvttpd2dqs ymm1{k3}{z}, zmm2` | `62 F5 FC CB 6D CA` | `aaa=3`, `z=1` |
| `vcvttpd2qqs zmm0, zmm1` | `62 F5 FD 48 6D C1` | `W`, `66` |
| `vcvttpd2qqs zmm0, [rax]{1to8}` | `62 F5 FD 58 6D 00` | `BC8` |
| `vcvttpd2udqs ymm0, zmm1` | `62 F5 FC 48 6C C1` | `6C` |
| `vcvttpd2uqqs zmm0, [rax]{1to8}` | `62 F5 FD 58 6C 00` | `66`, `6C` |
| `vcvttps2dqs xmm0, xmm1` | `62 F5 7C 08 6D C1` | `W0` |
| `vcvttps2dqs zmm0, zmm1, {sae}` | `62 F5 7C 18 6D C1` | `b=1` |
| `vcvttps2dqs zmm0, [rax]{1to16}` | `62 F5 7C 58 6D 00` | `BC16` |
| `vcvttps2qqs xmm0, xmm1` | `62 F5 7D 08 6D C1` | `66`, half-width source |
| `vcvttps2qqs zmm0, ymm1` | `62 F5 7D 48 6D C1` | `L2`, half-width source |
| `vcvttps2qqs zmm0, [rax]{1to8}` | `62 F5 7D 58 6D 00` | `BC8` |
| `vcvttps2udqs ymm0, ymm1` | `62 F5 7C 28 6C C1` | `6C` |
| `vcvttps2uqqs zmm0, ymm1` | `62 F5 7D 48 6C C1` | `66`, `6C` |
| `vcvttsd2sis eax, xmm1` | `62 F5 7F 08 6D C1` | `F2`, `W0`, `LIG` |
| `vcvttsd2sis rax, xmm1, {sae}` | `62 F5 FF 18 6D C1` | `W1`, `b=1` |
| `vcvttsd2usis eax, xmm1` | `62 F5 7F 08 6C C1` | `6C` |
| `vcvttss2sis eax, xmm1` | `62 F5 7E 08 6D C1` | `F3` |
| `vcvttss2usis rax, [rax]` | `62 F5 FE 08 6C 00` | `W1`, `6C` |
| `vcvtps2udq xmm0, xmm1` | `62 F1 7C 08 79 C1` | `NP`, `0F:79` |
| `vcvtps2udq zmm0, zmm1, {rn-sae}` | `62 F1 7C 18 79 C1` | `b=1`, rounding code |
| `vcvtps2udq zmm0, [rax]{1to16}` | `62 F1 7C 58 79 00` | `BC16` |
| `vcvttps2udq zmm0, zmm1, {sae}` | `62 F1 7C 18 78 C1` | `b=1` |
| `vcvttps2udq xmm0, [rax]{1to4}` | `62 F1 7C 18 78 00` | `BC4` |

`iced-x86` 1.22 measurements: the 12 AVX10.2 MAP5 mnemonics return `INVALID` (the same known boundary as ADR-0133/0134), while `vcvtps2udq`/`vcvttps2udq` decode normally. The criteria for this batch are therefore **NASM 3.02 bytes + NASM source constraints**, with an additional iced-x86 decode check for the two AVX-512F forms.

## 3. Decisions (D1–D5)

**D1 — Pure data gap-fill.** Append only 44 rows to `insns.dat` and 14 entries to `xref_access.dat`, then regenerate `src/lang_insn_tables.h`; no change to the encoder, disassembler, capability keys, CPU presets, type words, `BC` markers or diagnostic codes. Disassembly gains decoding automatically from the single data source. Multiple rows of one mnemonic must stay adjacent.

**D2 — Take prefixes and opcodes case by case from the NASM source, not from "conversion family intuition".** `6D` is truncating conversion to a signed destination and `6C` to an unsigned destination; `np` is for dword destinations (`dqs`/`udqs`) and `66` for qword destinations (`qqs`/`uqqs`); pd rows are `W1` and ps rows `W0`; scalar `sd` uses `F2` and `ss` uses `F3`. The two AVX-512F unsigned conversions are in the `0F` map (`79`/`78`); do not mistake them for MAP5.

**D3 — Narrowing/widening forms write explicit `L0/L1/L2`; same-width forms reuse `TFV`.** In narrowing pd rows the destination is half the source width (512 source → `ymm` destination), and in widening ps→qq rows the source is half the destination width; `form_ll()` deriving LL from the destination would be wrong, so `L0/L1/L2` must be written per row. Same-width forms (`pd2qqs`, `pd2uqqs`, `ps2dqs`, `ps2udqs`) and the two AVX-512F rows use `TFV`, with LL derived from the destination width.

**D4 — Broadcast counts use `BC<N>` as a match condition, and tuples follow the element width on the memory side.** Narrowing pd rows have three `BC2/4/8` steps (`m64bcst`, `T8`); widening ps→qq rows have three `BC2/4/8` steps (`m32bcst`, `T4`); broadcast counts on same-width `TFV` rows are derived and checked by the generator (`N × element == 16<<LL`). Broadcast and SAE share `EVEX.b`, so broadcast rows never carry `SAE`.

**D5 — `{sae}`/`{er}` are registered only on 512 rows marked by SDM.** Narrowing/same-width 512 rows are marked `.SAE`, and the 512 rows of the two AVX-512F forms are marked `.ER` (`vcvtps2udq`) and `.SAE` (`vcvttps2udq`) respectively; scalar rows use `LIG.NM.SAE`. Non-512 widths are rejected by the existing `AS224` rule and memory sources by `AS225`, with no new criteria.

## 4. Rejected alternatives

| Alternative | Why rejected |
| --- | --- |
| Fill only the 12 AVX10.2 mnemonics and ignore `vcvtps2udq`/`vcvttps2udq` | Both AVX-512F unsigned conversions are in this batch's candidate table and do not pair with the existing `vcvtpd2udq`/`vcvttpd2udq`; splitting them would leave two audit candidates |
| Fold the ten AVX10.2 `vcvtps2ibs`/`vcvttps2ibs` forms into this batch | They are float→int8 saturating conversions with different shapes/semantics, also uncovered by audit templates; use another batch |
| Use `vzx` plus automatic LL for every mnemonic and omit explicit `L` | Narrowing (pd→dqs/udqs) and widening (ps→qq/uqq) have different destination/source widths, so deriving LL from the destination encodes the wrong LL |
| Register `SAE`/`ER` on broadcast rows | `EVEX.b` and broadcast are mutually exclusive, and both existing compare families and conversion families reject this under `AS224`/`AS225` |
| Also attach the two AVX-512F rows to `avx10-2` | They are existing AVX-512F instructions; a new key would wrongly reject them on `avx512f` CPUs without AVX10.2 |

## 5. Verification

- Red stage first: `test_lang_asm` expected bytes per form (covering three widths, narrowing/widening, broadcast, `{sae}`/`{rn-sae}`, `{k}{z}`) plus negative cases (gating, non-512 decorators, wrong broadcast count, memory source with `{sae}`); `test_lang_disasm` 14 DecCases plus a full round trip; 30+ `same` entries in `nasm_syntax_matrix`.
- Green stage: append data rows and regenerate; `check_insn_tables.py` all green.
- Regenerate the audit and reproduce byte-for-byte with `--check`: successes on both sides 1142 → **1156**, candidates 136 → **122**, undecided unchanged at 599.
- Add iced-x86 decode verification for the two AVX-512F forms; record iced undecodability for the twelve AVX10.2 forms.
- Debug/Release: 0 warnings / 0 errors each, all CTest green; `check_docs.py` / `doc_version.py --check` / `gen_test_docs.py --check` all green.

## 6. Impact and compatibility

Data-only additions; existing form bytes and row order are unchanged (all new rows go at the end of `insns.dat`), and Golden files, `--show-config`, the CLI contract and diagnostic codes are untouched. The only user-visible change is that these 14 mnemonics go from `AS121` to assemblable; the AVX10.2 part is gated by `avx10-2`, and `vcvtps2udq`/`vcvttps2udq` by `avx512f`.
