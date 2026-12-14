---
title: P20 Batch 46: URDMSR/UWRMSR and AVX512BMM VBITREV
adr_id: ADR-0169
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0169 P20 Batch 46: URDMSR/UWRMSR and AVX512BMM VBITREV

- **Status**: Accepted (2026-12-01T23:43:11+08:00 user confirmed "start on the plan" via option card;
  2026-12-01T23:41:02+08:00 user selected the "three future-ISA instructions" direction, dropping the APX
  push2 family — the latter needs REX2 + EGPR lexing + EVEX map4/12, an L2/L3 multi-ADR effort;
  2026-12-02T00:01:24+08:00 implementation complete, full verification passed)
- **Date**: 2026-12-01
- **Scope**: `tools/cpus.dat`, `tools/insns.dat`, `tools/xref_access.dat`,
  two generated tables, `tests/unit/test_lang_{asm,disasm}.c`,
  `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/syntax-v0.1.md`,
  `docs/design-insn-tables.md`, `docs/plan/roadmap.md`,
  `docs/development-status.md`, `docs/development-log.md`,
  `docs/comparison/nasm-insn-coverage-audit-2026-11.md`, `.ai/sessions/`
- **Related**: ADR-0115 (coverage audit), ADR-0054 (evidence hierarchy), ADR-0002 (line-order semantics),
  ADR-0003 (generated artefacts), ADR-0074 (NASM dialect), ADR-0065 (xref memory-access classification)

## 1. Background and problem

Of the 23 remaining P20 audit candidates, three are future-ISA instructions accepted by NASM 3.02 but
  all reported as `AS121` in this repo (`temp/probe-apx/f*.asm`, `g*.asm`, `h*.asm`). Unlike the just-dropped APX push2 family,
  all three fall **within existing encoding kinds** (`SSE` 0F38 and `EVEX` map5/map6), so they can be closed in
  one batch via the existing data-line flow, without touching the encoder, lexer or disassembler source.

| Candidate | NASM 3.02 bytes (`bits 64`) | This batch's decision |
| --- | --- | --- |
| `urdmsr rax, rbx` | `f2 0f 38 f8 d8` | D1: `SSE.F2.NP.0F38:F8/s`, `r64,r64` |
| `uwrmsr rax, rbx` | `f3 0f 38 f8 c3` | D2: `SSE.F3.NP.0F38:F8/r`, `r64,r64` |
| `vbitrev xmm0, xmm1` | `62 f6 7c 08 81 c1` | D3: `EVEX.NP.M6:81/r.TFV`, `vzx,vzx/mvzx` |

The audit templates cover only the `rax,rbx` / `xmm0,xmm1` shapes of these three; after the addition,
expected candidates 23→**20**, both-sides-success 1255→**1258**, undetermined unchanged at 599 (measurement prevails).

## 2. Upstream basis and measured bytes

NASM 3.02 `-f bin` (measured 2026-12-01):

- - `urdmsr rax, rbx` = `f2 0f 38 f8 d8`; `urdmsr rbx, rax` = `f2
  0f 38 f8 c3`. ModRM `d8` = `11 011 000`: `reg=rbx(3)`, `rm=rax(0)` — **first operand in rm** ,
  so `/s` (store direction). The manual appendix F registers `URDMSR reg64,reg64` in both `NOAPX`
  and `LONG,PROT,APX,X86_64` rows, but the prefix and bytes are identical (no `{rex2}`/ EVEX variant),
  so this repo does not make an APX variant and adds only one line.
- - `uwrmsr rax, rbx` = `f3 0f 38 f8 c3`; `uwrmsr rbx, rax` =
  `f3 0f 38 f8 d8`. ModRM `c3` = `11 000 011`: `reg=rax(0)`, `rm=rbx(3)`
  — **first operand in reg** , so `/r`. The two differ only in the `F2`/`F3` mandatory
  prefix, isomorphic to the existing handling of `enqcmd`/`enqcmds` (F2/F3 with the same opcode).
- - `vbitrev xmm0, xmm1` = `62 f6 7c 08 81 c1` (P0=`f6` →
  map6; P1=`7c` → W0/NP/vvvv reserved; P2=`08` → LL=0, no z); `ymm` has P2=`28`,
  `zmm` has P2=`48`, and one `vzx` form covers all three widths (same convention
  as `TFV` forms such as `vaddph`). Masking: `xmm0{k1},xmm1` has P2=`09`, `xmm0{k1}{z},xmm1` has P2=`89`;
  `EVEX` allows `aaa` by default, so no `NM`. Measured disp8 tuple `[rax+128]`: xmm
  `40 08`, ymm `40 04`, zmm `40 02`, i.e. `128/16`, `128/32`, `128/64` —
  exactly `TFV` (16<<LL), so no T2/T4/T8 split is needed. Manual F.1.115 marks `AVX512BMM`.
- - Negative cases: `urdmsr rax,[rbx]`, `uwrmsr rax,[rbx]`, `urdmsr eax,ebx`, `vbitrev xmm0,1` are
  all rejected by NASM; this batch does not expand the scope.
- - Evidence hierarchy (ADR-0054): NASM 3.02 byte-for-byte measurement > NASM manual appendix F and F.1.115; there is no
  hardware measurement in this batch, so the byte contract follows NASM (as in all earlier code-filling batches).

## 3. Design

**D1 — `urdmsr` one line, `/s` direction.** `urdmsr r64,r64 SSE.F2.NP.0F38:F8/s`,
attached to the existing `x86-64` key (same convention as `syscall`/`swapgs`: long-mode baseline, no new capability key).
`r64` is in both `MEM_TYPES` and `REG_TYPES`, so the generator check passes; `/s` puts the first operand
in ModRM.rm and the second in ModRM.reg, matching the measured `d8`/`c3`. **Fix the first operand as a pure
register** (write `r64,r64`, not `r64/m64,r64`): the repo's lexer and form check allow it, NASM itself
rejects the memory form, and in line order it does not conflict with `enqcmd`'s `A16/A32/A64` addressing forms.

**D2 — `uwrmsr` one line, `/r` direction.** `uwrmsr r64,r64 SSE.F3.NP.0F38:F8/r`,
also attached to `x86-64`. The first operand goes in ModRM.reg and the second in ModRM.rm, matching the
opposite measured direction. `UWRMSR imm32,reg64` in the manual (measured `uwrmsr 1,rax` =
`c4 e7 7a f8 c0 01 00 00 00`, VEX encoding) is **out of this batch's scope**: this repo's form model fixes
the immediate in the last operand and cannot express an imm-first direction; the audit template does not cover
that form either. `urdmsr reg64,imm32` is likewise left blank.

**D3 — `vbitrev` one line, `vzx` + `TFV`.** `vbitrev vzx,vzx/mvzx EVEX.NP.M6:81/r.TFV`, add the `avx512bmm` capability key (`AVX-512BMM`, dual parent `avx512f,avx512vl`,
  class `ortho`, min_bits 64; the `vzx` three widths include xmm/ymm, while attaching only
  to `avx512f` would report AVX-512VL required under `cpu avx512bmm`), appended to the **end**
  of `tools/cpus.dat` `[isa]` (bit order is declaration order and cannot be inserted in
  the middle). Do not attach to any existing CPU model — no current
  model implements AVX512BMM, so the user must explicitly use `cpu avx512bmm`; this is
  consistent with the existing "key without model" handling of `amx-complex`/`amx-fp16`. On the
  disassembly side, decoding is obtained automatically from the single source (`src/lang_disasm.c` unchanged).

**D4 — Memory-access classification and generated artefacts.** Add only three lines to `insns.dat`; for `vbitrev`
add one `w r` line to `xref_access.dat` (source register read + destination register write); `urdmsr`/`uwrmsr`
are pure register forms — check `xref_access.dat` convention for whether an explicit `- - r` is needed —
**add it if the generator rejects a missing classification, otherwise do not** (per generation/verification results).
Regenerate `src/lang_insn_tables.h` and the CPU table, run `check_insn_tables.py`;
measured forms 3520→**3523**, mnemonics 1704→**1707**, capability keys 101→**102**
(`[isa]` 102), `insns.dat` 4287→**4292** lines. Generated artefacts are produced by scripts, not hand-edited.

**D5 — Unchanged items.** Encoder, disassembler, lexer, diagnostic-code table and CLI contract are unchanged;
existing Goldens are unchanged (all three are new mnemonics and do not alter neighbouring existing forms).
Line placement: put `urdmsr`/`uwrmsr` in the SSE 0F38 section of `insns.dat` and `vbitrev` in the AVX-512 map6
section; no line-order adjacency is needed within a mnemonic (each of the three has a single mnemonic).

## 4. Rejected alternatives and reasons

- - **Add the APX push2 family** : requires three new encoding capabilities — REX2 prefix, EGPR R16–R31 lexing
  and EVEX map4/12 — an L2/L3 multi-ADR effort, a different scale from "three
  pure data lines"; the user's 2026-12-01 option card explicitly chose this direction instead.
- - **Add `UWRMSR imm32,reg64` / `URDMSR reg64,imm32`** : this repo's form model cannot express the imm-first direction and would need
  encoder changes; the audit template does not cover it, so the benefit is low.
- - **Attach `vbitrev` to existing CPU models** : no current model implements AVX512BMM, so attaching would misreport capability (violating
  INV-01); follow the existing "key without model" handling, enabled explicitly by the user.
- - **Merge the three into an existing ADR** : this batch adds a capability key and a generated-artefact
  contract change, which need a standalone ADR on record (precedents ADR-0145/0168).

## 5. Verification method

- **Red phase**: first add tests (matrix `tc229-*`, unit positive/negative cases), confirm the three still report
  `AS121`; on the disassembly side confirm the three byte sequences degrade to `db`.
- **Green-phase expectations** (all from NASM 3.02 measurement, see §2):
  - `urdmsr rax,rbx` = `f2 0f 38 f8 d8`, `urdmsr rbx,rax` = `f2 0f 38 f8 c3`
  - `uwrmsr rax,rbx` = `f3 0f 38 f8 c3`, `uwrmsr rbx,rax` = `f3 0f 38 f8 d8`
  - `vbitrev xmm0,xmm1` = `62 f6 7c 08 81 c1`, `ymm` = `62 f6 7c 28 81 c1`,
    `zmm` = `62 f6 7c 48 81 c1`, mask `{k1}{z}` = `62 f6 7c 89 81 c1`,
    `[rax+128]` three widths = `62 f6 7c {08,28,48} 81 40 {08,04,02}`
  - negative cases: `urdmsr rax,[rbx]`, `uwrmsr rax,[rbx]`, `vbitrev xmm0,1`,
    `vbitrev xmm0,1,2`, `vbitrev` without `cpu avx512bmm` (reports insufficient capability)
- **Disassembly round-trip**: decode the three byte sequences back to source text, then re-assemble byte-identically.
- **Full run**: `gen_insn_tables.py` + `gen_cpu_tables.py` + both `--check`s;
  no new mismatches in the full comparison matrix; audit regenerated + `--check` identical;
  Debug/Release 284/284 each, 0 warnings; documentation gates all green.
