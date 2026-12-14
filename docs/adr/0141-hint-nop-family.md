---
title: P20 Batch 21: HINT_NOP reserved multi-byte NOP family
adr_id: ADR-0141
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0141 P20 Batch 21: HINT_NOP reserved multi-byte NOP family

- **Status**: Accepted (2026-11-30, user confirmed "start work per the plan": 23 mnemonics / 69 forms, all under the empty capability key `-`)
- **Date**: 2026-11-30
- **Scope**: `tools/insns.dat` (69 forms), `tools/xref_access.dat` (23 entries), `tools/gen_insn_tables.py` (allow `_` in mnemonics, see §3 D4), `src/lang_insn_tables.h` (regenerated), `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`, audit report, `.ai/sessions/`
- **Related**: ADR-0054 (evidence hierarchy), ADR-0065 D3 (memory-access classification), ADR-0115 D5 (each candidate gap-fill needs its own ADR/TC), ADR-0140 (previous batch, remaining candidates identified)

## 1. Background and problem

The candidate table of the audit report `docs/comparison/nasm-insn-coverage-audit-2026-11.md` lists 23 entries `hint_nop21`–`hint_nop43` from the NASM 3.02 documentation; tatum reports `AS121: unsupported instruction` for all of them. `insns.dat` currently has only `nop void FIXED.90` and no ModRM forms for `0F 18`–`0F 1D`.

This batch adds 23 mnemonics / 69 forms, all under the empty capability key `-` (as for the existing `nop`; these encodings are architectural NOPs with no CPUID gating): three rows per mnemonic, namely `r16/m16` (`SSE.66.0F:opcode/reg`), `r32/m32` (`SSE.NP.0F:opcode/reg`) and `r64/m64` (`SSE.W.NP.0F:opcode/reg`). No new capability keys, CPU presets, type words, `BC` markers or diagnostic codes; zero changes to the encoder and disassembler cores.

## 2. Upstream basis and measured bytes

The `NOP` page of SDM/Felix Cloutier lists `NP 0F 1F /0 NOP r/m16` and `NOP r/m32`, with Operand 1 as `ModRM:r/m (r)`, and explicitly states that registers are not read and no memory operation is initiated. The other `/reg` values of `0F 18`–`0F 1D` belong to the same set of reserved multi-byte NOP encodings; the NASM 3.02 documentation names them `hint_nop1`–`hint_nop43`, and the audit candidates take 21–43. Under the evidence hierarchy of ADR-0054, SDM supplies the encoding family and semantics, while mnemonic names and byte-for-byte criteria come from the reference implementation NASM 3.02; decoder fields are not used to infer hardware behaviour.

Mapping from mnemonic numbers to opcode/reg (derived from full-family NASM 3.02 measurements):

| Number | Opcode | ModRM.reg |
| --- | --- | --- |
| 1–7 | `0F 18` | 1–7 |
| 8–15 | `0F 19` | 0–7 |
| 16–23 | `0F 1A` | 0–7 |
| 24–31 | `0F 1B` | 0–7 |
| 32–39 | `0F 1C` | 0–7 |
| 40–43 | `0F 1D` | 0–3 |

Placement of 21–43 in this batch: `0F 1A /5`–`/7` (21–23), `0F 1B /0`–`/7` (24–31), `0F 1C /0`–`/7` (32–39), `0F 1D /0`–`/3` (40–43).

Measured with NASM 3.02 (`bits 64`, `-f bin`; the sole byte source for all comparisons in this batch):

| Source | Bytes | Key fields |
| --- | --- | --- |
| `hint_nop21 ax` | `66 0f 1a e8` | `0F1A /5`, 66 prefix |
| `hint_nop21 eax` | `0f 1a e8` | same as above, no 66 |
| `hint_nop21 rax` | `48 0f 1a e8` | REX.W |
| `hint_nop21 [rax]` | `66 0f 1a 28` | default 16-bit operand |
| `hint_nop21 dword [rax]` | `0f 1a 28` | explicit 32-bit |
| `hint_nop21 r8w` | `66 41 0f 1a e8` | REX.B extends rm |
| `hint_nop43 ax` | `66 0f 1d d8` | `0F1D /3` |
| `hint_nop8 ax` | `66 0f 19 c0` | `0F19 /0` (family-first boundary, probe only) |

Having three widths coexist for a fixed `/reg` follows the `rdrand` precedent (`SSE.66.0F:C7/6`, `SSE.NP.0F:C7/6`, `SSE.W.NP.0F:C7/6`). The memory-access classification is `a` per ADR-0065 D3 (`r/m` may be memory, but NOP neither reads nor writes data).

## 3. Decisions

1. **Data gap-fill**: append only 69 rows to `insns.dat` and 23 entries to `xref_access.dat`, then regenerate `lang_insn_tables.h`; no encoder source change.
2. **Gate `-`**: as for `nop`, `clac` and `stac`, no new capability key; NASM 3.02 imposes no `cpu` requirement on these mnemonics.
3. **Complete widths**: keep the three rows of a mnemonic adjacent, `r16/m16`, `r32/m32`, `r64/m64`, so already-measured forms such as `rax`/`r8w`/explicit `dword [rax]` do not leave new byte differences.
4. **Generator deviation D4**: `gen_insn_tables.py` previously restricted mnemonics strictly to `isalnum()` and rejected the `_` in NASM names. The identifier rules of `src/lang_lexer.c` already permit `_` anywhere, and mnemonics are only string keys in the generated artifact, so the check is relaxed to "lowercase alphanumeric or `_`", without changing the verdict on any existing row.
5. **Scope boundary**: take only audit candidates 21–43. `hint_nop1`–`hint_nop20` are likewise reserved NOP aliases accepted by NASM, but are absent from the NASM documentation candidate table and are left for a separate later batch. SDM's multi-byte `0F 1F /0 NOP r/m16/r/m32` form is also missing, but adding it would change the row group of the existing `nop` mnemonic, so it is handled in another batch and is untouched here.

## 4. Rejected alternatives

| Alternative | Why rejected |
| --- | --- |
| Fill all 43 family members at once | 1–20 are not in the audit candidates or the NASM documentation list; without independent criteria a mixed batch only widens the unsupported scope |
| Add only the `ax`/`eax` rows and omit r64 | NASM measurements accept `rax` and `r8w`; leaving them out would create new byte differences |
| Parse `0F 18`–`0F 1D` as `nop` aliases in the encoder | Mnemonic names carry fixed numbers, so static data rows are more direct; a source change would affect every NOP path |
| Create a `hintnop` capability key | No corresponding CPUID bit; NASM has no gating, so a new key would make default assembly fail |
| Classify the `/reg` memory forms as `r`/`w` | SDM states NOP initiates no memory operation, so ADR-0065 D3 requires `a` |
| Rename mnemonics to `hintnopNN` to bypass the generator check | Would lose the NASM names and invalidate both the diff matrix and the audit criteria; relaxing the check affects only name validity, not encode logic |
| Add a static alias table for `hint_nopNN` in source | Adds one more lookup layer than the generator relaxation, and the alias table would only accept the special case of an immediate zero, which does not fit pure register/memory forms |

## 5. Verification and risks

- Red stage: the 23 mnemonics report `AS121` in assembly unit tests and the matrix, and disassembly cases fail.
- Green stage: 69 data rows + 23 xref entries; `gen_insn_tables.py` and `check_insn_tables.py` pass; all new matrix entries are `same`, unit tests and disassembly round trips are green, and negative cases (unsupported pseudo-mnemonics, wrong widths) stay rejected.
- After audit regeneration candidates go 169→146 (measurement-based), with byte-for-byte reproduction by `--check`.
- Risks: the mnemonic-number→opcode/reg mapping is derived from NASM measurements, so the full mapping must be kept in the ADR table. The `r16/m16` forms combined with fixed `/reg` are already accepted by the generator, so there is no need to fall back to pure register operands; the only tool change is the underscore relaxation of D4.
