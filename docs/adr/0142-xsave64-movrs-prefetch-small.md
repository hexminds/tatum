---
title: P20 Batch 22: XSAVE64 leftovers and the MOVRS/PREFETCHI small memory-access family
adr_id: ADR-0142
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0142 P20 Batch 22: XSAVE64 leftovers and the MOVRS/PREFETCHI small memory-access family

- **Status**: Accepted (2026-11-30, user confirmed "start work per the plan": 8 mnemonics / 11 forms, adding the `prefetchi`/`movrs` keys)
- **Date**: 2026-11-30
- **Scope**: `tools/insns.dat` (11 forms), `tools/xref_access.dat` (8 entries), `tools/cpus.dat` (2 capability keys), `src/lang_cpu_tables.h` and `src/lang_insn_tables.h` (regenerated), `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`, audit report, `.ai/sessions/`
- **Related**: ADR-0054 (evidence hierarchy), ADR-0065 D3 (memory-access classification), ADR-0115 D5 (each candidate gap-fill needs its own ADR/TC), ADR-0141 (previous batch)

## 1. Background and problem

Eight of the 146 remaining audit candidates form one small family: `xsaveopt64`, `xsavec64`, `xsaves64`, `xrstors64`, `movrs`, `prefetchit0`, `prefetchit1`, `prefetchrst2`. `insns.dat` already has `xsave64`/`xrstor64`/`xsaveopt`/`xsavec`/`xsaves`/`xrstors` and `prefetcht0`–`prefetcht2`; only the 64-bit-wide forms and three new mnemonics are missing.

This batch adds 8 mnemonics / 11 forms:

1. **XSAVE64 leftovers (4 / 4)**: `xsaveopt64` (`SSE.W.NP.0F:AE/6`), `xsavec64` (`SSE.W.NP.0F:C7/4`), `xsaves64` (`C7/5`), `xrstors64` (`C7/3`), operand `m`, under the existing `xsave` key, xref `w`.
2. **PREFETCHI (2 / 2)**: `prefetchit0` (`SSE.NP.0F:18/7`), `prefetchit1` (`18/6`), operand `m`, new capability key `prefetchi`, xref `a` (acts only on cache lines, same convention as `prefetcht*`).
3. **MOVRS/PREFETCHRST2 (2 / 5)**: `prefetchrst2` (`18/4`, `m`, xref `a`) and four `movrs` rows: `r8/m8` (`SSE.NP.0F38:8A/r`), `r16/m16` (`SSE.66.0F38:8B/r`), `r32/m32` (`SSE.NP.0F38:8B/r`), `r64/m64` (`SSE.W.NP.0F38:8B/r`), under the new `movrs` key, xref `r`.

Zero changes to the encoder and disassembler source; the generator, type words and diagnostic codes are unchanged. The only "not pure data" part is the two new capability keys in `cpus.dat` and the regeneration of that table.

## 2. Upstream basis and measured bytes

Appendix F of the NASM 3.02 manual `nasmdoc.pdf` (local copy at `~/AppData/Local/Programs/NASM/nasmdoc.pdf`, extracted with `pdftotext -layout`) gives mnemonics, operands and feature flags: `MOVRS reg8/16/32/64,mem*` (`SM0-1`, with `LONG,PROT,X86_64` additionally on the 64-bit forms), `PREFETCHIT0/1 mem8` (`AR0,PREFETCHI`), `PREFETCHRST2 mem8` (`MOVRS`), `XSAVEOPT64/XSAVEC64/XSAVES64/XRSTORS64 mem` (`NOAPX,LONG,PROT,X86_64`). Those feature flags are the source of this batch's two new capability keys; the XSAVE64 forms keep the existing `xsave` key.

Measured with NASM 3.02 (`bits 64`, `-f bin`; the sole source for byte-for-byte criteria):

| Source | Bytes | Key fields |
| --- | --- | --- |
| `xsaveopt64 [rax]` | `48 0f ae 30` | `0FAE /6`, REX.W |
| `xsavec64 [rax]` | `48 0f c7 20` | `0FC7 /4` |
| `xsaves64 [rax]` | `48 0f c7 28` | `0FC7 /5` |
| `xrstors64 [rax]` | `48 0f c7 18` | `0FC7 /3` |
| `prefetchit0 [rax]` | `0f 18 38` | `0F18 /7` |
| `prefetchit1 [rax]` | `0f 18 30` | `0F18 /6` |
| `prefetchrst2 [rax]` | `0f 18 20` | `0F18 /4` |
| `movrs al, [ebx]` | `67 0f 38 8a 03` | `0F38 8A /r`, separate 8-bit opcode |
| `movrs ax, [ebx]` | `67 66 0f 38 8b 03` | `0F38 8B /r` + 66 |
| `movrs eax, [ebx]` | `67 0f 38 8b 03` | same as above, no 66 |
| `movrs rax, [rbx]` | `48 0f 38 8b 03` | REX.W |
| `movrs r8b, [rbx]` | `44 0f 38 8a 03` | REX.B, 8-bit |

The SDM opcodes of the four XSAVE64 forms are isomorphic to the existing non-64-bit forms, differing only by REX.W; the SDM pages for MOVRS and the three prefetch instructions are absent from the Felix Cloutier 1:1 mirror, so under the evidence hierarchy of ADR-0054 the criteria are the NASM manual (manual layer) plus NASM 3.02 measurements (reference implementation), and decoder fields are not used to infer hardware behaviour.

## 3. Decisions

1. **Data gap-fill + two capability keys**: append 11 rows to `insns.dat` and 8 entries to `xref_access.dat`; append `prefetchi` (PREFETCHI, parent `-`, ortho, 32) and `movrs` (MOVRS, parent `-`, ortho, 32) to `[isa]` of `cpus.dat`, then regenerate both tables.
2. **Gating**: XSAVE64 goes under `xsave`; `prefetchit0/1` under `prefetchi`; `prefetchrst2` and the four `movrs` rows under `movrs`, consistent with the NASM manual feature flags. NASM 3.02 has no corresponding `cpu` keyword, so matrix cases do not write `cpu` and the default assembler has all keys.
3. **Memory-access classification**: XSAVE64 writes memory, so `w`; the three prefetches are `a`; MOVRS is `- r` for its two operands (pure register destination, memory-read source, both per ADR-0065 D3). The generator requires the first operand of a fixed `/r` descriptor to be a pure register type, so MOVRS is written as `r8,m8`/`r16,m16`/`r32,m32`/`r64,m64` rather than compound words such as `r8/m8`; the bytes match the NASM measurements.
4. **Not doing**: KeyLocker, the AMX/TILE family, TBM/XOP, `vmovd`/`vmovw` and `hint_nop1`–`hint_nop20`, to keep families separate.

## 4. Rejected alternatives

| Alternative | Why rejected |
| --- | --- |
| Put everything under the empty key or the existing `sse`, with no new capability keys | The NASM manual identifies `PREFETCHI`/`MOVRS` as independent features; mixing them would distort gating semantics |
| Add only the r32/r64 rows for `movrs` | The NASM manual lists r8/r16 forms with different measured bytes; leaving them out would create new byte differences |
| Write 8-bit MOVRS as `0F38:8B/r` and rely on the operand-width selector | The 8-bit form actually uses the separate opcode `8A`; writing the wrong form would produce incorrect bytes |
| Classify the three prefetches as `r` | The manual marks `AR0` (cache-line-only), so like `prefetcht*` they must be `a` |
| Put XSAVE64 in the middle of the non-64-bit `xsave` row group | The generator requires rows of one mnemonic to be consecutive, but these mnemonics are all new and can simply be appended; changing existing rows has no benefit |

## 5. Verification and risks

- Red stage: the 8 mnemonics report `AS121` in assembly unit tests/the matrix, and disassembly cases fail.
- Green stage: 11 data rows + 8 xref entries + 2 keys; both generators and `check_insn_tables.py` pass; all new matrix entries are `same`.
- After audit regeneration candidates go 146→138 (measurement-based), with byte-for-byte reproduction by `--check`.
- Risks: the new keys affect only explicit `cpu` cases and are all enabled by default; the key names must be listed in the syntax document and `check_doc_cpu_names.py` must pass. The 8-bit standalone opcode of `movrs` and the `/reg` placement of the three prefetches must match NASM measurements byte-for-byte. The `m8`/`m16`/`m32`/`m64` type words make the disassembler render explicit `byte`/`word`/`dword`/`qword`, which is the existing convention; round-trip text expectations must follow it. NASM also accepts these explicit widths without changing the bytes.
