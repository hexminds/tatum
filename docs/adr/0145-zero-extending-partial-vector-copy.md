---
title: "P20 Batch 24: Zero-extending partial vector copy"
adr_id: ADR-0145
version: 0.6
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-21
source_of_truth: false
---

# ADR-0145 P20 Batch 24: Zero-extending partial vector copy

- **Status**: Accepted (2026-12-01T01:44:48+08:00, user confirmed "start work per the plan": four data rows plus one xref, all under the existing `avx10-2`; masked VMOVW in a separate batch)
- **Date**: 2026-12-01
- **Scope**: `tools/insns.dat`, `tools/xref_access.dat`, `src/lang_insn_tables.h` (regenerated), `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`, `docs/comparison/nasm-insn-coverage-audit-2026-11.md`, `docs/adr/README.md`, `.ai/sessions/`
- **Related**: INV-02 / INV-04 (generated artifact and first-match), ADR-0002 (row order is semantics), ADR-0054 (evidence hierarchy), ADR-0115 D5 (candidate does not equal defect), ADR-0133 (EVEX M5/M6), ADR-0136 (AVX10 key division), ADR-0144 (previous batch)

## 1. Background and problem

Two of the audit report's 138 candidates belong to one family: `vmovd xmm0, xmm1` (tatum `AS105`: the second operand must be r32/m32) and `vmovw xmm0, xmm1` (tatum `AS121`: mnemonic unsupported). NASM 3.02 manual F.1.114 "AVX10.2 Zero-extending partial vector copy instructions" lists four forms: `VMOVD xmmreg,xmmrm32`, `VMOVD xmmrm32,xmmreg`, `VMOVW xmmreg,xmmrm16`, `VMOVW xmmrm16,xmmreg`; the vector-destination forms write the low 32/16 bits of the source into the destination vector register and zero the upper bits.

The current `insns.dat` already has VEX and EVEX(66) rows for `vmovd xmm,r32/m32` and `vmovd r32/m32,xmm`, but **no** vector-source-to-vector-destination form; `vmovw` is not registered at all. F.1.84 (AVX-512) and F.1.103 (AVX512-FP16) of `temp/nasmdoc.txt` also list 66 forms with the same bytes, where VMOVW with a vector destination allows `{k}/{z}`; this batch handles only the four decorator-free forms of F.1.114.

NASM 3.02 `-f bin`, `bits 64` byte-for-byte measurements (local `temp/probe-zeroext.py`):

| Source | NASM bytes | Current tatum |
| --- | --- | --- |
| `vmovd xmm0, xmm1` | `62 f1 7e 08 7e c1` | `AS105` |
| `vmovw xmm0, xmm1` | `62 f5 7e 08 6e c1` | `AS121` |
| `vmovw xmm0, ax` | `62 f5 7d 08 6e c0` | `AS121` |
| `vmovw ax, xmm0` | `62 f5 7d 08 7e c0` | `AS121` |
| `vmovd xmm0, eax` | `c5 f9 6e c0` (VEX short form) | same bytes |
| `{evex} vmovd xmm0, eax` | `62 f1 7d 08 6e c0` | covered by existing EVEX(66) row |
| `vmovd xmm16, xmm31` | `62 81 7e 08 7e c7` | `AS105` |
| `vmovw xmm16, xmm31` | `62 85 7e 08 6e c7` | `AS121` |

Prefix reading: `62 f1` is EVEX map 0F and `62 f5` is EVEX MAP5 (ADR-0133); `7e`/`7d` in P2 are F3/66 respectively, W=0, vvvv reserved, P3=`08` means no mask/broadcast. In other words vector-source and r/m-source forms are **distinguished by pp**, with opcodes `0F:7E` and `M5:6E` (load) / `M5:7E` (store); this is not a new mapping.

NASM also rejects `vmovd xmm0{k1},eax`, `vmovd dword [rax]{k1},xmm0`, `vmovw xmm0{k1},xmm1` and `vmovw word [rax]{k1},xmm0` (`mask not permitted on this operand`), but accepts `vmovw xmm0{k1},ax` (`62 f5 7d 09 6e c0`). The last case is not covered by this batch; see §3 and §4.

## 2. Decisions

### D1 Reuse the existing `avx10-2` key, no new capability key or model preset

All four new forms go under the existing `avx10-2` of `tools/cpus.dat` (parent `avx10-1`, `[isa]` bit order unchanged); no model preset change and no new diagnostic code. `tools/cpus.dat` and `src/lang_cpu_tables.h` have **zero changes** in this batch.

The basis is the AVX10_2 feature flag of F.1.114; VMOVW also appears under the AVX512FP16 name in F.1.103 with identical bytes, but only one EVEX row is allowed per operand signature (the generator rejects a duplicate signature), so a single gate is chosen rather than two same-signature rows with different keys. `cpu avx10-2` enables all four rows; with only `cpu avx512fp16` (or model preset `sapphirerapids`) the four rows are still gated out, which is recorded as a known cost in §4.

### D2 Add four data rows

Append one `vmovd` row after the existing EVEX(66) row of `vmovd` in `tools/insns.dat`, followed immediately by three rows of the new mnemonic `vmovw` (keeping mnemonics consecutive):

```
vmovd       xmm,xmm         EVEX.NM.F3.0F:7E/r.T4      avx10-2
vmovw       xmm,xmm         EVEX.NM.F3.M5:6E/r.T2      avx10-2
vmovw       xmm,r16/m16     EVEX.NM.66.M5:6E/r.T2      avx10-2
vmovw       r16/m16,xmm     EVEX.NM.66.M5:7E/s.T2      avx10-2
```

- The fixed 128-bit `xmm` destination determines LL=0, so no `L0`/`LIG` is needed; `T4`/`T2` correspond to 32/16-bit scalar elements; `NM` means `{k}/{z}/{1toN}` are not accepted.
- The r/m32 source of `vmovd` continues to be handled by the existing `EVEX.NM.66.0F:6E/r.T4` row (`{evex} vmovd xmm0,eax` = `62 f1 7d 08 6e c0`); the new row covers only vector sources, and no new type word that could express both xmm and r/m32 is introduced.
- Existing `vmovd` bytes, VEX/EVEX row order and all mnemonics stay as they are; the new rows fall inside their own mnemonic block and must pass both `forms of '<mn>' must be consecutive` and the same-signature ambiguity check. Disassembly gains all four decodings automatically from the single data source.

### D3 Add memory-access classification only for `vmovw`

`tools/xref_access.dat` already has `vmovd   w r`, which the new `vmovd` row reuses unchanged; add one `vmovw   w r` entry (destination fully overwritten, source read-only). If the generator rejects a row for a missing classification, check the spelling first rather than registering a duplicate `vmovd`.

### D4 Verification criteria

- **Red → green**: add failing cases and record the red stage first, then add data rows; the green stage passes unit tests, matrix and disassembly.
- `nasm_syntax_matrix`: add `tc202-*` cases covering register and memory forms of all four rows (including one high-register case each for `xmm16/xmm31`), all expecting `same`; add two guard cases confirming that `vmovd xmm0,eax` is still VEX `c5 f9 6e c0` and `{evex}` is still `62 f1 7d 08 6e c0`.
- `test_lang_asm`: assert the NASM bytes of §1 case by case; negative cases cover insufficient capability outside `cpu avx10-2`, rejection of zmm/mask forms of `vmovd`/`vmovw`, and zero change to existing default bytes.
- `test_lang_disasm`: one DecCase for each of the four new encodings plus a full round trip.
- Audit regeneration with `--check`: candidates expected 138 → **136** (`vmovd
  xmm0,xmm1` and `vmovw xmm0,xmm1` covered); successes on both sides and undecided
  counts, if changed by template coverage, must be filled from the script's authoritative figures, not by hand.
- `check_insn_tables.py`, `check_doc_cpu_names.py`, documentation gates, Debug/Release build and full CTest (0 warnings); forms 3134 → **3138**, mnemonics 1512 → **1513**, capability keys still **81**, one more line in `xref_access.dat`.

## 3. Alternatives and reasons for rejection

| Alternative | Why rejected |
| --- | --- |
| Attach VMOVW to `avx512fp16` and VMOVD to `avx10-2` | Only one EVEX row per operand signature is allowed; two rows with different gates are rejected outright by the generator's same-signature ambiguity check, and one row would make F.1.114 VMOVW unencodable under `cpu avx10-2` |
| Accept masking on the VMOVW vector destination (`vmovw xmm{k}{z},ax`) | Belongs to the AVX512FP16 form of F.1.103 and needs a second same-signature row or a changed key semantics; not covered by audit candidates, so a separate ADR/TC is clearer |
| Add `avx512fp16` as a parent of `avx10-2` | A parent is a whole-family capability closure and would make **all** AVX10.2 instructions require FP16, changing the gating semantics of 42 existing mnemonics |
| Create a `zero-extend-copy` capability key | These four forms have no independent CPUID bit; a new key would merely duplicate an existing one and create a second set of gating names |
| Add an `xmm/r32/m32` type word and write the F3 row as `xmm,xmm/r32/m32` | NASM uses 66 for the EVEX r/m32 source (`62 f1 7d 08 6e`), not F3; merging would encode the wrong pp, and the existing 66 row already covers it |
| Make the encoder generally select 66/F3 from pp | Would affect every VMOVD/VMOVQ form in the table, beyond a data-only batch |

## 4. Consequences

**Positive**

- Both audit candidates are cleared; all four forms of NASM manual F.1.114 can be encoded and decoded, with high registers and memory sources byte-for-byte identical to NASM 3.02.
- No capability keys, model presets, encoder/disassembler source or diagnostic codes are touched; existing bytes and generated-table structure are unchanged.

**Negative**

- `cpu avx512fp16` / model `sapphirerapids` cannot encode these four rows (the gate accepts only `avx10-2`); masked VMOVW (`vmovw xmm0{k1},ax`) is also still unencodable. Both are known uncovered forms to be handled in a separate ADR/TC.
- The semantics of the `avx10-2` key are extended to carry VMOVD/VMOVW zero-extending copies; if an independent CPUID key is split out later, these four data rows must migrate.
- `NM` is an implicit contract: removing it later to support masking would also wrongly enable masking for the F3 vector-source and store forms, so NASM behaviour must be rechecked as a pair.

## 5. Review triggers

- A new NASM version changes the pp/opcode of F.1.114 or the default encoding choice;
- coverage of `vmovw xmm{k}{z},r/m16` or any F.1.103 masked form is needed;
- the parent/model presets of `avx10-2` change so that `cpu avx10-2` and `cpu avx512fp16` no longer equivalently cover this batch's forms;
- extended audit templates reveal new zero-extending-copy candidates;
- SDM's MAP5/pp fields for VMOVW disagree with the NASM 3.02 measurements.

## 6. Basis

- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`: candidates `vmovd xmm0,xmm1` / `vmovw xmm0,xmm1` (snapshot of 138).
- `temp/nasmdoc.txt` F.1.84, F.1.103, F.1.114 (NASM 3.02 manual appendix); the `-f bin` byte-for-byte measurements in `temp/probe-zeroext.py` / `temp/probe-zeroext.txt` (NASM 3.02 compiled Jun 28 2026).
- Header rules of `tools/insns.dat`, `tools/gen_insn_tables.py` (same-signature / same-mnemonic row-order checks), and the parent semantics in the header of `tools/cpus.dat`.
- `docs/charter.md` §5 INV-02 / INV-04 / INV-06; `docs/process/tdd-policy.md` (red→green evidence).
