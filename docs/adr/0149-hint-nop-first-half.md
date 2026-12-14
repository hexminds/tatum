---
title: P20 Batch 28: HINT_NOP reserved NOP family gap-fill (hint_nop1–hint_nop20)
adr_id: ADR-0149
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0149 P20 Batch 28: HINT_NOP reserved NOP family gap-fill (hint_nop1–hint_nop20)

- **Status**: Accepted (2026-12-01, user confirmed "start work per the plan")
- **Date**: 2026-12-01
- **Scope**: `tools/insns.dat` (60 forms), `tools/xref_access.dat` (20 entries), `src/lang_insn_tables.h` (regenerated), `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`, `docs/comparison/nasm-insn-coverage-audit-2026-11.md` (regenerated and `--check`), `.ai/sessions/`
- **Related**: ADR-0141 (previous batch of the same family, which defined this batch's scope), ADR-0054 (evidence hierarchy), ADR-0065 D3 (memory-access classification), ADR-0115 D5 (each candidate gap-fill needs its own ADR/TC)

## 1. Background and problem

ADR-0141 filled `hint_nop21`–`hint_nop43`, 23 mnemonics / 69 forms, and explicitly left `hint_nop1`–`hint_nop20` "for a separate later batch" in §3 D5. This batch is that reserved follow-up.

NASM 3.02's `x86/preinsns.pl` generates `HINT_NOP0`–`HINT_NOP63` with `0f (0x18 + (i >> 3)) / (i & 7)` (see the `hint_nops` macro in `preinsns.pl`); its manual list goes only to 1–43, and ADR-0141 took the latter half. Under the current `bits 64`, `hint_nop1`–`hint_nop20` all report `AS121: unsupported instruction` in tatum.

This batch adds **20 mnemonics / 60 forms**: three rows per mnemonic, `r16/m16` (`SSE.66.0F`), `r32/m32` (`SSE.NP.0F`) and `r64/m64` (`SSE.W.NP.0F`). No new capability key, CPU preset, type word, `BC` marker or diagnostic code; no change to the encoder and disassembler cores.

Number-to-opcode/reg mapping (from the same source as the full-family table of ADR-0141 §2):

| Number | Opcode | ModRM.reg |
| --- | --- | --- |
| 1–7 | `0F 18` | 1–7 |
| 8–15 | `0F 19` | 0–7 |
| 16–20 | `0F 1A` | 0–4 |

## 2. Upstream basis and measured bytes

SDM classifies the reserved `/reg` values of `0F 18`–`0F 1D` as architectural multi-byte NOPs and explicitly states that registers are not read and no memory operation is initiated; `0F 1F /0` on the `NOP` page is only one of them. Under the evidence hierarchy of ADR-0054, the encoding family and semantics come from SDM, while mnemonic names and byte-for-byte criteria come from the reference implementation NASM 3.02.

Measured with NASM 3.02 (`bits 64`, `-f bin`; the sole byte source for all comparisons in this batch):

| Source | Bytes | Key fields |
| --- | --- | --- |
| `hint_nop1 ax` | `66 0f 18 c8` | `0F18 /1`, 66 prefix |
| `hint_nop2 ax` | `66 0f 18 d0` | `0F18 /2` |
| `hint_nop3 ax` | `66 0f 18 d8` | `0F18 /3` |
| `hint_nop4 ax` | `66 0f 18 e0` | `0F18 /4` |
| `hint_nop5 ax` | `66 0f 18 e8` | `0F18 /5` |
| `hint_nop6 ax` | `66 0f 18 f0` | `0F18 /6` |
| `hint_nop7 ax` | `66 0f 18 f8` | `0F18 /7` |
| `hint_nop8 ax` | `66 0f 19 c0` | `0F19 /0` |
| `hint_nop15 ax` | `66 0f 19 f8` | `0F19 /7` |
| `hint_nop16 ax` | `66 0f 1a c0` | `0F1A /0` |
| `hint_nop17 ax` | `66 0f 1a c8` | `0F1A /1` |
| `hint_nop18 ax` | `66 0f 1a d0` | `0F1A /2` |
| `hint_nop19 ax` | `66 0f 1a d8` | `0F1A /3` |
| `hint_nop20 ax` | `66 0f 1a e0` | `0F1A /4` |
| `hint_nop1 eax` | `0f 18 c8` | no 66, 32-bit operand |
| `hint_nop1 rax` | `48 0f 18 c8` | REX.W |
| `hint_nop1 [rax]` | `66 0f 18 08` | default 16-bit memory operand |
| `hint_nop1 dword [rax]` | `0f 18 08` | explicit 32-bit |
| `hint_nop20 rax` | `48 0f 1a e0` | 64-bit form of `0F1A /4` |

The `eax` / `rax` / `[rax]` forms of `hint_nop2`–`hint_nop20` are isomorphic to those of `hint_nop1`, differing only in `/reg` and opcode (all 80 cases measured byte-for-byte identical).

**Encoding overlap with existing rows**: `0F 18 /1`–`/4`, `/6` and `/7` are already occupied by `prefetcht0`/`prefetcht1`/`prefetcht2`/`prefetchrst2`/`prefetchit1`/`prefetchit0`, but those six rows are `m` (memory only) while all three rows of this batch include register forms. The mnemonics differ, so matching does not conflict; disassembly is decided by row order: memory forms (without 66) hit the earlier prefetch rows, register forms and `hint_nop5` (`/5`, unoccupied) hit this batch's rows, and both paths round-trip byte-for-byte.

## 3. Decisions

1. **Data gap-fill**: append only 60 rows to `insns.dat` and 20 entries to `xref_access.dat`, then regenerate `lang_insn_tables.h`; no encoder source change.
2. **Gate `-`**: as for `nop` and `hint_nop21`–`hint_nop43`, no new capability key; NASM 3.02 imposes no `cpu` requirement on these mnemonics.
3. **Complete widths**: keep the three rows of a mnemonic adjacent, `r16/m16`, `r32/m32`, `r64/m64`, so measured forms such as `rax`/`r8w`/explicit `dword [rax]` do not leave new byte differences.
4. **Classification `a`**: SDM states NOP initiates no memory operation, so ADR-0065 D3 requires the address-type classification.
5. **Scope boundary**: take only 1–20. `hint_nop0` shares `0F 18 /0` with `PREFETCHNTA` and is outside the NASM manual's 1–43 list; 44–63 are likewise outside the list (63 overlaps the `0F 1F /7` multi-byte NOP). All three ranges are left for separate later batches.

## 4. Rejected alternatives

| Alternative | Why rejected |
| --- | --- |
| Fill the whole `hint_nop0`–`hint_nop63` range at once | 0 and 44–63 are not in the NASM documentation list and have no independent criteria; 0 and 63 also share encodings with `prefetchnta` and `0F 1F /7`, so a mixed batch would expand unsupported and ambiguous scope |
| Add only the `ax`/`eax` rows and omit r64 | NASM measurements accept `rax` and `r8w`; leaving them out would create new byte differences |
| Map `hint_nop1`–`hint_nop7` directly onto existing prefetch mnemonics in the encoder | Would lose the NASM names and invalidate both the diff matrix and audit criteria; register forms also have no prefetch row to carry them |
| Create a `hintnop` capability key | No corresponding CPUID bit; NASM has no gating, so a new key would make default assembly fail |
| Parse `0F 18`–`0F 1A` as `nop` aliases in the encoder | Mnemonic names carry fixed numbers, so static data rows are more direct; a source change would affect every NOP path |
| Move the existing prefetch rows after this batch to unify disassembly names | Would change the default decoding and byte provenance of existing mnemonics, violating "row order is semantics"; this batch does not touch existing rows |

## 5. Verification and risks

- Red stage: the 20 mnemonics report `AS121` in assembly unit tests and the matrix, and disassembly cases fail.
- Green stage: 60 data rows + 20 xref entries; `gen_insn_tables.py` and `check_insn_tables.py` pass; all new matrix entries are `same`, unit tests and disassembly round trips are green, and negative cases (`hint_nop0`, `hint_nop44`, wrong widths/types) stay rejected.
- Audit: candidate and undecided counts are expected to stay unchanged (the template registers only the unnumbered `hint_nop`), subject to the measured regenerated figures, with byte-for-byte reproduction by `--check`.
- Risks: decode priority against the `0F 18` prefetch rows is decided by row order, so disassembly cases must cover both paths — "register form hits this batch's row" and "memory form hits the prefetch row".
