---
title: AVX-512 integer gap-fill (VNNI, VBMI2, BITALG/VPOPCNTDQ, DQ bit-logic, and vpermw)
adr_id: ADR-0129
version: 1.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0129 AVX-512 integer gap-fill

- **Status**: Accepted (2026-11-30, user selected "confirm and start implementation" on the plan-confirmation card)
- **Date**: 2026-11-30
- **Scope**: `tools/insns.dat` (37 data rows), `tools/gen_insn_tables.py` (`T1` tuple and comments), `tools/cpus.dat` (4 extension keys and 3 model rows), `tools/xref_access.dat` (29 memory-access classifications), `src/lang_asm.c` (`disp8` compression sentinel semantics), `src/lang_cpu_tables.h` and `src/lang_insn_tables.h` (generated artifacts), `tests/compare_nasm/nasm_syntax_matrix.py`, `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, audit report
- **Related**: ADR-0115 (P19 audit and "candidate does not equal defect"), ADR-0124 (P20 gap-fill batching method), ADR-0125 (128-bit mask, enabling 4 new keys), ADR-0126 (previous batch, likewise pure data rows + a small amount of mechanism extension)

## 1. Background and problem

The P19 audit (`comparison/nasm-insn-coverage-audit-2026-11.md`) left 301 "NASM accepts but tatum rejects" candidates in the 2026-11-30 list. After merging by family, the AVX-512 integer side has five missing groups, **29 mnemonics** in total:

| Family | Mnemonics | Extension |
| --- | --- | --- |
| DQ bit-logic | `vpandq`, `vpandnq`, `vporq`, `vpxorq` | `avx512f` |
| Word permute | `vpermw` | `avx512bw` |
| VBMI2 compress/expand | `vpcompressb`, `vpcompressw`, `vpexpandb`, `vpexpandw` | `avx512vbmi2` |
| BITALG/VPOPCNTDQ | `vpopcntb`, `vpopcntw`, `vpopcntd`, `vpopcntq` | `avx512bitalg` (b/w), `avx512vpopcntdq` (d/q) |
| VNNI | `vpdpbusd`, `vpdpbusds`, `vpdpwssd`, `vpdpwssds` | `avx512vnni` |
| VBMI2 dual-register shift | `vpshldw/d/q`, `vpshrdw/d/q`, `vpshldvw/d/q`, `vpshrdvw/d/q` | `avx512vbmi2` |

These mnemonics have **zero rows** in `tools/insns.dat` (grep over the whole table returns nothing); it is not "the form was written too narrow" but a missing family. The measured bytes from NASM 3.02 and iced-x86 are as follows (`bits 64`; the full probe covers 128/256/512, masking, `disp8 × N`, and broadcast):

| Source | NASM 3.02 bytes | iced-x86 readback |
| --- | --- | --- |
| `vpandq zmm0, zmm1, zmm2` | `62 F1 F5 48 DB C2` | `vpandq zmm0,zmm1,zmm2` |
| `vpandq zmm0{k3}{z}, zmm1, zmm2` | `62 F1 F5 CB DB C2` | `vpandq zmm0{k3}{z},zmm1,zmm2` |
| `vpandq zmm0, zmm1, [rax+0x40]` | `62 F1 F5 48 DB 40 01` | `vpandq zmm0,zmm1,[rax+40h]` |
| `vpandq zmm0, zmm1, [rax+8]{1to8}` | `62 F1 F5 58 DB 40 01` | `vpandq zmm0,zmm1,[rax+8]{1to8}` |
| `vpandnq/vporq/vpxorq` (same shape) | `DF` / `EB` / `EF` | same-name readback |
| `vpermw zmm0, zmm1, zmm2` | `62 F2 F5 48 8D C2` | `vpermw zmm0,zmm1,zmm2` |
| `vpermw xmm0, xmm1, [rax+0x10]` | `62 F2 F5 08 8D 40 01` | `vpermw xmm0,xmm1,[rax+10h]` |
| `vpcompressb [rax]{k1}, xmm0` | `62 F2 7D 09 63 00` | `vpcompressb [rax]{k1},xmm0` |
| `vpcompressb [rax+0x10]{k1}, xmm2` | `62 F2 7D 09 63 50 10` | `vpcompressb [rax+10h]{k1},xmm2` |
| `vpcompressb xmm0{k1}{z}, xmm1` | `62 F2 7D 89 63 C8` | `vpcompressb xmm0{k1}{z},xmm1` |
| `vpcompressw [rax+0x20]{k1}, xmm2` | `62 F2 FD 09 63 50 10` | `vpcompressw [rax+20h]{k1},xmm2` |
| `vpexpandb xmm0{k1}{z}, [rax+0x10]` | `62 F2 7D 89 62 40 10` | `vpexpandb xmm0{k1}{z},[rax+10h]` |
| `vpexpandw xmm0{k1}{z}, [rax+0x20]` | `62 F2 FD 89 62 40 10` | `vpexpandw xmm0{k1}{z},[rax+20h]` |
| `vpopcntb xmm0, xmm1` | `62 F2 7D 08 54 C1` | `vpopcntb xmm0,xmm1` |
| `vpopcntw zmm0, zmm1` | `62 F2 FD 48 54 C1` | `vpopcntw zmm0,zmm1` |
| `vpopcntd xmm0, xmm1` | `62 F2 7D 08 55 C1` | `vpopcntd xmm0,xmm1` |
| `vpopcntq zmm0, zmm1` | `62 F2 FD 48 55 C1` | `vpopcntq zmm0,zmm1` |
| `vpdpbusd xmm0, xmm1, xmm2` | `62 F2 75 08 50 C2` | `vpdpbusd xmm0,xmm1,xmm2` |
| `vpdpbusd zmm0, zmm1, [rax]{1to16}` | `62 F2 75 58 50 00` | `vpdpbusd zmm0,zmm1,[rax]{1to16}` |
| `vpdpbusds/vpdpwssd/vpdpwssds` (same shape) | `51` / `52` / `53` | same-name readback |
| `vpshldw xmm0, xmm1, xmm2, 3` | `62 F3 F5 08 70 C2 03` | `vpshldw xmm0,xmm1,xmm2,3` |
| `vpshldd xmm0, xmm1, xmm2, 3` | `62 F3 75 08 71 C2 03` | `vpshldd xmm0,xmm1,xmm2,3` |
| `vpshldq xmm0, xmm1, xmm2, 3` | `62 F3 F5 08 71 C2 03` | `vpshldq xmm0,xmm1,xmm2,3` |
| `vpshrdw/d/q` (same shape) | `72`/`73`/`73` | same-name readback |
| `vpshldvw xmm0, xmm1, xmm2` | `62 F2 F5 08 70 C2` | `vpshldvw xmm0,xmm1,xmm2` |
| `vpshldvd xmm0, xmm1, [rax+0x10]` | `62 F2 75 08 71 40 01` | `vpshldvd xmm0,xmm1,[rax+10h]` |
| `vpshrdvq xmm0, xmm1, xmm2` | `62 F2 F5 08 73 C2` | `vpshrdvq xmm0,xmm1,xmm2` |

Three conventions that must be pinned down:

1. **The W bit of `8D` is the boundary between `vpermb`/`vpermw`**. Measured `62 F2 F5 ...` is `vpermw` (W1), `62 F2 75 ...` is decoded by iced as `vpermb` (W0). The data row must be written `EVEX.NDS.W.…:8D`; omitting `W` silently encodes the bytes of the other instruction.
2. **compress/expand's `disp8 × N` is per element byte count**: byte family `N=1`, word family `N=2` (measured `[rax+0x10]` compressed to `10` and `[rax+0x20]` compressed to `10`). The current generator's tuple words are only `T2/T4/T8/T16/T32/T64`, with **no `T1`**.
3. **`vpexpandb/w` only has load/register forms**. `vpexpandb [rax]{k1}, xmm0` is rejected by NASM 3.02, and iced-x86 also decodes the same bytes into the load form — the SDM has no store form, so this is not a NASM defect.

`vpcompressd`/`vpexpandd` are already in the data table (`0F38 8B/89`); this batch adds the byte/word pair of the same family, and the encoding shape is directly reused from the existing `/s` and `vzx/mvzx`.

Judged as an **omission rather than intentional deviation**: all 29 are independent instructions defined by the SDM, and the bytes agree across all three parties (NASM, iced-x86, and tatum) with no counter-example other than item 3 above.

## 2. Decision

### D1 Data rows (37 rows)

Append to `tools/insns.dat`, written consecutively by family:

```
vpandq      vzx,vzx,vzx/mvzx EVEX.NDS.W.66.0F:DB/r.TFV avx512f
vpandq      vzx,vzx,m64bcst  EVEX.NDS.W.66.0F:DB/r.T8  avx512f
vpandnq     vzx,vzx,vzx/mvzx EVEX.NDS.W.66.0F:DF/r.TFV avx512f
vpandnq     vzx,vzx,m64bcst  EVEX.NDS.W.66.0F:DF/r.T8  avx512f
vporq       vzx,vzx,vzx/mvzx EVEX.NDS.W.66.0F:EB/r.TFV avx512f
vporq       vzx,vzx,m64bcst  EVEX.NDS.W.66.0F:EB/r.T8  avx512f
vpxorq      vzx,vzx,vzx/mvzx EVEX.NDS.W.66.0F:EF/r.TFV avx512f
vpxorq      vzx,vzx,m64bcst  EVEX.NDS.W.66.0F:EF/r.T8  avx512f
vpermw      vzx,vzx,vzx/mvzx EVEX.NDS.W.66.0F38:8D/r.TFV avx512bw
vpcompressb vzx/mvzx,vzx     EVEX.66.0F38:63/s.T1        avx512vbmi2
vpcompressw vzx/mvzx,vzx     EVEX.W.66.0F38:63/s.T2      avx512vbmi2
vpexpandb   vzx,vzx/mvzx     EVEX.66.0F38:62/r.T1        avx512vbmi2
vpexpandw   vzx,vzx/mvzx     EVEX.W.66.0F38:62/r.T2      avx512vbmi2
vpopcntb    vzx,vzx/mvzx     EVEX.66.0F38:54/r.TFV       avx512bitalg
vpopcntw    vzx,vzx/mvzx     EVEX.W.66.0F38:54/r.TFV     avx512bitalg
vpopcntd    vzx,vzx/mvzx     EVEX.66.0F38:55/r.TFV       avx512vpopcntdq
vpopcntq    vzx,vzx/mvzx     EVEX.W.66.0F38:55/r.TFV     avx512vpopcntdq
vpdpbusd    vzx,vzx,vzx/mvzx EVEX.NDS.66.0F38:50/r.TFV    avx512vnni
vpdpbusd    vzx,vzx,m32bcst  EVEX.NDS.66.0F38:50/r.T4     avx512vnni
vpdpbusds   vzx,vzx,vzx/mvzx EVEX.NDS.66.0F38:51/r.TFV    avx512vnni
vpdpbusds   vzx,vzx,m32bcst  EVEX.NDS.66.0F38:51/r.T4     avx512vnni
vpdpwssd    vzx,vzx,vzx/mvzx EVEX.NDS.66.0F38:52/r.TFV    avx512vnni
vpdpwssd    vzx,vzx,m32bcst  EVEX.NDS.66.0F38:52/r.T4     avx512vnni
vpdpwssds   vzx,vzx,vzx/mvzx EVEX.NDS.66.0F38:53/r.TFV    avx512vnni
vpdpwssds   vzx,vzx,m32bcst  EVEX.NDS.66.0F38:53/r.T4     avx512vnni
vpshldw     vzx,vzx,vzx/mvzx,imm8 EVEX.NDS.W.66.0F3A:70/r+ib.TFV avx512vbmi2
vpshldd     vzx,vzx,vzx/mvzx,imm8 EVEX.NDS.66.0F3A:71/r+ib.TFV    avx512vbmi2
vpshldq     vzx,vzx,vzx/mvzx,imm8 EVEX.NDS.W.66.0F3A:71/r+ib.TFV avx512vbmi2
vpshrdw     vzx,vzx,vzx/mvzx,imm8 EVEX.NDS.W.66.0F3A:72/r+ib.TFV avx512vbmi2
vpshrdd     vzx,vzx,vzx/mvzx,imm8 EVEX.NDS.66.0F3A:73/r+ib.TFV    avx512vbmi2
vpshrdq     vzx,vzx,vzx/mvzx,imm8 EVEX.NDS.W.66.0F3A:73/r+ib.TFV avx512vbmi2
vpshldvw    vzx,vzx,vzx/mvzx EVEX.NDS.W.66.0F38:70/r.TFV avx512vbmi2
vpshldvd    vzx,vzx,vzx/mvzx EVEX.NDS.66.0F38:71/r.TFV    avx512vbmi2
vpshldvq    vzx,vzx,vzx/mvzx EVEX.NDS.W.66.0F38:71/r.TFV avx512vbmi2
vpshrdvw    vzx,vzx,vzx/mvzx EVEX.NDS.W.66.0F38:72/r.TFV avx512vbmi2
vpshrdvd    vzx,vzx,vzx/mvzx EVEX.NDS.66.0F38:73/r.TFV    avx512vbmi2
vpshrdvq    vzx,vzx,vzx/mvzx EVEX.NDS.W.66.0F38:73/r.TFV avx512vbmi2
```

- 128/256-bit forms are covered by `vzx` plus the existing `avx512vl` code check, no separate rows.
- `vpermw` does not broadcast (the SDM has no `m16bcst`), hence only one row.
- Broadcast rows only for the `vpandq` family (`m64bcst`, `T8`) and the VNNI family (`m32bcst`, `T4`); other families have no broadcast in the SDM.
- The shift family's immediate form and dual-register form are both `NDS` (`vvvv` = second operand), matching the measured ModRM/vvvv.

### D2 Add 4 extension keys and attach them to models

Append to the end of `[isa]` in `tools/cpus.dat` (`[isa]` 65 → **69**, 128-bit mask is enough):

```
avx512vbmi2    AVX-512VBMI2    avx512bw  ortho  64  ; CPUID.(EAX=7,ECX=0):ECX[6]
avx512bitalg   AVX-512BITALG   avx512bw  ortho  64  ; ECX[12]
avx512vpopcntdq AVX-512VPOPCNTDQ avx512f ortho  64  ; ECX[14]
avx512vnni     AVX-512VNNI     avx512f   ortho  64  ; ECX[11]
```

And append these 4 keys to the end of the `isa` list of the three model rows `icelake`, `sapphirerapids`, and `zen4`, avoiding the "key exists but no model can enable it" dead-key situation (TC-050's same treatment for `prefetchwt1`).

### D3 Add the `T1` tuple and change the "no compression" sentinel from 1 to 0

`vpcompressb`/`vpexpandb`'s `disp8 × 1` needs `N=1`, but the current generator regex only recognizes `T2|T4|T8|T16|T32|T64|TFV`.

- `tools/gen_insn_tables.py`: the tuple branch of `ENC_EVEX_RE` adds `T1`; the header comment changes to "T1/T2/T4/…, default means no compression".
- `src/lang_asm.c` `mem_analyze()`: `disp8_scale` semantics changes from "1 = no compression" to "**0 = no compression, ≥1 = compression**"; `q` and `fits8` branch by `disp8_scale > 0`.
- The existing 6 `mem_analyze(..., 1, ...)` calls (legacy/VEX/non-tuple paths) change to 0; the EVEX call site passes `n` (`tuple_n == 0xFF ? 16 << ll : tuple_n`), no longer replacing 0 with 1.
- `src/lang_disasm.c` is unchanged: on the disassembly side `disp8_scale`'s semantics is "multiplier", and both `tuple == 0` and `T1` take 1, giving the same result.

This change is **semantically equivalent** for existing rows: every existing row's `tuple_n` is either 0 or ≥2, so the branches taken and the bytes are identical before and after.

### D4 Memory-access classification

Append 29 entries to `tools/xref_access.dat` (destination first):

```
vpandq/vpandnq/vporq/vpxorq   - - r
vpermw                        - - r
vpcompressb/vpcompressw       w -
vpexpandb/vpexpandw           - r
vpopcntb/w/d/q                - r
vpdpbusd/ds/vpdpwssd/ds       - - r
vpshldw/d/q (4 operands)          - - r -
vpshrdw/d/q (4 operands)          - - r -
vpshldvw/d/q, vpshrdvw/d/q     - - r
```

`vpshld*`/`vpshrd*`'s immediate-form operands are "destination, source 1, source 2, imm8", hence the 4th position is written `-`.

### D5 Disassembly and the two exits

The disassembler shares the same data table (ADR-0053); this batch **does not change `src/lang_disasm.c`**: the register/memory decision for `/s` is handled by the existing `form_rm_ok()`, and the `disp8` scaling for `T1/T2` by the existing multiplication. The criterion remains "the disassembled text can be re-assembled by Tatum into the same bytes".

### D6 Criteria

- `nasm_syntax_matrix` adds about 24 entries (covering register, `disp8`, broadcast, masking, and the 128/256/512 tiers), all `same`.
- Unit tests cover byte-for-byte the key combinations in the D1 table and the three conventions (the `8D` W bit, compress/expand's `N=1/2`, the diagnostic when expand has no store form).
- Disassembly unit tests cover rendering of the new encodings and full round-trip.
- After re-running the audit script, all template candidates of the 29 mnemonics turn to "both sides succeed"; the report and `--check` reproduce byte-for-byte.
- Debug/Release CTest all green, build zero warnings.

### D7 Not done this batch

- **VEX-encoded AVX-VNNI forms** (`vpdpbusd ymm, ymm, ymm/m256` with the `C4` prefix): NASM chooses **EVEX** for the same spelling under the default CPU; registering both would make Tatum's "row-order first match" disagree with NASM's encoding preference; registering only the EVEX row is already byte-identical.
- AVX10.2's BF16/FP16 conversion family, the `vinsert*`/`vextract*` float family (belonging to the next float gap-fill batch), Key Locker, AMX, AMD XOP/TBM, APX.
- `cpu` semantic adjustments outside the model rows.

## 3. Alternatives and reasons for rejection

| Alternative | Reason for rejection |
| --- | --- |
| Special-case the encoding by mnemonic in `lang_asm.c` | Violates INV-03; the same behavior would be written once in the assembler and once in the disassembler |
| Register both VEX and EVEX VNNI forms | NASM defaults to EVEX, Tatum's first match would pick the earlier-written VEX, so bytes and lengths differ; making them agree needs "CPU-based preference", out of this batch's scope |
| Write `vpcompressb` as `T4` (reuse existing word) | `disp8` would scale by 4 bytes, so `[rax+0x10]` would differ in length from NASM |
| Express compress/expand with `m128`/`m256`/`m512` split into three rows | The existing `vzx`/`mvzx` already cover by vector width; splitting rows would still leave `T1/T2` missing |
| Keep the sentinel unchanged and add a dedicated `T1` branch | 1 would mean both "no compression" and the `N=1` compression, a semantic conflict; changing the sentinel is a one-time equivalent refactor |
| Add keys only, no model rows | Produces a dead key with zero reachability; users could only write `cpu avx512vbmi2`; the existing `prefetchwt1` is already a counter-example |
| Follow NASM's `vpexpandb [mem]` spelling | Neither NASM nor iced accepts that form, and the SDM has no store form; copying it would produce an encoding the hardware does not recognize |

## 4. Consequences

**Positive**: audit candidates reduced by 29 more; the common AVX-512 integer families (VNNI/VBMI2/BITALG/DQ logic) are filled in; the `T1` tuple makes "`disp8` compression for 1-byte elements" a general capability, reusable directly by later byte-class instructions; `mem_analyze`'s sentinel semantics is clearer.

**Negative**: `[isa]` gains 4 keys and 3 model rows grow longer; `mem_analyze`'s call convention changes (8 mechanical edits), needing unit tests and comparison to guard equivalence; `T1` is only used by compress/expand's byte forms, a narrow usage surface.

**Review triggers**: ① when VEX-encoded AVX-VNNI or AVX10 forms are needed; ② when a new "element smaller than 2 bytes" `disp8` tuple appears; ③ when NASM fixes the `vpexpandb` store form or changes its VNNI encoding preference.

**Acceptance**: all newly added matrix cases byte-for-byte identical; unit-test positive/negative cases pass; disassembly round-trip consistent; audit candidate count drops as expected and `--check` reproduces byte-for-byte; Debug/Release CTest all green, build zero warnings.
