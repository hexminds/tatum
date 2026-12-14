---
title: FP16 complex / 4FMAPS / 4VNNIW / AMX transpose and APX JMPABS
adr_id: ADR-0201
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: false
---

# ADR-0201 FP16 complex / 4FMAPS / 4VNNIW / AMX transpose and APX JMPABS

- **Status**: Accepted (2026-12-03 the user chose "confirm and start")
- **Date**: 2026-12-03
- **Impact**: `tools/insns.dat` (26 rows), `tools/cpus.dat`,
  `tools/xref_access.dat`, `tools/gen_insn_tables.py`,
  `src/lang_asm_encode.c`, `src/lang_disasm*.c/.h`, generated artefacts, `tests/`, `docs/`
- **Related**: ADR-0053 (shared disassembly data table), ADR-0125 (128-bit capability mask),
  ADR-0129 (EVEX tuples), ADR-0133 (FP16 map5/6), ADR-0171 (REX2 kind 12),
  ADR-0177 (REX2 prefix replacement), ADR-0200 (the previous census closure)

## 1. Background

The 2026-12 census compared the NASM 3.02 mnemonics with tatum byte for byte and left
FP16 complex, 4FMAPS/4VNNIW, AMX transpose/complex and APX `jmpabs` as `reject`. Re-checking with
`temp/probes/insn_census_after_tc275.json` put the real gap at
**23 mnemonics / 26 rows**:

| Family | Mnemonics | Rows | Basis |
| --- | --- | ---: | --- |
| FP16 complex add | `vfmaddcph/csh`, `vfcmaddcph/csh` | 6 | NASM `evex.nds.*.f2/f3.map6 56/57` |
| FP16 exponent scaling | `vendscaleph/sh` | 3 | NASM `0f3a 08/0a` |
| 4FMAPS | `v4fmaddps/ss`, `v4fnmaddps/ss` | 4 | NASM `evex.dds f2 0f38 9a/aa/9b/ab` |
| 4VNNIW | `vp4dpwssd/s` | 2 | NASM `evex.dds f2 0f38 52/53` |
| AMX transpose/complex | `t2rpntlvwz0rs/0rst1/1rs/1rst1`, `tconjtfp16`, `tconjtcmmimfp16ps`, `ttcmmimfp16ps`, `ttcmmrlfp16ps`, `ttdpfp16ps`, `ttmmultf32ps` | 10 | NASM `vex.128.*`, `NEVER` |
| APX | `jmpabs` | 1 | NASM `[i: a64 np rex2 a1 iq]` |

Except for `jmpabs`, all of them fit the existing EVEX/VEX specifications; `jmpabs` is a new
REX2 immediate shape.

## 2. Decision

### D1 FP16 complex and exponent scaling: mnemonic rows only

- `vfmaddcph`/`vfcmaddcph`: `vzx,vzx,vzx/mvzx` +
  `EVEX.NDS.ER.F2|F3.M6:56/r.TFV`, broadcast row `vzx,vzx,m32bcst` +
  `...56/r.T4`; `ER` holds only at 512 bits, and the existing `!lig && l != 2` rule rejects
  rounding at 128/256, matching the NASM measurement.
- `vfmaddcsh`/`vfcmaddcsh`: `xmm,xmm,xmm/m32` +
  `EVEX.NDS.LIG.ER.F2|F3.M6:57/r.T4`.
- `vendscaleph`: `vzx,vzx/mvzx,imm8` +
  `EVEX.NP.0F3A:08/r+ib.TFV`, broadcast row `vzx,m16bcst,imm8` + `.T2`;
  same encoding as the existing `vrndscaleph`.
- `vendscalesh`: `xmm,xmm,xmm/m16,imm8` +
  `EVEX.NDS.LIG.NP.0F3A:0A/r+ib.T2`; same encoding as the existing `vrndscalesh`.
- No `SAE` is written: NASM 3.02 rejects `vendscaleph ..., {sae}` in practice, which disagrees
  with the `|sae` annotation in the SDM table, so the measurement wins and is the stricter reading.
- Two-operand shorthands (`vfcmaddcph xmm0, xmm1`) are covered automatically by the NASM
  optional-operand rule of ADR-0074 D3; no extra rows are written.

### D2 4FMAPS/4VNNIW: fixed 128-bit memory + T16

Three-operand `NDS`; the second `zmm`/`xmm` goes to vvvv and memory is always `m128`:

- `v4fmaddps`: `zmm,zmm,m128` + `EVEX.NDS.L2.F2.0F38:9A/r.T16`
- `v4fnmaddps`: same shape, opcode `AA`
- `v4fmaddss`: `xmm,xmm,m128` + `EVEX.NDS.LIG.F2.0F38:9B/r.T16`
- `v4fnmaddss`: same shape, opcode `AB`
- `vp4dpwssd`: `zmm,zmm,m128` + `EVEX.NDS.L2.F2.0F38:52/r.T16`
- `vp4dpwssds`: same shape, opcode `53`

`|rs4` in the NASM data line only says the second source is a register and does not change the vvvv encoding;
`[rax+0x10]`/`[rax+0x20]` measure disp8 as `1`/`2`, so the tuple is `T16`.

### D3 AMX: keep the existing VEX specification

- `t2rpntlvwz{0,1}rs[*t1]`: `tmm,m512sib` +
  `VEX.B64.L0.NP|66.M5:F8/F9/r`. map5 was already introduced by AMX-FP8.
- `tconjtfp16`: `tmm,tmm` + `VEX.B64.L0.66.0F38:6B/r`.
- `tconjtcmmimfp16ps`: `tmm,tmm,tmm` + `VEX.B64.NDS3.L0.NP.0F38:6B/r`.
- `ttcmmimfp16ps` / `ttcmmrlfp16ps`: `NDS3`, `F2` / `F3`, `6B`.
- `ttdpfp16ps`: `NDS3`, `F2`, `6C` (the existing `ttdpbf16ps` is `F3 6C`).
- `ttmmultf32ps`: `NDS3`, `NP`, `48`.
- All reuse the existing `amx-transpose` key and the `B64` long-mode constraint.

### D4 APX JMPABS: the thirteenth encoding kind

`jmpabs imm` encodes as `D5 00 A1 <imm64>`: the REX2 payload is 0 (no register,
W=0), the opcode is `A1`, eight little-endian absolute-address bytes follow, 64-bit mode only.

- Data row: `jmpabs imm REX2.A1+io apx`.
- Generator: new `ENC_REX2_IMM_RE = ^REX2\.(<opc>)\+io$`, producing `kind=13`,
  `map=0`, `nops=1`, `imm=8`; checks that the operand is exactly `imm`.
- Encoder: new `emit_rex2_imm_form()`; emits `D5 00 <opc>` and then writes eight bytes with `put_le`,
  the value evaluated through `eval_maybe_symbol(..., REF_ACC_ADDR)`.
- Matching: kind 13, like kind 12, is selectable only in 64-bit mode; elsewhere it falls to the existing
  `AS121`.
- Disassembly: `parse_rex2()` sets `rex2_kind13` when it sees `payload==0 && opc==0xA1`;
  `BUCKET_CLASSES` goes 5→6 and kind 13 owns class 5;
  `render_kind13()` reads eight bytes and prints `jmpabs 0x…`.

### D5 Capability keys and access classes

- `tools/cpus.dat` appends `avx5124fmaps`, `avx5124vnniw` at the end of `[isa]`
  (parent `avx512f`), 104→106 keys; attached to no existing model, bit order appended only.
- `tools/xref_access.dat` gains 16 rows: FP16 complex `- - r`,
  `vendscaleph - r -`, `vendscalesh - - r -`, 4FMAPS/4VNNIW `- - r`,
  and the four `t2rpnt…rs` rows as `w r`. Register-only AMX and `jmpabs` are not registered.
- `--show-config` prints the preprocessor configuration and holds no ISA keys; the golden is still run to confirm it is unchanged.

### D6 Verification

- Regenerate + `check_insn_tables.py` + `gen_nasm_unimplemented.py --check`.
- `nasm_syntax_matrix.py --filter tc276`: FP16 three widths/mask/broadcast/ER,
  4FMAPS/4VNNIW `[reg]` and `disp8`, the ten AMX rows, two `jmpabs` values.
- `tests/unit/test_lang_asm.c` byte goldens plus `bits 32`/capability negatives;
  `tests/unit/test_lang_disasm.c` covers the `jmpabs` round trip.
- iced-x86 not recognising `jmpabs` or part of AMX is recorded as a tool gap.
- Full Debug/Release CTest and documentation gates.

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Write `jmpabs` as `GPR.A1/n+io` | The GPR path emits under the legacy REX rules, cannot force `D5 00`, and cannot express "REX2 is mandatory" |
| Special-case `jmpabs` in disassembly with a hand-written `try_*` | Splits into two systems with kind 12 and bypasses the bucket index's first-match semantics |
| Use `memg`/shared widths for 4FMAPS/4VNNIW | Memory is always 128 bits, independent of destination width; `memg` would accept wrong widths |
| Use `TFV` for the 4FMAPS tuple | `TFV` gives N=64 at 512-bit destinations, which contradicts the measured N=16 |
| Add `SAE` to `vendscaleph` | NASM 3.02 rejects bare `{sae}` in practice, so adding it would break the comparison |
| Generate the whole table from the NASM source | Violates INV-05 and would import NASM-private aliases |

## 4. Consequences

**Positive**: the 23 mnemonics of this card close in the census; FP16 complex addition and 4FMAPS/4VNNIW
become usable; the remaining AMX transpose/complex names are filled in; APX gains its first immediate
form, and kind 13 leaves a general channel for later REX2 immediate instructions.

**Negative**: disassembly gains one bucket class (5→6) and one REX2 shape test; the new
`jmpabs` must be synced across generator, encoder and disassembler, and the disassembly payload test
must be limited to `opc==0xA1`, or ordinary REX2 bytes would be misread.

**Known not done**: EVEX still allows 64-bit only (`AS234`); the 32/16-bit FP16/4FMAPS
difference from NASM is a pre-existing deviation; the `near`/`abs` qualifiers of `jmpabs` are not parsed
separately (NASM's two data rows encode identically).

**Review triggers**: (1) a second REX2 immediate instruction appears (kind 13's `+io` needs
generalising); (2) AMX transpose gains a new map or prefix combination; (3) NASM corrects the `rs4`
semantics of 4FMAPS or the `SAE` acceptance surface of FP16.

## 5. Acceptance

The 23 mnemonics are byte-identical to NASM under `bits 64`; `jmpabs` assembles and disassembles
round-trip consistently and `bits 32` rejects it; both new keys can be enabled and disabled by `cpu`; existing goldens unchanged;
Debug/Release CTest green.
