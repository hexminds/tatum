---
title: P20 Batch 29: Masked VMOVW load form
adr_id: ADR-0150
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0150 P20 Batch 29: Masked VMOVW load form

- **Status**: Accepted (2026-12-01, user confirmed "start work per the plan")
- **Date**: 2026-12-01
- **Scope**: `tools/insns.dat` (1 form), `src/lang_insn_tables.h` (regenerated), `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`, `docs/comparison/nasm-insn-coverage-audit-2026-11.md` (`--check` re-verification only), `.ai/sessions/`
- **Related**: ADR-0145 (zero-extending partial vector copy, which defined this batch's scope), ADR-0074 (NASM dialect), ADR-0133 (EVEX MAP5 foundation), ADR-0065 D3 (memory-access classification)

## 1. Background and problem

ADR-0145 filled four zero-extending partial vector copy forms (`vmovd xmm,xmm`, `vmovw xmm,xmm`, `vmovw xmm,r16/m16`, `vmovw r16/m16,xmm`) and explicitly left the `vmovw xmm{k}{z},r/m16` form of NASM manual F.1.103 for a separate later batch in §3. All four rows are currently marked `NM` (no mask or broadcast), so `vmovw xmm0{k1}, ax` reports `AS213: instruction 'vmovw' does not accept mask or broadcast decorators`.

NASM 3.02 measurements show that masking is available only in the **load** direction:

| Source (`bits 64`) | NASM result | Bytes |
| --- | --- | --- |
| `vmovw xmm1{k1}{z}, word [rax]` | accepted | `62 F5 7D 89 6E 08` |
| `vmovw xmm1{k1}, word [rax]` | accepted | `62 F5 7D 09 6E 08` |
| `vmovw xmm1{k1}{z}, [rax]` | accepted (default 16-bit) | `62 F5 7D 89 6E 08` |
| `vmovw xmm1{k1}{z}, ax` | accepted | `62 F5 7D 89 6E C8` |
| `vmovw xmm1{k1}{z}, r8w` | accepted | `62 D5 7D 89 6E C8` |
| `vmovw xmm1{k1}{z}, eax` | rejected (`mask not permitted`) | — |
| `vmovw xmm1{k1}{z}, xmm2` | rejected (`mask not permitted`) | — |
| `vmovw word [rax]{k1}, xmm1` | rejected (`mask not permitted`) | — |
| `vmovw ax{k1}, xmm1` | rejected (`mask not permitted`) | — |

In other words, the mask attaches only to an `xmm` destination and the source can only be `r16/m16`; the store direction and the vector-to-vector (F3) direction accept no mask.

This batch adds **1 form**: `vmovw xmm{k}{z}, r16/m16`, under the existing `avx10-2` key. No new capability key, CPU preset, type word, `BC` marker or diagnostic code; no change to the encoder and disassembler cores.

## 2. Upstream basis and measured bytes

SDM's `VMOVW` page (NASM manual F.1.103) lists a write mask on the load direction, with an `xmm` destination and an `r32/m16` source; NASM 3.02 accepts only the 16-bit GPR source (`ax`/`r8w`), consistent with the existing `r16/m16` type word. Under the evidence hierarchy of ADR-0054, encoding and mask permissions come from SDM and byte-for-byte criteria from NASM 3.02.

Byte fields: in `62 F5 7D 89 6E 08`, `P1=7D` (W=0, vvvv=1111, pp=66) and `P2=89` (z=1, b=0, aaa=001), i.e. `{k1}{z}` with no broadcast; `P2=09` for `{k1}` without `{z}`. The `P0=D5` of `r8w` is merely the REX.B equivalent bit.

## 3. Decisions

1. **Rewrite the existing load row**: change `EVEX.NM.66.M5:6E/r.T2` of `vmovw xmm,r16/m16` to `EVEX.66.M5:6E/r.T2` (drop `NM`). The generator forbids duplicate forms of one mnemonic with the same operand signature (`insns.dat:720` and `:719` would be judged ambiguous), so a single-row rewrite is the only viable pure-data solution.
2. **Leave the other three rows unchanged**: `vmovw xmm,xmm` (F3) and `vmovw r16/m16,xmm` (store) keep `NM`; undecorated encodings and rendering are unchanged, and masked inputs are carried only by the rewritten load row.
3. **Load direction only**: store and vector-to-vector directions keep `NM`, since NASM and SDM both reject masking there.
4. **No xref change**: `xref_access.dat` already has `vmovw w r`, and the rewritten row belongs to the same mnemonic, so no new entry is needed.
5. **Gating unchanged**: keep the existing `avx10-2` key (inheriting `avx512f`/`avx512vl` via `avx10-1`); no new capability key.

## 4. Rejected alternatives

| Alternative | Why rejected |
| --- | --- |
| Add a new masked row alongside the existing `NM` row | The generator rejects duplicate forms of one mnemonic with the same operand signature (`insns.dat:720 ... duplicates line 719`); splitting the signature would require changing a type word or operand shape, at greater cost |
| Allow masking in the store direction | NASM 3.02 reports `mask not permitted` and SDM grants a write mask only for the xmm destination; allowing it would produce illegal encodings |
| Allow masking in the vector-to-vector (F3) direction | NASM 3.02 rejects it and that direction has no write-mask semantics |
| Allow an `r32` source with a mask | NASM 3.02 rejects `eax`, and this conflicts with the existing `r16/m16` type word |
| Create a `vmovw` capability key | No corresponding CPUID bit; `avx10-2` already covers it |
| Add `m16bcst` or a broadcast row | VMOVW has no broadcast form and `{1toN}` is measured as unavailable in NASM |

## 5. Verification and risks

- Red stage: positive cases such as `vmovw xmm0{k1}, ax` report `AS213` and disassembly cases fail.
- Green stage: one data row; `gen_insn_tables.py` and `check_insn_tables.py` pass; all new matrix entries are `same`; unit tests and disassembly round trips are green; negative cases (store mask, vector mask, `eax` source, broadcast) stay rejected.
- Audit: counts are expected to stay unchanged (the template does not cover this form); regenerate and re-verify with `--check`.
- Risks: after dropping `NM`, the load row carries both undecorated and masked inputs; `{z}` without `{k}` is rejected by the existing EVEX check, `{1toN}` by the `m16` type word, and `{sae}` because the row has no `SAE` flag. Disassembly cases must cover both "no aaa" and "aaa/different k" paths. iced-x86 1.22 cannot decode MAP5, so byte-for-byte checks use NASM 3.02 only.
