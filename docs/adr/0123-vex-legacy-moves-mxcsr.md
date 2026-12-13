---
title: The VEX legacy move and MXCSR state family (vmovhlps and 9 others)
adr_id: ADR-0123
version: 1.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0123 The VEX legacy move and MXCSR state family

- **Status**: Accepted (2026-11-30T10:44:50+08:00; the user chose "VEX legacy move/MXCSR family (recommended)" on the option card)
- **Date**: 2026-11-30
- **Impact scope**: `tools/insns.dat` (14 data rows), `tools/xref_access.dat` (5 memory-access classifications), `src/lang_insn_tables.h` (generated artifact), `tests/compare_nasm/nasm_syntax_matrix.py`, `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `docs/syntax-v0.1.md`, `docs/comparison/nasm-insn-coverage-audit-2026-11.md`
- **Related**: ADR-0115 (coverage audit), ADR-0117 (pure data-row filling), ADR-0074 D3 (NASM's two-operand spelling that omits the middle register)

## 1. Background and problem

The TC-163 audit report lists 10 mnemonics as candidates. A read-only probe (`temp/probe171`) confirms that **what is missing is only the names and data rows**: the encodings are all within the existing VEX specification, and the VEX machinery (`NDS`/`vvvv`, `/s`, `L=0`, the `NP`/`66` prefix, the `0F38` map) needs no extension.

| Source (`bits 64`) | NASM 3.02 bytes |
| --- | --- |
| `vmovhlps xmm0, xmm1, xmm2` | `C5 F0 12 C2` |
| `vmovlhps xmm0, xmm1, xmm2` | `C5 F0 16 C2` |
| `vmovhpd xmm0, xmm1, [rax]` | `C5 F1 16 00` |
| `vmovhpd [rax], xmm0` | `C5 F9 17 00` |
| `vmovhps xmm0, xmm1, [rax]` | `C5 F0 16 00` |
| `vmovhps [rax], xmm0` | `C5 F8 17 00` |
| `vmovlpd xmm0, xmm1, [rax]` | `C5 F1 12 00` |
| `vmovlpd [rax], xmm0` | `C5 F9 13 00` |
| `vmovlps xmm0, xmm1, [rax]` | `C5 F0 12 00` |
| `vmovlps [rax], xmm0` | `C5 F8 13 00` |
| `vmovntdqa xmm0, [rax]` | `C4 E2 79 2A 00` |
| `vmaskmovdqu xmm0, xmm1` | `C5 F9 F7 C1` |
| `vldmxcsr [rax]` | `C5 F8 AE 10` |
| `vstmxcsr [rax]` | `C5 F8 AE 18` |

With a `0x67` address-size prefix, NASM puts `67` before the VEX prefix (`67 C5 F1 16 00` etc.), consistent with tatum's existing "statement-level prefix emitted first" behaviour.

Two points bear directly on this batch's approach:

- **Omitting the middle register**: the audit template writes two-operand abbreviations (`vmovhlps xmm0, xmm1`, `vmovhpd xmm0, [eax]`). NASM expands them into "the destination doubles as the middle source" (`vmovhlps xmm0, xmm0, xmm1` = `C5 F8 12 C1`). tatum's `--syntax nasm` already has the same rule (ADR-0074 D3, the "omittable operand" branch in `lang_asm.c`), so registering the three-operand form in the data table is enough for it to hold automatically.
- **Gating**: these 10 are all VEX forms, so they are gated `avx` per the existing AVX-row approach; `vmovntdqa`'s SSE version is SSE4.1, but the VEX version belongs to AVX.

Judged to be an **omission, not an intentional deviation**: the SDM defines these as the regular VEX.128 forms of `VMOVHLPS`/`VMOVLHPS`/`VMOVHPD`/`VMOVHPS`/`VMOVLPD`/`VMOVLPS`/ `VMOVNTDQA`/`VMASKMOVDQU`/`VLDMXCSR`/`VSTMXCSR`, and the legacy counterparts (`movhlps`/`movlhps`/`movhpd`/`movhps`/`movlpd`/ `movlps`/`movntdqa`/`maskmovdqu`/`ldmxcsr`/`stmxcsr`) are all already in the table — what is missing are the same family's VEX rows.

## 2. Decisions

- **D1 Add 14 data rows** (the AVX data-move section of `tools/insns.dat`):

  ```
  vmovhlps    xmm,xmm,xmm   VEX.NDS.NP.0F:12/r      avx
  vmovlhps    xmm,xmm,xmm   VEX.NDS.NP.0F:16/r      avx
  vmovhpd     xmm,xmm,m64   VEX.NDS.66.0F:16/r      avx
  vmovhpd     m64,xmm       VEX.66.0F:17/s          avx
  vmovhps     xmm,xmm,m64   VEX.NDS.NP.0F:16/r      avx
  vmovhps     m64,xmm       VEX.NP.0F:17/s          avx
  vmovlpd     xmm,xmm,m64   VEX.NDS.66.0F:12/r      avx
  vmovlpd     m64,xmm       VEX.66.0F:13/s          avx
  vmovlps     xmm,xmm,m64   VEX.NDS.NP.0F:12/r      avx
  vmovlps     m64,xmm       VEX.NP.0F:13/s          avx
  vmovntdqa   xmm,m128      VEX.66.0F38:2A/r        avx
  vmaskmovdqu xmm,xmm       VEX.66.0F:F7/r          avx
  vldmxcsr    m             VEX.NP.0F:AE/2           avx
  vstmxcsr    m             VEX.NP.0F:AE/3           avx
  ```

  The three-operand `vmovhlps`/`vmovlhps` use `NDS`: the second operand is the SSD middle source (into `vvvv`), and the third is the ModRM `rm`; the two-operand abbreviation is filled in by the existing `--syntax nasm` expansion rule, not a separate form in the data table. `m64`/`m128`/`m` are all existing type words, and the omittable-width semantics match `vmovsd` and `ldmxcsr`.
- **D2 No new type word, no generator change, no encoder change**: this batch only adds data rows and memory-access classifications; `K_VPATH`, the `NDS` role, the `/s` store form, and `L_AUTO` are all sufficient.
- **D3 Memory-access classification** (`tools/xref_access.dat`): `vmovhpd:3 - - r`, `vmovhpd:2 w -`, `vmovhps:3 - - r`, `vmovhps:2 w -`, `vmovlpd:3 - - r`, `vmovlpd:2 w -`, `vmovlps:3 - - r`, `vmovlps:2 w -`, `vmovntdqa - r`, `vldmxcsr r`, `vstmxcsr w`. The operands of `vmovhlps`/`vmovlhps`/`vmaskmovdqu` are all registers, so they are not registered.
- **D4 Criteria**: matrix adds 18 cases (14 full forms + 4 omit-the-middle abbreviations), unit tests assert byte-for-byte the three-operand, store, and `0x67` variants; the disassembly round-trip covers all 14; audit candidates 323 → **313**.

## 3. Alternatives and why they were rejected

| Option | Reason for rejection |
| --- | --- |
| Only register the audit template's two-operand abbreviations | The three-operand form is the SDM's canonical form, and disassembly output is three-operand; registering only the abbreviation would make the disassembly product impossible to re-assemble |
| Add a `m32` type word for `vldmxcsr`/`vstmxcsr` | The existing `ldmxcsr m`/`stmxcsr m` are registered with unrestricted width; a new type word would only introduce two approaches within one family |
| Gate `vmovntdqa` as `sse41` | The VEX form belongs to AVX; `sse41` would reject an AVX-only CPU configuration |
| Also fill NASM's self-accepted malformed spellings like `vmovd xmm0, xmm1` | The SDM has no such form; it is NASM's lax matching, not a coverage gap of this project (see ADR-0115 D5 for the audit approach) |
| Also fill the AVX-512 EVEX versions of `vmovhpd`/`vmovlpd` etc. | Those belong to the new AVX-512 extension family, needing a separate ADR and gating check; this batch only takes the VEX legacy family |

## 4. Consequences

**Positive**: fills the most common VEX-era half/low 64-bit moves and MXCSR state instructions, dropping 10 audit candidates at once; the disassembler gets decoding for free from the single source, with no extra branch to write.

**Negative**: instruction-table mnemonics 1219 → **1229**, forms 2482 → **2496**; matrix 270 → **288**; `test_lang_asm` and `test_lang_disasm` check items grow in step.

**Review triggers**: if the AVX-512 EVEX versions of the same family are filled later, the `m64` tuple compression (`.T8`/`.T4`) and mask-decorator approach must be re-checked.

**Acceptance**: 18 matrix cases byte-for-byte identical; unit-test positive and negative cases pass; disassembly round-trip consistent; audit candidates 323 → 313 and `--check` reproduces byte-for-byte; Debug/Release CTest green with zero build warnings.
