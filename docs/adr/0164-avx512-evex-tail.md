---
title: P20 Batch 41: AVX-512 EVEX tail gaps (audit candidate closure)
adr_id: ADR-0164
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0164 P20 Batch 41: AVX-512 EVEX tail gaps

- **Status**: Accepted (2026-12-01 user selected "AVX-512 EVEX tail gaps" via option card)
- **Date**: 2026-12-01
- **Scope**: `tools/insns.dat` (6 widened lines + 4 new lines), `tools/xref_access.dat`
  (one `vpsraq` entry), `src/lang_insn_tables.h` (regenerated),
  `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`,
  `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/design-insn-tables.md`,
  `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`,
  `docs/comparison/nasm-insn-coverage-audit-2026-11.md`, `.ai/sessions/`
- **Related**: ADR-0115 (coverage audit), ADR-0002 (first-match by line order), ADR-0001 (data-driven),
  ADR-0065 D3 (memory-access classification), ADR-0133 (EVEX convention)

## 1. Background and problem

The P20 coverage audit (ADR-0115) left 47 candidates. Checking each with NASM 3.02 and this repo's binary,
the vast majority are NASM syntax sugar, data declarations, prefix directives or odd cases (the APX
instruction family, the `movsxb` alias family, `do/dy/dz`, `bswap ax`, `lea eax, 1`,
`jmpe`, etc.) and are outside this project's gap criterion. The real architectural gaps are concentrated in AVX-512 EVEX:

| Symptom | Current state |
| --- | --- |
| Register sources of `vmovdqa32/64`, `vmovdqu8/16/32/64` | data lines written as `mvzx` (memory only); `xmm0, xmm1` reports `AS103` |
| EVEX forms of `vpalignr` | only VEX xmm/ymm; zmm and `{k}{z}` report `AS108`/`AS233` |
| Variable-count EVEX forms of `vpsllq`/`vpsrlq`/`vpsraq` | only imm8 forms; `zmm, zmm, xmm` reports `AS096` |

All three are missing consistently with the SDM encoding tables, and NASM 3.02 accepts them with definite bytes.

## 2. Upstream basis and measured bytes

NASM 3.02 `-f bin`, `bits 64` measurement (field-by-field consistent with the SDM Vol.2 encoding tables):

| Source | Bytes |
| --- | --- |
| `vmovdqa32 xmm0, xmm1` | `62 F1 7D 08 6F C1` |
| `vmovdqa64 ymm0, ymm1` | `62 F1 FD 28 6F C1` |
| `vmovdqu8 xmm0{k2}, xmm3` | `62 F1 7F 0A 6F C3` |
| `vmovdqu16 zmm0, zmm1` | `62 F1 FF 48 6F C1` |
| `vmovdqu32 ymm0, ymm1` | `62 F1 7E 28 6F C1` |
| `vmovdqu64 xmm0, xmm1` | `62 F1 FE 08 6F C1` |
| `vpalignr zmm0, zmm1, zmm2, 1` | `62 F3 75 48 0F C2 01` |
| `vpalignr zmm0{k1}{z}, zmm1, [eax], 1` | `67 62 F3 75 C9 0F 00 01` |
| `vpalignr xmm0{k1}{z}, xmm1, xmm2, 1` | `62 F3 75 89 0F C2 01` |
| `vpsllq zmm0, zmm1, xmm2` | `62 F1 F5 48 F3 C2` |
| `vpsrlq zmm0, zmm1, xmm4` | `62 F1 F5 48 D3 C4` |
| `vpsraq zmm0, zmm1, xmm3` | `62 F1 F5 48 E2 C3` |
| `vpsraq ymm0, ymm1, xmm2` | `62 F1 F5 28 E2 C2` |
| `vpsraq xmm0, xmm1` (NASM two-operand shorthand) | `62 F1 FD 08 E2 C1` |
| `vpsllq zmm0, zmm1, [rax+16]` | `62 F1 F5 48 F3 40 01` |
| `vpsraq xmm0{k1}{z}, xmm1, xmm2` | `62 F1 F5 89 E2 C2` |

Reading:

- The register forms of the six moves share **opcode and prefix** with the existing memory forms; only
  `ModRM.mod=11`. At the data layer it suffices to widen the source from `mvzx` to `vzx/mvzx` — no new line
  and no encoder change is needed.
- `vpalignr`'s EVEX encoding is `EVEX.NDS.66.0F3A.W0 0F /r ib`, with a full-vector tuple
  (`[rax+64]` → `disp8=1`), so write `.TFV`; `vzx` accepts `{k}{z}` automatically.
- The count source of variable-count shifts is **`xmm/m128`**, not the same width as the data: `[rax+16]` →
  `disp8=1`, i.e. a 16-byte scale; so write `.T16`, not `.TFV` or `m512bcst`.
- `vpsraq` has no VEX form; all three EVEX lines attach to the existing `avx512f`.
- The two-operand shorthand `vpsraq xmm0, xmm1` is covered automatically by the existing NASM-dialect
  "omit the middle operand" rule (the `ol->n + 1` branch of `lang_asm.c`, ADR-0074 D3), with no new code.

## 3. Decision

**D1 Widen the register source of the six EVEX move load lines** (`mvzx` → `vzx/mvzx`)

```text
vmovdqa32   vzx,vzx/mvzx    EVEX.66.0F:6F/r.TFV      avx512f
vmovdqa64   vzx,vzx/mvzx    EVEX.W.66.0F:6F/r.TFV    avx512f
vmovdqu8    vzx,vzx/mvzx    EVEX.F2.0F:6F/r.TFV      avx512bw
vmovdqu16   vzx,vzx/mvzx    EVEX.W.F2.0F:6F/r.TFV    avx512bw
vmovdqu32   vzx,vzx/mvzx    EVEX.F3.0F:6F/r.TFV      avx512f
vmovdqu64   vzx,vzx/mvzx    EVEX.W.F3.0F:6F/r.TFV    avx512f
```

The store lines (`mvzx,vzx`) keep the memory destination unchanged; register-register is carried by the load lines,
consistent with the existing `vmovaps`/`vmovups` line shape.

**D2 Append an EVEX line for `vpalignr`** (after the two VEX lines)

```text
vpalignr    vzx,vzx,vzx/mvzx,imm8  EVEX.NDS.66.0F3A:0F/r+ib.TFV  avx512f
```

**D3 Append three EVEX lines for variable-count shifts** (`xmm/m128` count source + `.T16`)

```text
vpsllq      vzx,vzx,xmm/m128  EVEX.NDS.W.66.0F:F3/r.T16  avx512f
vpsrlq      vzx,vzx,xmm/m128  EVEX.NDS.W.66.0F:D3/r.T16  avx512f
vpsraq      vzx,vzx,xmm/m128  EVEX.NDS.W.66.0F:E2/r.T16  avx512f
```

Line order is after the existing imm8 lines: undecorated xmm/ymm three-operand still matches the VEX line first
with unchanged default bytes; decorated or zmm forms fall through to the EVEX line.

**D4 `vpsraq` memory-access classification**: change `vpsraq - r -` to `- r r` in `xref_access.dat`
(the third operand of the variable-count form can access memory).

**D5 No additions**: encoding kinds, roles, type words, capability keys, diagnostic codes and C code are all unchanged.

## 4. Rejected alternatives

| Alternative | Reason for rejection |
| --- | --- |
| Add a separate `vzx,vzx` line for each of the six moves | Equivalent to widening `mvzx` but with 6 more lines; the existing `vmovaps` already covers both sources in a single `vzx/mvzx` line |
| Also widen the store lines to allow registers | The store direction's destination must be memory; widening it would make `vmovdqa32 xmm0, xmm1` match the store line and change bytes |
| Write the variable count as `vzx/mvzx` or `.TFV` | Measured `[rax+16]` → `disp8=1`, a 16-byte scale; full-vector would encode the wrong displacement |
| Add broadcast to the variable count | The SDM has no broadcast form; EVEX.b is illegal on this encoding |
| Implement APX in this batch as well (`push2`/`pop2`/`AADD`, etc.) | Requires REX2 prefix, EVEX map4, EGPR/NDD infrastructure; an independent large L2/L3 project |
| Also do the `movsxb`/`movzxw`/`salx` aliases and `do/dy/dz` in this batch | NASM syntax sugar, a different category from the EVEX tail gaps; mixing batches blurs the criterion |
| Follow odd cases such as `bswap ax`, `lea eax, 1`, `jmpe` | Redundant/undocumented forms accepted by NASM itself, with no SDM basis |

## 5. Verification and risks

- **Red phase**: the three form categories above currently report `AS103`/`AS108`/`AS096` respectively.
- **Positive cases**: one unit test per measured byte string (16); covering three widths, `{k}{z}`, `disp8×16`
  and `disp8×64`, and the two-operand shorthand.
- **Negative cases**: `vpsllq zmm0, zmm1, zmm2` (count source not xmm),
  `vpalignr zmm0, zmm1, ymm2, 1` (width mismatch),
  `vmovdqa32 zmm0, xmm1` (width mismatch), missing CPU capability.
- **Disassembly**: at least one DecCase and full round-trip per new form.
- **Matrix**: add `tc224-*`, all `same`; no new mismatches in the full matrix.
- **Audit**: rerun `audit_insn_coverage.py`, candidates 47→**44**, both-sides-success
  1231→**1234**; verify the report with `--check`.
- **Generated artefacts**: forms 3499→**3503**, mnemonics 1692, capability keys 97, type words 91 unchanged;
  `insns.dat` 4256→**4260** lines (including comments).
- **Risks**: widening the move sources only adds accepted inputs; existing memory-form bytes are unchanged; the
  `.T16` of the new EVEX shift lines is the only error-prone point, pinned by `[rax+16]`/`[rax+64]` boundaries.

## 6. Review triggers

- When the SDM adds broadcast to variable-count shifts or changes the tuple, open a separate batch.
- When NASM corrects the encoding convention of `vpsraq` or `vpalignr`, recheck this batch's bytes.
- When APX / aliases / data-declaration syntax sugar are decided for inclusion, open separate ADRs for each.
