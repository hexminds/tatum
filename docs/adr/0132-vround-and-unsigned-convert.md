---
title: P20 Batch 12 gap-fill: VEX rounding (vroundss/sd, vroundps/pd) and EVEX unsigned conversion (vcvt{t,}{ss,sd}2usi)
adr_id: ADR-0132
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-21
source_of_truth: false
---

# ADR-0132 VEX rounding and EVEX unsigned conversion gap-fill

- **Status**: Accepted (2026-11-30, user selected "confirm and start implementation" on the plan-confirmation card)
- **Date**: 2026-11-30
- **Scope**: `tools/insns.dat` (12 new rows), `tools/xref_access.dat` (8 memory-access classifications), `src/lang_insn_tables.h` (generated artifact), `tests/compare_nasm/nasm_syntax_matrix.py`, `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `.ai/bug-log.md` (BUG-038), `docs/design-insn-tables.md`, audit report (`--check`)
- **Related**: ADR-0131 (previous batch), ADR-0129 (integer gap-fill), ADR-0115 D5 (gap-fill requires a separate ADR/TC), ADR-0074 D3 (omitted middle operand), ADR-0053 (assembler and disassembler share the data table)

## 1. Background and problem

After the P20 eleventh batch (TC-187 / ADR-0131), the audit report `comparison/nasm-insn-coverage-audit-2026-11.md` still has both sides succeed 1019, candidates 259, "undetermined" 599. This batch handles two kinds of **zero-hit** scalar floating-point shapes in the table:

| Family | Current state | Gap |
| --- | --- | --- |
| SSE4.1 rounding `roundss/sd` | Only the `SSE.66.0F3A:0A/0B` three-operand rows | The VEX (AVX1) four-operand `vroundss/sd` fully missing |
| SSE4.1 rounding `roundps/pd` | Only the SSE rows | The VEX `vroundps/pd` (xmm/ymm) fully missing |
| Signed conversion `vcvt{,tt}{ss,sd}2si` | VEX + EVEX already in the table | The **unsigned** destination `vcvt{,tt}{ss,sd}2usi` fully missing |

`vround*` is not in the audit candidates (the template `xmm0, [eax], 1` does not hold for the four-operand/three-operand +imm8 shapes, and NASM also rejects them), so it is "undetermined"; `vcvt{ss,sd}2usi` and the truncating forms each have 1 template syntax in the candidates. ADR-0131 D7 has already left these two families to later batches.

Measured bytes from NASM 3.02 and iced-x86 (`bits 64`):

| Source | NASM 3.02 bytes | iced-x86 readback |
| --- | --- | --- |
| `vroundss xmm0, xmm1, xmm2, 3` | `C4 E3 71 0A C2 03` | same-name readback |
| `vroundss xmm0, xmm1, [rax+4], 3` | `C4 E3 71 0A 40 04 03` | same as left |
| `vroundss xmm0, xmm1, [rax+0x40], 3` | `C4 E3 71 0A 40 40 03` | same as left |
| `vroundsd xmm0, xmm1, xmm2, 3` | `C4 E3 71 0B C2 03` | same as left |
| `vroundsd xmm0, xmm1, [rax+8], 3` | `C4 E3 71 0B 40 08 03` | same as left |
| `vroundps xmm0, xmm1, 3` | `C4 E3 79 08 C1 03` | same as left |
| `vroundps ymm0, ymm1, 3` | `C4 E3 7D 08 C1 03` | same as left |
| `vroundpd xmm0, xmm1, 3` | `C4 E3 79 09 C1 03` | same as left |
| `vroundpd ymm0, ymm1, 3` | `C4 E3 7D 09 C1 03` | same as left |
| `vroundss xmm15, xmm14, xmm13, 7` | `C4 43 09 0A FD 07` | same as left |
| `vcvtss2usi eax, xmm0` | `62 F1 7E 08 79 C0` | same as left |
| `vcvtss2usi rax, xmm0` | `62 F1 FE 08 79 C0` | same as left |
| `vcvtss2usi eax, [rax+4]` | `62 F1 7E 08 79 40 01` | same as left |
| `vcvtss2usi eax, [rax+0x40]` | `62 F1 7E 08 79 40 10` | same as left |
| `vcvtsd2usi eax, xmm0` | `62 F1 7F 08 79 C0` | same as left |
| `vcvtsd2usi rax, xmm0` | `62 F1 FF 08 79 C0` | same as left |
| `vcvtsd2usi eax, [rax+8]` | `62 F1 7F 08 79 40 01` | same as left |
| `vcvtsd2usi eax, [rax+0x40]` | `62 F1 7F 08 79 40 08` | same as left |
| `vcvttss2usi eax, xmm0` | `62 F1 7E 08 78 C0` | same as left |
| `vcvttss2usi rax, xmm0` | `62 F1 FE 08 78 C0` | same as left |
| `vcvttsd2usi eax, xmm0` | `62 F1 7F 08 78 C0` | same as left |
| `vcvttsd2usi rax, xmm0` | `62 F1 FF 08 78 C0` | same as left |
| `vcvtsd2usi eax, xmm16` | `62 B1 7F 08 79 C0` | same as left |
| `vcvttss2usi rax, xmm31` | `62 91 FE 08 78 C7` | same as left |

Five encodings that must be pinned down:

1. **`vround*` has no EVEX form**: NASM reports `invalid combination of opcode and operands` for `vroundps zmm0, zmm1, 3`, and iced does not recognize it either. The AVX-512 counterpart is `vrndscale*` (already in the table). Therefore `vroundps/pd` use `vx` (xmm/ymm) and `vroundss/sd` use explicit `xmm`, never `vzx`.
2. **`vroundss/sd` are four-operand + `NDS`**: destination `xmm`, second source into `vvvv` (`NDS`), third source `xmm/m32|m64`, trailing `imm8`; `vroundps/pd` are three-operand (destination, source, `imm8`) with no `NDS`.
3. **The destination of `vcvt*2usi` can only be a GPR (r32/r64)**: the SDM has no mask/broadcast forms, so write `NM`; the source is `xmm/m32` (`ss`) or `xmm/m64` (`sd`), `LIG` scalar, tuple by element byte `T4`/`T8`. Gated by `avx512f`.
4. **Truncating forms use `SAE`, non-truncating forms use `ER`**: iced decodes `{rne-sae}` for the non-truncating `vcvtsd2usi` (the RC bit can change rounding) and `{sae}` for `vcvttsd2usi`; the opcodes are `79` and `78` respectively.
5. **The W bit only distinguishes destination width**: W0 = `r32`, W1 = `r64`; the source element width is determined by the mnemonic (`ss`/`sd`), not by W.

**An NASM 3.02 defect found during probing (BUG-038)**: the `{er}`/`{sae}` decorators of the 8 `vcvt*2usi` above are rejected by NASM, which reports `{{rn-sae}} is not an expected decorator` / `{{sae}} is not an expected decorator`; after setting the EVEX `b` bit (bit 4 of P2) to 1, iced-x86 clearly decodes `{rne-sae}` and `{sae}`. That is, the decorators are legal at the byte level and NASM's decorator table missed the registration. Per this project's criteria, responsibility is judged by SDM + iced, with NASM only as a byte baseline; this defect is recorded in BUG-038 of `.ai/bug-log.md`, and the matrix does not treat decorator syntax as a `same` case.

## 2. Decision

### D1 Data rows (12 new rows)

Appended consecutively by mnemonic at the end of `tools/insns.dat`:

```
vroundss    xmm,xmm,xmm/m32,imm8   VEX.NDS.66.0F3A:0A/r+ib  avx
vroundsd    xmm,xmm,xmm/m64,imm8   VEX.NDS.66.0F3A:0B/r+ib  avx
vroundps    vx,vx/mvx,imm8         VEX.66.0F3A:08/r+ib      avx
vroundpd    vx,vx/mvx,imm8         VEX.66.0F3A:09/r+ib      avx
vcvtss2usi  r32,xmm/m32   EVEX.LIG.NM.ER.F3.0F:79/r.T4    avx512f
vcvtss2usi  r64,xmm/m32   EVEX.W.LIG.NM.ER.F3.0F:79/r.T4  avx512f
vcvtsd2usi  r32,xmm/m64   EVEX.LIG.NM.ER.F2.0F:79/r.T8    avx512f
vcvtsd2usi  r64,xmm/m64   EVEX.W.LIG.NM.ER.F2.0F:79/r.T8  avx512f
vcvttss2usi r32,xmm/m32   EVEX.LIG.NM.SAE.F3.0F:78/r.T4    avx512f
vcvttss2usi r64,xmm/m32   EVEX.W.LIG.NM.SAE.F3.0F:78/r.T4  avx512f
vcvttsd2usi r32,xmm/m64   EVEX.LIG.NM.SAE.F2.0F:78/r.T8    avx512f
vcvttsd2usi r64,xmm/m64   EVEX.W.LIG.NM.SAE.F2.0F:78/r.T8  avx512f
```

- `vround*` are gated by `avx` (AVX1); `vcvt*2usi` are gated by `avx512f` (consistent with the same-family signed rows).
- `vroundps/pd` use `vx` in one row covering 128/256-bit, with `L_AUTO` setting `L` by operand width; `vroundss/sd` do not write an `L` qualifier (only the xmm carrier).
- `vcvt*2usi` use explicit `LIG` + `NM` + `ER`/`SAE` + `T4`/`T8`; do not reuse the `vcvt*2si` rows (opcode and signedness differ).

### D2 Memory-access classification

Append 8 entries to `tools/xref_access.dat` (destination first):

```
vroundps    - r -
vroundpd    - r -
vroundss    - - r -
vroundsd    - - r -
vcvtss2usi  - r
vcvtsd2usi  - r
vcvttss2usi - r
vcvttsd2usi - r
```

### D3 Generator, encoder, and disassembler unchanged

- VEX's `NDS`, `/r`, `+ib`, `L_AUTO`; EVEX's `LIG`, `NM`, `ER`, `SAE`, `T4`/`T8`; and the type words `vx`/`vx/mvx`/`xmm/m32`/`xmm/m64`/`r32`/`r64` all already exist, so `tools/gen_insn_tables.py` is unchanged line-by-line.
- The disassembler shares the same data table (ADR-0053), so this batch does not change `src/lang_disasm.c`.
- Only regenerate `src/lang_insn_tables.h` (forms 2588 → **2600**, mnemonics 1296 → **1304**); `src/lang_cpu_tables.h` unchanged.

### D4 NASM defect and criteria (BUG-038)

- The undecorated syntax of `vcvt*2usi` can go into `nasm_syntax_matrix` (byte-by-byte `same`).
- The `{er}`/`{sae}` syntax is rejected by NASM 3.02 and does not enter the matrix; the unit tests of `test_lang_asm` pin the bytes (`62 F1 FF 18 79 C0`, `62 F1 7F 18 78 C0`, etc.) and use iced-x86 readback for responsibility.
- Append BUG-038 to `.ai/bug-log.md` (symptom / reproduction / root cause / disposition / lesson), and add a pointer to the NASM entry in `docs/reference/sources.md`.

### D5 Audit refresh

- After the gap-fill, the template syntax (`eax, [ebx]`) of `vcvt{s,d}2usi` and `vcvtt{s,d}2usi` succeeds on both sides: both sides succeed 1019 → **1023**, candidates 259 → **255**, undetermined 599 unchanged.
- `vround*` remains "undetermined": the template `xmm0, [eax], 1` does not hold for the four-operand (`ss/sd`) or three-operand + `imm8` (`ps/pd`) shapes, and NASM also rejects them; evidence comes from the matrix and unit tests.
- `audit_insn_coverage.py --check` must match the refreshed report byte-by-byte.

### D6 Not done in this batch: AVX10.2 saturating conversion (EVEX map 5)

The `vcvttsd2sis`/`vcvttss2sis`/`vcvttsd2usis`/`vcvttss2usis` in the audit candidates are AVX10.2 **saturating** conversions, with byte prefix `62`, `P0=0xF5`, i.e. EVEX **map 5**; the existing encoder and disassembler only have map 1/2/3 (`0F`/`0F38`/`0F3A`), and iced-x86 1.22 also decodes them as `(bad)`. Implementing them requires adding map 5/6 transmit/receive and dispatch, a new encoding capability (L2) that shares the same foundation as AVX10 FP16/BF16, and is left to the AVX10 batch.

### D7 Acceptance criteria

- `nasm_syntax_matrix` adds about 20 cases (register, memory/`disp8×4/8`, dual width, high registers, W0/W1 of unsigned conversion); every syntax NASM accepts is `same`.
- Unit tests cover the 12 rows of D1 and the five encodings of §1 byte-by-byte; negative cases: `vroundss` missing `imm8`, `vroundps zmm`, `vroundps` mixed width, `vcvtss2usi ax` (16-bit destination), `vcvtsd2usi eax, dword [rax]` (memory width mismatch), `vcvtss2usi rax` with `k1` mask, insufficient gating (`cpu sse41`/`cpu avx512f` each report a capability gap).
- Disassembler unit tests: rendering assertions and full-segment round-trip for the 12 forms.
- `check_insn_tables.py` passes; audit `--check` reproduces 1023/255/599; Debug/Release CTest all green, build with zero warnings.

## 3. Alternatives and reasons for rejection

| Alternative | Reason for rejection |
| --- | --- |
| Add VEX spec to the existing SSE `roundss/sd`/`roundps/pd` rows | The encoding spec and operand shapes both differ (SSE is three-operand, no `vvvv`); one row cannot express two prefixes |
| Use `vzx` for `vroundps/pd` in one row covering up to 512-bit | This instruction has no EVEX form (NASM/iced both reject), `vzx` would put non-existent forms into the matcher |
| Add `k`/broadcast forms to `vcvt*2usi` | The SDM destination is a GPR, with no mask or broadcast; adding them would assemble bytes hardware does not recognize |
| Use `ER` for truncating forms too | iced only decodes `{sae}` for `vcvtt*`, the RC bit is meaningless; using `ER` would let illegal decorators in |
| Reuse the `vcvt*2si` rows, only changing the mnemonic | The opcodes differ (`2C/2D` vs `78/79`) and the signed semantics differ; not an alias |
| Implement AVX10.2 saturating conversion (map 5) in the same batch | Requires adding EVEX map 5/6 encode/decode capability, an L2 new encoding capability sharing the foundation with FP16/BF16 |
| Use NASM's decorator-accepting results as matrix criteria | NASM 3.02 missed registering decorators for these two families (BUG-038); the matrix uses undecorated syntax + unit tests/iced for responsibility |
| Extend audit templates to cover four-operand rounding | Template changes require bumping `TEMPLATE_VERSION` and rerunning the full audit, belonging to ADR-0115 criteria adjustment and handled separately |

## 4. Consequences

- The audit report's grouped counts only drop 4 candidates; 4 of the 8 mnemonics, the `vround*`, remain "undetermined", so this family's persuasiveness in the audit dimension is incomplete.
- The decorator syntax of `vcvt*2usi` works under tatum but is rejected by NASM 3.02, an alignment difference caused by an external tool defect (BUG-038); users migrating between the two assemblers will encounter decorator syntax that "tatum can assemble but NASM cannot".
- After adding 12 rows the instruction table keeps growing (2600 forms / 1304 mnemonics), and the linear scan cost of form matching slowly rises with row count; F2 has already been decided not to do, so leave it for now.

## 5. Review triggers

- After a NASM upgrade starts accepting the `{er}`/`{sae}` decorators of these two families (BUG-038 closed, matrix adds decorator cases).
- After an iced-x86 upgrade, `vcvtt{s,d}2si{s,usis}` can be decoded (map 5 support ready, the AVX10 batch can start).
- An SDM revision changes the existence of `vround*` (adds an EVEX form) or the tuple/gating of `vcvt*2usi`.
- The audit `TEMPLATE_VERSION` is bumped, adding templates that cover four-operand + `imm8` shapes.
