---
title: Instruction Form Table Design Evolution Record
doc_id: DESIGN-INSN
version: 0.134
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-18
category: design
source_of_truth: true
---

# Instruction Form Table Design Evolution Record

> **Audience**: developers and testers; AI agents as needed (mandatory constraints in `AGENTS.md`).
>
> This document records the design analysis of the data-driven instruction-form architecture, the conclusions drawn from comparison with NASM, and the implementation status of the improvement plan, preserving a trace for later design work. It states only facts and decisions already made; unimplemented items are always marked as "planned" and must never be cited as implemented features.

- Record date: 2026-11-10
- References: `docs/high-level-design.md` (module description), `tools/insns.dat` (data format), NASM sources (`~/github/netwide-assembler/nasm`), and the NASM manual (`~/技术资料/NASM/nasmdoc.pdf`)

## 1. Background

The earliest assembly logic was hardcoded in `src/lang_asm.c` (a family of hand-written encoding functions; before migration that file was about 4500+ lines). It was later changed to a data-driven design: `tools/insns.dat` describes instruction forms, `tools/gen_insn_tables.py` generates `src/lang_insn_tables.h` (operand-type enums, the `InsnForm` form table, and the `InsnDef` mnemonic table), and the form engine in `lang_asm.c` handles matching and encoding. The goal is to **add instructions without modifying C source whenever possible**.

## 2. Current Architecture and the "Three-Layer Boundary"

Data flow: `insns.dat` (3240 lines / 2558 forms / 1270 mnemonics) → `gen_insn_tables.py` → `lang_insn_tables.h` → the `lang_asm.c` form engine (`match_insn_op` matching → `emit_*_form` emission). Encoding specifications fall into 9 classes (VEX / EVEX / SSE / FIXED / X87 / GPR / BR / FAR / MOFFS), with 86 operand type words. The role of vvvv has four cases: reserved value, `NDS` (vvvv = second operand), `NDD` (vvvv = first operand), and `NDS3` (vvvv = third operand with ModRM.rm shifted forward to the second, as in the BMI2 BZHI family). Trailing immediates are declared by `+ib`/`+ib2` (count 1 or 2; SSE4a EXTRQ/INSERTQ use two imm8 values); value range and byte width are distinguished by immediate suffixes (`ib`/`ibu`/`ibs`/`iw`/`id`/`is`/`iz`/`io`, plus zero-byte `n1` — the final operand must be the constant 1, representing forms such as `D0`/`D1` where the opcode carries the count). The range of `ibs` is "**the imm8 sign-extends back to the operand width**", not `-128..127` (ADR-0025 D2); `iz` width follows operand width and is also the existing expression of "width follows mode" — `push imm` uses it in a single row for all three modes instead of three rows split by `B16`/`B32`/`B64` (ADR-0025 D3). Same-signature rows are ordered by the **rank table** (`IMM_RANK`): `n1` has rank 0, is the narrowest, and must be declared first; existing `IMM_CODES` values are unchanged, with only `n1 = 9` appended at the end. For concrete steps, verification commands, and checklists when adding an instruction, see `docs/guide-add-instruction.md`.

"Adding instructions without touching C" holds only at the first layer; in practice there are three boundaries:

| Layer | Scenario | Files to change |
|---|---|---|
| 1 Pure data | New instruction expressible with existing type words and encoding kinds | Only `insns.dat` + regenerate |
| 2 New type word | A new operand category is needed (such as AVX-512 `k`) | Only the `TYPE_WORDS` vocabulary in Python: semantics, match class, and diagnostic class registered with the word (B5 removed the C-side diagnostic-chain change; zero C source edits) |
| 3 New encoding kind | New prefix or new ModRM semantics (such as EVEX) | Generator gains a kind + `lang_asm.c` gains an `emit_*_form` + `InsnForm` gains a field |

The register table (`RegDef`) belongs to none of the above layers: adding a register class only changes `regs.dat` and regenerates (see A4 in section 4).

**Second data source: `tools/xref_access.dat`** (ADR-0065). The `; xref` output of `-l` must classify each reference as read / write / read-modify-write / address-taken, and access class is not an encoding property and cannot be inferred from `insns.dat` rows (`mov r,[m]` and `add r,[m]` have identical `/r`). It is a separate table keyed by `(mnemonic, operand count)` — the operand order in `insns.dat` is the source order (destination first), and access class depends only on position and semantics, not width or prefix, so 2462 forms collapse to 1244 combinations; only 33 mnemonics have multiple operand counts and are written as `mnemonic:count`. The generator packs the letters into `InsnForm.acc` (4 operands × 3 bits, 0=not applicable, 1=`R`, 2=`W`, 3=`RW`, 4=`A`) and refuses to generate on **missing entries / wrong letter count / `-` at a memory-capable position** — forgetting to classify a new instruction is a build failure, not a silent `W`. The table registers only combinations with "at least one memory-capable operand" (937); pure-immediate / pure-register combinations need not appear: symbol references there are always recorded as `A`.

## 3. Comparison with NASM

Key mechanisms of NASM's data-driven design (sources `x86/insns.dat`, `x86/insns.pl`, `asm/assemble.c`):

1. **Group-macro expansion in the data file**: group macros such as `$bwdq`, `$arith`, and `$shift` are expanded by `x86/preinsns.pl` into concrete rows; 6005 lines of data cover everything from 8086 to APX/AVX-512, far denser than writing every row by hand.
2. **Operand-layout letters plus prefix descriptors**: `MOV reg#,rm# [rm: o# 8a# /r]` declares which operand enters ModRM.reg/rm/immediate; `evex.nf0.nd0.l0.m4.o#` writes the prefix itself as data, interpreted by a generic encoder, so a new prefix class (rex2) only needs vocabulary extension.
3. **Bytecode intermediate representation**: `insns.pl` compiles encoding strings into packed bytecode (`insnsb.c`), executed by an interpreter in `assemble.c` — encodings can be arbitrary byte sequences and are not constrained by fixed fields.
4. **First match intersected with size constraints**: `matches()` returns a classification error code rather than a score (`MOK_FUZZYn` is a dead enum); selection relies on `if (m > merr)` in `find_match()` taking the earliest success; the real strength is `smsize &= isize[i]` intersecting sizes **before judging uniqueness** (`!is_power2(smsize)` rejects self-selection). There are also `OPT`/`SM`/`ND`/`SDWORD` flags; short-immediate forms are declared with `ib,s`, controlled by `-O0/-O1/-Ox` plus `strict` (manual sections 2.1.24, 3.7). See [`comparison/nasm-matching-model-2026-11.md`](./comparison/nasm-matching-model-2026-11.md).
5. **Register data driven**: `x86/regs.dat` declares registers and classes (including range expansion `r8-31b`).
6. **Pseudo-ops are in the data too**: DB/DW/RESB/INCBIN/EQU are all rows in `insns.dat`.
7. **One source, two artifacts**: the same data generates tables for both assembler and disassembler; mnemonic lookup uses a generated perfect hash (`perllib/phash.ph`), not a linear scan.

### Strengths and Weaknesses

NASM is stronger:

- **Closed vocabulary**: operand classes are few and general, so new instructions almost always fit existing classes; Tatum's 70 type words are semantics-driven by descriptor tables (B5), and new words only need vocabulary registration. `al/eax/dx` (implicit accumulators for in/out) are still not covered by the form engine because the C side lacks support — the blocker is not the type word but that `/n` GPR forms accept only `void` or a single `imm` (see the "E" entry in section 5 for measurements).
- **Optimization model**: NASM's `-O` has three levels (ADR-0213); Tatum has had the same three since TC-301 — `-O0` does not shrink sign-extended imm8, `mov r64` uses movabs only, `jmp` is always near while `jcc` may still be short; `-O1` shrinks imm8 and both `jmp`/`jcc` are always near; `-O2`+ (default) optimizes fully. The implementation reuses existing form selection and branch relaxation, adding only the data flag `O2` and one "jmp always near" branch, with no general multi-pass optimizer. The `0x66` gap for `push dword 33` remains unfixed (ADR-0181), and `mov rax, 0x8000000000000000` still reports a value-range error.
- **Data density**: group-macro expansion keeps maintenance cost low.
- **Lookup performance**: perfect hash vs Tatum's binary search over 853 mnemonics (once per instruction statement; `reg_lookup` is likewise still linear).
- **Forward-looking**: EVEX/APX are pure data in NASM; Tatum needed layer-3 work for AVX-512 (new kind + `{k1}{z}` decorator parsing + EVEX disp8 compression).

Tatum is stronger:

- **Simplicity and build independence**: no Perl, no bytecode interpreter, no build-time dependency on code generation; generated artifacts are checked in, and `tests/check_insn_tables.py` verifies in CI that regeneration is byte-identical to the checked-in files and that the generator rejects illegal data.
- **Diagnostic quality**: the best-match error chain yields custom messages such as "operand N of 'x' must be …"; NASM only has coarse errors such as `MERR_OPSIZEMISMATCH`.
- **Engine size and historical baggage**: NASM's `assemble.c` is 4197 lines carrying thirty years of special flags (HLE/ZU/NF!/APX/…); Tatum keeps matching and emission cleanly separated.
- **More proactive data validation**: the generator validates role conventions (ModRM.reg/vvvv must be pure registers, etc.) and rejects illegal rows; many NASM constraints surface only at runtime.

Design trade-offs:

- **Two ways to preserve "first match"**: both sides in practice use "the first fully matching row in the table wins". Tatum uses data ordering plus generator validation (the header comment of `insns.dat` says "the first fully matching form wins; range-sensitive forms should be written earlier", and A2 validation enforces narrow immediates first for identical signatures); NASM's row order is maintained **only by comments** and mostly serves disassembly. The `MOK_FUZZY1..8` "scores" in NASM's enum are never assigned (the 2024-08 refactor removed the former size-inference fallback) and cannot be used as evidence that "NASM has scoring" — see [`comparison/nasm-matching-model-2026-11.md`](./comparison/nasm-matching-model-2026-11.md) §2.3.
- **Three routes to disambiguation** (MASM provides a third): Tatum relies on human-maintained row order plus generator validation, NASM on intersecting size constraints before judging uniqueness, and MASM on **refusing to assemble** (`A2023 instruction operand must have size`: if width cannot be determined it errors rather than picking a candidate). None of the three scores, and MASM does not even have a "multiple candidates with equal score" step. The cost is that it rejects forms such as `call [rax]`/`inc [rax]`/`setz [rax]`/`fld [rax]`. See [`comparison/masm-matching-model-2026-11.md`](./comparison/masm-matching-model-2026-11.md) §8.
- **Fixed fields vs bytecode**: `InsnForm`'s 21 labeled fields are simple and direct, but fragile when fields are added or removed (the `Form()` constructor argument misalignment fixed on 2026-11-10 was of this kind: the header still compiled and the corruption was silently checked in); NASM's bytecode avoids structural drift at the cost of an interpreter.

## 4. Improvement Plan and Status

| ID | Content | Status |
|---|---|---|
| A1 | Generate a sorted mnemonic table + binary search (replacing the linear `insn_db_lookup` scan) | ✅ Implemented (2026-11-10) |
| A2 | Generator form-overlap detection: same-signature rows must put the narrower range first, else error | ✅ Implemented (2026-11-10) |
| A3 | Generator emits `InsnForm`/`InsnDef` with C11 designated initializers | ✅ Implemented (2026-11-10) |
| A4 | Register table datafied: new `tools/regs.dat`, `gen_cpu_tables.py` generates `RegDef`/`REGS[]` | ✅ Implemented (2026-11-10) |
| B5 | Type-word semantics table driven: per-type descriptors generated, `match_gpr_op` and the diagnostic chain table-driven, new words require no C changes | ✅ Implemented (2026-11-10) |
| B6 | Group-macro expansion (modeled on `$bwdq/$arith/$shift`) to reduce data redundancy | ✅ Implemented (2026-11-10) |
| C7 | Short-immediate forms + range fallback + `strict` keyword (aligned with NASM `-O1` semantics) | ✅ Implemented (2026-11-10) |
| C8 | Prefix descriptors + EVEX (AVX-512): including `{k}{z}` decorator parsing, disp8×N compression, new register classes | ✅ First batch implemented (2026-11-10; later extensions in the implementation record) |
| D9 | Add the "scope of changes for new instructions" guide to the `insns.dat` header (checklist in section 2 of this document) | ✅ Implemented (2026-11-10) |
| C3 | VSIB addressing (gather/scatter) | ✅ Implemented (2026-11-15; design in §4.1, record in §5) |
| B4 | Embedded rounding/SAE permission classes, AVX512ER/PF, scalar `vranges` | ✅ Implemented (2026-11-15; record in §5) |
| B5 | EVEX forms of VEX-only mnemonics (seven batches: move/broadcast, packed integer, shuffle/unpack, `vpmovsx/zx`, scalar compare, scalar convert, k-destination compare) | ✅ Implemented (all completed 2026-11-16; record in §5) |
| D1 | FMA3 (132/213/231 operand orders for `vfmadd/vfmsub/vfnmadd/vfnmsub` × ps/pd/ss/sd, including `vfmaddsub/vfmsubadd`) | ✅ Implemented (2026-11-16; record in §5) |
| D2 | F16C (`vcvtph2ps`/`vcvtps2ph`, the latter as `/s` store + imm8 rounding) | ✅ Implemented (2026-11-17; record in §5) |
| D3 | AES-NI (six legacy SSE instructions) and VAES (VEX/EVEX; combined feature key `vaes+avx512f`) | ✅ Implemented (2026-11-17; record in §5) |
| D4 | BMI2 (`pdep`/`pext`/`mulx`/`rorx`/`bzhi`/`sarx`/`shlx`/`shrx`; new `NDS3` role) | ✅ Implemented (2026-11-17; record in §5) |
| D5 | SSE4a (`movntss`/`movntsd`/`extrq`/`insertq`; new `+ib2` dual immediate) | ✅ Implemented (2026-11-17; record in §5) |
| D6 | MMX (`mm0`–`mm7` register class + `mm`/`mm/m64` type words + 70 mnemonics; `NP 0F` encoding) | ✅ Implemented (2026-11-17; evaluation and record in §5) |
| G1 | 16-bit mode (`bits 16`) and 8086 base instructions: 16-bit addressing, rel16 branches, segment-register type words, `FIXED.o16/o32/m64`, `GPR.B16/B64`, `BR.sjmp` | ✅ Implemented (2026-11-18; record in §5) |
| G4 | `bits 32` mode foundation (S5a): `B32` mode flag (`68 id` for `push imm`), `BR.A16/A32/A64` instruction-level address-size limits (the `jcxz` family), `les`/`lds` changed to `gprW,N64`; corners (S5b): `MOFFS` drops `o32`/`B16` for `n64`, `ptr1616` → `ptrfar`, `mfar` changed to `mem_w = -2` + `F_MEM_MODE` | ✅ Implemented (2026-11-18, TC-024/TC-025 / ADR-0024; record in §5) |

### 4.1 C3 VSIB (gather/scatter) Design Notes

This section is the "write the design note before acting" artifact required by RISK-04 in `plan/risks.md`: every bit layout was reverse-engineered from NASM 3.02 measurements and cross-checked, not inferred from appearances.

**Syntax shape (very different from the VEX version)**. The EVEX gather has only two operands, with the mask as a decorator on the destination operand and no AVX2-style third vector operand:

```asm
vgatherdps xmm1{k1}, [rax+xmm2]      ; destination{k}, VSIB memory
vscatterdps [rax+xmm2]{k1}, xmm3     ; VSIB memory{k}, source
```

- The mask is **required** (`aaa=0` is illegal), and `{z}` is not allowed (`vgatherdps xmm1{k1z}` makes NASM report `not a valid brace token` directly).
- Gather's `vvvv` must be 1111 (no NDS source); the same applies to scatter.

**VSIB bit layout** (measured conclusions, three points):

1. `SIB.index` holds the low three bits of the index vector, as in ordinary SIB.
2. Index bit3 → `EVEX.X'` (P0 bit6, complemented), consistent with ordinary SIB index.
3. Index **bit4 → `EVEX.V'` (P2 bit3, complemented)** — not P1 bit2.

Point 3 is the most critical conclusion in this section. Measured evidence (`[rax+xmmN]`, same for gather and scatter):

| Index | P0 | P2 | Decoded index |
|---|---|---|---|
| `xmm6` | `f2` (X'=1, bit3=0) | `09` (V'=1, bit4=0) | 6 |
| `xmm14` | `b2` (X'=0, bit3=1) | `09` (V'=1, bit4=0) | 14 |
| `xmm22` | `f2` (X'=1, bit3=0) | `01` (V'=0, bit4=1) | 22 |
| `xmm30` | `b2` (X'=0, bit3=1) | `01` (V'=0, bit4=1) | 30 |

Meanwhile `EVEX.P1` bit2 is an AVX-512 fixed bit, always 1 (P1 is `7d` in all four rows above).

**Latent defect in the current code**: in `emit_evex_modrm`, `x4 = !(rm->index && (rm->index->code & 16))` writes "index bit4" into **P1 bit2** (`x4 ? 0x04 : 0x00` in `emit_evex_prefix`), with the wrong polarity; meanwhile `v4` is always computed from `vvvv`. It is unreachable today — GPR index codes max out at 15, so bit4 is always 0 and `x4` is always true — so this is a latent defect that VSIB would expose immediately (for index ≥ 16 the produced prefix clears a reserved bit and is an illegal encoding). Fix: remove `x4` (P1 bit2 is always 1) and make `v4` take index bit4 for VSIB forms.

**disp8×N (tuple T1S)**: the compression factor `N` is the **data element size in bytes** (4 or 8), not the index element width. Measured: `vgatherdps xmm1{k1}, [rax+xmm2+64]` → disp8 `0x10` (N=4); `vgatherdpd xmm1{k1}, [rax+xmm2+64]` → disp8 `0x08` (N=8; dpd takes qword data and dword indices). Therefore data rows can simply register `T4`/`T8` and reuse the existing tuple mechanism; no new tuple kind is needed.

**Other measured conclusions**:

- No base + vector index `[xmm2]` → ModRM `0c`, SIB `15` (base=101), disp32 `00000000`, consistent with the existing "no base uses SIB base=101 + disp32" path.
- Explicit scale is written into `SIB.ss` as-is (`*4`→`0x90`, `*8`→`0xd0`); 1/2/4/8 are all accepted.
- The index may be register 4 (`[rax+xmm4]`); the ordinary SIB restriction that "rsp/r12 cannot be an index" does not apply to vector indices.
- A vector index cannot be a base; `[rsp+xmm2]` is legal (rsp as base).

**Width combination matrix** (`dest,index`; ✅ = accepted by NASM, LL follows index width):

| Mnemonic | Data | Index | ✅ combinations |
|---|---|---|---|
| `vgatherdps` `vpgatherdd` | dword | dword | (xmm,xmm)=L0 (ymm,ymm)=L1 (zmm,zmm)=L2 |
| `vgatherdpd` `vpgatherdq` | qword | dword | (xmm,xmm)=L0 (ymm,xmm)=L1 (zmm,ymm)=L2 |
| `vgatherqpd` `vpgatherqq` | qword | qword | (xmm,xmm)=L0 (ymm,ymm)=L1 (zmm,zmm)=L2 |
| `vgatherqps` `vpgatherqd` | dword | qword | (xmm,xmm)=L0 (xmm,ymm)=L1 (ymm,zmm)=L2 |

Note that `dpd/dq` still use **dword** indices (destination and index registers have the same width), while `qps/qd` use qword index elements, so the same number of elements needs a wider index register and the destination is one step narrower than the index. These two rules cannot be inferred from "whether the name contains a q"; they must be registered from the table.

**Model change points** (dependency order):

1. Add `bool vsib` to `Operand`; let `parse_mem` accept vector registers as indices (skipping the 64-bit width check and the register-4 check) and set `vsib`.
2. `emit_evex_modrm`: P1 bit2 is always 1; for VSIB, `v4` takes index bit4 and requires `vvvv` to be unused.
3. Type words: add `vm32x`/`vm32y`/`vm32z`/`vm64x`/`vm64y`/`vm64z` (VSIB memory + specified index-register width), with descriptors adding `F_VSIB` and index width. Gather and scatter share the same word set; scatter additionally needs a way to express "memory as destination".
4. Decorator validation: gather/scatter require a mask to be present and reject `{z}` (new `MK` flag).

**Batch split**: gather still has a vector-register destination, so the existing "ops[0] is a register destination" emission path can be reused; scatter has a memory destination (`/s`) and `reg_field` must come from ops[1], a structural change handled as a separate batch. Therefore C3a does gather (8 mnemonics / 24 rows) and C3b does scatter (8 mnemonics / 24 rows).

## 5. Implementation Record

### 2026-11-30: EVEX map 5/6 Foundation and AVX10 FP16/BF16 (TC-189 / ADR-0133)

First batch of the AVX10/AVX-512 FP16-BF16 family: first open up **EVEX maps 5/6**, then land 15 mnemonics / 23 base arithmetic rows (FP16 `vadd/sub/mul/div/max/min/sqrt` with `ph`/`sh`, and BF16 `vdpbf16ps`). The same batch records BUG-040 (NASM's FP16 tuple-scale error).

**1. The root cause is not the data rows but the map field**. `vaddph` has `P0 = F5`, whose low three bits `101` = map 5; `vcvtph2psx` has `P0 = F6` → map 6. The old disassembler used `mm = p0 & 3`, taking only two bits, and also rejected P0 bit2 as reserved, so bytes for both families all fell back to `db`. This batch makes the spec/generator recognize `M5`/`M6`, changes `parse_evex()` to read three bits and reject only `0/4/7` and bit3, and expands `BUCKET_MAPS` from 4 to 7. P0 bit3 remains reserved.

**2. Map and pp are orthogonal**. Packed `ph` is `M5` + NP (`P1=74`), scalar `sh` is `M5` + F3 (`P1=76`); `vdpbf16ps` is F3 but uses the existing `0F38` (`P1=76`, `P0=F2`). Mapping cannot be guessed from mnemonics or prefixes; it must be written row by row.

**3. ER and SAE division of labor**. Packed 512-bit and scalar add/sub/mul/div/sqrt use `ER` (`{rn-sae}` etc., b=1, rounding code in LL); `vmax*`/`vmin*` accept only bare `{sae}`. `vsqrtsh` is three-operand (destination, merge source in vvvv, `m16` source), while `vsqrtph` is two-operand — the two do not share a shape merely because they are in the same family.

**4. FP16 broadcast has 2-byte elements**. Add type word `m16bcst` (`mem_w=2`, `F_BCST`), with broadcast tuple `T2`: `[rax+2]`→`48 01`, `[rax+4]`→`48 02`. Reusing `m32bcst` would treat elements as 4 bytes, making both `{1toN}` and disp8 wrong.

**5. Capability keys split by CPUID**. Add `avx512fp16` (`CPUID.7.0:EDX[23]`, parent `avx512bw`) and `avx512bf16` (`CPUID.7.1:EAX[5]`, parent `avx512f`), `[isa]` 69→71; `sapphirerapids` carries both keys, `zen4` only BF16 (Zen 4 has no AVX512-FP16). 128/256-bit forms are still gated by existing `avx512vl` logic and scalar `LIG` is exempt — with `cpu avx512fp16` alone, `vaddph zmm` encodes while `vaddph xmm` reports a VL gap.

**6. NASM's tuple-scale error (BUG-040)**. NASM 3.02 compresses `vmaxsh`/`vminsh`/`vsqrtsh` and all `*ph` broadcasts using 4-byte tuples: `+2` falls back to disp32 and `+4` encodes as `01`; SDM/iced-x86 use T2 (`+2`→`01`, `+4`→`02`). Tatum encodes per SDM, and the matrix explicitly registers `diff:` for the two nonzero displacements rather than silently absorbing the difference.

**Result**: forms 2600 → **2623**, mnemonics 1304 → **1319**, type words 86 → **87**, capability keys 69 → **71**; generator and disassembler each have one foundation change (`MAP`/EVEX regex/`m16bcst` and `parse_evex`/`BUCKET_MAPS`). `nasm_syntax_matrix` 439 → **471 entries** (30 `same`, 2 `diff` registering BUG-040), `test_lang_asm` 9652 → **9746**, `test_lang_disasm` 2513 → **2769**; audit success on both sides 1023 → **1028**, candidates 255 → **250**, "undecided" unchanged at 599 (remaining FP16 conversions/FMA are still in candidates or outside template coverage).

### 2026-11-30: AVX512-FP16 Vector Conversions and FMA (TC-190/TC-191 / ADR-0134)

On the map 5/6 foundation, add two families totaling 52 mnemonics / 180 forms: 22 vector conversions (`vcvtph2psx`, `vcvtph2pd`, `vcvtph2dq/udq/qq/uqq/w/uw`, six `vcvttph2*` forms, `vcvtps2phx`, `vcvtpd2ph`, `vcvtdq2ph/udq2ph/
qq2ph/uqq2ph`, `vcvtw2ph/uw2ph`) and 30 FMA forms (`vfmadd/vfmsub/ vfnmadd/vfnmsub` in `ph/sh`, and `vfmaddsub/vfmsubadd` in `ph`).
The same batch records BUG-041 (a gap in NASM 3.02's FP16 conversion table).

**1. Conversions expand by five width shapes**. Widening sources are 1/2 (A: `xmm←m64`, `ymm←m128`, `zmm←m256`) or 1/4 (B: `xmm←m32`, `ymm←m64`, `zmm←m128`) of destination width; same-width family C has equal destination/source widths; narrowing destinations are 1/2 (D) or 1/4 (E) of source width. Each shape has exactly 3 non-broadcast rows + 3 broadcast rows and cannot be covered by one `vzx` row — `vzx` only expresses same width.

**2. Tuples follow the actual width on the memory side**. A: `T8/T16/T32`, B: `T4/T8/T16`, C: `T16/T32/T64`, and D/E sources are full width: `T16/T32/T64`. Narrowing conversions have memory on the source side, so the F16C `vcvtps2ph` rule of "tuple by narrow destination" does not apply.

**3. Broadcast count is a matching condition**. L0/L1/L2 broadcast rows of the same mnemonic differ only in `{1toN}`: A is `BC4/BC8/BC16`, B `BC2/BC4/BC8`, C `BC8/BC16/BC32`, D `BC4/BC8/BC16` (`m32bcst`), E `BC2/BC4/BC8` (`m64bcst`). This batch extends `BCST_FLAGS` to `BC32` to serve 512-bit `m16bcst` `{1to32}`; the runtime field is an integer and the matching algorithm is unchanged.

**4. ER and SAE division of labor**. Rounding conversions (`vcvtph2dq` etc.) and `vcvt*2ph` use `ER`, truncating `vcvttph2*` and exact `vcvtph2psx`/`vcvtph2pd` use bare `SAE`; both only apply to 512-bit forms and require a register source. L0/L1 rows carry no decorator.

**5. Source reachability limit of narrowing conversions**. Tatum's instruction width prefixes only go up to `tword`; in D/E shapes, L1/L2 non-broadcast memory forms whose destination is always `xmm` (such as `vcvtqq2ph xmm, [rax]`) cannot be uniquely selected with a width word and are reachable only through disassembly and broadcast rows with `BC`. Assembly tests therefore cover forms where destination width or broadcast count is uniquely determined; this matches the existing precedent of `vcvtpd2ps xmm, ymm/m256`.

**6. FMA is map 6 + 66 + W0**. Opcodes are the same as ps/pd FMA3 (`98/9A/9C/9E/96/97` etc.); packed `ph` uses `vzx` to cover three widths with `m16bcst`/`T2` broadcasts and `ER`; scalar `sh` is `LIG` + `m16` + `ER`; `addsub/subadd` have no scalar form. Six `$group` entries plus nine templates expand to 48 forms.

**7. NASM's conversion-table gaps (BUG-041)**. NASM 3.02 rejects five 128-bit `m16bcst` broadcasts (`vcvtph2pd/ph2qq/ph2uqq/vcvttph2qq/vcvttph2uqq`), all broadcasts of `vcvtuqq2ph`, and the 512-bit `{rn-sae}` forms of `vcvtudq2ph`/`vcvtuqq2ph`. Tatum encodes per SDM/iced, and the matrix excludes these 10 entries from `same`, with unit tests asserting each byte string against iced.

**Result**: forms 2623 → **2803**, mnemonics 1319 → **1371**, type words unchanged at 87, capability keys unchanged at 71; only `BC32` added to the generator, with zero encoder/decoder changes. `nasm_syntax_matrix` 471 → **652 entries** (85 conversion `same` + 96 FMA `same` added; the 10 NASM gaps are not put into the matrix), `test_lang_asm` 9746 → **10284**, `test_lang_disasm` 2769 → **4013**.

### 2026-11-30: AVX512-FP16 Scalar Conversions (TC-192 / ADR-0135)

On maps 5/6, add the 10 scalar conversion mnemonics / 20 forms of FP16, all `EVEX.LIG` (no width bit and no `avx512vl` requirement), with the W bit only distinguishing 32/64-bit integers.

**1. The four floating-point cross-conversions are `NDS` three-operand**. `vcvtsh2ss` (`M6:13`, NP), `vcvtss2sh` (`M5:1D`, NP), `vcvtsh2sd` (`F3.M5:5A`), and `vcvtsd2sh` (`F2.M5:5A`, W1) take the second `xmm` source in `vvvv`, so the data rows must write `NDS`; omitting it sets `vvvv` to the reserved value `1111`, differing in P1 bit3. Memory source widths are `m16`/`m32`/`m16`/`m64` with tuples `T2`/`T4`/`T2`/`T8`.

**2. Exact/truncating conversions use bare `SAE`, rounding conversions use `ER`**. `vcvtsh2ss`, `vcvtsh2sd`, and `vcvttsh2si/usi` do not accept a rounding mode, only `{sae}`; `vcvtss2sh`, `vcvtsd2sh`, `vcvtsh2si/usi`, and `vcvtsi2sh`/`vcvtusi2sh` accept `{rn,rd,ru,rz}-sae`. Both classes require a register source; memory sources with decorators are rejected by the existing ER/SAE permission rules, so no new criterion is needed.

**3. Integer destinations/sources carry `NM`, with source rows split by `m32!`/`m64!` and `r32`/`r64`**. The destinations of `vcvtsh2si/usi` and `vcvttsh2si/usi` are GPRs and the forms have no mask bit, so `NM` is written to reject `{k1}`; tuple `T2` (source `xmm/m16`). The memory forms of `vcvtsi2sh`/`vcvtusi2sh` are written `m32!`/`m64!` with `T4`/`T8`, while register forms carry no tuple, so `ER` lands only on register rows — the same shape as the existing `vcvtsi2ss` precedent.

**Result**: forms 2803 → **2823**, mnemonics 1371 → **1381**, type words 87 and capability keys 71 unchanged; zero encoder/decoder/generator changes. `nasm_syntax_matrix` 652 → **672 entries** (20 `same`, 0 `diff`), `test_lang_asm` 10284 → **10370**, `test_lang_disasm` 4013 → **4191**; audit counts on both sides remain at 1065 successes, 213 candidates, and 599 "undecided" (the fixed template does not cover three-operand shapes or GPR-destination shapes; `--check` reproduces byte-for-byte).

### 2026-11-30: AVX10.1/10.2 FP16/FP8 Conversions (TC-193 / ADR-0136)

Add 26 mnemonics / 78 forms (three L0/L1/L2 rows per mnemonic), plus two versioned capability keys:

- `avx10-1` has parents `avx512f,avx512vl` and `avx10-2` has parent `avx10-1`; `[isa]` 71 → **73**. On a `cpu` line, `avx10.1`/`avx10.2` are equivalent to `avx10-1`/`avx10-2` (comparison ignores `.`/`-`/`_`). `[isa]` may only be appended, preserving existing key order; no CPU model presets are added.
- **Width-and-height shapes**: FP8 single-source/biased narrowing (L0 `xmm,xmm/m128`, L1 `xmm,ymm/m256`, L2 `ymm,zmm/m512`), `vcvthf82ph` widening (L0 `xmm,xmm/m64`, L1 `ymm,xmm/m128`, L2 `zmm,ymm/m256`), dual-source `vcvt2ph2*` and `vcvt2ps2phx` same-width, saturating conversions same-width.
- **Prefixes** follow NASM measurements: `vcvthf82ph` is `F2.M5:1E`, `vcvtph2hf8(s)` is `F3.M5:18/1B`, `vcvtph2bf8` is `F3.0F38:74` and `bf8s` is `F3.M5:74`; `vcvt2ph2*` uses the same prefix but adds `NDS`, and `bias*` uses `NP` plus `NDS`; BF16 saturating conversions are `F2.M5`.
- **Decorators**: FP8 conversions allow only masks; saturating conversions carry `ER` (non-truncating `vcvt*`) or `SAE` (truncating `vcvtt*`) only on L2 register rows, and BF16 saturating conversions accept neither. Memory sources with decorators are rejected by existing rules.
- **Tuples**: `vcvthf82ph` takes T8/T16/T32 by narrow source, the rest take T16/T32/T64 by full vector; `xmm/m64`, `xmm/m128`, `ymm/m128`, `ymm/m256`, and `zmm/m512` are already in the type-word table, so no new type word is added.
- **Verification limit**: `iced-x86` 1.22 decodes all bytes of this batch as `(bad)`, so byte-level authority is NASM 3.02 + the SDM field tables; all 36 new `nasm_syntax_matrix` entries are `same`.

**Result**: forms 2823 → **2901**, mnemonics 1381 → **1407**, type words unchanged at 87, capability keys 71 → **73**; generator, encoder, and decoder unchanged. `nasm_syntax_matrix` 672 → **708 entries** (688 NASM passes, 684 `same`, 0 mismatches), `test_lang_asm` 10370 → **10688**, `test_lang_disasm` 4191 → **4429**; audit successes 1065 → **1082**, candidates 213 → **196**, undecided unchanged at 599.

### 2026-11-30: AVX512-BF16 Conversions and AVX-NE-CONVERT (TC-194 / ADR-0137)

Add 8 mnemonics / 18 forms and one capability key:

- **AVX512-BF16 conversions** (reusing `avx512bf16`): `vcvtne2ps2bf16` is dual-source `NDS.F2.0F38:72`, `vcvtneps2bf16` is single-source `F3.0F38:72`; each has one L0/L1/L2 row plus an `m32bcst` broadcast row (`BC4/BC8/BC16`), with `TFV` for non-broadcast and `T4` for broadcast. Mask `{k}{z}` and broadcast are available; ER/SAE are always rejected. The LL of `vcvtneps2bf16` decides source width, with destination widths xmm/xmm/ymm accordingly.
- **AVX-NE-CONVERT** (new key `avxneconvert`, parent `avx`, `CPUID.(EAX=7,ECX=1):EDX[5]`): six VEX 128/256 forms with memory-only sources, written `vx,mvx` (`vcvtne{e,o}bf162ps`, `vcvtne{e,o}ph2ps`) and `vx,m16` (`vbcstnebf162ps`, `vbcstnesh2ps`), one row each covering both width tiers; no mask, broadcast, or SAE, and VEX has no disp8 compression. `[isa]` 73 → **74**, attached only to `sapphirerapids`.
- **Prefix measurements**: even BF16 is `F3`, odd BF16 is `F2` (NASM bytes `7A`/`7B`, corresponding to pp=10/11); even PH is `66`, odd PH is `NP`. The first draft reversed the two BF16 prefixes and was corrected after eight red-phase failures.
- **Do not register the NASM-only spelling** `vbcstnebf16ps`: SDM Vol.2C and iced-x86 1.22 only have `VBCSTNEBF162PS`, while NASM encodes both spellings identically; the audit candidate is retained with the reason recorded.
- **Two-operand shorthand** is naturally supported by the existing NDS path (`vcvtne2ps2bf16
  xmm0, xmm1` = `dest=src1`), with no new rows or matching logic.

**Result**: forms 2901 → **2919**, mnemonics 1407 → **1415**, type words unchanged at 87, capability keys 73 → **74**; generator, encoder, and decoder unchanged. `nasm_syntax_matrix` 708 → **724 entries** (704 NASM passes, 700 `same`, 0 mismatches), `test_lang_asm` 10688 → **10780**, `test_lang_disasm` 4429 → **4535**; audit successes 1082 → **1090**, candidates 196 → **188**, undecided unchanged at 599. The bytes of this batch are decodable by iced-x86 1.22; a sample of 12 is byte-identical to NASM.

### 2026-11-30: AVX10.2 Floating-Point Non-Conversions (TC-195 / ADR-0138)

The AVX10.2 floating-point non-conversion family is completed in one pass: 42 mnemonics / 76 forms, all reusing `avx10-2`, with `[isa]` and type words unchanged:

- **BF16 (30 / 61)**: binary `vadd/sub/mul/div/max/minbf16` use `NDS.66.M5:58/5C/59/5E/5F/5D`, `vminmaxbf16` uses `NDS.F2.0F3A:52`; unary `vsqrtbf16` (`66.M5:51`), `vgetexpbf16` (`NP.M6:42`), `vrcpbf16` (`NP.M6:4C`), `vrsqrtbf16` (`NP.M6:4E`); imm8 forms `vgetmantbf16` (`F2.0F3A:26`), `vreducebf16` (`F2.0F3A:56`), `vrndscalebf16` (`F2.0F3A:08`); three-source `vscalefbf16` (`NDS.NP.M6:2C`); k-destination `vcmpbf16` (`NDS.F2.0F3A:C2`) and `vfpclassbf16` (`F2.0F3A:66`); scalar `vcomisbf16` (`LIG.NM.66.M5:2F`, `xmm,xmm/m16`); twelve BF16 FMA forms use `NDS.NP.M6:98/A8/B8`, `9A/AA/BA`, `9C/AC/BC`, `9E/AE/BE`. All allow `{k}{z}` and `m16bcst` broadcast (`T2`), **but do not accept ER/SAE**.
- **VMINMAX (6 / 9)**: `ps` uses `NDS.SAE.66.0F3A:52`, `pd` adds W1, `ph` uses `NDS.SAE.NP.0F3A:52`, each with `m32bcst`/`m64bcst`/`m16bcst` (`T4`/`T8`/`T2`); scalar `ss/sd/sh` are `NDS.[W.]LIG.SAE.{66,NP}.0F3A:53`. Only bare `{sae}` is accepted, and packed forms are restricted to 512 bits by `AS224`.
- **VCOMX/VUCOMX (6 / 6)**: two operands, `NM` (no mask/broadcast), may carry `{sae}`; `ss`=`LIG.NM.SAE.F3.0F:2F/2E`, `sd`=`W.LIG.NM.SAE.F2.0F:2F/2E`, `sh`=`LIG.NM.SAE.F3.M5:2F/2E`, with memory widths `T4`/`T8`/`T2`.
- **disp8 accountability**: NASM 3.02 still compresses `m16`/`m16bcst` for AVX10.2 on a 4-byte scale (BUG-042, same origin as BUG-040). Data rows uniformly carry `.T2`, and the matrix registers only zero-displacement cases; unit tests explicitly assert T2 bytes (for example `vaddbf16 zmm0, zmm1, [rax+0x40]{1to32}` = `... 40 20`). `iced-x86` 1.22 returns `(bad)` for the whole batch, so the criterion is NASM 3.02 + SDM tuple rules, not NASM bytes as an authority.

**Result**: forms 2919 → **2995**, mnemonics 1415 → **1457** (+42), type words 87 and capability keys 74 unchanged; generator, encoder, and decoder unchanged. `nasm_syntax_matrix` 724 → **774 entries** (754 NASM passes, 750 `same`, 0 mismatches), `test_lang_asm` 10780 → **11006**, `test_lang_disasm` 4535 → **4854**; audit successes 1090 → **1104**, candidates 188 → **174**, undecided unchanged at 599 (the BF16 arithmetic template still uses two-operand spelling, rejected on both sides, so classification is unchanged).

### 2026-11-30: AVX10.2 Integer VNNI and Media (TC-196 / ADR-0139)

Add 14 mnemonics / 29 forms and two capability keys:

- **VNNI-INT8 (6 / 12)**: `vpdpbssd/ssds/sud/suds/uud/uuds` use `NDS.0F38:50/51`, with pp distinguishing element combinations — `ss=F2`, `su=F3`, `uu=NP`; saturating versions simply increment the opcode. Each mnemonic has two rows: `vzx,vzx,vzx/mvzx` (`TFV`) and `vzx,vzx,m32bcst` (`T4`).
- **VNNI-INT16 (6 / 12)**: `vpdpwsud/wsuds/wusd/wusds/wuud/wuuds` use `NDS.0F38:D2/D3`, with `wsud=F3`, `wusd=66`, `wuud=NP`; shapes and broadcasts are as above.
- **Two new keys**: `avx10vnniint8` (`CPUID.(EAX=7,ECX=1):EDX[4]`) and `avx10vnniint16` (same `EDX[10]`), both parented by `avx10-2`, `[isa]` 74 → **76**. The two keys are independent and `avx10-2` implies neither; the VEX AVX-VNNI-INT8/16 families are not in this batch and will get `avxvnniint8`/`avxvnniint16` (parent `avx`) later.
- **VDPPHPS (1 / 2)**: `NDS.NP.0F38:52`, two rows (`TFV` and `T4`), attached to existing `avx10-2`.
- **VMPSADBW (1 / 3)**: VEX 128/256 (`VEX.NDS.66.0F3A:42/r+ib`, attached to `avx`/`avx2` respectively) come first, then the AVX10.2 EVEX row (`NDS.F3.0F3A:42/r+ib`, `TFV`). Row order is semantic: xmm/ymm without a mask hits the shorter VEX, matching NASM's default choice; only `{k}` or zmm falls through to EVEX. The EVEX row accepts `{k}{z}` but no broadcast.
- **No new ER/SAE**: VPDPB*, VDPPHPS, and VMPSADBW accept neither `{sae}` nor `ER`.
- **Verification**: VEX `vmpsadbw` uses dual authority of NASM 3.02 + iced-x86 1.22 (both decode `xmm0,xmm1,xmm2,1`); AVX10.2 EVEX bytes are still `(bad)` in iced-x86, so NASM + SDM tuple rules are used per ADR-0136/0138.

**Result**: forms 2995 → **3024**, mnemonics 1457 → **1471**, type words unchanged at 87, capability keys 74 → **76**; generator, encoder, and decoder unchanged. `nasm_syntax_matrix` 774 → **803 entries** (783 NASM passes, 779 `same`, 0 mismatches), `test_lang_asm` 11006 → **11106**, `test_lang_disasm` 4854 → **5026**; audit successes 1104, candidates 174, and undecided 599 are **all unchanged** (the fixed templates only cover two/three-operand shapes, not VPDPB* three-operand broadcast or `vmpsadbw` four operands + `imm8`).

### 2026-11-30: VEX Rounding and EVEX Unsigned Conversions (TC-188 / ADR-0132)

Two zero-hit scalar floating-point families, 8 mnemonics and 12 rows: `vroundss/sd`, `vroundps/pd`, `vcvt{s,d}2usi`, and `vcvtt{s,d}2usi`; the batch also records BUG-038 (NASM decorator omission).

**1. `vround*` only has VEX forms**: the AVX-512 counterparts are `vrndscale*`; NASM errors directly on `vroundps zmm0, zmm1, 3`, and iced does not recognize it either. So `vroundps/pd` uses `vx` (xmm/ymm) in one row covering both widths, and `vroundss/sd` uses explicit `xmm`; `vzx` cannot be used, or a nonexistent 512-bit form would enter the matcher.

**2. `vroundss/sd` are four-operand NDS**: destination, source 1 in vvvv, source 2/m32|m64, and `imm8`; `vroundps/pd` are three-operand (destination, source, `imm8`) with no vvvv.

**3. `vcvt*2usi` destinations are GPRs**: SDM has no mask/broadcast, so `NM` is written; non-truncating opcode `79` uses `ER` and truncating `78` uses `SAE`. The W bit only distinguishes destination width (W0=`r32`, W1=`r64`), source element width is decided by the mnemonic, with tuples `ss→T4` and `sd→T8`. iced decodes `b=1` of `79` as `{rne-sae}` and `78` as `{sae}`, consistent with the `ER`/`SAE` data rows.

**4. The boundary of decorator cross-checking (BUG-038)**: NASM 3.02 reports `not an expected decorator` for `{rn-sae}`/`{sae}` on these two families, yet bare bytes match Tatum; the matrix only includes undecorated spellings, decorator bytes are pinned by unit tests, and accountability follows iced.

**Result**: forms 2588 → **2600**, mnemonics 1296 → **1304**, type words still 86, zero generator/encoder/decoder changes; `nasm_syntax_matrix` 414 → **439 entries** (25 new, all `same`), `test_lang_asm` 9567 → **9652**, `test_lang_disasm` 2404 → **2513**; audit successes 1019 → **1023**, candidates 259 → **255**, undecided unchanged at 599 (NASM also rejects the template shape of `vround*`, and `--check` reproduces byte-for-byte).

### 2026-11-30: AVX-512 Scalar Floating-Point Gap Filling (TC-187 / ADR-0131)

Three packed families' scalar counterparts, 6 mnemonics and 6 rows: `vfixupimmss/sd`, `vfpclassss/sd`, and `vgetmantss/sd`; BUG-037 is fixed in the same batch.

**1. Scalar `vgetmant` uses opcode `27`**: packed `vgetmantps/pd` use `0F3A:26`, while scalar `vgetmantss/sd` use `0F3A:27`. Copying the packed row would encode a different instruction, rejected by both NASM and iced.

**2. Tuples by element bytes**: `ss` uses `T4` (`[rax+4]`→`01`, `[rax+64]`→`10`), `sd` uses `T8` (`[rax+8]`→`01`, `[rax+64]`→`08`), all `LIG`. Probing found BUG-037 in existing `vrcp28sd`/`vrsqrt28sd` rows, which mistakenly wrote `T4` (Tatum emitted `02`/`10`, NASM `01`/`08`); this batch changes them to `T8`.

**3. `vfpclass` has no `NDS`**: its destination is `k` and the operands are "k, source, imm8" (three); fixupimm/getmant have "destination, source 1, source 2/memory, imm8" (four), with the second source in vvvv.

**4. W bit segmented by element width**: `ss` is W0, `sd` is W1; `vfpclass` is gated by `avx512dq`, the other two groups by `avx512f`.

**Result**: forms 2582 → **2588**, mnemonics 1290 → **1296**, type words still 86, zero generator/encoder/decoder changes; `nasm_syntax_matrix` 391 → **414 entries** (23 new, all `same`), `test_lang_asm` 9497 → **9567**, `test_lang_disasm` 2319 → **2404**; audit counts unchanged (1019/259/599; the templates do not cover `k` destinations or scalar imm8 shapes, and `--check` reproduces byte-for-byte).

### 2026-11-30: AVX-512 Floating-Point Gap Filling (TC-186 / ADR-0130)

Four floating-point gaps among the P19 audit candidates, 20 mnemonics and 24 rows: insert/extract lanes (`vinsert{f32x4,f32x8,f64x4,i32x4,i32x8,i64x2,i64x4}` and corresponding `vextract*`), rounding `vfixupimmps/pd`, scalar `vrcp14ss/sd` and `vrsqrt14ss/sd`. Existing `vinsertf64x2`/`vextractf64x2` (L1/L2, T16) are the encoding templates.

**1. Lane width decides the tuple**: 128-bit lane sources (`xmm/m128`) use `T16` (`[rax+16]`→`01`, `[rax+64]`→`04`), 256-bit lane sources (`ymm/m256`) use `T32` (`[rax+32]`→`01`, `[rax+64]`→`02`). A wrong tuple shifts everything by one tier: byte counts do not match but the semantics still look "almost right".

**2. W bit segmented by element width**: `ps`/`f32x*`/`i32x*` are W0, `pd`/`f64x*`/`i64x*` are W1; omitting `W` silently encodes a different form. `i64x2` has L1 (ymm) and L2 (zmm), while the other new insert/extract forms are EVEX.512-only with no 128/256-bit carriers (NASM rejects them too).

**3. Broadcast belongs only to packed `vfixupimm`**: full-vector rows `TFV` (`[rax+64]`→`01`); `m32bcst` uses `T4` (`{1to16}` `[rax+64]`→`10`), `m64bcst` uses `T8` (`{1to8}` `[rax+64]`→`08`). Insert/extract and scalar forms have no broadcast.

**4. Scalar compressed by element bytes**: `vrcp14ss`/`vrsqrt14ss` have `[rax+4]`→`01`, `[rax+64]`→`10` (N=4); sd family `[rax+8]`→`01`, `[rax+64]`→`08` (N=8). Same criterion as existing `vaddss/sd`, **not** `T1`.

**Result**: forms 2558 → **2582**, mnemonics 1270 → **1290**, type words still 86, zero generator/encoder/decoder changes; `nasm_syntax_matrix` 360 → **391 entries** (31 new, all `same`), `test_lang_asm` 9416 → **9497**, `test_lang_disasm` 2150 → **2319**; audit successes 1006 → **1019**, candidates 272 → **259** (seven extract mnemonics are outside template coverage, see ADR-0130 §3).

### 2026-11-30: AVX-512 Integer Gap Filling (TC-185 / ADR-0129)

Among the P19 audit candidates, five whole families were missing on the AVX-512 integer side, 29 mnemonics and 37 rows: DQ bitwise logic (`vpandq/vpandnq/vporq/vpxorq`, W1 of `0F DB/DF/EB/EF`, including `m64bcst`), `vpermw` (`0F38 8D`), VBMI2 `vpcompressb/w`/`vpexpandb/w` (`63`/`62`) and dual-register shifts `vpshld*/vpshrd*` (immediate `0F3A 70-73`, vector `0F38 70-73`), BITALG/VPOPCNTDQ (`0F38 54/55`), and VNNI (`0F38 50-53`, including `m32bcst`).

**1. `8D`'s W bit is the family boundary**: `W1` is `vpermw`, `W0` is decoded by iced as `vpermb`. Omitting `W` from the data row silently encodes another instruction; this batch pins it with dual NASM + iced baselines and unit tests.

**2. New tuple `T1`**: disp8 of `vpcompressb`/`vpexpandb` compresses by 1-byte elements (`[rax+0x10]` → `10`), while the generator previously had only `T2/T4/T8/T16/T32/T64`. To support this, the "no compression" sentinel in `mem_analyze()` changes from **1 to 0** (`0 = no compression, ≥1 = compression`), and the EVEX call site passes `n` directly; existing rows have `tuple_n` either 0 or ≥2, so they take the same branch before and after with unchanged bytes. The disassembler needs no change: its `disp8_scale` is a multiplier, and both `T1` and "no tuple" take 1.

**3. `vpexpand*` has no store form**: `vpexpandb [rax]{k1}, xmm0` is rejected by NASM 3.02 and iced-x86 decodes the same bytes as a load form; SDM has no such form, so the data rows only have `vzx,vzx/mvzx`.

**4. Four extension keys**: `avx512vbmi2` (`ECX[6]`, parent `avx512bw`), `avx512bitalg` (`ECX[12]`, parent `avx512bw`), `avx512vpopcntdq` (`ECX[14]`, parent `avx512f`), and `avx512vnni` (`ECX[11]`, parent `avx512f`), appended to the `icelake`/`sapphirerapids`/`zen4` model rows as well.

**Result**: forms 2521 → **2558** (37 rows), mnemonics 1241 → **1270**, `[isa]` 65 → **69**, type words still 86 (only tuples added, no type words). `nasm_syntax_matrix` 325 → **360 entries** (35 new, all `same`), `test_lang_asm` 9327 → **9416**, `test_lang_disasm` 1969 → **2150**.

### 2026-11-30: Three Instructions Where Operands Are Addresses (TC-174 / ADR-0126)

What `umonitor`/`movdir64b`/`enqcmd(s)` (deferred by ADR-0124) have in common is that **the register operand itself is an address**: width is selected by the address-size prefix, not by `0x66`. Previously `InsnForm.ia` only served `BR.` (the `jcxz` family), and `0x67` was emitted at statement level only from the base/index width of memory operands; register-only `umonitor` could not be found, and memory forms had no consistency check between "destination register width ↔ address size".

**1. `SSE.A16|A32|A64`: reuse `InsnForm.ia`**. `ENC_LEGACY_RE` allows one A qualifier after `SSE.`, parsed into `ia`; the legal kinds of `ia` widen from "only 5" to "1 and 5", while other kinds remain forced to zero. The A qualifier affects only address size and emits no `0x66`:

```
umonitor    r32               SSE.A32.F3.0F:AE/6      waitpkg
movdir64b   r64,m512          SSE.A64.66.0F38:F8/r    movdir
enqcmd      r32,m512          SSE.A32.F2.0F38:F8/r    enqcmd
```

**2. The `m512` type word**. A 512-bit memory block (`mem_w=64`, `F_MEM_ONLY`) with `F_NOSHARE`: the 4-byte destination `r32` and the 64 bytes of memory would otherwise always collide as `MATCH_WIDTH` if they shared width. The width prefix may be omitted, and `qword [rbx]` is rejected as a width mismatch.

**3. Emission and validation**. In `emit_insn_form()`, for `kind == 1 && f->ia`: mode gating reuses `AS202`/`AS203`; each memory operand's `mem_addr_bits()` must equal `ia` or the new `AS258` is reported; with no memory operand (only `umonitor`), `0x67` is inserted at the head of the instruction body when `ia != mode_addr_bits(a)`, reusing `width_needs_i386()`. With memory operands it is not emitted here — statement-level `emit_addr_prefix()` has already emitted it based on address-register width, and validation guarantees equality.

**4. The disassembler selects rows by `ia`**. The entry of `render_kind1()` requires `f->ia ==
c->adsz`: in 64-bit mode, no `67` selects `r64` and `67` selects `r32`; in 16-bit mode
the default is `r16` and after `67` it is `r32`. Both register and memory widths come from `c->adsz`.

**5. The 65th extension key**. `enqcmd` (`CPUID.(EAX=7,ECX=0):ECX[29]`) and `movdir`'s `ECX[28]` are two distinct bits and cannot be merged; `umonitor` continues to use `waitpkg`. The 128-bit capacity from ADR-0125 is used here for the first time, with the bit order of the first 64 keys unchanged.

**Two deviations from NASM** (recorded in the comparison report, not followed): for `bits 16` `movdir64b eax, [bx]`, NASM emits `67 66 0F 38 F8 07`, but after `67` the `07` decodes as `[edi]`, disagreeing with the source; for `bits 32` `enqcmd eax, [ebx]`, NASM reports `invalid 16-bit effective address`, while SDM and iced-x86 both accept the form. This repo implements address-size consistency: the former reports `AS258`, the latter encodes `66 0F 38 F8 03`.

**Result**: forms 2509 → **2521** (12 rows), mnemonics 1237 → **1241**, type words 85 → **86**, `[isa]` 64 → **65**, diagnostic codes 498 → **499** (`AS258`). `nasm_syntax_matrix` 306 → **325 entries** (19 new, all `same`), unit tests `test_lang_asm` 9258 → **9327** and `test_lang_disasm` 1789 → **1969**; `nasm_diff` 306 cases and `iced_check` 276 cases have zero mismatches.

### 2026-11-30: Expanding the CpuFeat Capability Mask to 128 Bits (TC-173 / ADR-0125)

The 64 keys of `[isa]` exactly filled `typedef uint64_t CpuFeat` after TC-172, and `len(ISA_ORDER) > 64` in generator `validate()` would reject the next batch of new keys. Following the review trigger in ADR-0124, infrastructure expansion is done first: **no new instructions and no real new keys**.

`CpuFeat` becomes a struct of two 64-bit words (`w[0]` bits 0–63, `w[1]` bits 64–127, with bit order still equal to `[isa]` declaration order), capacity 128. The generated header provides five `static inline` helpers: `cpu_feat_bit(bit)`, `cpu_feat_zero()`, `cpu_feat_is_zero()`, `cpu_feat_eq()`, and `cpu_feat_contains()`. `CPU_FEAT_*` macros expand to `cpu_feat_bit(N)` and are used only in function-body expressions. The `feat` fields of `CPU_DEFS`/`ISA_DEFS`/`REGS`/`INSN_FORMS`/`INSN_DEFS` are now emitted by Python as explicit `{{lo, hi}}` literals, relying on neither macros nor compound literals (static initialization and MSVC compatibility).

Fifteen places in `src/lang_asm.c` for zero-checking, bit containment, single-key equality, and clearing are switched to helpers; the `cpu` column of `regs.dat` still takes only the key's own bit (no parent closure), and the messages of `AS084` for `fs`/`gs` and `AS085` for `cr8` are unchanged verbatim.

Criteria: the generator succeeds when keys 65–67 are appended to a temporary `cpus.dat`, with bit 64 landing in `w[1]`; the 129th key fails cleanly with `too many isa keys for a 128-bit mask`. Both generated headers are reproduced byte-for-byte by `check_insn_tables.py`; matrices, audits, instruction bytes, and diagnostic output are unchanged.

### 2026-11-20: The Message Family for Width Conflicts (TC-071)

`err_width` used to be filled uniformly with `E_VEC`. The consequence shows up in everyday erroneous input: `imul eax, al`, `movsx eax, eax`, and `popcnt ax, eax` all reported `operand 2 of … must be a xmm register`, although the second operand of these mnemonics **cannot be a vector register at all**.

There are two layers of root cause; fixing one is not enough:

1. **Data layer**: **12 words** — `r8`/`r16`/`r16/m16`/`r32/m8`/`r32/m16`/`r64/m8`/`r64/m16`/`gprm8`/`gprmW`/`rm8`/`rm16`/`rm32` — had `err_width = E_VEC`, and `r8`/`r16` also had `err_kind = E_VEC_ANY`. They are corrected to same-family `E_GPR` / `E_GPR_REGMEM` / `E_GPR_REGMEM_RANGE` / `E_GPR_REGMEM_EXPL`.
2. **Code layer**: the `MATCH_WIDTH` branch of `report_match_error()` had its own switch recognizing only `OPE_GPR`/`OPE_GPR_RANGE`/`OPE_KREG`, with **all other classes falling through to default** — so changing only the data did not help and xmm was still printed. That switch is now extracted into `report_operand_class()`: both diagnostic-class columns (`err_kind` / `err_width`) share one set of messages, while width conflicts additionally receive `want_vw` (= `best_vw`) and `reg_only = true`; `OPE_VEC` keeps its original behavior with `reg_w ? reg_w : want_vw`.

**The width path no longer says "or memory"**: the operand is already known to be a GPR, so that half-sentence is noise. `reg_only` (= `best_tag == MATCH_WIDTH`) makes the three REGMEM tiers keep only the register-side width requirement on the width path, so the message for `setz ax` is word-for-word the same as in TC-069; on a class mismatch (`setz xmm0`) memory is still mentioned as before.

**Two words are deliberately unchanged, each for a reason**: `cl` (`err_width = E_VEC_ANY`) — `MATCH_WIDTH` is unreachable for it, and `shl al, ch` goes through `err_kind = E_CL` reporting `must be 'cl'`, more accurate than "8-bit general register"; `memg` and the other memory-only words (`m8`/`m16`/…) likewise — `MATCH_WIDTH` returns `operand size mismatch in '%s'` directly in the `op->kind == OP_MEM` branch, so `err_width` is a dead field for them.

**Zero encoding change**: only diagnostic columns change; the first seven columns of `INSN_FORMS` and `INSN_OP_DESCS` are untouched; type words 84 / forms 2462 / mnemonics 1204 are all unchanged; full round-trip `ok` 2719 / `bad` 5 matches the TC-070 closeout. `test_lang_asm` 8564 → **8588**.

### 2026-11-20: Explicit Annotations Allowed for Memory Operands with Unique Width (TC-069 / ADR-0054 D7)

ADR-0054 D7 established "true ambiguity must error; unique width need not be annotated", but that only stayed at the level of policy: `setz [rax]` and `fldcw [rax]` still reported `operand size required`, and `fnstsw [rax]` / `fstsw [rax]` were worse — they reported `operand 1 of 'fnstsw' must be
'ax'` (the `ax` form failed first at the same position and hijacked the diagnostic). This batch closes the gap per D7.

**Enumeration criterion** (`temp/mem_width_survey.py`, black-box only): try `mn [rax]` for all 1204 mnemonics, and on failure try the four prefixes `byte`/`word`/`dword`/`qword`, keeping cases where "exactly one form encodes".

| Class | Mnemonics | Action |
|---|---|---|
| **Unique width (34)** | 30 `setcc` forms (m8); `fldcw`/`fnstcw`/`fnstsw`/`fstsw` (m16) | Allow |
| **True ambiguity (29)** | `inc`/`dec`/`neg`/`not`/`imul`/`mul`/`div`/`idiv` (b/w/d/q); `fadd`/`fcom`/`fcomp`/`fdiv`/`fdivr`/`fld`/`fmul`/`fst`/`fstp`/`fsub`/`fsubr` (d/q); `fi*` (w/d) | Keep erroring |

The remaining 1099 mnemonics are not applicable (multiple operands, no memory form, vector/MMX operands required), and the multi-operand cases never had a gap — `cmovz eax, [rax]` already encodes via shared width, and `movzx eax, [rax]` correctly errors (the source may be byte or word).

**Implementation**:

1. **Add type word `r8/m8`** (`K_GPATH, reg_w = 1, mem_w = 1`), used only by `$setcc`. **Do not change `gprm8`**: it is shared with the eight GPR mnemonics in the "true ambiguity" table above, and making it "default 8-bit" would let `inc [rax]` silently encode `FE 00`, same class as BUG-023 (annotation ineffective and no error).
   - The kind must be **GPATH**, not the r-family VPATH: VPATH's register branch only validates and **does not write the shared width**, so `setz al` would report `operand size required` at emission because `width == 0` (the first draft hit this).
   - The bare-memory branch of GPATH gains `if (d->mem_w > 0) *gw = d->mem_w;`. Existing GPATH type words all have `mem_w` **0**, so this branch serves only the new word.
   - `err_width` is `E_GPR`, not same-family `E_VEC`: the latter reports `setz eax` as "must be a xmm register". The same flaw exists in the twelve existing same-family words and is corrected together by TC-071 (above).
2. **Four x87 data rows `m16!` → `m16`** (the `m16` type word already existed, with exactly the semantics "width prefix may be omitted"); add `m16` to the `X87_MEM_TYPES` allowlist, or generation-time validation of `X87 /m` forms rejects it outright.

**Zero disassembler change**: rendering still outputs explicit widths (`sete byte [rax]`, `fldcw word
[rax]`), round-trips unchanged; `9B DD 38` is still split into `fwait` + `fnstsw`, the inverse of `fstsw`
encoding.

**Counts**: type words 83 → **84**; forms 2462 and mnemonics 1204 unchanged; `test_lang_asm` 8546 → **8564**, `test_lang_disasm` 1512 → **1524**.

### 2026-11-20: 32/64-bit Forms of Segment-Register Transfers (TC-067 / ADR-0018 D3/D4)

TC-018 had fixed only the **silent mis-encoding** of "`8C` missing `66` under `bits 64`"; `mov eax, es` / `mov rax, es` / `mov es, eax` / `mov es, rax` and their memory forms were **errors** (no form matched) and were deferred. This batch fills them in, with **four data rows added, one type word added to the generator, and only width inference changed on the C side**:

```
mov  r32/m32,sreg   GPR.NONE:8C/s          # 8C C0 / 8C 00
mov  r64/m64,sreg   GPR.NONE:8C/s          # 48 8C C0 / 48 8C 00 (width 8 auto-emits REX.W)
mov  sreg,r32/m16   GPR.N66.NONE:8E/r      # 8E C0
mov  sreg,r64/m16   GPR.D64.N66.NONE:8E/r  # 8E C0 (D64: no REX.W emitted)
```

**The asymmetry between `8C` and `8E` is the core criterion of this batch.** `8C` means "write the segment selector **out** to r/m", so the outgoing width **is** the operand size — 16/32/64 are three distinct semantics and must be distinguished; `8E` writes only the **low 16 bits** of the source into the segment register, and source width **does not change the encoding** (`mov es, eax` and `mov es, rax` are both `8E C0`, taking the shorter one), so `r64/m16` must be paired with `D64` — same origin as the existing use in `push`/`pop`.

**New type word `r64/m16`**: the 64-bit version of `r32/m16` (`K_VPATH`, width 8, memory width 2). It is only **appended** to the end of `TYPE_WORDS` (declaration order is the enum value). It is not collapsed into one `gprmW` row because `gprmW` would also accept memory of any width (`mov es, dword [rax]` is outside NASM's policy); an asymmetric form would turn "register allowed, memory not" into a rule that is hard to explain.

**Row order is semantic**: `r16/m16` must come before `r32/m32`/`r64/m64`, and the width attribution of bare memory `mov [rax], es` (still `66 8C 00`, i.e. m16) depends on that order. Writing 32 bits requires explicit `mov dword [rax], es`.

**Only one width-inference change on the C side**: the `OPK_SREG` branch of `match_insn_op` was `if (*gw && *gw != 2) return MATCH_WIDTH;`, treating the segment register's inherent 16-bit width as a hard constraint — but in the `8C` direction the width actually comes from r/m, so `mov dword [rax], es` was misjudged as a width conflict. After changing it to "**backfill without overwrite**" (`if (!*gw) *gw = 2;`), `emit_gpr_form` changes `width` to the rm-side `reg_w` based on "ModRM.reg side is a segment register, rm-side type word carries its own width" (no mnemonic special case).

**The knock-on gap on the decode side** (caught by the `assemble(disasm(x)) == x` criterion): the `r64/m16` row of `8E` does not emit `REX.W`, so `66 8E C0` was once decoded as `mov es, rax` but re-encoded as `8E C0`. Two fixes — add "66 and 64-bit operands are mutually exclusive" to the `w == 8` branch of `width_ok()`, and add a second global scan pass rejecting "`66` falsely matching a `N66` form". Now `66 8E C0` falls back to `db 0x66, 0x8E`.

> **Correction (later the same day, TC-068)**: the two `8C` rows above (`r32/m32` / `r64/m64`) and the statement "writing 32 bits requires explicit `mov dword [rax], es`" have been overturned — hardware measurements show the memory destination always writes two bytes (ADR-0018 §1.4), and `dword`/`qword` annotations now error. The current data rows are in the next section.

**Result**: type words 82 → **83**, forms 2458 → **2462**, mnemonics unchanged at 1204; `test_lang_asm` 8525 → **8530**, `test_lang_disasm` 1455 → **1500**; full round-trip 2692 → **2701** (the remainder is still 12 expressiveness boundaries, zero regressions).

### 2026-11-20: `8C`'s Memory Form Pulled Back to `m16` (TC-068 / ADR-0018 follow-up)

TC-067 wrote the memory forms of `8C` as `r32/m32` / `r64/m64`, effectively declaring "memory writes 4/8 bytes". Hardware probes (`ml64` emitting raw bytes, C side filling `0xFF`, executing, and reading back, `temp/masm/hwprobe/`) proved that `8C 00` / `66 8C 00` / `48 8C 00` **all write only two bytes**, with `66` and `REX.W` changing only the register-side width. The data rows change to be isomorphic with the `8E` side:

```
mov  r32/m16,sreg   GPR.NONE:8C/s          # 8C C0 (register destination) / 66 8C 00 (memory)
mov  r64/m16,sreg   GPR.NONE:8C/s          # 48 8C C0 / 66 8C 00
```

Two criteria:

1. **Annotations must mean what they say**. Accepting `mov dword [rax], es` without effect (it does not write four bytes) is more dangerous than rejecting it — it raises no error and still emits bytes. It now reports `operand 1 of 'mov' must be a 2-byte memory operand (explicit size is
   4 bytes)`, consistent with MASM `A2022` / NASM `invalid operand sizes`.
2. **`66` is still emitted**. `8C 00` and `66 8C 00` are hardware-equivalent; Tatum produces only the latter (bytes are self-describing and consistent with SDM operand-size text). The cost is that `8C 00` / `48 8C 00` become **un-assemblable** encodings and the whole disassembly falls back to `db` — the criterion is "`/s` + memory destination + unequal widths on the two sides of the type word + **not a vector type word**" (`store_mem_width_differs`), with no mnemonic special case. The last restriction was added after measurement: `movss xmm/m32, xmm` also has unequal widths (16/4), but its width is determined by `F3` and `m32` and `gw` does not participate, so `movss [rax], xmm0` still round-trips — omitting the restriction would misclassify the whole SSE/MMX store family as "un-assemblable".

**The matching layer does not need to follow**: `match_gpr_desc` / `match_vpath_desc` already validate explicit memory width against `mem_w`, and `r32/m16`'s `mem_w = 2` naturally rejects `dword`. What is added is only **diagnostic priority**: width conflicts are reported before "trailing mismatch", and require all other operands to be of the right class too (otherwise `mov dword [bx], cr0` would be misreported as a width problem).

**Result**: all three counts — type words **83**, forms **2462**, mnemonics **1204** — are unchanged (only type words swapped, no rows added); `test_lang_asm` 8530 → **8546**; `test_lang_disasm` case count unchanged, checks 1500 → **1494** (two db cases skip the triple round-trip assertion); full round-trip `ok` 2701 → **2704** and `bad` still **12**.

### 2026-11-19: 3DNow!'s "Suffix imm8" Encoding Kind (TC-049 / ADR-0043)

**This is the first time the project encountered an encoding shape with "a fixed byte after ModRM".** In 3DNow!'s `0F 0F /r`, the two bytes `0F 0F` are not by themselves an instruction; Reg/rm are the usual "mm destination / mm or m64 source", and what actually decides the operation is the imm8 **after** ModRM (including SIB/disp) — AMD's opcode suffix: `pfadd … 9E`, `pfmul … B4`.

None of the ten encoding kinds can express this: `FIXED` has no ModRM; `SSE`'s `+ib` is a **user-written immediate operand**, whereas here the suffix is part of the encoding; `X87`'s identity is in the escape byte and `GPR`'s in the group number — both in the wrong place.

So `kind=10` and the spec `3DNOW.<ss>/r` are added:

| Item | Value |
|---|---|
| Generator parsing | `ENC_3DNOW_RE = ^3DNOW\.([0-9A-Fa-f]{2})/r$` |
| Compiled result | `kind=10, map=1, opc=0x0F, pp=0, w=0, ext=0xFF, suffix=<ss>` |
| New field | `InsnForm.suffix` (`unsigned char`, added to the designated initializer, zero impact on existing rows) |
| Emission | Reuse `emit_legacy_modrm(map=1, opc=0x0F, …)`, then `put8(suffix)` — six lines total |
| Validation | Operand table must be exactly `mm,mm/m64`; only `/r` allowed |

**Why the suffix does not go through `+ib`.** The whole chain of `+ib` ("final operand must be imm8" validation, immediate class and range matching, `emit_trailing_imm8` taking the value from the operand) is built on "it is an operand". A suffix is not an operand; routing it through `+ib` would require opening a "but 3DNow! excepted" hole in three or four validation places, and a user typo in the suffix would **silently encode a different instruction**.

**Why reuse `emit_legacy_modrm`.** Its job is "prefix + `0F` + [38/3A] + opcode + ModRM + SIB + disp", and `map=1, opc=0x0F` produces exactly `0F 0F`. The only difference for 3DNow! is one fixed byte at the tail; copying a whole ModRM emitter would only let the two drift.

**Two incidental criteria.** `femms` is `0F 0E` (no ModRM, no suffix) and uses existing `FIXED`; `prefetch` is AMD's `0F 0D /0` and uses existing `SSE`, gated by `amd3dnow` rather than `sse` (Intel still has no `/0` encoding). `pmulhrw` is the only entry without NASM cross-checking — NASM 3.02 no longer recognizes the mnemonic and bytes are confirmed by iced-x86 readback; the mnemonic set follows AMD APM and NASM is only the byte-for-byte baseline.

**Result**: mnemonics 1172 → **1198**, forms 2423 → **2449**, `test_lang_asm` 8361 → **8435**; `tatum_err` of the coverage probe 51 → **2** (`sysretq` deliberately unregistered at the time, `vgetexpss` three-operand deliberately rejected), closing the gap inventory established by TC-044. (On 2026-12-17, P28-M1 / TC-390 registered `sysretq` as the 64-bit `48 0F 07` form as a temporary exception to the naming convention of that round — so the surviving probe entry became only the `vgetexpss` three-operand spelling. TC-398 / ADR-0249 on 2026-12-18 then retired `sysretq` and added the `o64` prefix with the `O64OK` form flag: `o64 sysret` emits `48 0F 07`, `sysretq` reports `AS121` again, and the `O64OK` field is a new `InsnForm.o64ok` bit gated only on `sysret`.)

### 2026-11-18: Symbolic Evaluation of Far Pointers (TC-028 / ADR-0027)

**No data-table change in this batch.** The byte order of `FAR.<opc>` specs (opcode + off + seg16) and offset width (2/4 bytes by mode) are unchanged; what changes is **whether the operand expression may contain symbols**:

| Side | Rule | Reason |
|---|---|---|
| Offset | Accept constant expressions (including symbols), evaluated as an **absolute address** | Under `-f bin` symbols have definite values (`org` participates), same policy as `moffs` (ADR-0016) and `[disp]` |
| Segment | Still must be a constant | A label value is an address and a segment base is a selector, differing by a `/16` conversion; NASM directly uses the absolute address as segment base, a deliberate deviation |

**Why no relocation is needed.** `--format=elf64` only accepts `bits 64`, and long mode has no immediate far jump of `ptr16:16`/`ptr16:32` — the form does not exist, so there is no relocatable field. Thus in ADR-0009 §2(5)'s "far pointer symbols/relocations", symbols land and relocations are void.

**Why two-pass fixed length is not broken.** The segment is always two bytes and the offset 2 (`bits 16`) or 4 (`bits 32`) bytes, with width decided only by mode and not by value; `eval_maybe_symbol()` takes 0 in pass 1 for symbolic expressions and the real value in pass 2. Range checks remain in pass 2 (`0..0xFFFF` / `0..0xFFFFFFFF`) and are not done in the syntax layer — otherwise policy would split into "constants in syntax, symbols at emission".

### 2026-11-18: Three Tails of the 80286 System-Instruction Family (TC-027 / ADR-0026)

**One thing first: of the 16 instructions in this family, 13 were implemented long ago but are not in the data table.** The six `0F 00` forms and `smsw`/`lmsw` are in `enc_desc_rm()`, and `0F 01 /0../3` and `invlpg` are in `enc_desc_mem()`, all hand-written paths in `lang_asm.c`. A gap count that checks only `insns.dat` records all 13 as missing (the initial TC-027 card made exactly this mistake). The genuinely missing ones were only `lar`/`lsl`/`arpl`, added here, plus one gating fix.

**1. `lar`/`lsl`: width decided by destination register, source always r/m16.**

```
lar         gprW,rm16s        GPR.0F:02/r              i286
lsl         gprW,rm16s        GPR.0F:03/r              i286
```

The source constraint is "16-bit register or 16-bit memory, width prefix may be omitted, **does not participate in shared width**". The differences among the three candidates (full table in ADR-0026 D2): `gprmW` folds the source width into shared width, so SDM's canonical `lar eax, word [eax]` is judged a conflict while the wrong `lar eax, dword [eax]` passes; `rm16` is `K_GPATH`, whose `F_FIXED_SRC` forces memory to carry a width prefix (`lar eax, [eax]` reports "width required"). Therefore a **new type word `rm16s`** is added: `K_VPATH` + `F_NOSHARE`, width validated only, and memory width word allowed by default via `F_MEM_REQ` (not set). One vocabulary entry in the generator, zero C code changes.

**2. `arpl`: always 16-bit, never emits `66`, absent in long mode.**

```
arpl        gprmW,gpr16       GPR.N64.N66.NONE:63/s    i286
```

The destination is written as `gprmW` rather than `gpr16` because of `/s`'s hard constraint (the generator requires the first operand to be "memory-capable"); the only cost is that `arpl dword [bx], cx` reports the width conflict on operand 2.

**3. `invlpg`'s 80386 gate (BUG-022).** The hand-written path checked only `CPU_FEAT_I286`, so `cpu 286` silently encoded `0F 01 3F`. `enc_desc_mem()` gains a `feat` parameter (0 means no extra requirement), and `invlpg` passes `CPU_FEAT_I386`; `I286` is still checked first, preserving the 8086 message "0F prefix does not exist".

**Result**: forms 2263 → **2266**, mnemonics 1058 → **1061**, type words 80 → **81**; `test_lang_asm` 7886 → **7940**; byte-for-byte comparison of 66 cases across three modes leaves only two deliberate deviations (`REX.W` of `lar rax, …`, errors for source written as `ebx`/`dword`).

**Leftover**: those 13 hand-written implementations were not migrated — their width words express **structural byte counts** (`sgdt tword [bx]`, `invlpg byte [bx]`), while data-table width words express only "whether to emit `66`". Migration would require introducing a "structure width" in the data table, an independent task; and since table lookup precedes hand-written dispatch, duplicate registration would shadow the old paths.

### 2026-11-19: Encoding-Length Optimization (TC-033 / ADR-0032)

**Both cases are "shorter synonymous form"; semantics change not at all.**

**1. Zero-extended short form of `mov gpr64, imm` (D1).** `B8+r id` in long mode writes the **32-bit destination register**, with hardware zero-extending the result into r64, so constants in `0..0xFFFF_FFFF` take only 5 bytes (6 with `REX.B` for r8–r15) and the value matches the source. A new immediate code **`idz`** is added: four-byte field, no sign extension, no `REX.W`. One code fixes three things at once, simpler than adding `Z32` to the `GPR.` flag group — both `/f` and `/o` paths decide REX.W only by `width`, so one negation suffices.

In row order, `B8/o+idz` comes **before** `C7/0+iz`: the rank table is inserted between `id` and `is` (`IMM_RANK` is an independent rank table, so changing it does not affect `InsnDef`/`InsnForm` values), so negative numbers (`mov rax, -1`) let `idz` yield to the sign-extended form, while values like `0x100000000` still fall to `B8/io`. At matching time **symbolic immediates** are always `BLOCKED` (two-pass lengths agree), so `mov r64, sym` still uses the `C7/iz` movabs special path.

**2. Address compression of baseless `[reg*s]` (D2).** `s ∈ {2,3,5,9}` is rewritten to `[reg + reg*(s-1)]`: base and index take the same register and the scale drops to `s-1` (1/2/4/8, exactly the four values SIB can express directly), saving the four bytes of "no base + disp32". The change sits in address-term handling during parsing, next to the existing `[reg*1] ≡ [reg]`, and `mem_analyze` is untouched. Three boundaries: the existing rule that `rsp`/`esp` cannot be an index applies **before** rewriting (`[rsp*2]` still errors, matching NASM); `r12` is legal (REX.X supplies bit 4, `[r12*2]` → `4B 8B 04 24`); **with a base**, 3/5/9 cannot be expressed and error. `eval_scale`'s allowlist widens from {1,2,4,8} to {1,2,3,4,5,8,9}.

**Not done (D3)**: the generic layer in analysis §3.1 of "collect the first K matching forms and emit each to take the shortest". Rationale: the two gaps here are solved by "one data row + one criterion" and "one parse-time rewrite", while the generic layer would have to change emission from "first match immediately `return emit_*_form()`" to trial-emitting multiple forms, requiring re-argumentation of `strict` semantics, diagnostic messages, and two-pass length consistency — the same risk that made batch E reject migrating the hand-written encoders.

**Result**: forms 2281 → **2282**, type words unchanged at 82, mnemonics unchanged at 1064; `test_lang_asm` 8062 → **8094**; 20 cases of `mov`/addressing spelling are byte-identical to NASM 3.02 (including `[r13*2]` with disp8=0 and `[r12*2]` emitting X+B together).

### 2026-11-19: Gap Filling for NASM Cross-Checking (TC-032 / ADR-0031)

**Origin**: 60 spellings cross-checked byte-for-byte against NASM 3.02, with gaps concentrated in "64-bit operands with immediates" and "second mnemonic name for the same encoding" — all **missing criteria**, with no change to the encoding skeleton.

**1. Two paths for 64-bit immediates (D1/D2).** Originally `mov gpr64,imm` had only `C7/0+iz`, so `mov rax, 0x100000000` reported "value out of range". Add `mov gpr64,imm GPR.NONE:B8/o+io` (10 bytes) **after** `C7/0+iz` — narrow immediates first is the generator sorting contract (IMM_RANK), so constants fitting a sign-extended 32-bit value still use the 7-byte `C7`.

The real trap is not the data row but "it fits but the value is wrong": `mov rax, 0xFFFFFFFF` took `C7/0+iz` and encoded `48 C7 C0 FF FF FF FF`, sign-extending to `-1`, a different value from the source `4294967295`. The criterion is **round-trip** — a 64-bit operand with a 32-bit immediate must satisfy `(int64_t)(int32_t)v == v`. It lands in two places with the same origin: `insn_imm_selectable()` upgrades to a three-state return (`IMM_SEL_OK/BLOCKED/RANGE`), where `RANGE` means "form itself legal, just this value does not fit", so `C7` is blocked and `B8` catches it; at emission `emit_gpr_form` checks again and gives a value-bearing message rather than "operand 2 must be a GPR".

A pre-existing **criterion error** is fixed at the same time: `imm8_ext_fits()` clamped effective width to `min(width,4)`, so `and rax, 0xFFFFFFFF` was treated as a legal imm8 and encoded `48 83 E0 FF` (wrong value). After computing the mask from the operand's real width (capped at 8 bytes), both `and rax, 0xFFFFFFFF` and `test rax, 0x80000000` correctly error, while `and rax, 0x7fffffff` is unaffected.

**Deviation from NASM (D2)**: NASM only warns for `and rax, -1` and still emits `48 83 E0 FF` (wrong value). Tatum errors — **value correctness takes priority over "it can be encoded"**. Not introducing zero-extension optimization (`B8 id`, 5 bytes + implicit zero extension) is left as an independent topic for the optimization layer.

**2. The 64-bit members of accumulator short forms (D3).** The `$arith` group had only `ax`/`eax` rows for `/f`, and `test` only `al`/`ax`/`eax`. Add `$arith rax,imm` and `test rax,imm`, in **exactly the same position as `eax`** (after `83`, before `81`), so `add rax, 0x1234` drops from 7 to 6 bytes as `48 05 id`. Operand width comes from the fixed register operand (`OPK_FIXREG` with `reg_w=8`), `REX.W` is emitted by existing `emit_gpr_form` logic, and the `/f` encoding kind is unchanged.

**3. Aliases (D4).** `movsxd gpr64,rm32` (`63 /r`, same encoding as `movsx rax, ebx`), `pushfq`/`popfq` (`FIXED.m64.9C`/`9D`, long mode only), and `st0`–`st7` as equal-length spellings of `st(0)`–`st(7)` (falling into `x87_name_index()`, sharing one path with `st`/`st(N)`). `st0`–`st7` therefore cannot enter the label-name allowlist, and `st0:` is rejected by ADR-0015's rejection set.

**Result**: forms 2268 → **2281** (`$arith` group expanded by 8 rows), mnemonics 1061 → **1064**, type words unchanged at 82; `test_lang_asm` 8008 → **8062**; among 60 cross-check cases, two deliberate deviations (`mov rax, 0xFFFF_FFFF` changes from 5 to 10 bytes, and `and`/`add`-class cases change to errors), the rest byte-identical.

**Not done**: length optimization for zero-extended immediates (whether `mov rax, imm32` should emit 5-byte `B8 id`), and gating of `B8 io` in bits 16/32. Both belong to the encoding-skeleton layer; see ADR-0031 D2 "Consequences".

### 2026-11-19: Cleaning Up Existing Small Issues (TC-031 / ADR-0030)

**All three are "data/criterion gaps"; the encoding skeleton is untouched.**

**1. Short form of `xchg r64, rN` (D1).** The `90+r` short form was registered only for `gpr16,ax`/`ax,gpr16` and `gpr32,eax`/`eax,gpr32` (four rows); 64-bit fell back to `87 /r` (3 bytes) while NASM used `48 93` (2 bytes). Add two rows `xchg gpr64,rax` / `xchg rax,gpr64` (`GPR.NONE:90/o`) and a new type word **`rax`** (`K_FIXREG`, `reg_w = 8`, `reg_code = 0`) — it goes directly through `OPK_FIXREG`'s generic branch (weight and encoding number), needing no new matching branch. `REX.W` is emitted by the emitter from operand width, with no w prefix written in the data row.

**2. Explicit width words for `les`/`lds` (D2).** `mfarld` originally had `mem_w = 2`, so `dword` was always judged a width conflict. Change it to `mem_w = -3`, meaning "16 or 32, and must equal the **destination register** width": the destination register comes first, and by the time the source operand is matched, shared width `*gw` is already in place, so consistency can be decided in `match_insn_op` without touching the emitter. `OPF_MEM_MODE` is not used: the width of `les`/`lds` is determined by the destination register, independent of mode (`bits 32` `les ax, [eax]` is still m16:16).

**3. Listing `seg:off` (D5).** `lst_stmt_src` reassembles the source column token by token, and a space was always inserted after a colon, rendering far pointers as `0x1234: 0x5678`. The criterion is to tighten only when the token **before** the colon is a numeric literal (first character a digit) — a label's `msg:` keeps its space, while `0x1234:target` and `0x1234:0x5678` are tightened.

**Result**: forms 2266 → **2268**, type words 81 → **82**, mnemonics unchanged at 1061; `test_lang_asm` 7980 → **8008**; case-by-case across three modes matches NASM 3.02 (`xchg rax, rbx`, `les eax, dword [eax]`, `les ax, word [eax]`).

**Not done**: `xchg` register direction (`86 D8` vs `86 C3`, equivalent and same length) and the order of `rep` with `0x66`/`0x67` (requiring refactoring prefix emission and `body_shift`); see ADR-0030 D3/D4, deviations registered in `syntax` §9.7.

### 2026-11-18: Short Forms and Immediate-Width Optimization (TC-026 / ADR-0025)

**Three classes of root cause closed in one pass, one criterion changed in the data layer and one in the emission layer.**

**1. Short forms drop `B16` (13 data rows)**. `$arith al/ax,imm`, `test
al/ax,imm`, `$incdec gpr16`, `xchg gpr16,ax` (two rows), and the `D0`/`D1` forms of `$shift4`/`$rot`/
`sal` all carried `B16`, forcing non-16-bit modes back to `80`/`F6`/`FF`/`87`/`C0` forms one byte longer. After removing the flag, width is decided by the type word and `want_size_prefix()`; `$incdec gpr16` uses **`N64`** instead of simply dropping the flag — `40` is a REX prefix in long mode, so `inc ax` must fall back to `66 FF C0` there. The meaning of `B16` narrows to "only available in `bits 16`", and `n1` no longer requires it.

**2. `ibs` range changes to "imm8 sign-extension can restore it"**. Add `imm8_ext_fits(v, width)`, with two conditions that must both hold:

| Criterion | Effect |
|---|---|
| `disp_fits(v, wb * 8)`, `wb = min(width, 4)` | Original value must fit operand width — overly wide immediates still error, no NASM-style silent truncation |
| `(v & mask)` equals the sign-extended low 8 bits | Immediates written in two's-complement form such as `0xFFFF`/`0xFF80`/`0xFFFFFFFF` also fit into imm8 |

`min(width, 4)` is because `68` carries an imm32: long mode's `push 0xFFFFFFFF` therefore counts as -1 (consistent with NASM). `insn_imm_selectable()` and the `ibs` branch of `emit_insn_form()` use **the same function and the same width** (`imm_target_width(a, gw)`), so both passes agree; when `gw == 0` the mode default is used (2 bytes for `bits 16`, 4 for `bits 32/64`).

**3. `push imm`'s `68` merges into one `iz` row**. The three `B16`/`B32`/`B64` rows are deleted and replaced with `GPR.NONE:68/n+iz`: `iz` width is already "2/4 following operand width". Meanwhile `iz`'s `sgn` changes from `width == 8` to `false` — imm32 of `68` is written as a bit pattern, so `0x80000000` and `-2147483648` are the same field; previously only long mode allowed it, so `push 0x80000000` was rejected. The `B32` flag consequently has **no data rows using it** (definition retained, see ADR-0025 D3).

**Result**: 12 classes of spelling under `bits 32`/`bits 64` are byte-identical to NASM 3.02; `push 0xFFFF` (`6A FF`) and `add ax, 0xFFFF` (`83 C0 FF`) under `bits 16` match NASM for the first time. `insns.dat` 2265 → **2263** forms (two `push` rows merged), `test_lang_asm` 7810 → **7886**, cross-check matrix 306 cases and `iced_check` 276 cases have zero mismatch (no existing `bits 16` case changed), and golden `lang_8086_short`'s `bits 64` section is updated accordingly.

### 2026-11-18: `bits 32` Mode Foundation (TC-024 / ADR-0024, S5a)

**Three data-layer changes: two new syntax features and one correction to existing rows.**

**1. The `B32` mode flag (isomorphic to `B16`/`B64`)**. The `68` immediate width of `push imm` follows the mode's default operand size: `bits 16` → `iw`, `bits 32` → `id`, `bits 64` → `is`. The three forms cannot share one row — shared width `gw` would pick width by value and `push 0xFFFF` would encode as four bytes. Implemented item-by-item in parallel with `B16`/`B64`: add `B32\.` to the `ENC_GPR_RE` flag group, the `ALLOWED_FLAGS` allowlist, `Form.b32`/`InsnForm.b32` fields, and clearing in the loop head (cleared when `kind not in (4, 8)`). **Existing semantics of `B16`/`B64` are untouched.**

```
push        imm               GPR.B16.NONE:68/n+iw     i80186
push        imm               GPR.B32.NONE:68/n+id     i80186   <- new
push        imm               GPR.B64.NONE:68/n+is     i80186
```

**2. `BR.A16|A32|A64`: instruction-level address size (new syntax, `InsnForm.ia`)**. Which counter register `E3` uses is decided by **address size**, not mode, and these three mnemonics have no memory operand from which `mem_addr_bits` could infer it (the premise of ADR-0023 fails here). Before the fix, `jcxz`'s `E3` encoded as `jecxz` in `bits 32` and `jrcxz` in `bits 64` — both silent mis-encodings (BUG-020).

```regex
^BR\.(?:(A16|A32|A64)\.)?(jmp|jcc|call|sjmp):([0-9A-Fa-f]{2})(?::([0-9A-Fa-f]{2}))?$
```

`ia` is allowed only in combination with `sjmp` (the generator rejects others). On emission, `0x67` is emitted before the opcode when `ia != mode_addr_bits(a)`; `ia == 16` is rejected in `bits 64` and `ia == 64` outside 64-bit mode — long mode has only 64/32 address sizes and `67 E3` there is `jecxz`. Data rows:

```
jcxz        imm               BR.A16.sjmp:E3           -
jecxz       imm               BR.A32.sjmp:E3           i386
jrcxz       imm               BR.A64.sjmp:E3           -
loop        imm               BR.sjmp:E2               -          <- no qualifier
```

`loop`/`loope`/`loopne` always count the default-size register and must **not** receive the qualifier either.

**3. `les`/`lds` change from `r16,B16,D16` to `gprW,N64`**. `C4`/`C5` are legal LES/LDS in 32-bit mode (VEX only claims those two bytes in 64-bit mode), and the original rows' `B16` made them completely unavailable in `bits 32`. After the change they are spelled like the same-family `lss`/`lfs`/`lgs` (all `gprW,mfarld`), and `bits 16` `les ax, [bx]` = `C4 07` is byte-identical.

**4. `pusha`/`popa` drop `o16`**. `60` pushes the register set at **mode-default width**, same policy as `pushf` (`FIXED.9C`, already handled this way in ADR-0021). `o16` would encode `bits 32` `pusha` as `66 60` (a 16-bit push, which NASM cannot express in 32-bit mode). `bits 16` bytes are unchanged and `bits 64` is still rejected by `n64`.

**5. Report an error when the only form is excluded by mode gating (BUG-021)**. The data-layer changes make the path "all forms of a mnemonic excluded by `B16`/`B32`/`B64`/`n64`" common (`les` under `bits 32`/`bits 64`), and it used to fall through to `expect_nops` — when operand count matched, that helper returned `true` directly, emitting zero bytes with rc=0. The match loop now records `mode_skip` and, when `best_pos < 0` and `same_nops`, reports `instruction 'x' is not available in N-bit mode`.

**Statistics**: forms 2262 → **2265**, mnemonics 1056 → **1058** (+`jecxz`/`jrcxz`), type words 80 (unchanged).

**Documentation impact**: the "encoding spec" table at the head of `insns.dat` gains a `BR.A16|A32|A64` description; the "add a mode" step in `guide-add-instruction.md` is unchanged (`B32` is fully symmetric with `B16`/`B64`).

### 2026-11-18: Three Width-Follows-Mode Places in `bits 32` (TC-025 / ADR-0024 §8, S5b)

**Common premise**: all three cases are "the same operand has a different width in different modes", and `B16`/`B32` two-row forms would be judged duplicates by the generator's duplicate-row check (which looks only at "operand signature + immediate code", not mode flags). Therefore all are changed to **one data row + emitter choosing width by `a->bits`**.

**1. `MOFFS` drops `o32`/`B16`, changes to `n64`, with offset width following mode.** The `0x66` of the six rows was previously decided by an `o32` + `bits == 16` dedicated branch; it now merges with other forms into `want_size_prefix(a, mem_w)`, which also automatically gives `66` to `mov ax, [0x1234]` under `bits 32`. Offset width is two bytes in `bits 16` and four in `bits 32`, with range checked by `disp_fits()`; `n64`'s match-time test widens from "only `kind == 4`" to `kind == 8`, and long mode falls back to ModRM (NASM also does not use `A0`–`A3` in long mode, **bytes unchanged**).

```
mov         al,moffs8         MOFFS.n64.A0             -
mov         gpr32,moffs32     MOFFS.n64.A1             i386
```

**2. Far-pointer type word `ptr1616` → `ptrfar`.** The old name described only a 16-bit offset, while the same word must emit off32 in `bits 32`. `emit_far_form` takes offset width from mode (2/4) and the segment is always two bytes; parser gating changes from "reject when `bits != 16`" to "reject when `bits == 64`" (long mode's `EA` is ptr16:64, a different thing).

**3. `mfar`'s `mem_w` changes from 2 to -2 plus the new flag `F_MEM_MODE` (4096).** The three far-indirect shapes (m16:16 / m16:32 / m16:64) and "explicit width may override" (`dword` in `bits 16`, `word` in `bits 32`, `dword` in `bits 64`) cannot be expressed in one data row. At match time `F_MEM_MODE` rejects only `byte` (far pointers have no 8-bit form), leaving mode legality to emission, where `a->bits` is available:

| Mode | Default width | Legal explicit widths |
|---|---|---|
| `bits 16` | 2 (m16:16) | `word`(2), `dword`(4 → `66 FF /5`) |
| `bits 32` | 4 (m16:32) | `dword`(4), `word`(2 → `66 FF /5`) |
| `bits 64` | 8 (m16:64, `REX.W`) | `qword`(8), `dword`(4 → no `REX.W`) |

Knock-on effects: `bits 64` `jmp far [rax]` changes from an error to `48 FF 28`, and `bits 16` `jmp far dword [bx]` from an error to `66 FF 2F`, both matching NASM 3.02 (gap fixes, ADR-0024 §8.3).

**Statistics**: forms 2265 (unchanged — the two `mfar` rows only change flags and the six MOFFS rows only change mode qualifiers and encoding strings), mnemonics 1058 (unchanged), type words 80 (unchanged, `ptr1616` merely renamed).

### 2026-11-18: Control/Debug/Test Registers (TC-022 / ADR-0022)

S3 differs from S1/S2: what it lacks is not data rows but **lexer-level names** — before the rows were added, `cr0` was an `undefined symbol`. So the protagonist of this section is `tools/regs.dat`.

**1. The new register class follows the existing "flag bit + matching branch" shape.** The segment register `sreg` (width 2, `OPK_SREG`) is a ready-made template; this round adds three families in the same shape: the flag letters `c`/`d`/`t` → `RegDef.creg/dreg/treg` → three matching branches `OPK_CREG/DREG/TREG`. **Width is always written 0**: `reg_is_gpr()` (widths 1/2/4/8) and address-register parsing will not accept them, and type words like `r32` cannot mis-match; the encoding number is given directly by `RegDef.code` into ModRM.reg, and `code >= 8` (`cr8`) is converted to REX.R automatically by `build_rex`. **"Judging by name prefix" was rejected**: `reg_lookup`'s result also participates in address registers, label-name rejection sets, and other places, so string-based judgment would contaminate all of them.

**2. Matching branches do not touch shared width.** `OPK_SREG` sets `*gw = 2` (a segment register's inherent 16 bits, used by `mov ax, es` to decide the `8C` encoding), while CR/DR/TR are the opposite — **width is implied by the instruction** and can only come from the GPR side. So the three new branches only check "is it a register of this family" and do not modify `gw`:

```c
case OPK_CREG:
    return (op->kind == OP_REG && op->reg && op->reg->creg) ? MATCH_OK
                                                            : MATCH_KIND;
```

**3. The GPR side uses `gpr32`/`gpr64` + `N66`/`D64`; `r32` is not enough.** Ten rows were first written with `r32`, and all reported "operand size required for 'mov'" — the **non-vector** register branch of `match_vpath_desc` only compares width and **does not set `gw`** (`les`/`lds` escaped this only because `D16` backfilled it). Switching to `gpr32`/`gpr64` (`K_GPATH`, which writes `gw`) hit the generator's `/s` check: it requires the first operand to be in `MEM_TYPES`, while `gpr32` is `F_REG_ONLY`. Finally, `gpr32`/`gpr64` are added to `MEM_TYPES` — that check's semantics were always "can serve as rm", not "must be memory".

Byte criteria:
- `bits 16` `mov eax, cr0` = `0F 20 C0`, **no `0x66`** → `N66`;
- `bits 64` `mov rax, cr0` = `0F 20 C0`, **no REX.W** → `D64`;
- `bits 64` `mov eax, cr0` must be rejected (long mode only accepts r64) → the r32 row carries `N64`;
- `mov dword [bx], cr0` is rejected on both sides: `gpr32`'s `mem_w = 0` already blocks it.

**4. An over-broad criterion left by TC-020 is also fixed.** The message-selection block at the end of `match_insn` — "has an N64 form and an operand is r32 → report 'not available in 64-bit mode'" — originally checked only "whether an r32 operand exists". After adding `mov`'s cr rows, `mov es, eax` was also judged a mode problem (`mov`'s cr rows are likewise n64 + 2 operands). The real criterion is "**re-run matching ignoring n64 and it still succeeds**": now `mov es, eax` returns to the operand-shape message while `push eax` still reports a mode problem.

**5. Register-level capability messages no longer always say 80386.** `reg_cpu_allows` hardcoded `requires 80386 or later` (at the time only fs/gs used it). `cr8`'s minimum level is `x86-64`, so keeping the old text would be wrong. Now i386 uses the wording frozen in TC-017, and other levels go through `cpu_feat_name`: `register 'cr8' requires x86-64, which is not enabled by cpu '386'`.

### 2026-11-18: 386-New Instructions (TC-021 / ADR-0021)

S2 fills in the mnemonics introduced by 386 and absent from 8086/80186/286 (`shld`/`shrd`, `lfs`/`lgs`/`lss`, `pushad`/`popad`/`pushfd`/`popfd`, `insd`/`outsd`). The data rows are unremarkable; the real gain is **two "expressiveness" gaps** — both are half-finished artifacts where a contract existed before the implementation.

**1. `/s`'s trailing `cl` operand: the generator computed it correctly, but the emitter did not follow.** `shld r/m, r, cl` (`0F A5`) has its register source in the middle and `cl` at the end, but `cl` has no encoding field. The `/s` validation in `gen_insn_tables.py` had long established the `reg_idx` contract by "skipping `imm`/`cl`":

```python
last = len(ops) - 1
while last >= 0 and ops[last] in ("imm", "cl"):
    last -= 1
```

But `emit_gpr_form` skipped only `f->imm`, so `cl` was treated as the reg field and took `cl->code` (=1), making `shld ax, bx, cl` encode as `0F A5 C8` instead of `0F A5 D8`. One added statement fixes it (**not** a new kind for `shld`: the structure is standard `/s` and only consistency was missing):

```c
if (last >= 0 && (int)f->ops[last] == (int)INSN_OP_CL) {
    last--;
}
```

Incidentally, why the `shl`/`shr` family did not expose this bug: they use `/N` to fix ModRM.reg, so `cl` never participates in computing `reg_idx`.

**2. `FIXED` could write only one prefix, but semantics are orthogonal in two dimensions.** `pushad`/`popad`/`pushfd`/`popfd` need both "32-bit operand" (emit `0x66` in `bits 16`) and "not encodable in 64-bit mode", while `ENC_FIXED_RE`'s prefix group was `(?:(o16|o32|m64|n64)\.)?` — a single value. Changing it to "zero or more" and parsing as a set lookup:

```python
r"^FIXED\.((?:(?:o16|o32|m64|n64)\.)*)((?:[0-9A-Fa-f]{2}){1,4})"
r"(?:\.(rep|repc))?$"
```

Combination semantics need no new definition: `o16`/`o32` govern `0x66` and `m64`/`n64` govern mode, with decisions still in the original two places (`o32` in `emit_fixed_form`, `n64` at the entry of `emit_insn_form`).

**3. `pushf` is not "a 16-bit operand" but "mode-default width", and was mislabeled.** `FIXED.o16` means "this form's operand width is 16", so `bits 64` `pushf` emitted `66 9C` (pushing 16-bit flags). NASM's `pushf` in 64-bit mode is `9C` (pushing 64-bit RFLAGS). The fix is to drop `o16` (`FIXED.9C`) and establish explicit-width `pushfw`/`popfw` (`FIXED.o16.9C`, `66 9C` in 64-bit mode) and `pushfd`/`popfd` (`FIXED.o32.n64.9C`). `cbw`/`cwd` look similar, but their `66 98`/`66 99` in `bits 64` match NASM (NASM defines `cbw` as "16-bit accumulator") — **do not change them too**.

**4. The three far-pointer loads do not take `B16`**. `les`/`lds`'s `C4`/`C5` are VEX prefixes in 64-bit mode (since TC-024 these two rows changed from `B16` to `gprW,N64` — `C4`/`C5` are legal LES/LDS in 32-bit mode and `B16` made `bits 32` unusable); `0F B2`/`B4`/`B5` have no such problem, and `lfs rax, [rbx]` = `48 0F B4 03`. Operand width uses `gprW` (`F_NO_BYTE`, excluding `al`) in one row covering 16/32/64, with the source using existing `mfarld` (`F_NOSHARE`, `gw` only from the register).

### 2026-11-18: 32-bit Operand Size (TC-020 / ADR-0020)

Under `bits 16`, `mov eax, ebx` previously reported `32-bit operands are not supported` directly. S1's goal was to open the path for `0x66` (operand-size prefix) so all existing GPR forms work at width 4 — **not** merely to add a few `gpr32` data rows.

**The criterion is consolidated into one place.** Before the change, `0x66` decisions were scattered across four places with different spellings:

| Location | Before | Problem |
|---|---|---|
| `emit_gpr_form` | `width == 2 && !f->no66 && a->bits != 16` | Only recognized width 2, semantics inverted under `bits 32` |
| `enc_in_out` | `w == 2 && a->bits != 16` | Same; plus a hardcoded error for `bits 16 && w == 4` |
| `enc_sldt_str_smsw` | `allow_wide && op->kind == OP_REG && width == 2 && ...` | Same, plus extra coupling to "allow wide" |
| `emit_moffs_form` | none | `moffs` width hardcoded by type word; 32-bit forms emitted no prefix at all |

It is now unified to one sentence: "width differs from this mode's default operand size":

```c
static bool want_size_prefix(const Asm *a, int width) {
    if (width == 1 || width == 8) { return false; }
    return (a->bits == 16) ? (width == 4) : (width == 2);
}
```

After `bits 32` landed (ADR-0024), the criterion was **not changed by a single line** yet is correct — it only compares "width with mode default", and the `bits 32` default of 32 naturally falls into the conditional branch. `f->no66` is still excluded separately **after** the criterion, with unchanged semantics (ADR-0018 froze the values of the two `8C`/`8E` rows). `moffs` was the only place bypassing it (only a "emit under `bits 16`" branch); TC-025 makes the six MOFFS rows also go through `want_size_prefix(a, mem_w)`, removing the `o32` prefix from the data layer (ADR-0024 §8.1) — now **there are no exceptions**.

**CPU gating hangs on width, not on rows.** A `gprW` row covers widths 16/32/64, so per-row `feature` marking is impossible — same idea as ADR-0017's register-level gating. The criterion is consolidated into one function, **shared by three places**:

```c
static bool width_needs_i386(const Asm *a, int width) {
    return a->bits == 16 && width == 4 && !cpu_has(a, CPU_FEAT_I386);
}
```

The three places are `emit_gpr_form` (data-table path), `enc_in_out` (accumulator of `in`/`out`), and `enc_desc_rm` (register operands of `sldt`/`str`/`smsw`) — the latter two are **hand-written encoding paths** that bypass the data table's feature gating; after deleting the old hardcoded error, `0x66` would silently be emitted on 8086/286 (confirmed by measurement: `cpu 80286` + `in eax, dx` once encoded `66 ED`).

The old gate "block widths 4 and 8 outright" therefore remains only for width 8 (`64-bit operand is not available in 16-bit mode`).

**`N64` is uppercase and is not the same word as lowercase `n64`**. `FIXED`'s `n64` (lowercase) is an **encoding-string prefix** (`FIXED.n64.06`), while `GPR`'s `N64` (uppercase) is a **flag** (`GPR.N64.NONE:50/o`); the semantics are the same (encodable only outside 64-bit mode) but their positions differ, so they cannot share a word — the generator's `ENC_GPR_RE` flag group is a hardcoded enum, and adding to the allowlist requires changing the regex too, or `unsupported encoding spec` is reported.

The r32 forms of `push`/`pop`/`jmp`/`call` must carry it: `50` is `push rax` in 64-bit mode and `jmp eax` of `FF /4` does not exist either.

`N64`'s decision has two phases, unlike `FIXED`:

| Phase | Scope | Reason |
|---|---|---|
| Match | Rows with `f->kind == 4` (GPR) | If `jmp m32` is not excluded at match time, `bits 64` `jmp dword [rax]` hits the wrong row |
| Emission (`emit_insn_form`) | `FIXED` (kind 2) is still decided here | `push es` would degrade to "operand must be a 16-bit register" if excluded during matching; `FIXED` has no operands and cannot take another form, so keeping the message at emission is more accurate (TC-014 frozen) |

**The three-operand accumulator short forms must be added as data rows.** Three measured differences (before → NASM):

| Source | Before | NASM / after |
|---|---|---|
| `add eax, 0x12345678` | `66 81 C0 78 56 34 12` | `66 05 78 56 34 12` |
| `inc eax` | `66 FF C0` | `66 40` |
| `xchg eax, ebx` | `66 87 D8` | `66 93` |

`New rows: `$arith eax,imm` (in the same position as `ax`: after `83`, before `81`), `$incdec gpr32` (`{p*8+64}/o`, with `N64` — `40` is a REX prefix in 64-bit mode), and `xchg gpr32,eax` / `xchg eax,gpr32` (`90/o`, **without** `N64`: `93` in `bits 64` is already `xchg eax, ebx`).

The two `xchg` rows change the value of an existing assertion: `xchg eax, r8d` in `bits 64` changes from `44 87 C0` to `41 90`. Before the fix, the `90+rd` short form had only the `gpr16,ax` row and r32 took the long form; with the short form added, optimization hits it, the bytes are shorter, and iced decoding is consistent.

**`moffs32` and `o32` must appear in pairs.** The type words `moffs32` (`K_MOFFS`, `mem_w = 4`) and `eax` (`K_FIXREG`, `reg_w = 4`) are added, and the `MOFFS` encoding string gains an optional `o32` (with the same semantics as `FIXED`'s `o32`: in `bits == 16` emit `0x66` first, while the offset width stays 16-bit absolute). The generator enforces that the two appear together and reports `must be used together` if one is missing — `moffs` width is decided by the type word and the prefix by the encoding string, so specifying only half would necessarily emit the wrong prefix.

**The reverse check for `far` is an existing silent mis-encoding.** `match_vpath_desc` only checks that "a form requiring far was written with `far`", not the reverse. After adding `jmp m32`, `jmp far dword [bx]` falls onto the `m32` row and **silently encodes a near jump** (`66 FF 27`); `mov far word [bx], ax` is likewise silently encoded as `89 07`. The fix is a unified check at the entry of `emit_insn_form` (placing it in the matching layer would exclude the whole form and degrade into the noisy first-candidate message "operand 1 of 'mov' must be 'al'"), and `OPF_FAR_OK` (2048) is added for `mfarld` — writing `far` on the memory operand of `les`/`lds`/`lfs` is allowed.

Statistics: forms 2214 → **2237**, mnemonics 1043 (unchanged), type words 73 → **76**.

One item is deferred: `push imm32` (`68 id`). After adding `GPR.B16.NONE:68/n+id`, `push 0xFFFF` changes from `6A FF` to `68 FF FF` — the shared-width (`gw`) inference selects a wider immediate, while NASM chooses `6A`; meanwhile `push 0x10000` reports an error (NASM gives `6A 00`). Resolving "immediate width optimization" is a separate item, not part of this round.

### 2026-11-18: `enter`'s Dual-Immediate Form (TC-019 / ADR-0019)

`enter`'s encoding is `C8 iw ib` — **one 16-bit immediate plus one 8-bit immediate**, unlike any existing immediate shape:

| Existing shape | Immediate form | Why it cannot be used directly |
|---|---|---|
| `FIXED.<bytes>` | No operands | Generator explicitly validates "at most one operand, and only `ax`/segment register" |
| `GPR...+ib/iw/...` | **One trailing immediate**, described by a single `InsnForm.imm` code | `insn_imm_selectable()` only looks at `ops[nops-1]` and cannot hold two immediates |
| `FAR.<opc>` | One `ptrfar` (formerly `ptr1616`) split into two fields | Different semantics (`seg:off` reversed) |
| `MOFFS.<opc>` | Offset of one `moffs` (width follows mode) | Only one immediate |

So `kind=9` (`ENTER.<opc>`) is added with the data row:

```
enter       imm,imm8          ENTER.C8                 i80186
```

The **widths of the two immediates are implied by the kind** (first 16 bits, second 8 bits), and the signature `imm,imm8` exists only for readable validation and diagnostics — the only place in `insns.dat` where "the signature does not express width", documented in a comment. Emission order is `opc` → `le16(v1)` → `u8(v2)`, matching source order (unlike `FAR.` which needs reversal).

**No `B16`/`B64` is needed**: the 2+1 bytes after `C8` are mode-independent, and `bits 16` and `bits 64` produce identical bytes (NASM 3.02 confirms), so there is no form requiring mode qualification.

**Ranges**: frame size `-0x8000..0xFFFF` (same criterion as `emit_moffs_form`'s disp16, allowing symbol references — always three bytes across two passes), nesting level `-0x80..0xFF` (reusing `sse_imm8_operand`'s `value_fits(v, 8, false)`). Out-of-range values **error** rather than NASM's warning + truncation.

**Relationship to INV-03**: `kind` is a category of encoding shape rather than per-instruction hardcoding, and which shape is used is still decided by the data row — same handling as `FAR.`/`MOFFS.`. Forms 2213 → 2214, mnemonics 1042 → 1043.


### 2026-11-18: Operand-Width Semantics of `8C`/`8E` (TC-018 / ADR-0018)

Under `bits 64`, `mov ax, es` encodes as `8C C0` — the 64-bit default operand size is 32, so those bytes actually mean `mov eax, es` (iced reports `MOV_rm32_Sreg`), **silently writing 4 bytes**. The root cause is not a missing form but **the same `N66` flag taking opposite correct values on two data rows**:

```
mov  r16/m16,sreg  GPR.N66.NONE:8C/s   # before fix
mov  sreg,r16/m16  GPR.N66.NONE:8E/r
```

`emit_gpr_form`'s `0x66` criterion is already mode-aware:

```c
if (width == 2 && !f->no66 && a->bits != 16) { put8(b, 0x66); }
```

"Do not emit `66` under `bits 16`" is already handled by `a->bits != 16`, so:

| Row | Effect of `N66` | Conclusion |
|---|---|---|
| `8C` (write r/m) | Redundant suppression: redundant in `bits 16`, harmful in `bits 64` (16-bit write missing `66`) | **Remove** |
| `8E` (read r/m) | Only low 16 bits taken; width does not change encoding, neither mode should emit `66` | **Keep** |

The fix is simply removing `N66` from the `8C` row, with **no change to a single line of `lang_asm.c`**; the diff in `lang_insn_tables.h` is one line (that form's `no66` bit 1 → 0), with type-word/form/mnemonic counts unchanged.

**Why not split into `B16`/`B64` rows**: the generator's duplicate-row check looks only at "operand signature + immediate code"; `B16`/`B64`/`D16`/`D64` do not participate in deduplication, so two same-signature rows would be rejected as duplicates (`push`/`pop` were forced into `m64+B64` / `m16+D16` this way). The `bits 16` behavior of this row is already covered by the guard, so no split is needed — a reminder to "read the guard first, then decide whether to add a row".

**Knock-on change**: bare-memory `mov [rax], es` changes from `8C 00` to `66 8C 00`. Bare memory has no width operand, so width can only come from the row's declared `m16`, which `N66` had masked. The new behavior matches the existing convention of `mov [rax], ax` = `66 89 00`.

**Criterion does not follow NASM**: NASM 3.02 omits `66` for the **memory** destination form of `8C` (`mov word [rax], es` → `8C 00`, also writing 4 bytes); per existing policy (ADR-0012 §5, BUG-015) SDM + iced readback are authoritative.

### 2026-11-18: `moffs` Accepts Symbolic Offsets (TC-016 / ADR-0016)

The `A0`–`A3` absolute-address forms previously matched only when the offset was a **constant**; symbolic offsets fell back to ModRM (`mov al, [msg]` → `8A 06 00 01` vs NASM's `A0 00 01`, one byte longer). ADR-0012 D5's original concern was "needing a new relocation type for 16-bit offsets", but `bits 16` forces `-f bin`, bin output has no relocation section, and symbols have definite values in pass 2.

| Change | Location | Description |
|---|---|---|
| Remove the `op->disp_has_symbol` exclusion | `match_moffs_desc` | Mode boundary is carried by the row's `B16` — `MOFFS` has only four 16-bit rows, already excluded when `bits != 16` |
| Comment changed to two-pass policy | `emit_moffs_form` | `eval_maybe_symbol()` takes 0 in pass 1 for fixed length (3 bytes) and the real value in pass 2 with disp16 range check |

**Failure-semantics change**: a symbol value above `0xFFFF` changes from "silent ModRM fallback" to reporting `offset N out of range for the 16-bit absolute address form`. The 8086's absolute address is only 16 bits, so an error is more useful than quietly changing encoding (same direction as BUG-016's handling).

**Comparison (`bits 16` + `org 0x100` + `msg: db 1`)**: `mov al, [msg]` = `A0 00 01`, `mov ax, [msg]` = `A1 00 01`, `mov [msg], al` = `A2 00 01`, `mov [msg], ax` = `A3 00 01`, `mov al, es:[msg]` = `26 A0 00 01`, all byte-identical to NASM 3.02; `bits 64` unchanged (still `8A 04 25 <disp32>`).

### 2026-11-18: `fs`/`gs` and Register-Level CPU Tiers (TC-017 / ADR-0017)

`regs.dat` registered only `es`/`cs`/`ss`/`ds` (codes 0–3); `fs`/`gs` (codes 4/5) were entirely absent and `push fs` reported `undefined symbol 'fs'`. The difficulty is not adding two rows but **"from which CPU generation is this register available" has no data-layer expression**: `mov r16/m16,
sreg` (`8C /s`) is one row covering all segment registers, and a row-level `feature` applies to the whole row — marking `i386` would also disable `mov ax, es`, the same trap as ADR-0012 D2.

| Change | Location | Description |
|---|---|---|
| Add optional fifth column `cpu` (isa key) | `tools/regs.dat` | `fs 2 4 s i386`, `gs 2 5 s i386`; generator maps to `RegDef.cpu` (`CpuFeat`, default 0 = no requirement) |
| Move `REGS = load_regs()` after `load_dat()` | `tools/gen_cpu_tables.py` | Validate that the `cpu` column is an isa key from `cpus.dat` |
| `PFX_FS`/`PFX_GS` + `prefix_kind` exhaustive enumeration | `lang_asm.c` | Original `default → PFX_DS` silently treated fs/gs **as DS** |
| Segment-prefix table changed to an explicit array | `emit_seg_prefix` | Original formula `0x26 + (code & 3) * 8` computed `26`/`2E` (ES/CS) for 4/5 |
| `reg_cpu_allows()` + three call sites | `dispatch_insn` entry, prefix-word branch of `encode_insn`, `seg:` binding | Message `register '%s' requires 80386 or later`; criterion hangs on the register, not the mnemonic |
| Four `FIXED.0FA0/0FA1/0FA8/0FA9` rows + `i386` | `tools/insns.dat` | `push`/`pop fs/gs`; **no** `n64` (legal in 64-bit mode) |

**Two places must change together**: `emit_seg_prefix` (for `seg:` operands) and `prefix_byte` (for prefix-word spelling) each have a prefix-byte table; changing only one would make either `fs:` or `fs movsb` wrong. Measured `fs movsb` = `64 A4`, `gs movsb` = `65 A4`, `mov ax, fs:[bx]` = `64 8B 07`, all matching NASM 3.02; `gs stosb` reports "ES segment cannot be overridden" (same as NASM).

**Knock-on**: once `fs`/`gs` enter `reg_lookup`, `fs:`/`gs:` as **top-level** label names are automatically rejected by ADR-0015's validation (`label name 'fs' is a register`); `.fs:`/`.gs:` local labels still work (`90 90 EB FD`).

### 2026-11-18: `FIXED.n64` Non-64-bit Restriction (TC-014 / BUG-014)

Under `bits 64`, the seven forms `push es`/`pop es`/`push cs`/`push ss`/`pop ss`/`push ds`/`pop ds` kept emitting single bytes (`06`/`07`/`0E`/`16`/`17`/`1E`/`1F`), while the whole family is cancelled in 64-bit mode (only `fs`/`gs` remain via `0F A0`/`0F A8`). The root cause is that `FIXED` encoding strings recognized only three prefixes `o16`/`o32`/`m64`, where `m64` means "**only** 64-bit"; these seven need the opposite — "legal everywhere except 64-bit".

| Change | Location |
|---|---|
| Add `n64` to `ENC_FIXED_RE`'s prefix group | `tools/gen_insn_tables.py` |
| Add `n64` field to `InsnForm`, emit `.n64 = %d` | Generator + `src/lang_insn_tables.h` (regenerated) |
| Add `n64.` prefix to seven rows (e.g. `FIXED.n64.06`) | `tools/insns.dat` |
| 64-bit reports `not available in 64-bit mode` | `src/lang_asm.c`'s `emit_insn_form`, adjacent to `only64` |

**The criterion is `bits == 64`, not "list 16 and 32"**: 64-bit is the only mode where these seven are illegal; once `bits 32` lands (G4) they are naturally legal, and hardcoding 16/32 would leave an assertion that must be changed later.

**Placed at emission rather than matching**: mode qualifiers like `B16`/`B64` choose between two forms with the same operand signature and must be filtered at match time; these seven have no competing form, and skipping at match time would let matching land on some other form and degrade the diagnostic to `operand 1 of 'push' must be …` — misreporting "this instruction cannot be encoded" as "wrong operand". `only64`'s existing location is in emission, and `n64` is symmetric with it.

**Write the prefix lowercase `n64`**: consistent with existing `FIXED.o16`/`FIXED.m64` (FIXED prefixes in the data file are always lowercase); `N64` is only a name in prose.

**Verification**: `test_lang_asm` 7060 → 7098 cases (seven 64-bit negatives, seven 16-bit positives, gpr/mem forms of the same `push`/`pop` family unaffected, `push fs`/`gs` still reporting `undefined
symbol` to lock the known gap); `check_insn_tables.py` gains one positive and one negative sample (`FIXED.n64.06` must write `.n64 = 1`, while `GPR.n64.…` must still be rejected as `unsupported encoding spec`); `bits 16` bytes unchanged and `nasm_diff_8086` 299 cases unchanged (the matrix is entirely `bits 16`).

### 2026-11-18: Upfront `0F` Gating and Long Conditional-Branch Expansion (TC-010 / ADR-0012 D2/D3)

**Goal**: under `cpu 8086`, never emit bytes that do not exist on the 8086, while preserving "conditional branches spanning more than 127 bytes"; with `bits 64` and `bits 16` default cpu, bytes unchanged.

| Change | Location | Reason |
|---|---|---|
| Map-level gate `f->map != 0 && f->br == 0 && !cpu_has(I286)` | `enc_insn_db` in `src/lang_asm.c` | `0F`/`0F38`/`0F3A` are a whole opcode space introduced with the 80286; map-level judgment is closer to fact than per-row features and cannot miss rows (including future ones). Branch forms are excepted — `jcc`'s rel16 (`0F 8x`) and rel8 (`7x`) **share one row** (`BR.jcc:8x:7x`) and blocking here would lose the short form too |
| Gate hand-written paths (`enc_desc_mem` / `enc_desc_rm`) | Same | The `sgdt`/`lgdt`/`sldt`/`smsw` family uses hand-written encoders and bypasses the mode database, so the map-level rule cannot catch it; check once at entry |
| Three-state relaxation: `branch_near[]` = 0 short / 1 near / 2 expanded | Same `relax_step` + `emit_branch_form` | Expansion is a **third layout** (5 bytes), not "a longer near branch"; one more value is simpler than a parallel array and the two places share one array without desync. Criterion uses `cpu_has(I386)` rather than row feature: `jcc`'s two shapes are attributes of one row, so marking `i386` would block rel8 too |
| `BranchRec.expand` (only `f->br == 2` and 16-bit) | Same | Expansion only makes sense for conditional branches: `jmp`'s rel16 is native 8086 `E9`. The first draft missed this and encoded `jmp target` as `EA …` (`jmp far`) via `opc2 ^ 1`, a bug caused by "one array shared by two branch classes" |
| Feature annotations on 42 `0F` data rows | `tools/insns.dat` | `FIXED` forms (`cpuid`/`rdtsc`/`ud2`/`clts`…) have no `map` field in the encoding string, so map-level gating cannot catch them and features are **the only** way; annotating the rest also sharpens `cpu 286`/`cpu 386` targets |

**Division of labor (written into the contract)**: **"whole space absent" uses the map-level rule; "how much extension a form needs" uses row-level features**. They do not duplicate: map-level guarantees nothing is missed on the 8086 side, row-level guarantees precision on 286/386/486. The 8086 diagnostic is therefore unified as `requires 80286 or later (0F-prefixed opcodes do not exist on the 8086)` (map-level triggers first and overrides recorded row-level requirements — for an 8086 user "all of 0F is absent" is more fundamental than "movzx needs 386"), while `FIXED` rows and 286+ targets still report specific capability bits.

**Expansion shape**: `je far_l` → `75 03 E9 <rel16>`, i.e. an **inverted** conditional short jump (`74 ^ 1 = 75`) skipping the following `jmp rel16` (3 bytes). `put8` here writes only the three-byte opcode, and the displacement field is computed correctly by the existing `insn_addr + b->len + rel` formula (`b->len == 3`, `rel == 2`).

**Verification**: `test_lang_asm` 7060 cases all green (+64 this batch); `nasm_diff_8086` 299 cases `same` 249 → 275, `len` 26 → 0, `nasm_err` 2 → 0, `both_err` 13 → 15, `mismatch 0`; `iced_check_8086` gains the "two instructions = inverted short jump + jmp" criterion and has 0 mismatch across 276 cases (it previously recognized only "one instruction" and misreported expansion); golden `lang_8086_branch` (220 bytes, byte-identical to NASM).

### 2026-11-18: G3 8086 Short Encodings and Aliases (TC-009 / ADR-0012)

**Goal**: under `bits 16`, fill in native 8086 short encodings (moffs, `90+r`, `40+r`, accumulator immediates) and three aliases (`retn`/`loopz`/`loopnz`), fitting an 8KB BIOS image into an 8176-byte code area; `bits 64` bytes unchanged.

| Change | Location | Reason |
|---|---|---|
| Ninth encoding spec `MOFFS.[B16.]<opc>` (`kind = 8`) | `tools/gen_insn_tables.py` | `A0`–`A3` are "opcode + 16-bit offset" with no ModRM: GPR's `/r`/`/s`/`/o` all imply ModRM and `/n` has no operands, so none can express it |
| New GPR encoding suffix `/f` (`modrm = 5`) | Same + `emit_gpr_form` in `src/lang_asm.c` | Accumulator immediates (`04`/`05`/`A8`/`A9`…) have a fixed opcode and no ModRM, with operands only participating in matching. Reusing `/o` fails: `/o` clears the low three opcode bits (`0x04 & ~7 = 0`) |
| Type words `al`, `moffs8`, `moffs16` (73 total) | Same | `al` is another instance of the fixed-register mechanism for `ax`/`cl` (`K_FIXREG` + `reg_w=1`/`reg_code=0`); `moffs8`/`moffs16` are a new match class (absolute address, constant offset) |
| `/o` number source changed to "first `K_GPATH` operand" | `src/lang_asm.c` | In `xchg ax, gpr16`, `ax` is a fixed register and does not enter the opcode; always taking `ops[0]` would encode `ax`'s number (0), making `xchg ax, bx` become `90` (nop). Single-operand `/o` forms (`push`/`bswap`/`mov imm`) unchanged |
| 30 data rows | `tools/insns.dat` | Short rows must **come before** long rows (first-match ordering): four `moffs` rows before `mov gpr*,gprm*`, two `xchg` rows before `xchg gprm*,gpr*`, `$incdec gpr16` before `FF /N`, `$arith al/ax,imm` and `test al/ax,imm` before `80`/`F6` |
| Group-macro substitution supports chained operations (`{p*8+64}`) | `tools/gen_insn_tables.py` | Group values for `inc`/`dec` are ModRM group numbers 0/1, while `40+r`/`48+r` need "group × 8 + 0x40"; one-step arithmetic cannot express it. Chaining remains left-associative; existing `{p//8}`/`{p:X}` unaffected |

**Row-order detail (position of `$arith ax,imm`)**: under NASM, `add ax, 0x12` is `83 C0 12` (sign-extended imm8 form), while `05 12 00` is the same length — neither is shorter, and NASM picks `83`. So the accumulator row for `ax` must come **after** `83 /N + ibs` and **before** `81 /N + iz`: earlier would steal `83`'s case, later would never be reached (`81` hits first, `05` registered in vain). `al` is the opposite — `04 ib` (2 bytes) is strictly shorter than `80 /0 ib` (3 bytes) and comes first.

**Two differences from NASM** (both outside TC-009's "no change" list and pre-existing, not introduced here):

1. Immediates such as `xor ax, 0xFFFF` written unsigned but valued -1: **already fixed by ADR-0025 D2** — after changing `ibs`'s range to "imm8 sign-extension can restore it", Tatum and NASM both choose `83 F0 FF`. The pre-fix record follows: NASM interpreted it as sign-extended and chose `83 F0 FF`; Tatum's `ibs` range accepted only `-128..127`, so it fell to the accumulator form `35 FF FF`. Both are 3 bytes and semantically the same (`xor ax, 0xFFFF` is `xor ax, -1`); only Tatum's `ibs` criterion was narrower.
2. `mov al, [msg]` with a symbolic offset: NASM emits `A0` in both 64/16-bit, while Tatum falls back to ModRM (`8A 06 …`), one byte longer — relocation for 16-bit offsets is unimplemented (ADR-0012 D5).

**Verification**: `test_lang_asm` 6970 cases all green (+112 this batch); `nasm_diff_8086` 289 cases `same` 210 → 240, `len` 53 → 26 (only long conditional branches and `jmp short` remain, assigned to TC-010); `iced_check_8086` 269 cases with no residual bytes; golden `lang_8086_short` (106 bytes, bits-16 section byte-identical to NASM, bits-64 section locked as "unchanged") passes; Debug/Release each 231 ctests all green. Result: the IBM 5150 BIOS (`temp/bios/`, 3776 statements) drops from 8364 to **8123 bytes**, fitting an 8KB ROM in one pass, with the reset vector and ROM date bytes (`EA 5B E0 00 F0` + `04/24/81`) exactly matching the original ROM.

### 2026-11-18: Bare Memory for `push`/`pop` under `bits 16` (TC-007 / BUG-013)

**Goal**: make `bits 16` `push [bx]`, `pop [bx]`, and `push [0x1234]` available (width from mode, no `0x66`) while keeping `bits 64` bytes unchanged. Pure data, no C changes.

**Changes**: two rows each for `push` and `pop`, with row order unchanged —

| Mnemonic | Before | After |
|---|---|---|
| `push` | `m64 GPR.D64.NONE:FF/6` | `m64 GPR.D64.B64.NONE:FF/6` |
| `push` | `m16 GPR.NONE:FF/6` | `m16 GPR.D16.NONE:FF/6` |
| `pop` | `m64 GPR.D64.NONE:8F/0` | `m64 GPR.D64.B64.NONE:8F/0` |
| `pop` | `m16 GPR.NONE:8F/0` | `m16 GPR.D16.NONE:8F/0` |

**Why not two rows of the same type word**: the first draft tried "m16 + D16 + B16" and "m16 + B64", one row per mode domain, but the generator rejected it — `form of 'push' with operand list 'm16' duplicates line 1761 (ambiguous:
identical signature and immediate)`. **`gen_insn_tables.py`'s duplicate-row check
looks only at "operand signature + immediate code", not at `B16`/`B64`/`D16`/`D64`**, so a mnemonic cannot have two rows with the same type word. The correct solution is to let both mode domains share the `m16` row: `m64` gets `B64` (only 64-bit mode has r/m64 `push`), and `m16` gets `D16` (bare memory gets 16-bit width). In bits 16, `m64` is blocked by `B64` and `m16` takes over; in bits 64, bare memory is still taken by `m64` first, and only explicit `word` falls to `m16` and emits `0x66`. **Row order is unchanged**, with mode gating rather than row order dividing the work.

**Verification**: `test_lang_asm` 6766 → **6822** cases; NASM 3.02 cross-check 26/27 byte-identical (the only difference is `push word 0x1234` — the lang front end disallows a width prefix on an immediate, an existing deliberate rule differing from NASM); new golden `lang_push_pop_16` (30 bytes, iced-x86 16-bit disassembly confirms no residual bytes); Debug/Release ctest 227/227.

### 2026-11-18: G2 Wrap-Up for 16-bit Near-Indirect `jmp`/`call` (TC-006)

**Goal**: add `FF /4` (`jmp r/m16`) and `FF /2` (`call r/m16`) so `bits 16` `jmp ax`, `jmp [bx]`, and `call [bx]` work; pure data additions, no C changes.

| Change | Location | Reason |
|---|---|---|
| Four data rows (`jmp`/`call` × `gpr16`/`m16`) | `tools/insns.dat` | Reuse existing type words: `gpr16` (register-only) and `m16` (memory-only, width prefix may be omitted); `push gpr16`/`push m16` are same-shape precedents. Do not use the combined `r16/m16` word — it goes through VPATH and `/r`'s reg field is an opcode extension, not a real register |
| `mem_w` of `mfar`/`mfarld` changed from 4 to 2 | `tools/gen_insn_tables.py` | `mem_w` means "operand width", not the 4-byte total length of a far pointer. Recording 4 would make `jmp far word [bx]` a width mismatch and fall to the near-indirect row, silently dropping `far` (encoding `FF 27` instead of `FF 2F`) |

**Row order is semantic (INV-04, the core of this batch)**: `gpr16` → `mfar` → `m16` → `rm64`.

1. `m16` must come **before** `rm64`: `rm64` carries `D64` and would first match a memory operand **without an explicit width**, then hit the hardcoded `a->bits == 16 &&
   width == 8` error in `emit_gpr_form`, terminating the whole statement (emission failure does not fall back to later forms).
   This is the root cause of `jmp [bx]` previously reporting `64-bit operand is not available in 16-bit
   mode`.
2. `m16` must come **after** `mfar`: the matcher only validates "forms requiring `far` must have `far` written", **not the reverse**. If `m16` came first, `jmp far word [bx]` would be taken by it and `far` silently lost. The root cause is registered as the same class of problem as `BUG-013`, see `syntax-v0.1.md` §9.7.

**Verification**: `test_lang_asm` 6766 cases all green (+54 this batch); all 28 NASM 3.02 cases byte-identical (including `jmp [bp]`=FF 66 00, `jmp [bp+si]`=FF 22, `jmp [0x1234]`=FF 26 34 12, `jmp far word [bx]`=FF 2F, `les ax,
far word [bx]`=C4 07); golden `lang_indirect_near` (28 bytes) passes;
iced-x86 1.22.0 verifies 16-bit disassembly with no residual bytes and correct near/far distinction (`jmp word ptr [bx]` vs `jmp far dword ptr [bx]`).

### 2026-11-18: G2 Segment Overrides and Far Pointers (TC-002 / ADR-0009)

**Goal**: land ADR-0009's three classes of 8086 spelling as regular data-driven paths — segment overrides (`es:[bx]`), far-pointer immediate jumps (`jmp 0x1234:0x5678`), and far-indirect/far-pointer loads (`jmp far [bx]`, `call far [bx]`, `les`/`lds`). Bytes are byte-for-byte identical to NASM 3.02.

| Change | Location | Reason |
|---|---|---|
| Eighth encoding spec `FAR.<opc>` (`kind = 7`, `E_FARPTR = 21`) | `tools/gen_insn_tables.py` | A far pointer's "opcode + off16 + seg16" is neither an immediate suffix (cannot express two values, nor off-then-seg) nor ModRM; putting it in GPR would pollute `IMM_CODES` |
| Type words `ptr1616`, `mfar`, `mfarld` (70 total) | Same | `mfar` (requires `far`) and `mfarld` (may omit) must be separate: bare memory spellings of `jmp far [bx]` and `les ax, [bx]` must both work in NASM |
| Flags `F_FAR = 512`, `F_NOSHARE = 1024` | Same | The former means "must write `far`"; the latter removes far memory's width 4 from "memory width shares register width", otherwise `jmp far [bx]` is judged a 64-bit operand error and `les ax, [bx]` demands `operand size required` |
| GPR flag `D16` | Same | `FF /5`'s `reg` field writes no reg in 16-bit, while existing `gprmW` validation requires reg width to equal operand width; `B64` cannot express "default 16-bit" |
| Six data rows (`FAR.EA`, `FAR.9A`, `FF/5`, `FF/3`, `C4/r`, `C5/r`) | `tools/insns.dat` | Gated by `i8086`, adjacent to existing `jmp`/`call` rows; `les`/`lds` reuse the existing GPR path to decide whether to emit `66` (none in 16-bit, automatic in 32-bit later) |
| `parse_operand` three-stage: leading modifier loop → segment override → top-level `:` far pointer | `src/lang_asm.c` | `far`/width prefix/`strict` may appear in any order; segment override and far pointer have independent branches and do not nest |
| `emit_far_form`, `emit_seg_prefix` | Same | Segment prefixes do **not** enter `MemEnc`: `mem_analyze`'s mod/rm computation is untouched and prefixes are inserted only at emission, zero risk to the eight 16-bit addressing shapes and the `[bp]` special case |

**Prefix order**: `rep`/`lock` → segment prefix → `0x66`/REX. The segment prefix must precede `66` (`eb 66 …` is illegal), so `emit_seg_prefix` sits in `enc_insn_db` before `emit_insn_form`, with `66` emitted by each form itself.

**Three deliberate deviations from NASM** (details in ADR-0009 §3):

1. Segment override must be written outside the brackets (**default dialect**): `es:[bx]` is legal while `[es:bx]` reports `segment override must be written outside the brackets ('es:[...]')`. Under `--syntax=nasm` the inside-brackets form is also accepted per ADR-0084 (`[es:di]` and `es:[di]` are the same bytes), with the segment register first and at most one per instruction.
2. At most one segment override per instruction (NASM allows mixing `mov ax, es:[bx]` with `ds:[si]`, silently ignoring the latter).
3. Far-indirect must write `far`: `jmp far [bx]` is legal and `jmp [bx]` must be rejected — but it currently reports `64-bit operand is not available in 16-bit mode` instead of the new `operand 1 of 'jmp' must be a '<segment>:<offset>' far
   pointer`. This is due to hit ordering: `jmp rm64` (ungated `-`) gives
   `MATCH_WIDTH`, ranked before `mfar`'s `MATCH_KIND` (missing `far`) and chosen as "best failed candidate". `OPE_FARPTR` is currently unreachable and only becomes meaningful once `FF /4` near-indirect lands — then the ordering issue disappears naturally.

**Verification**: `test_lang_asm` 6712 cases all green (29 added: 19 positive + 10 negative); golden `lang_seg_override` (21 bytes) and `lang_far_ptr` (27 bytes) pass, expected values generated by NASM 3.02 and cross-validated by iced-x86 1.22.0 in 16-bit mode (`len == code length`, no residual bytes, segment prefix and `EA`/`9A` operand order correctly recognized); Debug/Release ctest 224/225 (the sole failure is a parallel work line's new `docs/compatibility/` document missing frontmatter).

### 2026-11-18: G5 Filling in Missing 8086 Mnemonics and Aliases (TC-005)

**Goal**: fill the last five classes of "encodable but missing spelling" in the 128-item 8086 checklist: `rcl`/`rcr`, `sal`, `xlatb`, and `repz`/`repnz`. Purely additive; existing mnemonics' semantics and bytes unchanged.

| Change | Location | Reason |
|---|---|---|
| Add `rcl:2, rcr:3` to the `$group rot` members | `tools/insns.dat` | Group macros expand "each member × all templates", naturally producing six forms `D2`/`D3`/`D0`/`D1`/`C0`/`C1`, with row order consistent with `rol`/`ror` |
| `sal` as six standalone rows (`/4`) | `tools/insns.dat` | A group macro is "one key, one value"; `sal` sharing a value with `shl` would redefine the same mnemonic; four extra rows of data are cheaper than adding `$alias` syntax to the generator |
| `xlatb` as one row (`FIXED.D7`) | `tools/insns.dat` | Alias of `xlat`, same encoding |
| Add `repz`/`repnz` to `prefix_kind` | `src/lang_asm.c` | Reuse existing prefix validation and emission paths, no new code path; diagnostics still use canonical names `repe`/`repne` |

**Synchronization convention for `sal` and `shl`**: the two share encoding (`/4`) but have independent data rows. When adding a form to `shl` (such as TC-004's `n1`), **the same must be added to `sal`**, or the two behave inconsistently under `cpu 8086` (`shl ax, 1` encodes `D1 E0`, while `sal ax, 1` falls back to `C1 E0 01` and is rejected by gating). The `C0`/`C1` rows must likewise carry `i80186` in both.

**Verification**: red phase had 12 failing assertions (8 positive + 2 prefix-negative cases, each with two assertions, appearing as `unsupported instruction 'rcl'/'sal'/'xlatb'` and unrecognized prefix aliases); after implementation `test_lang_asm` is all green (6636 cases); Debug/Release ctest 222/223 (the sole failure is a parallel work line's new `docs/compatibility/` document missing frontmatter, unrelated to this batch); NASM 3.02 `[BITS 16]` cross-check of 17 cases byte-identical.

### 2026-11-18: G5 `i80186` Capability Tier and 186-Only Form Gating (TC-003)

**Goal**: make `cpu 8086` a trustworthy assertion at the **186 boundary** — 186-only forms report a capability gap, `cpu 80186`/`cpu 286` encode normally, and sources with no `cpu` have unchanged bytes. Per ADR-0010 §2(1)(2).

**Layering conclusion**: gating **fully reuses** the existing per-form path (`cpu_has(a, f->feat)` in `enc_insn_db` plus `cpu_allows` diagnostics), with `src/lang_asm.c` untouched; all changes are two data files plus regeneration (INV-02/INV-03).

| Change | Location | Reason |
|---|---|---|
| Append `i80186  80186  i8086  base  16` to `[isa]` | `tools/cpus.dat` | Bit order is declaration order and may **only be appended**; insertion would change all existing masks and `CPU_FEAT_*` macro values |
| Change `i286.parent` from `i8086` to `i80186` | `tools/cpus.dat` | 286 hardware is 186-compatible; otherwise `cpu 286` cannot encode `pusha` |
| Change isa leaf of `80186`/`80188` model rows to `i80186` | `tools/cpus.dat` | Model closure must match real capability; `8086`/`8088` unchanged |
| Change the last column of 17 data rows from `-` to `i80186` | `tools/insns.dat` | Group-macro expansion covers 23 forms |

**Gating inventory (17 rows / 23 forms)**: `pusha`/`popa` (`60`/`61`), `insb`/`insw`/`outsb`/`outsw` (`6C`–`6F`), `leave` (`C9`), three `push imm` rows (`6A`, `B16 68`, `B64 68`), three `imul` rows (three-operand `6B`/`69` and `imul gprW,imm` `69`), and two rows each for the `C0`/`C1` immediate templates of `$shift4` and `$rot` (expanding to 6 + 4 = 10 forms).

**Explicitly not gated**: `imul gprm8/gprmW` (`F6 /5`, `F7 /5`), `shl/shr/sar/rol/ror ...,cl` (`D2`/`D3`), and implicit-1 `D0`/`D1` forms — all 8086 instructions. The 286/386/586 boundaries (`movzx`/`cmovcc`/`cpuid`) are **not in this batch** (ADR-0010 §2(5) Non-goals); a unit test locks "no over-gating" by keeping `movzx ax, al` encodable under `cpu 8086`.

**Verification**: all 8 negative cases were "source accepted" in the red phase (two assertions per group → 16 failures), and after data changes `test_lang_asm` is all green (6620 cases); Debug/Release ctest 223/223; NASM 3.02 `cpu 8086`/`cpu 186` behavior matches in all 12 cases; `check_insn_tables.py` adds a negative case "misspelled extension key is rejected".

### 2026-11-18: G5 Implicit-1 Forms (`n1` Suffix + `D0`/`D1`, TC-004)

**Goal**: under `bits 16`, `shl/shr/sar/rol/ror ...,1` uses the only legal 8086 encoding `D0`/`D1` (`C0`/`C1` were added with 80186 and are undefined on 8086/8088), with no change to any `bits 64` byte. Per ADR-0010 §2(3).

**Layering conclusion**: `D0`/`D1` have one operand (no immediate byte), while the source writes `shl ax, 1` with two operands — the existing form model cannot express it, so a ninth GPR immediate suffix `n1` (implicit 1) is added:

| Change | Location | Reason |
|---|---|---|
| `n1` suffix (`IMM_CODES["n1"] = 9`) | `tools/gen_insn_tables.py` | Data rows `D0/{p:X}+n1` need a word for "zero-byte immediate" |
| `IMM_RANK` rank table | `tools/gen_insn_tables.py` | Same-signature ordering uses rank comparison (`n1`=0, narrowest); **do not reorder existing `IMM_CODES` values** — `InsnForm.imm` is branched on literal values in emit, so changing values shifts the whole generated header |
| Ten `n1` data rows (`shift4`×6, `rot`×4) | `tools/insns.dat` | `B16` limits to 16-bit mode; rows placed before `ibu` rows (first match) |
| `imm_code_width(IMM_N1) == 0`, optionality decision, `emit_gpr_form` skipping the immediate byte | `src/lang_asm.c` | About 20 lines; matching and gating remain fully data-driven (INV-03) |

**Key trade-off**: `n1` matches when "the trailing operand is an evaluable constant 1" — symbolic references and other constants are skipped and fall back to `C1` (two-pass lengths stable, same as existing `ibs` handling); `strict` on the count likewise skips (`n1` has no width).

**Verification**: assertions added first in the red phase; 8 positive `test_lang_asm` cases failed one by one (actual `C1 E0 01`, expected `D1 E0`), all green after implementation (6592 cases); Debug/Release ctest 223/223; NASM 3.02 `[BITS 16]` cross-check of 14 cases byte-identical (including 8/16-bit and `[bx]` memory forms of `shr`/`sar`/`ror`); `insn_tables_gen` adds a negative case "`n1` row after `ibu` row is rejected" and a positive case "`n1` first is accepted".

**Not done**: `bits 32` (G4) will relax `B16` when it lands; `imul bx, 3` still encodes `69` rather than NASM's `6B` (both 186 encodings, not affecting 8086 determination).

### 2026-11-18: G1 16-bit Mode (`bits 16`) and 8086 Base Instructions

**Goal**: support 16-bit programming (the 8086 family) without changing any byte in 64-bit mode.

**Layering conclusion**: bit width is **emission-time state**, not a data-row attribute, so the main change is in `lang_asm.c`'s mode engine; the data layer only needs three kinds of expressiveness:

| Change | Location | Reason |
|---|---|---|
| `bits 16|32|64` pseudo-op | `lang_asm.c` (`asm_bits`) | Width must be switchable within a file; `bits 32` landed via TC-024 / ADR-0024 |
| 16-bit `mem_analyze`/`emit_modrm` | `lang_asm.c` | 16-bit addressing has no SIB, rm is determined by combinations, and displacement is only disp8/disp16 |
| Operand-size prefix follows width | `emit_gpr_form`/`enc_string`/`enc_in_out` | Meaning of `66` flips when the default is 16 bits |
| `rel16` near branches | `emit_branch_form` | `E8`/`E9`/`0F 8x` in 16-bit mode followed by a 2-byte displacement |
| `FIXED.o16/o32/m64` | Generator + `emit_insn_form` | Prefixes of `cbw`/`cwde`/`pushf` flip with width; `cdqe` etc. only legal in 64-bit mode |
| `GPR.B16/B64` | Generator + `enc_insn_db` | `push imm`'s immediate is `iw` in 16-bit and `id` in 64-bit, so two rows cannot share |
| `sreg`/`es`/`cs`/`ss`/`ds` type words | Generator + `regs.dat` | Segment registers all have width 2 but separate encoding domains, and `push es` must work |
| `BR.sjmp` | Generator + `emit_branch_form` | `loop`/`jcxz` only have rel8 and cannot enter near-branch relaxation |

**Structural facts of 16-bit addressing** (SDM table 2-2): rm has only eight combinations (`bx+si`/`bx+di`/`bp+si`/`bp+di`/`si`/`di`/`bp`/`bx`), and `mod=00,rm=110` is not `[bp]` but a disp16 absolute address — so `[bp]` must be encoded as `mod=01` + `disp8=0`. The implementation initially wrote "all combinations involving bp need a displacement", which NASM cross-checking caught (`[bp+si]` is `8B 02`, not `8B 42 00`), showing that such special cases must be verified one by one against the table rather than from a vague memory that "bp has an exception".

**Segment registers and shared width**: matching the `sreg` type word sets `*gw` to 2. Otherwise a form like `mov ax, es` where "neither operand supplies shared width" would fall to `operand size required` — a segment register is inherently 16 bits and is a natural width source.

**Verification**: `test_lang_asm` 6504 cases (94 new); Debug/Release ctest 215/215; NASM 3.02 `[BITS 16]` cross-check of 122 cases, 114 byte-identical, 7 where Tatum uniformly chose a generic form (`inc ax` uses `FF C0`, `xchg ax, bx` uses `87 D8`, `shl ax, 1` uses `C1 E0 01`, `mov al, [disp16]` uses ModRM, `add ax, imm16` uses `81 /0`), and one where Tatum does not support NASM's `short` keyword (automatic relaxation achieves the same effect).

**Not done** (already written in `syntax-v0.1.md` §9.7): segment overrides, far pointers (`jmp seg:off`/`les`/`lds`), `enter`, and 8086 short encodings. (Segment overrides/far pointers were filled by TC-002 and TC-006, short encodings by TC-009 (G3 above) on 2026-11-18; `enter` remains undone.)

### 2026-11-18: E Hand-Written Encoder Migration Assessment (Conclusion: Defer All Three Classes)

Before assessment, extracted from roadmap §7: **do not migrate for migration's sake**; migration must guarantee **unchanged diagnostic messages and encoding bytes**. The three classes of hand-written paths under assessment amount to about 200 lines (including `dispatch_insn` branches and the table reused by `rep` validation):

| Item | Hand-written implementation | Size |
|---|---|---|
| E1 `in`/`out` | `enc_in_out` (`lang_asm.c` 2259–2318) | ~60 lines + 3 branch lines |
| E2 descriptor instructions | `enc_desc_mem` (2320–2357: sgdt/sidt/lgdt/lidt/invlpg), `enc_desc_rm` (2359–2423: sldt/str/lldt/ltr/verr/verw/smsw/lmsw) | ~103 lines + 14 branch lines |
| E3 string instructions | `STR_INSNS` 20-line table + `string_lookup` + `enc_string` (2097–2133) | ~37 lines + 6 branch lines |

**Conclusion summary**

| Item | Migratability | Blocker | Conclusion |
|---|---|---|---|
| E1 | **No** (generator-level hard blocker) | `/n` GPR forms accept only `void` or **a single `imm`**; `out`'s port immediate is in the **first position** (engine hardcodes `imm_idx = nops-1`); the three fixed-register type words `al`/`dx`/`eax` do not exist (only `ax`, `cl`); `in ax, dx` requires **forcing** `66`, while GPR specs only offer the suppression switch `N66`, no forcing switch | Keep hand-written |
| E2 | **Partial** (bytes can stay unchanged, diagnostics must change) | The `sldt` family can be reproduced with `r16/m16` + `GPR.N66.0F:00/N`; `smsw` needs two rows (`gprW` + `m16`); the `sgdt` family can only use `m` words, which would **relax** explicit widths (NASM accepts `sgdt qword [rax]`, Tatum currently rejects); diagnostic text inevitably degrades from hand-written custom wording to generic "operand N of 'x' must be …" | Defer; possible as an independent batch |
| E3 | **Yes**, with bytes and count diagnostics unchanged | 20 `FIXED` rows (`movsw` = `FIXED.66A5`, `movsq` = `FIXED.48A5`); the empty rows for `movsd`/`cmpsd` **must be placed after** same-named SSE forms or the "expects N operands" message flips (see third measurement below); the `rep`/`repe`/`repne` `mn→cond` table must still be kept | Marginal benefit; defer |

**Three pieces of measured evidence**

1. **The generator directly rejects E1's candidate rows**. Pointing `temp/e/probe_e.py`'s `G.DAT_PATH` at a temporary data file and calling the generator's `parse()`: `in al,imm8 GPR.NONE:E4/n+ib -` → `unknown operand type 'al'`; replacing `al` with `imm8` (single operand) → `/n GPR forms accept no operands or
   a single 'imm'`. The two errors fall at the type-word and form-shape layers respectively, showing E1 needs
   not "a few more words" but implicit-operand semantics for `/n`.
2. **All E2 candidate rows parse, but width sources are asymmetric**. `sldt r16/m16 GPR.N66.0F:00/0 -`, `str r16/m16 GPR.N66.0F:00/1 -`, `smsw gprW|m16 GPR.N66.0F:01/4 -`, `lmsw r16/m16 GPR.N66.0F:01/6 -`, `sgdt m GPR.0F:01/0 -`, and `movsw void FIXED.66A5 -` all parse (`no66=1`, `modrm=2`, `ext` matches the group). But width sources differ between the two matching branches: the **memory** branch of `r16/m16` records `mem_w` into shared width `gw` (end of `match_vpath_desc`), while the **register** branch only compares `reg_w` and does not set `gw`. Thus after migration `sldt ax` would still have `gw=0` (no `66`) while `sldt word [rax]` would become `gw=2` (emitting `66`) — the latter must be suppressed by `N66` to match today. This is exactly the existing "register and memory paths give different widths" semantics and the easiest thing to overturn during migration.
3. **E3's data layout decides whether diagnostics stay unchanged**. When no form matches, `enc_insn_db` uses the **first form's** `nops` for `expect_nops` to report a count. With the empty row placed **before** the same-named SSE form, `movsd xmm0` (one operand) would instead report "expects 0 operands, got 1"; placed **after**, `movsd` (zero operands) still matches the empty row by equal `nops` and emits `A5`, while `movsd xmm0`'s message stays unchanged. So E3's feasibility depends on data-row placement, interacting with pitfall 46 (forms of the same mnemonic must be contiguous).

**An existing defect found in passing: 16-bit forms of SLDT/STR/SMSW lack `66` (BUG-012)**. `enc_desc_rm` emits REX.W only for `w == 8` and never emits `0x66` for 16-bit operands; meanwhile `sldt`/`str`/`smsw` all have 16/32/64 operand sizes (`allow_wide = true`), so 16-bit and 32-bit spellings encode **the same byte string**:

| Source | Tatum | NASM 3.02 | iced-x86 1.22.0 decoding Tatum's bytes |
|---|---|---|---|
| `sldt ax` | `0F 00 C0` | `66 0F 00 C0` | `sldt eax` (32-bit destination, zero-extended into RAX) |
| `str ax` | `0F 00 C8` | `66 0F 00 C8` | `str ebx` |
| `sldt eax` | `0F 00 C0` | `0F 00 C0` | `sldt eax` ✓ |
| `sldt rax` | `48 0F 00 C0` | `0F 00 C0` | `sldt rax` ✓ (NASM drops REX.W) |
| `smsw ax` | `0F 01 E0` | `0F 01 E0` | `smsw eax` (NASM also lacks `66`) |
| `smsw rax` | `48 0F 01 E0` | `0F 01 E0` | `smsw rax` ✓ |
| `lmsw ax`/`lldt ax`/`ltr ax`/`verr ax`/`verw ax` | No `66` | No `66` | Consistent ✓ |

So `sldt ax` writes **EAX**, clearing the upper 48 bits of RAX; NASM and iced both distinguish the 16-bit form via `66`. `lmsw`/`lldt`/`ltr`/`verr`/`verw` only have a 16-bit operand form and need no `66`, so they behave correctly.

**Fixed (2026-11-18, TC-008 / ADR-0011)**: the fix point really is only `enc_desc_rm`, but there are two directions rather than one — under `bits 16` the `sldt eax` family originally **omitted** `66` (encoding `sldt ax`), and the `sldt rax` family originally **silently degraded** to the 16-bit form. The landed rule is "register destination emits `66` by 'width != mode default width'; memory forms never emit it":

| Width | `sldt ax` | `sldt eax` | `sldt rax` | `sldt word [rax]` |
|---|---|---|---|---|
| `bits 16` | `0F 00 C0` | `66 0F 00 C0` | error | `0F 00 07` (`[bx]`) |
| `bits 64` | `66 0F 00 C0` | `0F 00 C0` | `48 0F 00 C0` | `0F 00 00` |

`smsw ax` emitting `66` under `bits 64` is a **deliberate deviation from NASM** (NASM omits it and `0F 01 E0` is actually `smsw eax`), recorded in `syntax-v0.1.md` §9.7. The basis for "memory emits nothing" is that the opcode fixes memory access at r/m16 and `66` affects only register destinations; when adding this rule, do not extend it to `enc_desc_mem` (the sgdt family's memory width comes from an explicit prefix and is unrelated).

**Why all three choose "do not migrate"**: the shared cost of the three hand-written paths is not encoding itself but **diagnostic quality**. Hand-written messages (`'in' accumulator must be al, ax or eax`, `'in' port register must be dx`, `operand size mismatch in 'sgdt'`, `'smsw' requires a 16-bit register or memory operand`) are closer to what the user wrote wrong than the generic engine's "operand N of 'x' must be …"; generic-engine diagnostics are formatted uniformly from type words' `E_*` classes (a B5 result), and aligning these few sentences would require adding "custom message ids" to data rows — a larger change than migration itself. If migration is restarted later, the precondition is either allowing diagnostic changes and updating goldens, or first adding a data-driven message hook to the generic engine.

### 2026-11-17: D6 MMX (New Register Class `mm`, Implemented After Assessment)

- **Assessment conclusion**: roadmap recorded D6 as "assess the cost of an mm0–mm7 register class and 0F encoding". Measurement showed encoding cost was zero — the NP prefix path of `SSE.NP.0F:xx` already existed (used by comiss/andps), REX is emitted normally by `build_rex` based on base, and `emms` is a no-operand form that can use `FIXED.0F77`. The only real cost is the **register class**: `mm0`–`mm7` and mask registers `k0`–`k7` share the encoding domain of "width 0 / encoding 0..7", while previously "width 0" was the criterion for k (three `width == 0` checks); without distinction, `kmovb k1, mm0` would silently encode as `kmovb k1, k0`. The assessment conclusion is therefore "implementable at low cost", differing from the roadmap's default deferral — this batch proceeds with "implement", with the reasoning recorded here.
- **Change (register layer)**: add an `mmx` field to `RegDef`, an `m` flag to `regs.dat` and eight rows `mm0`–`mm7` (width 0); the three k checks are supplemented with `!mmx`. `reg_is_gpr` (widths 1..8) and `is_vec_reg` (16/32) naturally exclude width 0, needing no change.
- **Change (type-word layer)**: add `K_MMX` and two type words — `mm` (register only) and `mm/m64` (mm or 64-bit memory, width prefix may be omitted); append `E_MMX` at the end of `E_*` to keep C-side `OPE_*` values consistent; add one entry each to `REG_TYPES`/`MEM_TYPES`. `emit_legacy_modrm` gains an `mmx_rm` branch (previously only vec and gpr paths, so mm fell into the gpr path and reported "requires a GPR").
- **Data**: 82 forms / 70 mnemonics (forms 2022→2104, mnemonics 995→1010; `insns.dat` including comments 2327→2437 lines). The original MMX set uses `mmx`; SSE-added `psadbw`/`pshufw`/`pavg*`/`pmin*`/`pmax*`/`pmulhuw`/`pextrw`/`pinsrw`/`pmovmskb`/`cvtpi2ps`/`cvtps2pi`/`cvttps2pi` use `sse`; `pmuludq`/`cvt*pd2pi`/`movq2dq`/`movdq2q` use `sse2`.
- **Seven measured conclusions** (NASM 3.02):
  1. MMX forms have no mandatory prefix (`SSE.NP.0F:xx`); mm has only a 3-bit encoding with no REX.R/B extension, but **memory bases may still use r8–r15** (`paddb mm7, [r8]` → `41 0F FC 38`).
  2. The GPR direction of `movd`/`movq` is a `/s` store form: `movd eax, mm3` → `0F 7E D8` (reg=mm3, rm=eax); `movd mm3, eax` is `/r` (`0F 6E D8`). 64-bit GPRs always use `movq` (REX.W).
  3. NASM accepts `movd mm0, rax` as `movq` (emitting REX.W), but rejects `movd xmm0, rax` itself — Tatum rejects both directions per SDM.
  4. `pextrw`/`pmovmskb` put the GPR in ModRM.reg and mm in rm (`pextrw eax, mm3, 3` → `0F C5 C3 03`); `pinsrw` is the reverse (`0F C4 D8 03`).
  5. Immediate-shift group numbers match the xmm version: `psll*` `/6`, `psra*` `/4`, `psrl*` `/2` (`psllw mm3, 3` → `0F 71 F3 03`).
  6. `emms` is the fixed bytes `0F 77` with no operands.
  7. `maskmovq`'s destination memory is implicit `[rdi]` (iced-x86 puts it in position 0 and counts it in op_count; the source writes only two mm operands).
- **One data-layout constraint**: the generator requires forms of the same mnemonic to be **contiguous**, so the 55 mnemonics shared with xmm (movd/movq/paddb/…) cannot be grouped into a new section and must be inserted after their respective xmm forms; only the 15 MMX-only mnemonics stay in the D6 section at the end of the file. Recorded as guide pitfall 46.
- **Gating data unchanged**: `mmx` in `cpus.dat` remains an independent key (parent `-`, not on the sse ladder), so `cpu sse2` alone cannot encode `paddb mm0, mm1`; use `cpu mmx` or a model carrying the bit. This batch does not change that existing semantics and only documents it in `syntax` §9.7.
- **Verification**: NASM 3.02 cross-check **188 cases, 0 differences** (including three "Tatum stricter" one-sided assertions and 16 gating cases); iced-x86 1.22.0 decodes 25 cases all consistent; 13 historical cross-check suites totaling 1500 cases all 0 differences (1688 cases in total); `test_lang_asm` 6292→**6410**; Debug/Release ctest both **215/215**, zero warnings.

### 2026-11-17: D5 SSE4a (New `+ib2` Dual Immediate)

- **Starting point**: fifth slice of the D group. The assessment point noted in the handoff holds — `extrq`/`insertq`'s dual-immediate forms have two consecutive imm8 bytes after ModRM, while `InsnForm.ib` was previously a boolean (only "append one imm8 at the end") and cannot express it.
- **Change (form layer)**: `ib` changes from boolean to count (0/1/2), with suffixes `+ib`/`+ib2`; the generator validates "the last `ib` operands must all be `imm8`" and changes `rm_idx`/`reg_idx`'s "last non-imm8 operand" to `nops-1-ib`; emission in `lang_asm.c` becomes an `emit_trailing_imm8` loop (emitting one byte per operand in written order), with `insn_imm_selectable` checking `strict` width one by one. Matching logic unchanged.
- **One generator trap**: the output template was written as `1 if f.ib else 0`, collapsing the count back to a boolean — with `+ib2` in data, the artifact still had `.ib = 1` and only emitted the first immediate, appearing as "this instruction fails to assemble" (the second imm8 became an extra operand). Changed to output `f.ib` directly. Lesson: **when changing a field's semantics, check the output template too**, or the artifact looks consistent with the source and the check script still passes.
- **Data**: 6 forms / 4 mnemonics (forms 2016→2022, mnemonics 991→995; `insns.dat` including comments 2294→2327 lines).
- **Seven measured conclusions** (NASM 3.02):
  1. `extrq xmm, imm8, imm8` is `66 0F 78 /0 ib ib` — ModRM.reg is **fixed /0** and the only xmm is in ModRM.rm; writing `/r` would produce wrong bytes like `66 0F 78 C9` (xmm1 in both reg and rm).
  2. `insertq xmm, xmm, imm8, imm8` is `F2 0F 78 /r ib ib` — reg=destination, rm=source, the same roles as its register form; this is the only structural difference between the two mnemonics.
  3. The register forms use `0F 79` (`extrq` with 66, `insertq` with F2); there is no "register dual-source + two immediates" hybrid.
  4. **No memory-source form**: `extrq xmm1, [rax]` and `insertq xmm1, [rax], 3, 2` are both illegal in NASM (the handoff's guess of "memory source + two imm8" is disproved).
  5. `movntss`/`movntsd` are `F3`/`F2 0F 2B /s`: source xmm in reg, destination memory in rm, each with only one memory width (m32/m64), and a wrong width reports `operand size
     mismatch`.
  6. High registers rely only on REX: xmm8–15 legal (`66 41 0F 78 C1`), xmm16+ rejected — no EVEX fallback.
  7. Existing immediate-range differences continue: NASM silently truncates `extrq xmm1, 256, 0` to `0x00`, while Tatum reports out-of-range; length semantics (≤64) are unchecked on both sides.
- **Gating**: `sse4a` and `sse4.1`/`sse4.2` all hang off `sse3` — the three are **siblings, not parent/child** — so `cpu sse3`/`sse41`/`sse42` cannot encode these four; use `cpu sse4a` or an AMD model carrying the key (`k10`, `zen4`, etc.).
- **Verification**: NASM 3.02 cross-check 74 cases, 0 differences (11 gating, three "Tatum stricter" one-sided assertions); iced-x86 1.22.0 decodes 20 cases all consistent (two imm8 checked with `immediate8`/`immediate8_2nd`); 12 historical cross-check suites (B4, seven B5 slices, D1, D2, D3, D4 — 1426 cases) all 0 differences; `test_lang_asm` 6204→6292; Debug/Release each 215/215, zero warnings.

### 2026-11-17: D4 BMI2 (New `NDS3` Role)

- **Starting point**: fourth slice of the D group. The assessment holds — the operand order of `bzhi`/`sarx`/`shlx`/`shrx` is `dest, rm source, vvvv source`, with vvvv taking the **third** operand; existing `NDS` (vvvv=op1) and `NDD` (vvvv=op0) cannot express it.
- **An underestimated knock-on**: changing vvvv's source to the third operand is not enough — in `emit_insn_form`, `ModRM.rm` takes "the last non-immediate operand" and for NDS3 must move forward to the second operand. Changing only vvvv encodes `bzhi eax, ebx, ecx` as `c4 e2 78 f5 c1` (vvvv reserved, rm=ecx): the bytes "look right", semantics are entirely wrong, and no error is reported.
- **Decision**: add `NDS3` (`role=3`) to encoding specs, constrained as "exactly three operands, no `/s` or `+ib`"; the generator also validates op1 can serve as rm and op2 is a register type. Matching logic unchanged — the operand type table already expresses both orders.
- **Data**: 16 rows / 8 mnemonics (forms 2000→2016, mnemonics 983→991; `insns.dat` including comments 2258→2294 lines). Two rows each (W0/W1), with rm always a type word including memory (`r32,r32/m32,r32` style), without splitting register/memory rows.
- **Four measured conclusions** (NASM 3.02):
  1. **Both orders coexist**: `pdep`/`pext`/`mulx` are `dest, vvvv source, rm source` (NDS); `bzhi`/`sarx`/`shlx`/`shrx` are `dest, rm source, vvvv source` (NDS3). Judge by where NASM's `*` marker sits, not by mnemonic semantics.
  2. **MULX is written `vex.ndd` in NASM's data**, but the `*` in `$dq MULX reg#,reg#*,rm#` lands on the second operand — `*` is the marker for "into vvvv", so the Tatum side is `NDS`, not `NDD` (writing NDD would put dest1 into vvvv).
  3. **RORX has no vvvv** (reserved value 1111), and imm8 is a **true value**: `255` accepted, `-1` encoded as 0xFF, `256` errors (NASM silently truncates 256 to 0 and encodes a different instruction).
  4. **The mandatory prefixes of the four NDS3 forms all differ**: `bzhi`=NP, `sarx`=F3, `shlx`=66, `shrx`=F2; `pdep`/`mulx`=F2, `pext`=F3. All pp values within one family differ, so reasoning "same family, same prefix" would cause widespread mis-encoding.
- **One generator trap**: data-row flags must pass the `FLAGS` allowlist; changing only the `ROLE` dictionary is insufficient and the generator reports `unknown encoding flag 'NDS3'`. The first round also missed the `NDS3` branch in the `role` assignment (`"NDS" in flags` is an exact membership test and does not match `NDS3`), causing the whole family to encode with role=0.
- **Verification**: NASM 3.02 cross-check 91 cases, 0 differences (5 gating and four "Tatum stricter" one-sided assertions: imm8 out-of-range not truncated, NDS two-operand shorthand rejected); iced-x86 1.22.0 decodes 24 cases with mnemonic/operand numbering/memory element width all consistent; 10 historical cross-check suites (seven B5 slices, D1 FMA, D2 F16C, D3 AES/VAES — 1230 cases) all 0 differences; `test_lang_asm` 6042→6204; Debug/Release each 215/215, zero warnings.

### 2026-11-17: D3 AES-NI and VAES (Combined Capability Keys, DAG Closure)

- **Starting point**: third slice of the D group. The assessment holds — VAES requires both keys "AVX ∧ AES" to be present, while `InsnDef.feat`/`InsnForm.feat` are single keys and `cpu` accepts only one name (RISK-03). This batch settles semantics before acting.
- **Decision (user confirmed)**: take the **data-side combination**. `cpus.dat`'s `parent` column allows commas (DAG closure), and `insns.dat`'s `feat` column allows `a+b` (bitwise AND); at the language level only one `[isa]` key `vaes` is added, with `cpu` syntax unchanged. The two alternatives (single parent `vaes`, new `cpu a + b` concatenation syntax) are in the handoff record.
- **Data**: 16 rows / 12 mnemonics (forms 1984→2000, mnemonics 971→983; `insns.dat` including comments 2217→2258 lines). The six legacy AES-NI forms are pure data (`SSE.66.0F38` and `SSE.66.0F3A`+imm8); the four VAES forms use **one row** `vx,vx,vx/mvx` for VEX 128/256 and one row `vzx,vzx,vzx/mvzx` for EVEX three widths, with `vaesimc`/`vaeskeygenassist` one row each (VEX.128 only).
- **Six measured conclusions**:
  1. **`VAESIMC`/`VAESKEYGENASSIST` only have VEX.128**: vvvv is reserved (two operands), with no 256-bit or EVEX form — iced-x86's `Code` table likewise has only `VEX_VAESIMC_XMM_*` and `VEX_VAESKEYGENASSIST_XMM_*`.
  2. **EVEX VAES accepts no decorator at all**: SDM's operand table has no `{k1}{z}`, NASM 3.02 reports `mask not permitted on this operand` and iced-x86 reports `instruction doesn't support opmask registers`. Data rows marked `NM`.
  3. **512-bit memory sources compress disp8 by TFV** (64-byte scale): `[rax±64]` encodes `48 01`/`48 FF`, `±63`/`±65` fall back to disp32.
  4. **EVEX 128/256 can only be triggered by high-numbered registers**: `vaesenc xmm1,…` hits the VEX row first; only `xmm16`–`xmm31`/`ymm16`–`ymm31` take EVEX (bytes `62 …`); VL<512 also requires `avx512vl` as usual.
  5. **NASM's VAES gating is not trustworthy**: its `VEX.128` row is marked `AVX,SANDYBRIDGE` (effectively "AVX alone is enough to encode VAES"), while 256-bit and EVEX rows are marked `VAES`. Tatum always requires `vaes` — aligning bytes only, not gating.
  6. **Legacy AES-NI pp is always 66** (`66 0F 38 DC..DF`, `DB`, `0F3A DF`), not F3/F2.
- **Two implementation changes**:
  - `cpus.dat` `parent` supports commas → generator changes closure traversal to DAG (with cycle detection), and `vaes` is written `avx,aes`: `cpu vaes` lights VAES/AVX/AES together, encoding both VAES and legacy AES-NI. `[isa]` now has 42 keys.
  - `insns.dat` `feat` supports `a+b` → generator outputs bitwise OR `CPU_FEAT_VAES | CPU_FEAT_AVX512F`; `cpu_has`'s `(mask & feat) == feat` naturally gives bitwise-AND semantics, with no C-side logic change. `cpu_feat_name` changes to name-wise concatenation (`"AVX-512F and VAES"`).
- **A diagnostic defect fixed in passing**: when the shape fully matched but only the extension was missing (e.g. `vaesenc zmm1, zmm2, zmm3` under `cpu avx512f`), the message was "operand 1 of 'vaesenc' must be an xmm or ymm register", unrelated to the real cause. Now `feat_full` is recorded and such inputs prioritize a capability-gap message; the impact is global (`vaddps zmm…` under `cpu avx2` also changes from a misleading shape error to `requires AVX-512F`).
- **Data added in passing (BUG-011)**: Intel model rows from Westmere on **all lacked `aes`**, so `cpu haswell` could not even encode `aesenc`; VAES models lacked it too. Added `aes` to 17 Intel models and `vaes` to seven models (icelake, tigerlake, alderlake, raptorlake, sapphirerapids, zen3, zen4). Skylake-SP/Cascade Lake genuinely lack VAES and are not patched.
- **Verification**: NASM 3.02 cross-check 75 cases, 0 differences (47 positive, 12 both-reject, two "NASM wider" one-sided assertions, 14 cpu gating); `test_lang_asm` 5888→6042 (77 new cases); Debug/Release ctest both 215/215.

### 2026-11-17: D2 F16C Half-to-Single Precision Conversion (VEX + EVEX)

- **Starting point**: second slice of the D series; the handoff judged it a "pure data slice". The data-side judgment holds, but **one C change is required outside the data rows**: the trailing `{sae}` of store forms cannot be retrieved (see the latent defect below).
- **Ten rows added this batch** (forms 1974→1984, mnemonics 969→971; `insns.dat` including comments 2188→2217 lines): five load rows (VEX 128/256 + EVEX `L0`/`L1`/`L2`) and five store rows (`/s` + imm8 VEX 128/256 and EVEX `L0`/`L1`/`L2`). Both mnemonics are newly registered — the `f16c` key in `cpus.dat` previously had no instructions using it.
- **Five measured conclusions**:
  1. **Source/destination widths always differ by one tier**: load `xmm←m64`, `ymm←m128`, `zmm←m256`, and the reverse for store. NASM rejects same-width spellings (128-bit destination with m128 reports `invalid operand sizes`), while Tatum's form table matches literal widths, naturally consistent; there is no room on either side to "guess the other width".
  2. **Tuple `hvm` follows the narrow side**: load looks at source width, store at destination width, i.e. T8/T16/T32. The same displacement maps to different disp8 at different widths (`[rax+8]` is `01` in 128-bit load and `[rax+16]` is also `01` in 256-bit load); using vector width shifts everything by a tier.
  3. **pp is 66, not F3**: NASM's source table writes `vex.128.66.0f38.w0 13` and `vex.128.66.0f3a.w0 1d`. Reasoning "float conversion usually uses F3" produces the wrong mandatory prefix, shifting the whole byte sequence by one.
  4. **No broadcast on the load side**: NASM reports `broadcast not permitted` for `{1to32}` and SDM's EVEX broadcast column does not include m16bcst; the b16 form is `vcvtph2psx` (AVX512-FP16, out of scope). Therefore no `m32bcst` rows are registered on the data side.
  5. **`{sae}` availability and location are asymmetric**: load is valid only at 512 bits and requires a register source; store's 512-bit form is valid only with a **register destination** (may coexist with a mask, `62 f3 7d 19`), and 128/256 bits always report `unsupported mode decorator`. Memory destination + rounding is a combination with trustworthy bytes on neither side: NASM accepts it but its disp8 scale comes from an unhandled branch marked "XXX: consider RC/SAE here?!" in `include/disp8.h` (`ea_evex_flags` clearing RC also clears LL to 0, dropping HVM's N from 32 to 8, so `[rax+32]` encodes as `48 04` instead of `48 01`), while iced-x86 directly marks that encoding `(bad)`. Tatum therefore **explicitly rejects** it (stricter than NASM), see FR-59. Also, `vcvtps2ph`'s rounding is carried by the **low two bits of imm8** (bit2 means switch to MXCSR), not a `{rn-sae}` decorator; out-of-range values (8, 255) are accepted verbatim as imm8 by both NASM and Tatum, with no range check.
- **A latent defect fixed in passing (store-form rounding decorator unreachable, BUG-010)**:
  - Symptom: `vcvtps2ph ymm1, zmm2, {sae}, 3` encoded as `62 f3 7d 48` (b bit lost), and the masked `62 f3 7d 49` likewise lacked b.
  - Root cause: for a `/s` form the destination is in `ModRM.rm` and the data being converted is in `ModRM.reg`; `extract_tail_decorator` uniformly attached trailing `{sae}` to ops[0] (the destination), while at emission rc was read only from `ops[reg_idx]` and position validation recognized only `dest_idx` (=rm). The two criteria disagreed, so any "store form + rounding" silently dropped b — no such form existed before this batch, so the defect stayed latent.
  - Fix: `rnd_idx = ops[reg_idx].rc ? reg_idx : dest_idx`; both position checks accept it; values are always taken by `rnd_idx`; the "rounding requires a register source" criterion uses the **real data operand** (reg side for store, rm side otherwise). Existing forms have `reg_idx == dest_idx`, so behavior is unchanged.
- **Verification**: `test_lang_asm` 5776→5888 (56 new cases = 31 positive + 25 negative, counted as two checks per case); NASM 3.02 cross-check 76 cases, 0 differences (`temp/gs/cmp_d2.py`: 53 positive byte-for-byte + 11 both-reject + 9 cpu-gating one-sided assertions + 3 "Tatum stricter" one-sided assertions); Debug/Release each 215/215 zero warnings; 10 historical cross-check suites (B4 105, B5 seven slices 85/71/87/141/46/87/101, FMA 461) all 0 differences.

### 2026-11-16: D1 FMA3 VEX and EVEX Forms (P8 follow-up, first D slice)

- **Starting point**: first D slice. `temp/gs/probe_fma.py` asked three questions of 60 mnemonics: opcode, whether VEX and EVEX coexist, and rounding/broadcast permissions (`temp/gs/probe_er.py`'s existing probes).
- **62 rows added this batch** (forms 1818→1974, mnemonics 909→969). Twelve `$group`s each carry 2–3 template rows, expanding to **156 forms**: packed 6 families × 3 variants × 2 elements = 36 mnemonics × 3 forms (VEX / EVEX full / EVEX broadcast) = 108, scalar 4 families × 3 variants × 2 elements = 24 mnemonics × 2 forms = 48. `$group`'s `{p}` only does one-step arithmetic substitution, compressing 156 rows of data — the highest single-batch compression ratio in this table so far (156 forms / 62 rows).
- **Six measured conclusions**:
  1. **Encoding is a three-dimensional coordinate**: family (`fmadd`/`fmsub`/`fnmadd`/`fnmsub`/`fmaddsub`/`fmsubadd`) × variant (132→`9x`, 213→`Ax`, 231→`Bx`) × element. ps and pd share opcodes differing only in `W`; **ss/sd are ps/pd opcode +1** (`vfmadd132ps:98` vs `vfmadd132ss:99`). The `addsub`/`subadd` families have **no scalar** (only 2 of the 4 variants). The generation script first reused ps opcodes for scalar groups, and 30 cross-check DIFFs caught it — reasoning "same shape, same opcode" would be wrong.
  2. **FMA belongs to the ER family, fully isomorphic to `vaddps` permissions**: `{rn-sae}` only works on 512-bit packed forms and `.LIG.` scalars and requires a register source (broadcast and rounding compete for EVEX.b); bare `{sae}` is always rejected. Existing rules cover it directly, no new criterion.
  3. **Packed has broadcast, scalar does not**: ps→`m32bcst` (`T4`), pd→`m64bcst` (`T8`); `vfmadd132ss xmm1, xmm2, dword [rax]{1to1}` is rejected on both sides.
  4. **VEX and EVEX are distinguished by width and `W`/`LIG`, with no `BC<N>` constraint**: VEX rows come first, low-numbered registers with no decorator still take VEX bytes (`c4 e2 69
     98 cb`), high numbers switch to EVEX (`62 ..`).
  5. **CPU gating is a minefield for mixed-form mnemonics**: FMA's VEX rows require `fma`, EVEX rows only `avx512f`, and `avx512f`'s capability closure parent is `avx2`, **not including `fma`**. See the defect fix below.
  6. **Two rounding decorators on one operand**: NASM silently accepts and gives meaningless bytes (`vfmadd132ps zmm1, zmm2, zmm3, {rn-sae}, {rd-sae}` encodes the same as a single decorator), while Tatum reports `duplicate rounding decorator`. Tatum is stricter and correct; the cross-check script lists it in a separate STRICT section.
- **A cross-slice gating defect fixed in passing** (affects all mixed VEX/EVEX mnemonics, not just this slice):
  - **Symptom**: under `cpu avx512f`, `vfmadd132ps zmm1, zmm2, zmm3` reported `requires FMA`, while `cpu skylake-avx512` worked.
  - **Two layers of root cause**. First, `dispatch_insn` used the first form's `feat` from `insn_db_lookup(mn)` as a mnemonic-level pre-check, sealing off all other forms of the same mnemonic. Second, after removing that pre-check it still failed — in `enc_insn_db`'s form-matching loop, `if (!cpu_has(...)) return false;` returned immediately, and the first VEX row (requiring `fma`) broke the entire match chain so later EVEX rows were never reached.
  - **Fix**: remove `dispatch_insn`'s pre-check (keeping only the `idf` existence check); change `enc_insn_db` to record the gap and continue trying — `CpuFeat feat_blocked` records the first missing capability, and if no form matches after all are tried, use it for the diagnostic, inserted before `imm_blocked`. Add `cpu_has()` and `cpu_allows()` reusing one criterion (`feat == 0 || !cpu_restricted || (cpu_feat & feat) == feat`).
  - **Byproduct**: under `cpu avx512f`, scalar `vfmadd132ss` now correctly selects the EVEX form (`62 f2 6d 08 99 cb`) instead of VEX — exactly the behavior "per-form checking" should produce, so the same assembly has **different expected bytes** under `cpu fma` and `cpu avx512f` in unit tests.
- **Verification**: NASM 3.02 cross-check 461 cases, 0 differences (428 positive, 22 both-reject, 7 cpu-gating one-sided, 2 STRICT one-sided, 2 Tatum-syntax-superset one-sided); `test_lang_asm` 4858→5776. After the gating fix, 10 historical cross-check suites (B4 105, C3 73, six B5 slices 85/87/71/101/46/87/141, C8 73) all 0 differences, with **no** byte or acceptance-set change to any existing mnemonic.
- **No parser change in this slice**: `extract_tail_decorator`'s relaxation was done in the previous slice (k-destination compare); FMA is merely the first beneficiary — `{rn-sae}` at the tail already worked, and on the destination is a Tatum superset (NASM rejects).

### 2026-11-16: B5 EVEX Forms of Scalar Conversions (P8 follow-up, sixth slice)

- **Starting point**: sixth B5 slice. `temp/gs/probe_b5cv.py` asked five questions of eight mnemonics: width (LIG?), mask, rounding permission (ER or SAE), memory width, and destination type.
- **18 rows added this batch** (forms 1794→1812, mnemonics still 909): `vcvtss2sd` (1 row), `vcvtsd2ss` (1 row), `vcvtss2si`/`vcvttss2si`/`vcvtsd2si`/`vcvttsd2si` (2 rows each for r32/r64, source written `xmm/m32` or `xmm/m64`, source width independent of W), and `vcvtsi2ss`/`vcvtsi2sd` (4 rows each for r32/r64/m32!/m64!). Triggered by the "scalar conversion" item on B5's remaining list; the same-family `vcvtsi2ss`/`vcvtsi2sd` are completed in passing to avoid leaving half a family.
- **Five measured conclusions**:
  1. **Rounding permissions are inconsistent within a family and must be checked per SDM**: `vcvtss2sd` (result precision not reduced) and truncating `vcvttss2si`/`vcvttsd2si` are **SAE family** (bare `{sae}` only); `vcvtsd2ss` (precision reduced) and non-truncating `vcvtss2si`/`vcvtsd2si`, `vcvtsi2ss`/`vcvtsi2sd` are **ER family** (`{rn,rd,ru,rz}-sae` only). Reasoning "same family, same permission" would get four of eight mnemonics wrong, in both directions (SAE written as ER and ER as SAE). The criterion is **whether this conversion step may lose precision**: pure precision-preserving or truncating conversions need no rounding-mode selection.
  2. **Rounding/SAE requires a register source**: writing `{rn-sae}` with a memory source reports `embedded rounding ... only with a register source`, consistent with B4.
  3. **Masks only valid on destinations of ss2sd/sd2ss**. `*2si` destinations are GPRs (no mask semantics), and although `vcvtsi2ss`/`vcvtsi2sd` destinations are xmm, SDM's EVEX column has no `{k1}{z}` — both marked `NM`. This is the first row with "NM + ER coexisting" after NM's narrowing, validating the narrowing.
  4. **Scalar `.LIG.`**: P2's LL is always `00`, the xmm tier is exempt from `avx512vl`, so encoding works under `cpu avx512f`.
  5. **Memory width follows the mnemonic's source element width, independent of W**: `vcvtss2si r64,
     dword [rax]` is legal (source remains m32), while `vcvtss2si eax, qword [rax]` is rejected.
     Tuples follow source width `T4`/`T8`.
- **Fix in passing**: `NM`'s rejection message changes from `does not accept decorators` to `does not accept mask or broadcast decorators` — after narrowing, the old message would mislead (`vcvtsi2ss xmm1, xmm2, eax, {rn-sae}` is accepted).
- **Verification**: NASM 3.02 cross-check 87 cases, 0 differences (62 positive, 0 one-sided, two syntax-superset one-sided, 23 both-reject); `test_lang_asm` 4500→4668.
- **Two existing differences (not introduced, not fixed)**: NASM accepts NDS's two-operand shorthand (`vcvtss2sd xmm1, xmm2`, destination also serving as vvvv source) while Tatum requires all three operands; `vcvtsi2ss xmm1, xmm2, [rax]` without a size defaults to dword in NASM while Tatum requires explicit `dword`/`qword` (m32/m64 dual-form ambiguity). Both are "explicit over implicit" design choices, but cross-check scripts must write full forms or they will report false mismatches.

### 2026-11-15: B5 EVEX Forms of Scalar Compares `vcomis*`/`vucomis*` (P8 follow-up)

- **Starting point**: fifth B5 slice. `temp/gs/probe_b5c.py` asked five questions of four mnemonics: three widths, whether decorators can attach, where SAE is written, memory width, and W bit.
- **Four rows added this batch** (forms 1790→1794, mnemonics still 909): `vcomiss`/`vucomiss` (`EVEX.LIG.NM.SAE.NP.0F:2F`, `2E`, tuple `T4`) and `vcomisd`/`vucomisd` (`EVEX.W.LIG.NM.SAE.66.0F:2F`, `2E`, tuple `T8`).
- **Four measured conclusions**:
  1. Results go to EFLAGS, so there is no mask, but `{sae}` is newly available. Note the permission kind is **SAE, not ER**: `{sae}` is accepted while `{rn-sae}`/`{rz-sae}` are always rejected.
  2. **`{sae}` requires a register source**: `vcomisd xmm16, [rax+8], {sae}` is rejected by NASM. Consistent with B4's "rounding/SAE needs a register source", not a family exception.
  3. **Scalar LIG**: P2's LL is always `00`, and the xmm tier is not AVX-512VL-gated — `vcomiss xmm16, xmm2` encodes under `cpu avx512f`.
  4. Memory width must match the mnemonic's element width (ss accepts only `dword`, sd only `qword`), with no broadcast; low-numbered registers with no decorator still take VEX with unchanged bytes.
- **One narrowing of the permission model**: previously `NM` meant "accepts no decorator at all", combining mask and rounding into one switch; VCOMISS is exactly "no mask but `{sae}` allowed", so the two cannot be combined. `NM` is narrowed to **mask and broadcast only**, with rounding/SAE still declared separately by `ER`/`SAE` (remove the `rc` item from `f->nomask` check in `lang_asm.c`). All 19 existing `NM` rows have no `ER`/`SAE` marking, so behavior is unchanged. This is the slice's only C-side change: the data-driven permission table has no way to express "two switches were conflated" and must be split.
- **Tests**: 82 new checks (41 cases = 26 positive + 15 negative). Positives include VEX fallback bytes, high registers, T4/T8 disp8 compression and disp32 fallback, trailing standalone `{sae}`, and equivalent destination-attached spelling; negatives include both mask spellings, broadcast, ER-family rounding, ymm/zmm, memory width, argument count, and cpu gating. `test_lang_asm` 4418 → 4500; NASM cross-check 46 cases, 0 differences.
- **Still missing**: none (all seven B5 slices are now complete). Replacing the predicate with an opcode extension is a different family, `VPCMP*` (`1F`/`3F` of `0F3A`), not on B5's list.

### 2026-11-16: B5 k-Destination Compare Forms (P8 follow-up, seventh slice)

- **Starting point**: the seventh and final B5 slice. `temp/gs/probe_b5k.py` asked five questions of four mnemonics: destination register class, write mask and zeroing, `{sae}` width and position, broadcast, and predicate range.
- **Six rows added this batch** (forms 1812→1818, mnemonics still 909). Four mnemonics get one or two rows each: `vcmpps` (`k,vzx,vzx/mvzx,imm8` + `k,vzx,m32bcst,imm8`), `vcmppd` (same two rows, `W` + `m64bcst`), `vcmpss` (`k,xmm,xmm/m32,imm8`, `LIG`), and `vcmpsd` (`k,xmm,xmm/m64,imm8`, `W`+`LIG`).
- **Six measured conclusions**:
  1. **Distinction from VEX forms relies on destination type**: the EVEX destination must be a mask register and the VEX destination xmm/ymm, so both forms of one mnemonic coexist without ambiguity — unlike the shuffle/broadcast slice, no LL or operand-width distinction is needed. Row order does not affect matching (VEX rows still first, consistent with actual byte selection).
  2. **`{k2}` is a merging mask and `{z}` is always rejected**: `vcmpps k1{k2}{z}, zmm2,
     zmm3, 0` is rejected on both sides (NASM: `unsupported mode decorator`). This matches the existing judgment that "mask destinations cannot be zeroed"; `lang_asm.c` already had a `{z}` check for `reg->width == 0`, and this slice is the first real use of it.
  3. **The predicate is still `imm8` (low five bits significant), not an opcode extension**: `0F:C2` is unchanged, bits 5–7 are reserved but unchecked by both NASM and this implementation (`vcmpps k1, zmm2, zmm3, 255` is accepted). The previous document's statement "predicate replaced by opcode extension" was wrong and is corrected; the family that switches to opcode extension is `VPCMP*`.
  4. **Packed has broadcast, scalar does not**: ps→`m32bcst` (tuple `T4`, `[rax+64]{1to16}` → `10`), pd→`m64bcst` (`T8` → `08`); `vcmpss`/`vcmpsd` with `{1to1}`/`{1to4}` are rejected on both sides. Full vectors take `T*` by 64/32/16, so `[rax+64]` lands at disp8=1 in all three widths (not the same tuple).
  5. **`{sae}` only works on 512-bit packed forms and `.LIG.` scalars, and requires a register source**: the existing rule "reject rounding when `!lig && l != 2`" covers it with no new criterion; broadcast and SAE compete for EVEX.b, so `{sae}` with broadcast/memory is always rejected.
  6. **NASM writes `{sae}` before imm8** (`vcmpps k1, zmm2, zmm3, {sae},
     0`). This is the slice's only C-side change: `extract_tail_decorator` originally recognized only the "last segment" as a standalone decorator group and would treat this spelling as a fifth operand and report `too many operands`. Changed to find the first segment starting with `{` in order, remove it, and move remaining operands forward; also add a check reporting a duplicate when a second standalone decorator group appears. The function is renamed to "standalone decorator group" in comments, and its parameter type changes from `const Slice *` to `Slice *` (in-place shifting needed).
- **Verification**: NASM 3.02 cross-check 101 cases, 0 differences (66 positive, 25 both-reject, 7 cpu-gating one-sided, three Tatum-syntax-superset one-sided); `test_lang_asm` 4668→4858. The first six B5 slices, this slice's own regressions, B4 105, C3 73, and B2.5 76 all 0 differences — the parser relaxation changed **no** existing case's bytes.

### 2026-11-15: B5 `vpmovsx/zx` Half-Width Source Extending Moves (P8 follow-up)

- **Starting point**: fourth B5 slice. `temp/gs/probe_b5x.py` asked three questions of 12 mnemonics: whether EVEX exists at all three widths, whether masks can be attached to the destination, and how wide the source register should be.
- **36 rows added this batch** (forms 1754→1790, mnemonics 906→909): `vpmov{s,z}xbw/bd/bq/
  wd/wq/dq`, three widths each. The shape is regular — **the source is half the destination element width**, so for 128/256/512 the source registers are `xmm/xmm/ymm` (bw, wd, dq families) or `xmm/xmm/xmm` (bd, bq, wq families). Writing "full width to full width" is always rejected (`vpmovsxbw zmm1, zmm2` → NASM `invalid combination of opcode and
  operands`).
- **Three measured conclusions**:
  1. **No broadcast**. The source element width differs from the destination, so broadcasting one element cannot fill the destination, and SDM gives no `m32bcst`/`m64bcst` form; `vpmovsxbw zmm1, qword [rax]{1to8}` is rejected on both sides. This contradicts the intuition that "every EVEX form with a memory source should have broadcast".
  2. **Tuples follow source element width, not destination width**: bw/wd/dq families `T8/T16/T32`, bd/wq `T4/T8/T16`, bq `T2/T4/T8`. The same `[rax+64]` therefore lands at different disp8 values (`0x02` for bw, `0x04` for bd, `0x08` for bq); using destination width gets all of them wrong.
  3. **ISA membership cannot be inferred by "same family, same permission"**. Per SDM's CPUID column, only `VPMOVSXBW`/`VPMOVZXBW` require **AVX512BW**, while the other ten (including `VPMOVSXWD`/`VPMOVZXWD` and `VPMOVSXDQ`, which look "more BW") require only **AVX512F**. The usable explanation is **destination element granularity**, not source granularity: producing word destinations needs BW's word element support, while producing dword/qword belongs to F's base granularity.
- **How to write the gating assertion**: the `cpu` directive goes through `cpu_isa_lookup` and also recognizes feature names, and `avx512bw`'s mask is cumulative (includes `avx512f`). So a probe with "F but no BW" is written `cpu avx512f`: `vpmovsxbw` should be rejected and `vpmovzxwd` accepted, pinning conclusion 3; under `cpu avx512bw`, `vpmovsxbd` should be accepted, verifying the cumulative relationship.
- **Tests**: 132 new checks (66 cases = 54 positive + 12 negative, covering three-width register sources, masks, disp8 for six tuple scales, disp32 fallback, high registers, source-width mismatch, broadcast negatives, memory-width negatives, cpu gating). `test_lang_asm` 4286 → 4418; NASM cross-check 141 cases all consistent (shuffle/unpack 87, packed integer 71, moves 85, B4 105, C3 73, B2.5 76 regressions all green).
- **Still missing**: compares (`vcmpps/pd`'s EVEX is a new k-destination form, not an isomorphic extension like this slice) and scalar conversions (`vcvt*2si`, `vcvtss2sd`/`vcvtsd2ss`). The list is in roadmap B5.

### 2026-11-15: B5 Shuffle/Unpack EVEX Forms and dword Variable Shifts (P8 follow-up)

- **Starting point**: third B5 slice. `temp/gs/probe_b5s.py` first probed each mnemonic on four questions ("512-bit / mask / broadcast / imm8 and register-control two forms"), and `temp/gs/probe_b5v.py` added the three dword variable shifts (`vpsllvd`/`vpsrlvd`/`vpsravd`).
- **46 rows added this batch** (forms 1708→1754, mnemonics 906→909): `vpshufd/hw/lw`, `vpslldq/rldq`, `vpsrad` (imm8), `vpermilps/pd` (both imm8 and register-control forms), `vshufps/pd`, `vunpcklps/hps/lpd/hpd`, plus newly registered `vpsllvd`/`vpsrlvd`/`vpsravd` (VEX 128/256 + EVEX + broadcast).
- **Four measured conclusions**:
  1. `vpslldq`/`vpsrldq` EVEX forms have **no mask** (whole-vector byte shifts cannot be element-masked), so data rows must be `NDD.NM`. Omitting `NDD` lets the destination register fall outside ModRM.reg semantics and encodes `vvvv=0` bytes (measured this round as `62 f1 7d` vs NASM's `62 f1 75`).
  2. **"broadcast not permitted" is sometimes a false alarm**: probing `vshufps zmm1,
     zmm2, dword [rax]{1to16}` (missing imm8) and `vpshufd zmm1, zmm2, dword [rax]{1to16}` gets both rejected, but after adding the trailing imm8 both are legal.
     Broadcast probes must be written with the **real operand count**, or "has broadcast" is misjudged as "no broadcast". The corrected matrix: `vpshufd` has `m32bcst`, `vpshufhw/lw` (word operations) **do not**, and `vshufps/pd`, `vpermilps/pd`, `vunpcklps/hps/lpd/hpd` all do.
  3. **Immediate-shift forms allow memory and broadcast**: SDM writes `EVEX.NDD.512.66.0F.W0 72 /4 ib VPSRAD zmm1{k1}{z},
     zmm2/m512/m32bcst, imm8` (Op/En FVI). Previously B1.2 registered only the register-form EVEX row, so `vpslld zmm, [mem], 4` was wrongly rejected. This batch completes memory + broadcast for all 13 immediate forms of `vpsll/rl/ra` and `vprol/r` (word forms have no broadcast).
  4. **Broadcast rows in NDD shape are three operands**: `vzx,m32bcst,imm8`; writing `vzx,vzx,m32bcst,imm8` is silently skipped for operand-count mismatch (appearing in cross-check as "NASM accepts, we reject"). NDS shapes (`vshufps`, `vpternlogd`, `valignd`) are four-operand.
- **Tuples and W**: full vector `TFV`; broadcast `m32bcst`→`T4` and `m64bcst`→`T8`; the pd family (`vshufpd`, `vunpcklpd/hpd`, `vpermilpd`) uses **W1** (VEX version ignores W), ps family W0.
- **Tests**: 84 new checks (32 positive + 10 negative, covering both imm8/register-control forms, mask/zero merging, broadcast matrix, disp8 compression, high registers, `vpslldq` mask negative, word-broadcast negative, element-width mismatch, cpu gating). `test_lang_asm` 4202 → 4286; NASM cross-check 87 cases all consistent (B5 packed integer 71, moves 85, B4 105, C3 73, B2.5 76 regressions also green).
- **Still missing**: `vpmovsx/zx` 12 rows, compares (`vcmpps`'s EVEX is a new k-destination form), and scalar conversions (`vcvt*2si`). The list is in roadmap B5.

### 2026-11-15: B5 Packed-Integer EVEX Forms (P8 follow-up)

- **Starting point**: second slice after the moves slice. `temp/gs/probe_b5i.py` asked NASM for each of 16 mnemonics whether 512/256/128 EVEX forms exist and tried broadcast, yielding three tiers: F-class dword broadcast (`vpabsd`, `vpmulld`, `vpmaxsd/ud`, `vpminsd/ud`), W1-class qword broadcast (`vpmuldq`, `vpmuludq`, `vpsubq`), and BW-class **no broadcast** (`vpabsb/w`, `vpmaddwd`, `vpmullw/hw/huw`, `vpsadbw`).
- **24 rows added this batch** (forms 1684→1708, mnemonics still 906): the three-operand shape of all 16 mnemonics is uniformly written `EVEX.NDS.<flags>.0F:xx/r.TFV`, with `m32bcst`/`m64bcst` destination rows added where broadcast is possible; qword broadcast rows carry `W`.
- **Three counterintuitive conclusions**:
  1. `vpsadbw`'s EVEX form has **no mask** — SDM writes `EVEX.512.66.0F.WIG F6 /r VPSADBW zmm1, zmm2, zmm3/m512` with no `{k1}{z}`. The data row must be marked `NM` or it will encode `EVEX.aaa≠0` that hardware rejects. Same-family `vpmullw`/`vpmaddwd` do have masks, so "same family implies same" cannot be inferred.
  2. **BW forms without broadcast require full-width memory operands**: `vpmullw zmm1, zmm2,
     dword [rax+64]` is rejected (`operand size mismatch`); only `m512` or
     `m512bcst` spellings work. This contradicts the "save bytes whenever possible" intuition.
  3. **qword broadcast goes W1 + T8**: `vpmuldq zmm1, zmm2, qword [rax+64]{1to8}` → disp8 `08` (64/8), and dword broadcast `[rax+64]{1to16}` → `10` (64/4). A wrong tuple shifts the disp8 scale by one tier: byte counts mismatch while semantics still "look right".
- **Gating**: `vpabsb/w`, `vpmaddwd`, `vpmullw/hw/huw`, `vpsadbw` marked `avx512bw`; the rest `avx512f`; 128/256 bits are caught by `avx512vl`.
- **Tests**: 92 new checks (36 positive + 10 negative, covering three-width basic shapes, mask/zero merging, broadcast matrix, disp8 scale, high registers, VEX fallback bytes, `vpsadbw` mask negative, full-width memory negative, cpu gating negatives). `test_lang_asm` 4110 → 4202; NASM cross-check 71 cases all consistent (B5 moves 85, B4 105, C3 73, B2.5 76 regressions also green).
- **Still missing**: shuffle/unpack (`vpshufd/hw/lw`, `vpslldq/rldq`, `vpermil*`, `vshuf*`, `vunpck*`), `vpmovsx/zx` 12 rows, compares (`vcmpps`'s EVEX is a new k-destination form), and scalar conversions (`vcvt*2si`). The list is in roadmap B5.

### 2026-11-15: B5 EVEX Forms of Data Movement and Broadcast (P8 follow-up)

- **Starting point**: mnemonics such as `vmovaps` with only VEX rows reported "requires an EVEX form" when using xmm16-31. `temp/gs/vex_only.py` asked NASM about 164 VEX-only mnemonics for same-named EVEX forms at 512 bits and split them into three classes: EVEX exists (add data), EVEX absent (stay VEX-only), and EVEX renamed (`vmovdqa`→`vmovdqa32`, `vpand`→`vpandd`, not added).
- **28 rows added this batch** (forms 1656→1684, mnemonics still 906): `vmovaps/apd/ups/upd` each load + store; `vmovddup/sldup/shdup`; `vmovss/sd` merge/load/store; `vmovd` both directions and `vmovq` three shapes; `vmovntps/pd/dq` stores; `vbroadcastss` (three widths) and `vbroadcastsd` (256/512 only, **no 128-bit form**).
- **Three counterintuitive conclusions** (all measured, not from "should be consistent"):
  1. `vmovaps/ups/apd/upd` EVEX forms have **no broadcast** — `vmovaps zmm1{k2},
     dword [rax]{1to16}` is rejected by NASM ("broadcast not permitted on this
     operand"). Broadcast only goes through dedicated mnemonics such as `vbroadcastss/sd` and `vpbroadcast*`.
  2. `vmovd`/`vmovq`/`vmovnt*` EVEX forms **accept no decorator**, so data rows are marked `NM`; a mask reports "does not accept decorators".
  3. `vmovq xmm, xmm`'s EVEX form is **W1** (`62 e1 fe 08 7e c2`), while the VEX version ignores W and NASM encodes W0 (`c5 fa 7e ca`). Same mnemonic and operand shape, but VEX and EVEX W bits differ — copying the VEX row's W would encode wrong bytes.
- **Tuples**: disp8 of `vmovss/sd`, `vmovd/q`, and `vbroadcast*` compresses by element (dword 4, qword 8; measured `[rax+4]`→`01` and `[rax+64]`→`10`/`08`), registered as `T4`/`T8`; the `vmovaps` family uses `TFV`.
- **Gating**: `vmovss/sd` marked `LIG` (scalar, not VL-gated); the other EVEX rows take automatic width from `vzx`, with xmm/ymm caught by B3's `avx512vl` gating.
- **Tests**: 64 new checks (26 positive + 7 negative, covering unchanged VEX fallback bytes, mask/zero merging, disp8 compression, W1 difference, high registers, minimum broadcast width, VL gating and cpu gating). `test_lang_asm` 4046 → 4110; NASM cross-check 85 cases all consistent (B4 105 and B2.5 76 regressions also green).
- **Still missing**: packed integers (`vpabs*`/`vpmul*`/`vpmax*`), shuffles/unpacks (`vpshuf*`/`vpsll*`/`vshuf*`/`vunpck*`), `vpmovsx/zx`, compares (`vcmpps`/`vcomiss` EVEX are new k-destination forms), and scalar conversions (`vcvt*2si`). They are all on the "VEX-only mnemonic" list and can be added incrementally using this batch's method.

### 2026-11-15: B4 Embedded Rounding/SAE, ER Family, PF Family, Scalar Range (P8)

- **Two permission classes must be declared separately**: `ER` (accepts `{rn,rd,ru,rz}-sae`) and `SAE` (bare `{sae}` only) are not the same. Measured NASM matrix: `vaddps`/`vdivps`/`vsqrtps`/`vscalefps`/`vcvtps2dq`/`vcvtpd2dq`/`vcvtpd2ps`/`vcvtqq2ps`/`vcvtps2qq` accept only mode-bearing rounding; `vmaxps`/`vminps`/`vgetexpps`/`vcvttps2dq`/`vcvttpd2dq`/`vcvtps2pd` accept only bare `{sae}`; `vrangess/sd`, `vrcp14`, `vfpclass`, and `vcmpps` reject both. Generator `EVEX_ROUND = {"ER","SAE"}`, with the mark written in the encoding flags (`EVEX.NDS.NP.ER.0F:58/r.TFV`), not at the tuple tail.
- **Three encoding constraints** uniformly checked by `emit_insn_form`: packed forms can encode a rounding mode only at 512 bits (LL bits are occupied); the source must be a register (EVEX.b is taken by rounding and cannot coexist with broadcast); `.LIG.` scalar forms are exempt from the LL limit.
- **Fallback for decorator position**: previously `rc`/`bcst` attached to non-destination operands were silently dropped (e.g. `vaddps zmm1, zmm2{sae}, zmm3` encoded bytes with no rounding). Now rounding is allowed only on the destination operand and broadcast only on the `ModRM.rm` memory operand; other positions report an error (BUG-008).
- **Standalone trailing decorator**: NASM only accepts the spelling `vaddss xmm1, xmm2, xmm3, {rn-sae}` where the decorator stands alone as an operand (attaching to a register always reports `{{rn-sae}} is not an expected decorator`). `parse_operands` therefore removes the trailing `{...}` slice (`extract_tail_decorator`), permits only rounding/SAE, and attaches it to the destination — validation and encoding take exactly the same path as "attached to destination". The old destination-attached spelling remains and both are equivalent.
- **Data (27 rows)**:
  - Complete AVX512F packed-arithmetic EVEX rows: `vdivps/pd` and `vsqrtps/pd` previously had only VEX rows; `vsubps/pd` and `vmulpd` lacked broadcast rows; `vminps/pd` and `vmaxps/pd` had only VEX rows (including EVEX for scalars `vminss/sd` and `vmaxss/sd`). Mark `ER` on `vaddps/pd`, `vsubps/pd`, `vmulps/pd`, `vdivps/pd`, `vsqrtps/pd` and `SAE` on `vmin`/`vmax`.
  - `vcvtps2dq`/`vcvttps2dq` had only VEX rows; add four rows (including broadcast; the former ER, the latter SAE).
  - AVX512ER 10 rows: six packed mnemonics (`vexp2ps/pd`, `vrcp28ps/pd`, `vrsqrt28ps/pd`, `66.0F38:C8/CA/CC`, W distinguishing ps/pd, `{sae}`) plus four scalars (`vrcp28ss/sd`, `vrsqrt28ss/sd`, `LIG`).
  - AVX512PF 16 rows: one memory operand, `ModRM.reg` is an opcode extension (`/1`/`/2` gather, `/5`/`/6` scatter), `66.0F38:C6` (dps/dpd) / `C7` (qps/qpd), `W` selects dword/qword data, LL always 512. Index widths differ from gather: `dps`→zmm, `dpd`→ymm, `qps`/`qpd`→zmm.
  - `vrangess/sd` two rows (`66.0F3A:51+ib`, DQ); note they are four-operand (trailing imm8), and omitting imm8 makes NASM pass while we report "expects 3 operands".
- **Tests**: 80 new cases (positives cover both ER/SAE classes, packed 512 and scalar, converts, completed EVEX broadcast rows, VRANGES, ER family, PF family's three index widths and disp8×N; negatives cover permission mismatch, width, memory source, decorator position, standalone decorator payload, cpu gating, PF index width and `{z}`). `test_lang_asm` 3966 → 4046; NASM 3.02 cross-check 105 cases all consistent (plus C3 73 and B2.5 76 regressions green). Table scale 906 mnemonics / 1629 → 1656 forms.
- **Known limitations**: VEX-only mnemonics such as `vmovaps` still report "requires an EVEX form"; FMA is unimplemented (its rounding permission system differs from this batch).

### 2026-11-15: C3 Gather/Scatter (VSIB, P8)

- **Data (48 rows / 16 new mnemonics)**: `vgather{dps,dpd,qps,qpd}`, `vpgather{dd,dq,qd,qq}`, `vscatter{dps,dpd,qps,qpd}`, and `vpscatter{dd,dq,qd,qq}`, all `66.0F38`, AVX512F, three rows each (LL follows index width). Gather uses `/r`, scatter `/s` (memory destination in the first operand).
- **Type words**: add `vsibx`/`vsiby`/`vsibz` (memory-only + `F_VSIB`), descriptor gains an `idx_w` field (index register width, 0=non-VSIB), `flags` widens from `unsigned char` to `unsigned short` to hold `F_VSIB=256`, and diagnostic class `E_VSIB` is appended (existing values unchanged).
- **Parsing**: `Operand.vsib`; `parse_mem` uses the new `slice_index_reg` to recognize vector indices; vector registers can only land in index (including baseless `[xmm2]`) and are exempt from the two GPR rules "address registers must be 64-bit" and "rsp/r12 cannot be an index".
- **Encoding**: `emit_evex_modrm` writes index bit4 to `EVEX.V'` for VSIB and requires `vvvv` unused (`form_is_vsib` validates `f->role == 0`); `EVEX.P1` bit2 returns to its fixed-always-1 semantics (remove the old `x4` parameter); VSIB memory skips the width-prefix check (NASM accepts `dword [rax+xmm2]` but ignores it). `{z}` is always rejected on VSIB forms.
- **Paired existing-defect fixes** (VSIB makes them reachable from unreachable):
  1. `regs.dat` gains `xmm16..31`/`ymm16..31` (previously only 0..15, missing the 32 128/256-bit register names of AVX-512).
  2. `match_gpr_desc` rejects VSIB memory — otherwise `mov rax, [ymm0]` would go through the ordinary SIB path and silently encode `[xmm0+disp32]`.
  3. `emit_vex_modrm`/`emit_legacy_modrm` validate that rm vector register numbers are ≤15 (new `check_vec_rm_range`), or bit4 would be dropped.
  4. EVEX fallback for high registers: the matcher skips kind 0/1 forms (`high_skip`) so EVEX forms catch them; on total failure it reports "xmm/ymm 16-31 require an EVEX form". Matches NASM's `vaddps xmm16,xmm1,xmm2` → `62 e1 74 08 58 c2`.
- **Validation rules**: add three vsib words to `MEM_TYPES` (scatter's `/s` first operand must be a memory-encodable type). No new `BC<N>`/`MK` mechanism is needed.
- **Tests**: 52 new cases (41 positive: three-width basic shapes, no base, disp8×N with N=data element bytes, scale, index register 4, rsp base, registers 16..31, high-register EVEX fallback; 11 negative: VL gating, `{z}`, GPR index, missing index, index-width mismatch, source-width mismatch, VSIB leaking to GPR path, no EVEX form). `test_lang_asm` 3862 → 3966; NASM 3.02 cross-check 73 cases all consistent.
- **Known limitations**: mask `{k}` may be omitted (NASM also allows it with `aaa=0`; SDM treats it as illegal, and byte consistency takes priority here); instructions with only VEX forms (such as `vmovaps`) report "requires an EVEX form" with registers 16..31 — adding data is the B series' job.

### 2026-11-15: B2.5 Lower-Half DQ Family and vfpclass Broadcast (P8)

- **Data (54 rows / 7 new mnemonics)**:
  - Source-half-width widening (AVX512DQ, `66.0F:7A/7B/78/79`, W0): `vcvttps2qq`(7A), `vcvtps2qq`(7B), `vcvttps2uqq`(78), `vcvtps2uqq`(79), each with L0 (xmm←m64)/L1 (ymm←m128)/L2 (zmm←m256)
    plus three broadcast tiers.
  - Narrowing (DQ, W1): `vcvtqq2ps` (`NP.0F:5B`) and `vcvtuqq2ps` (`F2.0F:7A`), each with L2 (ymm←m512)/L1 (xmm←m256)/L0 (xmm←m128)
    plus three broadcast tiers; L0/L1 destinations are both xmm, so broadcast rows must be distinguished by `BC2`/`BC4`.
  - Widening (AVX512F, `F3.0F:7A/E6`, W0): `vcvtudq2pd` and `vcvtdq2pd`, each with three widths + memory + three broadcast tiers; `vcvtdq2pd`'s EVEX rows must follow its VEX rows immediately (form-contiguity contract).
  - `vfpclassps` (`EVEX.66.0F3A:66/r+ib`, W0) and `vfpclasspd` (W1): add `{1to4}/{1to8}/{1to16}` and `{1to2}/{1to4}/{1to8}` broadcast rows. A k destination has no vector operand from which to infer width, so previously only the 128-bit form could be encoded.
- **Validation-rule correction**: for half-width conversions the broadcast count equals "source width ÷ element bytes", not vector width, so `enc_insn_db`'s derived check "N × element == 16<<LL" does not hold for these rows (it would reject a valid `{1to4}` and allow an out-of-range `{1to8}`). Changed to skip the derived check when `f->bcst` is nonzero — the count is already fixed at match time by `BC<N>`.
- **Tests**: 32 new cases (each width, `{k}{z}`, disp8 compression, three broadcast tiers, three VL-gating negatives, three broadcast-count negatives), all bytes verified against NASM 3.02 (76 comparisons, 0 differences); `test_lang_asm` 3798 → 3862; suite 215/215.
- **Documentation**: syntax §9.7 coverage updated (FR-31 → implemented); requirements/traceability FR-31 → implemented and removed from the gap table; guide-add-instruction pitfall 11 already covers this class of problem.

### 2026-11-15: B2.5 Half-Width Narrowing Conversions + Broadcast Count in Matching (P8)

- **Form-model change (`BC<N>`)**: narrowing conversions (`vcvttpd2udq` etc., destination half the source width) and `vfpclass` can have the same destination width across two LLs — e.g. `xmm,m64bcst` L0 (`{1to2}`) and L1 (`{1to4}`) have identical operand signatures. Matching takes the first type-compatible row in order, so the later row is unreachable; using render-time broadcast validation as a discriminator also fails (`enc_insn_db` emits as soon as it matches, no backtracking).
- **Approach**: add EVEX flags `BC2/BC4/BC8/BC16` → `InsnForm.bcst`, used as an extra condition in the matching loop (the N of `{1toN}` must equal `f->bcst`); LL remains explicitly declared per row (`L0`/`L1`/`L2`) with no derivation — the "derive LL from broadcast count" approach was tried first and made `vcvtpd2ps xmm1,[rax]{1to8}` derive L2, whose destination must be ymm, a false acceptance, so it was abandoned.
- **Generator validation**: `BC<N>` participates in operand signatures (BC2 and BC4 with the same signature are no longer judged duplicates); a mnemonic may not contain both a `BC<N>` row and an unconstrained broadcast row (the latter shadows the former, so it errors); `BC<N>` is EVEX-only and at most one per form.
- **Diagnostics**: when the type matches but the broadcast count does not, the `bcst_mismatch` branch reports `invalid broadcast count '{1toN}' for '<mn>'`, taking priority over the generic "operand type mismatch" — otherwise the user sees "operand must be xmm or memory" when it *is* memory, which is highly misleading.
- **Data (narrowing family, 5 mnemonics, 25 rows)**: `vcvttpd2udq`/`vcvtpd2udq` (`0F:78/79`, W1, NP), `vcvttpd2dq`/`vcvtpd2dq` (`0F:E6`, W1, pp=66/F2), and `vcvtpd2ps` (`0F:5A`, W1, pp=66), each with L2/L1/L0 rows + memory + three broadcast rows; `vcvtpd2ps` previously had only L2 and L0 and lacked L1.
- **Fix in passing**: the VEX narrowing rows of `vcvtpd2ps`/`vcvtpd2dq`/`vcvttpd2dq` were written `xmm,mvx` (L1), which defaulted a memory source with no width prefix to 256 bits while NASM gives 128 bits (`c5 f9 5a 48 20` vs Tatum's `c5 fd 5a 48 20`) — silently wrong bytes. Changed to `xmm,xmm/m128` first and `xmm,ymm/m256` second, with the existing unit case `vcvtpd2ps xmm0, [rax]` expectation corrected accordingly.
- **Tests**: 24 new cases (all shapes at three widths, memory disp8 compression, three broadcast tiers, two broadcast-count negatives, VL-gating negative, VEX fallback, zmm-destination negative), all bytes verified against NASM 3.02; `test_lang_asm` 3754 → 3798; suite 215/215.
- **Documentation**: `insns.dat` header gains `BC<N>`; `guide-add-instruction` gains the flag row and pitfall 11; syntax §9.7 coverage updated; requirements/traceability FR-31 → partial.

### 2026-11-15: B3 AVX-512VL Gating (P8)

- **Problem**: `InsnForm.feat` is registered per data row, while one EVEX row (such as `vaddps vzx,vzx,vzx/mvzx EVEX...TFV avx512f`) covers xmm/ymm/zmm widths simultaneously. The hardware rule is "EVEX forms with vector length below 512 bits require AVX512VL", which row-level feat cannot express, so `cpu avx512f` incorrectly accepted `vaddps xmm1{k1}, xmm2, xmm3` (a real entry point for RISK-01).
- **New `InsnForm.lig`**: marks scalar forms (LL ignored). The generator adds EVEX flag `LIG` → `InsnForm.lig = 1` (LL always 0 when encoding); `LIG` is mutually exclusive with `L0`/`L1`/`L2` and only allowed on EVEX rows.
- **Data**: ten scalar EVEX rows (vaddss/vaddsd/vsubss/vsubsd/vmulss/vmulsd/vdivss/vdivsd/vsqrtss/vsqrtsd) changed from `.L0.` to `.LIG.`. Per Intel SDM's CPUID table, these scalar forms belong only to AVX512F and do not need AVX512VL — gating them all would wrongly reject valid input.
- **Code**: `enc_insn_db` adds one check after per-form `cpu_allows` — when `kind == 6 && !lig && form_ll(...) < 2`, additionally require `CPU_FEAT_AVX512VL`. The existing LL derivation in `emit_insn_form` is extracted into `form_ll()` so emission and gating share it and cannot drift.
- **Unaffected paths**: inputs with no decorator and a VEX equivalent (`vaddps
  xmm1, xmm2, xmm3`) hit the VEX row first by order and do not enter this check; with no declared
  `cpu`, `cpu_allows` is always true, preserving existing behavior.
- **Tests**: 15 new cases (VEX fallback, 512 bits not requiring VL, scalar exemption, five VL negatives, four VL positive byte checks, an `avx512vl`-without-BW negative, and no-cpu exemption); 86 existing cases change `cpu avx512f/dq/bw/cd` to `avx512vl`/`skylake-avx512` — the old spelling described the unrealistic "DQ without VL" target, and the new one matches hardware. All bytes re-verified against NASM 3.02. `test_lang_asm` 3670 → 3754 checks; full suite 215/215 Debug/Release.
- **Documentation**: `syntax-v0.1.md` §9.7 adds the AVX-512VL rule and two exceptions and removes this gap.

### 2026-11-11: B2.1–B2.4 AVX-512BW/DQ Data Batches (P8)

- **B2.1 BW integer arithmetic/compare/pack**: 47 EVEX.NDS forms (TFV tuples; of which `vpackssdw`/`vpackusdw` and `vpunpckl/h dq/qdq` additionally include m32bcst/T4 and m64bcst/T8 broadcast forms) — `vpaddb/w`, `vpsubb/w` plus eight saturating variants, `vpavgb/w`, k-destination `vpcmpeqb/w`/`vpcmpgtb/w`, `vpmin/max` in ub/sb/uw/sw, `vpunpckl/h bw/wd`, `vpacksswb`/`vpackssdw`/`vpackuswb`/`vpackusdw`, `vpmaddubsw`/`vpmulhrsw`/`vpshufb`; require avx512bw. Cross-checking confirms `vpunpckl/h dq/qdq` belongs to **avx512f** (dword/qword elements) and is not in the BW group.
- **B2.2 BW shifts and mask moves**: six EVEX immediate (NDD) and `xmm/m128` count forms of `vpsllw/vpsrlw/vpsraw` (count width fixed, T16); seven new mnemonics `vpsllvw/vpsrlvw/vpsravw` (W1, TFV) and `vpmovm2b/w`/`vpmovb2m/w2m` (opcodes 28/29, W0/W1, NM).
- **B2.3 DQ bitwise logic/classification/extract-insert/range**: two EVEX forms each of `vand/vandn/vor/vxor` in ps/pd (ps W0/NP, pd W1/66, all requiring avx512dq); 12 rows total with `vpmullq`, `vfpclassps/pd`, `vextractf64x2`/`vinsertf64x2`, and `vrangeps/pd` (packed forms). `vextract/
  insert f64x2` uses the T16 tuple (NASM's `t2` is 16 bytes, not Tatum's T2=×2). The two `vfpclass` broadcast forms are not registered because a k destination has no vector operand to infer width from; plain memory sources encode as 128-bit (LL=0). EVEX forms of `vandps` etc. belong to DQ, not F, as planned.
- **B2.4 DQ full-width W1 conversions**: two rows each (register/memory TFV + m64bcst/T8) of `vcvttpd2qq`/`vcvttpd2uqq`/`vcvtpd2qq`/`vcvtpd2uqq`/`vcvtqq2pd`/`vcvtuqq2pd`. Half-width destination conversions (`vcvttpd2udq` etc.) are deferred per correctness-first because an xmm destination cannot distinguish L0/L1 memory widths.
- **Review-driven extra tests**: add six broadcast rows for `vpackssdw`/`vpackusdw` and `vpunpckl/h dq/qdq` (m32bcst/T4, m64bcst/T8); add direct positives for previously uncovered broadcast rows, T8 disp8 boundaries, and count-memory LL2 coverage. Forms 1362→1462, mnemonics 833→853.
- **Tests**: 52+25+33+16=126 positives and 12+14+18+10=54 negatives; review extras add 28 positives + 7 negatives. All positive expected bytes double-checked against local NASM 3.02 and iced-x86 1.22.0 (xmm/ymm/zmm, disp8 ±N and N±1 boundaries, broadcast, mask/zero merging). `test_lang_asm` finally 3726 checks; full suite Debug/Release 214/214. `check_insn_tables.py` passes.
   insert f64x2` uses the T16 tuple (NASM's `t2` is 16 bytes, not Tatum's T2=×2). `vfpclass`'s two broadcast forms are not registered because a k destination has no vector operand to infer width from; plain memory sources encode as 128-bit (LL=0). EVEX forms of `vandps` etc. belong to DQ, not F, as planned.

### 2026-11-11: B1.7 Mask↔Vector Moves (P8)

- **Capability**: the EVEX emission path supports k in ModRM.rm (`vpmovm2*`'s k source) and in ModRM.reg (`vpmov*2m`'s k destination); k0..k7 encode directly into the 3-bit rm/reg fields, with P0's B3/B4 and R3/R4 retaining the "unextended" reserved values. `emit_evex_modrm` gains a `kreg_rm` check (reusing the VEX path's "requires a mask register" message).
- **New form flag `NM`**: VPMOVM2*/VPMOV*2M accept no decorators (EVEX.aaa and other fields must stay reserved; NASM rejects and iced-x86 treats nonzero aaa as invalid). The generator adds EVEX flag `NM` → `InsnForm.nomask`, and at emission any `{k}`/`{z}`/`{1toN}`/rounding decorator reports "instruction 'x' does not accept decorators"; `NM` is EVEX-only (using it on a VEX row is an error).
- **Data**: four rows — `vpmovm2d`/`vpmovm2q` (`vzx,k`, opcode 38) and `vpmovd2m`/`vpmovq2m` (`k,vzx`, opcode 39); F3.0F38, D→W0 and Q→W1; LL follows vector operand width (xmm/ymm/zmm); requires avx512dq. Forms 1358→1362, mnemonics 829→833, type words still 57.
- **xmm/ymm gating**: both families' xmm/ymm forms additionally need avx512vl on real hardware; this batch registers avx512dq uniformly per existing convention, leaving VL gating to B3.
- **Tests**: 14 positives + 11 negatives (failure confirmed first); all 14 positive forms' expected bytes double-checked against local NASM 3.02 and iced-x86 1.22.0 (covering xmm/ymm/zmm, zmm16/zmm31, and k0..k7); negatives cover extension gating, operand kind/count, no memory forms, and decorator rejection. `test_lang_asm` 3246→3296 checks; full suite Debug/Release 214/214.
- **Documentation**: `syntax-v0.1.md` §9.6/§9.7 and `high-level-design.md` synchronized.
- **Follow-up**: B2 adds `vpmovm2b/w` and `vpmovb2m/w2m` (avx512bw).

### 2026-11-11: C1 Mask Register Instructions (P8)

- **Encoding-fact correction**: mask instructions (KAND/KMOV/KSHIFT etc.) actually use **VEX** encoding, not EVEX (`VEX.L1`/`VEX.L0`; B/W/D/Q distinguished by pp and W, KMOV's k↔GPR forms use F2). The plan's "EVEX mask forms" premise is false and this batch does not touch the EVEX emission path; EVEX k in the ModRM.rm position (needed by B1.7's `vpmovm2*`/`vpmov*2m`) is left to B1.7.
- **Capability**: the `k` type word is opened to ModRM.reg, ModRM.rm, and a VEX.vvvv source; `emit_vex_modrm` gains `kreg_rm` validation and encoding; the generator's `RM_TYPES` allows k; a new diagnostic class `E_KREG` ("operand N of 'x' must be a mask register") is added, and `k`'s descriptor err_kind/err_width changes from E_VEC3 to E_KREG.
- **Data**: 67 rows — `kmovb/w/d/q` with five forms each (k↔k, k↔m8/m16/m32/m64 in both directions, k↔r32/r64 in both directions), `kand*`/`kandn*`/`kor*`/`kxor*`/`kxnor*`/`kadd*`/`knot*`/`kshiftl*`/`kshiftr*` in b/w/d/q, `kunpckbw`/`kunpckwd`/`kunpckdq`, and `ktest*`/`kortest*` in b/w/d/q. Forms 1291→1358, mnemonics 778→829, type words still 57.
- **Extension gating**: KMOV/KAND/KOR/KXOR/KXNOR/KNOT/KSHIFT/KORTEST B→avx512dq, W→avx512f, D/Q→avx512bw; KADD and KTEST B/W→avx512dq, D/Q→avx512bw; KUNPCKBW→avx512f and KUNPCKWD/DQ→avx512bw.
- **Tests**: 89 positives + 25 negatives (failure confirmed first); all 67 forms' expected bytes double-checked against local NASM 3.02 and iced-x86 1.22.0 (covering k0/k7, high GPRs r8/r12/r13, negative disp8, omitted width prefixes); negatives cover extension gating, width/kind mismatch, decorator/broadcast rejection, and k as an address register. `test_lang_asm` 3018→3246 checks; full suite Debug/Release 214/214.
- **Leftover/follow-up**: B1.7 needs the EVEX k-rm position and will implement it; EVEX vvvv is still limited to vector registers (no current EVEX instruction needs k in vvvv).

### 2026-11-11: C2 Tuple/Memory-Destination Type Words + B1.1/B1.4 (P8)

- **C2 tuples**: register literal tuples as needed by B1.1/B1.4 rather than introducing named tuples that vary with L — NASM's QV/HV/OV/T1S all have N determinable per row in these forms (narrowing stores split rows by source width, compress/expand T1S is the element width T4/T8), so writing `T4/T8/T16/T32` is precise; only `T2` is newly added (OV's xmm→mem16, disp8×2). The planned EW tuple does not apply to `vmovdqu*` per NASM measurement (its memory forms use the FVM full-vector tuple, i.e. existing TFV), so it is not registered.
- **C2 memory-destination type word**: add `m256` (57 type words); a `/s` store destination can sit in ModRM.rm and `MEM_TYPES` validation now also accepts fixed vector registers (`xmm`/`ymm`/`zmm`), so narrowing stores share one row for register and memory destinations. Mask `{k}` is now allowed on a store form's destination (rm); `{z}` on a memory destination is explicitly rejected (matching NASM). Ten scalar EVEX rows gain T1S tuples (ss→T4, sd→T8), where disp8 had previously always used disp32.
- **B1.1 data**: 12 rows — load/store forms (TFV) of `vmovdqa32`/`vmovdqa64` (W1) and `vmovdqu16` (avx512bw)/`vmovdqu64` (W1); memory sources of `vpbroadcastd`/`vpbroadcastq` (T4/T8), plus xmm register sources and r32/r64 sources (opcode 7C).
- **B1.4 data**: four compress/expand rows (ps T4, pd T8, destination/source may be register or memory); 18 narrowing-store mnemonics with six rows each (three source widths × register/memory destination): `vpmovdb`/`vpmovdw`/`vpmovqb`/`vpmovqd`/`vpmovqw`/`vpmovwb` and the `vpmovs*`/`vpmovus*` saturating variants, with destination memory width narrowing with the source (QV/HV/OV). Total forms 1167→1291, mnemonics 750→778.
- **Tests**: 51 positives + 9 negatives (failure confirmed first; double-checked byte-for-byte against local NASM 3.02 and iced-x86 across 69 cross cases), covering three widths, disp8 boundaries (including non-multiples of N for T2/T4/T8/T16/T32), masked stores, register/memory destinations, `{z}` and mask-position errors, and cpu gating; `test_lang_asm` 2898→3018 checks; full suite Debug/Release 214/214.
- **Leftover/follow-up**: EVEX forms of `vpmovsx`/`vpmovzx` and the B2/B3 families are not in this batch; xmm/ymm EVEX forms are still not gated by `avx512vl` (B3 will handle uniformly); fixed-element-count tuples such as T1S4/T1S8 will be registered if B2 conversions need them.
- **Documentation**: `syntax-v0.1.md` §§9.6/9.7 and the §9.3 decorator description synchronized; this record archived.

### 2026-11-10: B1.5/B1.6 AVX-512 Arithmetic Extensions and CD Count/Conflict Detection (P8)

- **Data**: B1.5 adds 24 rows (EVEX.NDS three-operand forms of `vscalefps/pd`; two-operand forms of `vgetexpps/pd`, `vrcp14ps/pd`, `vrsqrt14ps/pd` with vvvv reserved; `vgetmantps/pd` two-operand + imm8; `valignd/q` NDS + imm8; qword forms W1, all including `m32bcst`/`m64bcst` broadcast forms, requiring avx512f). B1.6 adds eight rows (`vplzcntd/q` and `vpconflictd/q` two-operand, qword W1, with broadcast forms, requiring avx512cd — the first user of the `avx512cd` key). Both batches are pure data: full-vector TFV tuples plus broadcast T4/T8, no new type words. Total forms 1135→1167 and mnemonics 734→750.
- **Tests**: B1.5 18 positives + 6 negatives, B1.6 10 positives + 4 negatives (all failure-confirmed first; double-checked against local NASM 3.02 and iced-x86, covering xmm/ymm/zmm widths, disp8×32/64 boundaries, `{1to4}`/`{1to8}`/`{1to16}` broadcasts, two-operand vvvv reserved, and error paths: missing imm8, imm8 out of range, broadcast N mismatch, cpu gating with avx512cd alone, and operand count); `test_lang_asm` 2822→2898 checks; full suite Debug/Release 204/204.
- **Commit approach**: B1.5 and B1.6 are combined into one commit (data rows and generated headers are interleaved; splitting would need two temporary rollbacks and regenerations, costing more than the benefit; the message explicitly names both sub-batches).

### 2026-11-10: B1.3 AVX-512 Ternary Logic and Shuffles (P8)

- **Data**: 52 new rows (`vpternlogd`/`vpternlogq` EVEX.NDS+imm8 forms, W0/W1; `vshufi32x4`/`vshufi64x2` ymm/zmm only, NDS+imm8; EVEX variable-count NDS forms of `vpermd`/`vpermq`/`vpermps`/`vpermpd` (ymm/zmm only) and imm8 forms of `vpermq`/`vpermpd`; EVEX.NDS forms of `vpermi2d/q/ps/pd` and `vpermt2d/q/ps/pd`; all with `m32bcst`/`m64bcst` broadcast forms), requiring avx512f; qword forms W1. Memory operands all use the full-vector tuple (TFV), with broadcast compressed by element width (T4/T8); no new type words or tuples. Total forms 1083→1135, mnemonics 722→734.
- **Row order**: ymm EVEX forms of `vpermd`/`vpermps`/`vpermq`(imm8)/`vpermpd`(imm8) coexist with existing VEX forms with the same signature (A2 kind exception), VEX rows first — no decorator hits VEX and a decorator hits EVEX (cross-validation covers both paths).
- **Tests**: 31 positives + 8 negatives (failure confirmed first; all double-checked against local NASM 3.02 and iced-x86, covering xmm/ymm/zmm widths, positive/negative disp8×16/32/64 boundaries, `{1to8}`/`{1to16}` broadcasts, automatic VEX/EVEX selection, and error paths: missing imm8, imm8 out of range, no xmm form, broadcast N mismatch, cpu gating, and operand count); `test_lang_asm` 2744→2822 checks; full suite Debug/Release 204/204.
- **Known gap (left to B3)**: xmm/ymm EVEX forms are still not gated by avx512vl (following B1.2's convention, vzx rows register only avx512f); NASM cross-checking assembles xmm/ymm EVEX forms with `cpu avx512vl` and the bytes match Tatum.

### 2026-11-10: B1.2 AVX-512 Shifts and Rotates (P8)

- **Data**: 21 new rows (EVEX.NDD.W imm8 forms of `vpsllq`/`vpsrlq`/`vpsraq`; EVEX.NDS forms of `vpsllvq`/`vpsrlvq`/`vpsravq` and `vprolvd`/`vprorvd`/`vprolvq`/`vprorvq` with `m32bcst`/`m64bcst` broadcast forms; EVEX.NDD imm8 forms of `vprold`/`vprord`/`vprolq`/`vprorq`), all requiring avx512f; total forms 1062→1083, mnemonics 710→722.
- **Existing bug fixed**: when decorators filtered out all non-EVEX forms of the same count and no matching EVEX form existed (e.g. `vpsllq xmm0, xmm1{k1}, xmm2`), `expect_nops` silently returned true because got==want — the statement emitted no error and zero bytes. It now reports `decorator is only valid on EVEX forms...`.
- **Tests**: 24 positives + 6 negatives (failure confirmed first; all double-checked against local NASM 2.16+ and iced-x86, covering xmm/ymm/zmm widths, disp8×64 boundary, `{1to8}`/`{1to16}` broadcasts, automatic VEX/EVEX selection, and decorator error paths); `test_lang_asm` 2721→2744 checks; full suite 204/204.

### 2026-11-10: D9 `insns.dat` Header Guide to "Scope of Changes for New Instructions"

- Add a change-scope section to `insns.dat`'s header, written by the three-layer boundary: 1 pure data changes only `insns.dat` + regeneration; 2 a new type word changes only the `TYPE_WORDS` vocabulary (zero C source edits); 3 a new encoding kind changes the generator kind + a `lang_asm.c` emission function; register classes are independent of the three layers (only `regs.dat`).
- Correct stale statements in sections 2 and 3 of this document in passing (encoding specs 6→7 classes, type words 48→56, layer-2 scope per B5 closeout, forms 1005→1062, mnemonics 702→710, lookup linear→binary).
- Pure comment/documentation change: regenerated artifacts byte-identical; `check_insn_tables.py` passes.

### 2026-11-10: C8 Fourth Batch (Scalar EVEX and Embedded Rounding/SAE)

- **Embedded rounding/SAE**: `{rn-sae}`/`{rd-sae}`/`{ru-sae}`/`{rz-sae}`/`{sae}` decorators (on the destination operand; Tatum's syntax equivalent to NASM's standalone trailing decorator); `Operand.rc` (1..4=RC value, 5=sae); encoded in EVEX.b=1 and LL bits (rn=00..rz=11, sae=00); scalar-only (`l==0`) forms and mutually exclusive with broadcast. `parse_decorators` refactored to multi-token decorators (`rn-sae` is lexically IDENT '-' IDENT three tokens and recognized by concatenated text).
- **Scalar EVEX rows** (10 rows, L0 forced): vaddss/vaddsd/vsubss/vsubsd/vmulss/vmulsd/vdivss/vdivsd/vsqrtss/vsqrtsd — same signatures coexist with VEX rows (A2 kind exception), decorators (including rounding) force EVEX. Cross-validation found sd-family EVEX is W1 (five rows gain the W flag).
- **Tests**: 16 new unit cases (four rounding modes, sae, mask/zero merging combinations, memory forms; all checked against NASM/iced plus four error paths), `test_lang_asm` 2648 → 2680 checks; full suite 199/199.
- **Documentation**: `syntax-v0.1.md` (SAE decorators, scalar EVEX forms); this record archived.

### 2026-11-10: C8 Third Batch (Broadcast `{1toN}`, W1 Fix)

- **Broadcast `{1toN}`**: new type words `m32bcst`/`m64bcst` (`F_BCST` flag: broadcast words and `{1toN}` decorators are mutually prerequisite — plain memory does not match a broadcast word and decorated memory does not match a plain vector word); `Operand.bcst` records N; EVEX emission gains the b bit (P2 bit4); N × element byte count must equal the form's vector width (128/256/512 → 1to4/8/16 etc.) or it errors; disp8 compresses by element size (literal tuples T4/T8). The lexer gains whole-token scanning for `1to16` (1toN starts with a digit, which the old implementation rejected as "number followed by identifier"). Seven new rows (broadcast forms of vaddps/vaddpd/vmulps/vpaddd/vpaddq/vpandd/vpcmpeqd).
- **W1 fix**: cross-validation found batch 1's EVEX pd/q forms lacked the W flag (vaddpd/vsubpd/vmulpd fixed; vpaddq's EVEX rows were missing entirely and were added).
- **Tests**: 18 new unit cases (all broadcasts checked against NASM/iced plus four error paths: N mismatch, broadcast word without decorator, wrong decorator position, element mismatch), `test_lang_asm` 2612 → 2648 checks; full suite 199/199.
- **Documentation**: `syntax-v0.1.md` gains `{1toN}` syntax and broadcast tuple rules; this record archived.

### 2026-11-10: C8 Second Batch (Mask Destinations, Conversions, TFV Tuple)

- **Mask-destination forms**: new type word `k` (K_KREG match class: a width-0 special register, k0..k7, ineligible for ModRM.rm/vvvv); the k destinations of compare/test instructions (vpcmpeqd/vpcmpeqq/vpcmpgtd/vpcmpgtq/vptestmd/vptestmq) encode in ModRM.reg with write mask `{kN}` in aaa; k destinations and `{z}` are mutually exclusive (consistent with NASM). Eight new rows.
- **TFV full-vector tuple**: fixes a batch-1 hazard — a width-sharing row (vzx) fixed to T64 would compress disp8 by the wrong tuple for xmm/ymm forms (`[rax+64]` mis-encoded as disp8×64). Add the `TFV` suffix (tuple=0xFF), scaled at emission by form width (N=16<<l); all vzx rows change to TFV. Cross-validation includes disp8 compression at all three widths xmm/ymm/zmm.
- **Conversion instructions**: vcvtdq2ps (same-width TFV), vcvtps2pd (source half-width: a T32 512 form plus L0/T8 and L1/T16 128/256 forms), vcvtpd2ps (destination half-width: an L2-forced 512 EVEX.W1 form plus an L0/T16 128 form). Four new rows.
- **A2 rule refinement**: forms with the same signature but different kinds may coexist (VEX and EVEX xmm/ymm conversion forms), with the non-EVEX form first — no decorator takes the earlier form in order and decorators are allowed only on EVEX, making the latter reachable. The validator correctly caught the initial "ambiguous" conflict, and the rule was refined with the semantics.
- **Tests**: 23 new unit cases (all bytes checked against NASM/iced plus four error paths), `test_lang_asm` 2566 → 2612 checks; full suite 199/199.
- **Documentation**: the AVX-512 section of `syntax-v0.1.md` is rewritten (mask destinations, conversions, TFV/tuple rules, automatic VEX/EVEX selection semantics); this record archived.

### 2026-11-10: C8 First Batch of EVEX/AVX-512

- **Registers**: `regs.dat` gains zmm0..31 (width 64) and k0..7 (width 0, ineligible as address registers); register encoding range widened to 0..31.
- **New type words**: `vzx`/`vzx/mvzx`/`mvzx`/`zmm`/`zmm/m512` (`F_VEC_ANY` flag: equal-width xmm/ymm/zmm family) plus a new diagnostic class `E_VEC3`.
- **EVEX encoding spec** (kind=6): `EVEX.[NDS|NDD|W|L0|L1|L2]<pp>.
  <map>:<opc>(/r|/N|/s)[+ib][.T4|T8|T16|T32|T64]`; `InsnForm` gains a
  `tuple` field; EVEX prefix emission follows NASM/Intel's authoritative bit layout (P0's R3/X3/B3/R4 complemented bits, vector rm's B4 occupying the X3 slot, index X4 in P1 bit2, and vvvv V4 in P2 bit3), with all expected bytes double-checked against local NASM and iced-x86 (20 cross-validation cases byte-identical, including high registers zmm16..31).
- **Decorators**: `{k1}..{k7}{z}` (`{z}` must accompany a mask; `{k0}` rejected); the lang parser allows balanced `{..}` groups within a statement (unclosed is an error); decorators are allowed only on EVEX destination operands and force EVEX encoding for xmm/ymm when present.
- **disp8×N compression**: `mem_analyze` gains a `disp8_scale` parameter; disp8 is chosen only when displacement is a multiple of N and the quotient fits a signed 8-bit value, storing the compressed value; symbolic references always use disp32 (two-pass length stability).
- **Per-form capability check**: `InsnForm` gains a `feat` field (emitted by the generator), and `enc_insn_db` checks capability per form after a successful match — fixing the design defect where `InsnDef.feat` (only the first form) missed requirements when one mnemonic mixed VEX/EVEX forms.
- **Data**: the first batch of 17 AVX-512 rows (`vaddps`/`vaddpd`/`vsubps`/`vsubpd`/`vmulps`/`vmulpd`/`vpaddd`/`vpsubd`/`vpandd`/`vpord`/`vpxord`/`vmovdqu32`/`vmovdqu8`/`vpslld`/`vpsrld`), total forms 1015 → 1032; the `avx512f`/`avx512bw` keys already existed in cpus.dat.
- **Tests**: 26 new unit cases (all encoding bytes verified against NASM/iced plus error paths), `test_lang_asm` 2514 → 2566 checks; full suite 199/199.
- **Later extensions (not in this stage)**: EVEX broadcast `{1toN}`, embedded rounding/SAE (b bit), mask-destination forms (k destinations of compares), `avx512vl`, and more instructions and tuple types (HV/QV/T1S…) — all mechanisms are in place and can be added row by row.
- **Documentation**: `syntax-v0.1.md` (decorators/registers/first AVX-512 instructions) and `high-level-design.md` (EVEX form description) synchronized; this record archived.

### 2026-11-10: C7 Short-Immediate Forms + Range Fallback + `strict`

- **Data**: `IMM_CODES` renumbered (sorted by range width, adding `ibs` as the sign-extended imm8 short form with value 3); ten short-form rows added to `insns.dat` (eight `$arith` `83/N+ibs` templates, `push 6A/n+ibs`, `imul 6B/r+ibs`), total forms 1005 → 1015.
- **Matching semantics** (`insn_imm_selectable`, documented in syntax-v0.1.md §9.6):
  - The `ibs` short form matches only when the immediate is a **constant** and its range is satisfied; expressions containing symbol references (including `$`) are always skipped → the wide form is always available, two-pass lengths are stable, and statement size is independent of symbol values;
  - `strict byte/word/dword/qword` (parsed in `parse_operand`, adding `Operand.strict`) matches only immediate forms of the corresponding encoding width; `strict` is allowed only on immediate operands; a standalone `strict` identifier is still treated as an ordinary symbol.
- **Semantic changes (planned)**: `add eax, 5` → `83 C0 05` (was `81`), `push 33` → `6A 21` (was `68`), `imul eax, ebx, 5` → `6B C3 05` (was `69`); symbolic immediate behavior unchanged (always wide form). Existing tests and golden expectations (`lang_basic.hex`) updated to the new semantics and verified byte-for-byte.
- **Tests**: 27 unit cases added/updated (short-form selection, out-of-range fallback, symbolic-immediate determinism, all `strict` combinations and error paths), failure confirmed first; `tests/check_insn_tables.py` and the full suite (199/199) guarantee no regression.
- **Documentation**: §9.6 of `docs/syntax-v0.1.md` rewritten for immediate-form selection rules with a new `strict` description; this record synchronized.

### 2026-11-10: B5 Type-Word Semantics Table-Driven + B6 Group-Macro Expansion

- **B5**: `OPERAND_TYPES` in `gen_insn_tables.py` is refactored into a `TYPE_WORDS` vocabulary (each entry carries eight semantic fields: kind/flags/reg_w/reg_code/mem_w/err_kind/err_width/size_hint), generating the `INSN_OP_DESCS` descriptor table (`InsnOpDesc`) and enums; `match_gpr_op`/`match_insn_op`/`op_type_is_vec`/`op_type_reg_w`/`op_type_mem_w`/`op_type_is_mem_only` in `lang_asm.c` are deleted and replaced by descriptor-driven `match_gpr_desc`/`match_vpath_desc`/`match_insn_op`; roughly 130 lines of type-word-hardcoded diagnostic chains are replaced with `report_match_error` (formatted by `err_kind`/`err_width` classes, message text verbatim unchanged — GPR-class messages display by width, with width values taken from descriptors). **Adding a type word now means only registering it in `TYPE_WORDS` + regenerating, with zero `lang_asm.c` edits** (layer-2 boundary eliminated).
- **B6**: the generator gains a group-macro preprocessor (`expand_groups`): `$group <name> {<mnemonic>:<hex>, ...}` defines members, and template rows `$<name> <operand list> <encoding template> <extension>` expand as "member × template", with one-step arithmetic substitutions such as `{p}`/`{p:X}`/`{p+8}`/`{p//8}`. Expansion happens before four-field parsing, and the output goes through all existing validation. Six instruction families are converted in the data file: `$arith` (eight major arithmetic ops), `$jcc` (all aliases, 30 members), `$cmovcc`, `$setcc`, `$shift4`/`$rot`, and `$incdec`/`$negnot` — `insns.dat` drops from 1278 to 1152 lines while expansion still yields 702 mnemonics/1005 forms (line-for-line equivalent to before; the `sub`/`xor` values were written backwards during conversion and caught and fixed by unit tests immediately).
- **Tests**: `tests/check_insn_tables.py` gains two group-macro rejection cases (unknown group, template not immediately following a definition) and one positive case (expanded artifact validation), with B5's semantic equivalence guaranteed by the full suite (199/199, including existing byte-level instruction assertions and diagnostic-message regressions).
- **Documentation**: a group-macro syntax description is added to the header of `tools/insns.dat`; this record synchronized.

### 2026-11-10: Review-Found Fixes + Regression Test Reinforcement

Each remaining issue found in the 2026-11-10 code review is fixed, with a regression test added for each (write the test, confirm failure, fix, confirm pass):

- **RIP-relative displacement** (`[rel]` + trailing immediate/prefix): `emit_modrm` changes to record a `RipFix` backfill item (disp32 placeholder), and `encode_insn` evaluates and backfills uniformly after the whole instruction is assembled (including lock/rep prefixes), with `resolve_rip_fixes` handling range checks and error location. Regression tests: `mov dword [rel b], 1`, `vpshufd xmm0,
  [rel f], 0`, and `lock add dword [rel a], eax` (before the fix they emitted disp=4/1/1).
- **Branch relaxation `$` evaluation**: `Asm` gains `cur_override`/`has_cur_override` and `relax_step` overrides `$` for each `BranchRec` by that branch's own position. Regression tests: `jmp $-127` (previously wrongly rejected) and `jmp $+5`.
- **VEX shift immediate forms**: ten data rows `vx,vx/mvx,imm8` are changed to `vx,vx,imm8` (Intel has no memory encoding; previously `vpslld ymm2, [rbx], 4` emitted #UD bytes). Regression tests: all memory sources fail assembly and the positive case `vpslld ymm1, ymm2, 4` = `C5 F5 72 F2 04`.
- **vmovss/vmovsd operand model**: the three-operand merge changes to `xmm,xmm,xmm` and the two-operand load to `xmm,m32|m64` (previously memory merge emitted #UD and register load emitted implicit xmm0 merge). Regression tests: all four incorrect forms fail assembly.
- **Orphaned documentation comment**: delete a comment in `lang_asm.c` describing a removed hand-written encoder.
- **Generator positive cases**: `tests/check_insn_tables.py` gains two positive cases (same-signature narrow-range-first accepted, N66 flag written as `.no66 = 1`) to prevent over-strict validation or flag-parsing regressions.
- **Verification**: Debug/Release zero warnings, full ctest 199/199, and all 2474 `test_lang_asm` checks pass.

### 2026-11-10: A1–A4

- **A1 sorted mnemonic table + binary search**: `generate()` in `gen_insn_tables.py` sorts `INSN_DEFS` by mnemonic (case-insensitive); `insn_mn_eq` + a linear scan in the generated header are replaced by `insn_mn_cmp` + binary search. Form order and matching semantics are unchanged (pure performance refactor, no new behavior tests).
- **A2 form-overlap detection**: `parse()` in `gen_insn_tables.py` gains same-signature validation — identical signature and immediate suffix → "ambiguous"; a narrower-range form declared later → "narrower … declare narrower forms first". `tests/check_insn_tables.py` gains two rejection cases (test first, confirm failure, then implement).
- **A3 designated initializers**: all `INSN_FORMS`/`INSN_DEFS` output changed to C99 designated initializers, so field additions/removals no longer silently misalign (background: the `Form()` constructor argument misalignment fixed on 2026-11-10 was exactly a consequence of positional binding).
- **A4 register table datafied**: add `tools/regs.dat` (name/width/encoding/flags, 100 registers including high8 and force_rex flags); `gen_cpu_tables.py` reads it and generates `RegDef`/`REGS[]` into `lang_cpu_tables.h`; `lang_asm.c` deletes hand-written `RegDef`/`REGS[]` (~60 lines), retaining `ST_REGS` and `reg_lookup`. Register semantics and order are completely unchanged (100 registers correspond one-to-one).
- **Test infrastructure**: `tests/check_insn_tables.py` is extended to validate regeneration consistency of both `lang_insn_tables.h` and `lang_cpu_tables.h` (run in a temporary directory, source tree untouched), with illegal-data rejection cases increased to seven.
- **Verification**: Debug build zero warnings, full ctest 199/199 (including the new `insn_tables_gen` case).
- **Documentation**: `docs/high-level-design.md` updated in sync (register-table provenance, sorted lookup, generated-artifact validation) and the stale statement "SSE4.1 insert/extract still handled by a hand-written encoder" corrected (it is actually encoded by the form engine); the header comment of `tools/insns.dat` gains a note on generator validation of the ordering contract.

### 2026-11-30: AVX-512 FP16 Leftover Non-Conversions (TC-197 / ADR-0140)

Add 10 mnemonics / 14 data rows, all reusing `avx512fp16`:

- **Compare family (2 / 2)**: `vcomish`/`vucomish` are `EVEX.LIG.NM.SAE.NP.M5:2F/2E/r.T2`, `xmm,xmm/m16`, tuple `T2`; `NM` leaves vvvv reserved, SDM has no write mask, and `{sae}` is the only EVEX.b use, so one row covers both spellings.
- **Reduce/scale (4 / 6)**: `vreduceph`/`vrndscaleph` use `NP.0F3A:56/08`, with two rows `vzx,vzx/mvzx,imm8` (`TFV`) and `vzx,m16bcst,imm8` (`T2`); `vreducesh`/`vrndscalesh` use `57/0A` with `xmm,xmm,xmm/m16,imm8` (three-operand NDS, TC-256 / ADR-0193, `T2`). The vvvv of scalar `vreduce*`/`vrndscale*` is a real source (not reserved); NASM's "destination doubles as middle" shorthand is covered by the existing ADR-0074 D3 path, expanding to vvvv=destination. Accepts `{k}{z}` but not SAE.
- **Complex multiply (4 / 6)**: `vfcmulcsh`/`vfmulcsh` use `NDS.LIG.F2/F3.MAP6:D7`, `xmm,xmm,xmm/m32` (`T4`); `vfcmulcph`/`vfmulcph` use `D6`, with two rows `TFV` and `m32bcst` (`T4`). The conjugate version has pp=F2 and the non-conjugate pp=F3; one FP16 pair occupies 32 bits, so both broadcast and scalar memory use `T4`. The two-operand shorthand is covered by the existing ADR-0074 D3 path as `dest,dest,src`, with identical bytes.
- SDM lists only 512-bit `{sae}`/`{er}` forms and NASM 3.02 rejects all of them; per the "byte-verifiable" criterion they are not registered, and a real scenario would need a new ADR.

### 2026-11-30: HINT_NOP Reserved NOP Family (TC-198 / ADR-0141)

- Add `hint_nop21`–`hint_nop43`, 23 mnemonics / 69 forms, with one row each for the three widths `SSE.66.0F` / `SSE.NP.0F` / `SSE.W.NP.0F` and operands `r16/m16`, `r32/m32`, and `r64/m64`; the fixed `/reg` is mapped from the number, isomorphic to the three rows of `rdrand`'s `SSE.*.0F:C7/6`. Empty capability key `-` and xref class `a` (NOP does not read or write memory).
- **Generator deviation D4**: `gen_insn_tables.py` originally required mnemonics to be `isalnum()` and rejected underscores in NASM names; `src/lang_lexer.c`'s identifier rules already allow underscores anywhere and mnemonics in the artifact are only string keys, so the check changes to "lowercase alphanumeric or `_`". Existing row decisions are unchanged, and encoder/decoder sources are untouched.
- Red phase `test_lang_asm` 33 failures (11209 cases), `test_lang_disasm` 14 failures (5174 cases), and 13 matrix mismatches; green phase **11242 / 5262** all green, matrix 835 entries (811 `same`); `check_insn_tables.py` 3107 forms / 1504 mnemonics / 76 keys; audit successes 1132, candidates 146, undecided 599 (`--check` reproduces). Debug/Release each 0 warnings/0 errors.

### 2026-11-30: XSAVE64 and MOVRS/PREFETCH Memory-Access Mini-Family (TC-199 / ADR-0142)

- Add eight mnemonics / 11 forms: the four XSAVE64 rows reuse `SSE.W.NP.0F`'s fixed `/reg` and the `xsave` key; `prefetchit0/1` and `prefetchrst2` land at `SSE.NP.0F:18` `/7`, `/6`, and `/4`; for MOVRS's four widths the 8-bit form uses `SSE.NP.0F38:8A/r` and the rest use `SSE.66.NP.0F38:8B/r` etc.
- Add two keys `prefetchi` and `movrs` (`cpus.dat` `[isa]`, parent `-`), based on feature flags in NASM 3.02's manual appendix F; XSAVE64 remains attached to `xsave`. Memory-access classes: XSAVE64 `w`, three prefetch forms `a`, MOVRS `- r`.
- The generator's `/r` descriptor requires the first operand to be a pure register type, so MOVRS is written `r8,m8` rather than `r8/m8`; `m8`–`m64` make the disassembler render an explicit width word, and round-trip text is written accordingly, with unchanged bytes.
- Red phase `test_lang_asm` 15 failures (11269 cases), `test_lang_disasm` 13 failures (5287 cases), 12 matrix mismatches; green phase **11284 / 5371** all green, matrix 847 entries (823 `same`); `check_insn_tables.py` 3118 forms / 1512 mnemonics / 78 keys; audit successes 1140, candidates 138, undecided 599 (`--check` reproduces). Debug/Release each 0 warnings/0 errors.

Verification: red phase `test_lang_asm` 21 failures (11141 cases) and `test_lang_disasm` 15 failures (5055 cases); green phase **11162 / 5147** all green; `nasm_syntax_matrix` 822 entries (802 NASM passes, 798 `same`, 0 mismatches); `check_insn_tables.py` 3038 forms / 1481 mnemonics / 76 keys; audit successes 1109, candidates 169, undecided 599 (`--check` reproduces). Debug/Release each 0 warnings/0 errors.

### 2026-12-01: NASM `{vex}` Statement Prefix (TC-200 / ADR-0143)

- `{vex}` is not a new encoding kind but **form-selection input**: `asm_body()` strips a statement-head `{`/`vex`/`}` in the NASM dialect (case-insensitive, repeated application idempotent), and `force_vex` flows through `encode_insn()`/`dispatch_insn()` to `enc_insn_db()`; it is not written into `Operand`, does not enter global `Asm` state, and both assembly passes behave consistently.
- Generator facts: `VEX.*` descriptors generate `.kind = 0` and `EVEX.*` generate `.kind = 6`. When forcing VEX, first scan whether the mnemonic has a kind-0 form and report `AS259` if not; the matching loop skips rows with `kind != 0`, and among VEX rows INV-04 first-match still applies, with unchanged emission and bytes.
- Recognized only in the NASM dialect; `{vex}` before a pseudo-op or statement prefix, or alone on a line, reports `AS259`, while the default dialect still reports `AS165`. Repeated `{vex}` is idempotently accepted without imitating NASM's redundant-prefix warning (deviation registered). No instruction data rows, capability keys, or type words are added; the table remains 3118 forms / 1512 mnemonics / 78 keys, with audit candidates still 138.
- Red phase `test_lang_asm` six failures (11304 cases) and all four `tc200-*` matrix entries mismatched; green phase **11308** all green, matrix 851 entries (827 `same`), `diag_codes_check` 500 codes / 856 call sites.

## 2026-12-01: AVX-VNNI VEX Family (TC-201 / ADR-0144)

- Add 16 rows of `vx,vx,vx/mvx` in `VEX.NDS.<pp>.0F38:<op>/r` form, all placed **after** each mnemonic's existing EVEX rows: with default `cpu all`, INV-04 still hits EVEX and `{vex}` filters EVEX out per ADR-0143 to take VEX. The VEX row's operand word `vx` differs in signature from EVEX's `vzx`, so the generator's same-signature row-order check is not triggered; all 16 mnemonics already existed, so mnemonics stay at 1512 and forms 3118→**3134**.
- Add three keys `avxvnni`/`avxvnniint8`/`avxvnniint16` (parent `avx`), with `avxvnni` appended to `alderlake`/`raptorlake`/`sapphirerapids`/`zen4`; `xref_access.dat` already had 16 `- - r` entries and none are duplicated. Capability keys 78→**81**.
- The 32 xmm/ymm shapes of manual F.1.79–F.1.81 are covered by `vx` + VEX.L without fixed-width double rows; encoder, decoder, and diagnostic codes are untouched, and the disassembler automatically gains VEX decoding from the single `insns.dat` source.
- The audit template set still has no three-vector-operand template, so the report stays at 138 candidates / 599 undecided; byte-level criteria are carried by the NASM matrix and unit tests. Red phase `test_lang_asm` 67/11393 and `test_lang_disasm` 17/5404 failures, with all 32 `tc201-*` matrix entries mismatched; green phase **11460** / **5449**, matrix 887 entries (863 `same`).

## 2026-12-01: Zero-Extending Partial Vector Copies (TC-202 / ADR-0145)

- Add four rows to `insns.dat`, all attached to existing `avx10-2`, with no new capability key/model/type word/diagnostic code: `vmovd xmm,xmm` uses `EVEX.NM.F3.0F:7E/r.T4`; `vmovw xmm,xmm` uses `EVEX.NM.F3.M5:6E/r.T2`; `vmovw xmm,r16/m16` and `vmovw r16/m16,xmm` use `EVEX.NM.66.M5:6E/r.T2` and `EVEX.NM.66.M5:7E/s.T2` respectively. The vector source uses pp=F3 to distinguish it from the existing EVEX(66) r/m-source rows, the fixed `xmm` determines LL=0, and `NM` rejects mask/broadcast; the default VEX short forms and row order are unchanged. The disassembler automatically gains all four rows from the single source.
- `xref_access.dat` gains `vmovw   w r`; `vmovd` already has `w r` and is unchanged. Mnemonics 1512→**1513**, forms 3134→**3138**, keys still 81.
- During evidence gathering the plan was to use NASM's `r16w` for a high GPR, but tatum's lexer does not accept that alias (an existing register-naming difference, not a defect of this batch), so `r9w` was used and NASM and tatum both give `62 45 7D 08 6E F9`; the matrix and unit cases were corrected accordingly without expanding scope.
- Audit regeneration: successes 1140→**1142**, candidates 138→**136**, undecided still 599, with `--check` byte-identical. Red phase `test_lang_asm` 12/11490 and `test_lang_disasm` 5/5458 failures with all ten `tc202-*` matrix entries mismatched; green phase **11502** / **5489** all green, matrix 887→**900** entries (876 `same`, two pre-registered `diff`, four `gap`, zero mismatches).

## 2026-12-01: AVX-512 FP16 Leftover Non-Conversions, Second Batch (TC-203 / ADR-0146)

- Add 20 rows / 11 mnemonics, all attached to existing `avx512fp16`, with no new capability key, model, type word, or diagnostic code. This family's map is **M6** (`P0=F6`), not the M5 of same-family arithmetic; packed forms use `TFV` and 16-bit elements use `T2`/`m16bcst`.
- `vgetexpsh` is registered per SDM as a three-operand NDS form (`EVEX.NDS.LIG.SAE.66.M6:43/r.T2`, `xmm,xmm,xmm/m16`, vvvv=op1); the old two-operand criterion and bytes of `vgetexpss`/`vgetexpsd` are unchanged, registered as an existing deviation for separate evaluation.
- Decorators narrowed per SDM: `vgetexpph`/`vgetexpsh` accept `{sae}` (512/scalar), `vscalefph`/`vscalefsh` accept `{rn,rd,ru,rz}-sae` (`ER`), and `vrcpph`/`vrcpsh`/`vrsqrtph`/`vrsqrtsh` accept no `{sae}` — NASM 3.02 accepts `{sae}` for scalars as its own extension, which is not followed.
- `vfpclassph` is `NP.0F3A:66` (`vfpclassps`/`vfpclasspd` are 66), with a k destination, and broadcast rows must explicitly write `L0/L1/L2` with `BC8/BC16/BC32` and tuple `T2`; `vfpclasssh` is `NP.0F3A:67`.
- `vmovsh` has three rows: `NDS.LIG.F3.M5:10` (three-operand register), `LIG.F3.M5:10` (load), and `LIG.F3.M5:11/s` (store). Two-operand register shorthand is rejected per the same criterion as `vmovss`; two-operand memory load is restricted by existing shorthand rules in NASM's syntax front end and is not registered in the matrix.
- `xref_access.dat` gains ten entries: `vgetexpph`/`vrcpph`/`vrcpsh`/`vrsqrtph`/`vrsqrtsh` are `- r`; `vgetexpsh`/`vscalefph`/`vscalefsh` are `- - r`; `vfpclassph`/`vfpclasssh` are `- r -`; `vmovsh:2` is `w r`.
- Mnemonics 1513→**1524**, forms 3138→**3158**, keys still 81, data rows 3835→**3857** (including comments). Audit regeneration: successes 1142, candidates 136, undecided 599 all unchanged (templates do not cover these shapes), with `--check` byte-identical. Red phase `test_lang_asm` 31/11553 and `test_lang_disasm` 21/5530 failures with all 22 `tc203-*` matrix entries mismatched; green phase **11584** / **5670**, matrix 900→**921** entries (897 `same`, zero mismatches).
## 2026-12-01: HINT_NOP First Half (TC-206 / ADR-0149)

- Following ADR-0141's reservation, add 60 rows / 20 mnemonics: `hint_nop1`–`7` land at `0F18 /1`–`/7`, `hint_nop8`–`15` at `0F19 /0`–`/7`, and `hint_nop16`–`20` at `0F1A /0`–`/4`; one row each for `SSE.66.0F` / `SSE.NP.0F` / `SSE.W.NP.0F`, isomorphic to TC-198. Empty capability key `-` and xref class `a`.
- `0F 18 /1`–`/4`, `/6`, and `/7` share encodings with the six existing prefetch rows: the mnemonics differ so assembler matching does not interfere; disassembly uses row order, with no-66 memory forms hitting earlier prefetch rows and register forms plus `0F18 /5` hitting this family, with unchanged round-trip bytes.
- `hint_nop0` and `hint_nop44`–`hint_nop63` were not in this batch: the former shares `0F18 /0` with `PREFETCHNTA` and the latter are not in NASM's documented 1–43 list; they were completed later by TC-209 / ADR-0152.
- Red phase `test_lang_asm` 31/11791 and `test_lang_disasm` 13/6006 failures with all 31 `tc206-*` matrix entries mismatched; green phase **11822** / **6087** all green, matrix 979→**1010** entries (986 `same`, zero mismatches); mnemonics 1542→**1562**, forms 3208→**3268**; audit successes 1156, candidates 122, undecided 599 all unchanged (`--check` byte-identical).
## 2026-12-01: Masked VMOVW Load (TC-207 / ADR-0150)

- Change `vmovw xmm,r16/m16`'s `EVEX.NM.66.M5:6E/r.T2` to `EVEX.66.M5:6E/r.T2`. The generator forbids duplicate forms with the same mnemonic and operand signature (judged ambiguous), so an `NM` row cannot coexist with the new row; the single row must be rewritten.
- The mask applies only to the load direction; store (`EVEX.NM.66.M5:7E/s.T2`) and vector-to-vector (`EVEX.NM.F3.M5:6E/r.T2`) keep `NM`, and NASM 3.02 reports `mask not permitted` for both.
- Disassembly: no aaa renders no decorator and aaa≠0 renders `{k}`/`{k}{z}`; `{1toN}` is rejected by the `m16` type word and `{z}` without `{k}` by existing EVEX validation.
- Verification: red phase `test_lang_asm` 7/11833 and `test_lang_disasm` 5/6096 failures with six matrix mismatches; green phase **11840** / **6127** all green, matrix 1016 entries (992 `same`, zero mismatches); forms still 3268; audit 1156/122/599 unchanged (`--check` consistent).

## 2026-12-01: x87 Zero-Operand Implicit Forms (TC-208 / ADR-0151)

- Add one `void FIXED.<bytes> -` row to each of 22 mnemonics: `fld`/`fst`/`fstp`, `ffree`/`fcomi`/`fcomip`/`fucomi`/`fucomip`, and eight `fcmov*` forms have implicit operand `st(1)`; `fadd`/`fmul`/`fsub`/`fsubr`/`fdiv`/`fdivr` have implicit operands `st(1), st(0)` in the `p` forms (`DE C1`/`DE C9`/`DE E9`/`DE E1`/`DE F9`/`DE F1`).
- Reuse the existing `FIXED` pattern of `fcom void`/`faddp void`, with no encoder, matcher, type-word, or diagnostic-code changes; the capability key is `-`, consistent with all x87 rows.
- `fld`/`fst`/`fstp` thereby gain a zero-operand count, so the three existing keys in `xref_access.dat` are rewritten as `fld:1`/`fst:1`/`fstp:1`; zero-operand forms have no memory-capable operand and need no new entry.
- Disassembly: `FIXED` rows use rank 0 and, among equal bytes, take the earlier row in order; all 22 byte patterns uniformly render zero-operand text (including `fadd` for `DE C1` rather than `faddp`); re-encoded bytes are unchanged, with 22 DecCases plus whole-section round-trip coverage.
- Verification: red phase `test_lang_asm` 22/11862 and `test_lang_disasm` 17/6260 failures with 22 matrix mismatches; green phase **11884** / **6329**, matrix 1038 entries (1014 `same`, zero mismatches); Debug/Release each 284/284; audit successes 1176, candidates 102, undecided 599.

## 2026-12-01: XOP Encoding Kind Foundation and TBM/LWP (TC-210 / ADR-0153)

- Add encoding kind `kind=11`: a three-byte XOP prefix `8F R̄X̄B̄|map | W v̄vvv L pp`, with map 8/9/10. The generator adds the spec `XOP.<flags>.<pp>.M8/M9/M10:<opc>/(/r|/N)[+ib]` with no new `InsnForm` fields; `XOP` enters `check_insn_tables.py`'s encoding-first-word list, and header kind/map/w/l comments are synchronized.
- The encoder adds `emit_xop_prefix()`, and `emit_vex_modrm()` gains an `xop` parameter to switch prefixes; XOP emits no additional REX, with R/X/B extension still carried by the prefix. The decoder adds `parse_xop()`: after `0x8F`, only when the second byte's low five bits are 8/9/10 is it parsed as XOP; on failure the cursor is reset and it falls back to `pop r/m` (`pop`'s ModRM.reg is always 0 and its low five bits are 0–7, so it does not conflict with XOP); XOP joins the VEX index class, `BUCKET_MAPS` 7→**11**, `render_form`'s `case 11` reuses `render_kind0`, and the second pass's "66 as width" skips 11.
- Data: 22 rows — nine TBM mnemonics with two rows each, `r32,r32/m32` and `r64,r64/m64` (`XOP.NDD[.W].NP.M9:<opc>/<ext>`, destination in vvvv and source in rm); `llwpcb`/`slwpcb` with `r32`/`r64` (`XOP[.W].NP.M9:12/0` and `/1`, pure-register rm). `xref_access.dat` gains nine `- r` entries; LWP has no memory-capable operand and is not registered.
- Add capability keys `tbm` (`CPUID 8000_0001H:ECX[21]`) and `lwp` (bit 15), appended to models `bulldozer`/`piledriver`/`steamroller`/`excavator`; keys 81→**83**. No single `xop` key: XOP is a prefix encoding and vector families get keys by bit 11 in a separate batch.
- Verification: red phase `test_lang_asm` 23 failures, `test_lang_disasm` 23 failures, and all 21 `tc210-*` matrix entries mismatched; green phase **12032** / **6676** all green, matrix 1070→**1091** entries (1067 `same`, zero mismatches); mnemonics 1583→**1594**, forms 3353→**3375**, `insns.dat` 4062→**4086** lines; audit successes 1176→**1187**, candidates 102→**91**, undecided 599 with `--check` byte-identical; Debug/Release each **284/284**. All 22 forms' bytes agree three ways with NASM 3.02 and iced-x86 1.22.
- Known boundary (closed by TC-211): the matching layer shared by VEX and XOP originally did not reject `r64` by mode (`bits 32` `blcfill rax, rbx` was accepted while NASM rejected it; existing VEX forms had the same issue). TC-211 adds an `AS185` gate at the unified `dispatch_insn` entry for `kind=0/6/11`, checking only `OP_REG` GPR width 8 and not `f->w` (`m64` memory forms are legal), leaving SSE/legacy diagnostics unchanged.

## 2026-12-01: XOP Compare Family (TC-213 / ADR-0155)

- Add eight rows / eight mnemonics, all attached to the existing `xop` key with the same signature `xmm,xmm,xmm/m128,imm8`: `vpcomb`/`vpcomw`/`vpcomd`/`vpcomq` use map-8 opcodes `CC`/`CD`/`CE`/`CF`, and unsigned `vpcomub`/`vpcomuw`/`vpcomud`/`vpcomuq` use `EC`/`ED`/`EE`/`EF`; specs are uniformly `XOP.NDS.NP.M8:<opc>/r+ib` (`pp=NP`, `W=0`, `L=0`).
- Operand roles: destination in ModRM.reg, second source in vvvv (`NDS`), third source in ModRM.rm, with `imm8` predicate trailing; `last = nops-1-ib = 2` puts rm at the third operand, with **zero encoder/decoder changes**.
- Omitting the second source (`vpcomb xmm0, xmm2, 3` ≡ `vpcomb xmm0, xmm0, xmm2, 3`) takes effect automatically via ADR-0074 D3's "`f->nops == ol->n + 1` and `role != 0`" rule, with NASM bytes `8F E8 78 CC C2 03`; the tatum dialect still rejects by count.
- `xref_access.dat` gains eight `- - r -` entries: only the third operand is memory-capable and read-only.
- This family has **no** 256-bit, W=1, or `/is4` forms: NASM 3.02 rejects `vpcomb ymm0, ymm1, ymm2, 3` and iced-x86 1.22 decodes `CC`–`CF`/`EC`–`EF` back to `vpcom*`. `/is4` (`vpcmov`/`vpperm`/`vpmac*`) gets a separate card.
- Verification: red phase `test_lang_asm` 14/12184 and `test_lang_disasm` 11/6887 failures with all 13 `tc213-*` matrix entries `AS121` on the tatum side; green phase **12198** / **6957** all green, matrix 1118→**1131** entries (1107 `same`, zero mismatches); mnemonics 1625→**1633**, forms 3422→**3430**, `insns.dat` 4138→**4149** lines; audit counts 1218/60/599 **unchanged** (the probe template set has no four-operand form, so `vpcom*` falls under "undecided"), with `--check` content identical; Debug/Release each **284/284**. Eight register forms and three representative memory/shorthand forms agree three ways with NASM 3.02 and iced-x86 1.22.

## 2026-12-01: XOP /is4 Four-Operand Family (TC-214 / ADR-0156)

- Add 16 rows / 14 mnemonics, all on the existing `xop` key: `vpcmov` (`M8:A2`, `vx` sharing 128/256) and `vpperm` (`M8:A3`, 128-bit) with two W0/W1 rows each, plus twelve `vpmac*` forms (`85`/`86`/`87`/`8E`/`8F`/`95`/`96`/`97`/`9E`/`9F`/`A6`/`B6`, W0 only). The fourth **register** operand of `/is4` is encoded in trailing `imm8[7:4]` (low four bits 0), not a user-written immediate, so `+ib` cannot be reused.
- Add a generator flag `IS4` (XOP-only; must be used with `NDS` and never mixed with `NDD`/`NDS3`) and an `is4` field on `Form`/generated `InsnForm` (added to the designated initializer, zero impact on existing rows). `IS4` forms must have exactly four operands, no `/s`, and no `+ib`.
- **The W bit is an operand-order selector**: with W0, `rm` is the third operand and `imm8[7:4]` the fourth; with W1 the reverse. The encoder's kind-11 path in `emit_insn_form` computes `rm_idx`/`imm4_idx` accordingly (no longer using the "last" default) and appends `imm8 = code(imm4) << 4` after `emit_vex_modrm`; an `imm4` register number above 15 reports `AS187`. The decoder's `render_kind0` reads an imm8 after `decode_modrm`, declines to decode (falling back to `db` for round-trip) if the low four bits are nonzero, and restores the high four bits to the third/fourth operand by W.
- Row order: `vpcmov` puts W0 first (third operand memory-capable), and `vpperm` W1 first (fourth operand memory-capable), so register-register spellings take NASM's default W bits; W=1 has no valid encoding for `vpmac*` (iced `Code=0` and NASM rejects memory in the fourth position), so only W0 is written. `vpcmov`'s `L` comes from `form_ll` based on `vx` width; the rest are fixed 128-bit.
- `xref_access.dat`: `vpcmov`/`vpperm` each get `- - r r` (the W variants share one entry keyed by mnemonic + operand count; both sources can become `rm`); the twelve `vpmac*` each get `- - r -`.
- Verification: red phase 22 new assembly cases and 12 disassembly cases failed (baseline before data introduction), with negatives still rejected; green phase `test_lang_asm` **12258** and `test_lang_disasm` **7054** all green, matrix 1131→**1143** entries (1119 `same`, zero mismatches); mnemonics 1633→**1647**, forms 3430→**3446**, `insns.dat` 4149→**4169** lines, keys still 84; audit 1218/60/599 **unchanged** (the probe template set has no "four operands + imm4 register" form), with `--check` content identical; Debug/Release each **284/284**. 23 representative forms agree three ways with NASM 3.02 and iced-x86 1.22 (W0/W1 map to different `Code` values in iced).

## 2026-12-01: XOP Vector Family (TC-212 / ADR-0154)

- Add 47 rows / 31 mnemonics, all on the new capability key `xop`: `vfrczps`/`vfrczpd` use one `vx,vx/mvx` row covering xmm and ymm (L derived from operand width, same criterion as the VEX family), `vfrczss`/`vfrczsd` use `xmm,xmm/m32` and `xmm,xmm/m64`; twelve `vphadd*` and three `vphsub*` use `xmm,xmm/m128`, with map-9 opcodes `C1-C3`/`C6-C7`/`CB`/`D1-D3`/`D6-D7`/`DB`/`E1-E3`.
- `vprotb/w/d/q` have three rows each: rmv (`XOP.NDS3.NP.M9:90-93/r`, W=0), rvm (`XOP.NDS.W.NP.M9:90-93/r`, W=1), and imm8 (`XOP.NP.M8:C0-C3/r+ib`); `vpshab/w/d/q` and `vpshlb/w/d/q` have two rows each (rmv/rvm). The W bit of `vprot`/`vpsha`/`vpshl` selects source order rather than data width; rmv rows must come before rvm rows so register-register spellings take W=0 and match NASM.
- `vpsha`/`vpshl` **have no immediate form**: NASM 3.02 rejects `vpshab xmm0, xmm1, 5` as `invalid combination` and iced-x86 1.22 decodes `8F E8 78 C8..CB` as `(bad)` (`CC..CF` are `vpcom*`).
- Two-operand shorthand (`vprotb xmm0, xmm1` ≡ `vprotb xmm0, xmm0, xmm1`) takes effect automatically via the existing ADR-0074 D3 rule with zero encoder/matcher changes; `vprotb xmm0, [rax]` automatically lands on the rvm row (W=1). Disassembly reuses `parse_xop`/`render_kind0` for `kind=11`, with **zero code changes** in this batch.
- `xref_access.dat`: 19 `- r` entries for two-operand families and 12 `- r r` entries for three-operand families (rmv/rvm memory may land in position two or three, so both positions are marked read).
- Add capability key `xop` (`CPUID 8000_0001H:ECX[11]`) appended to `bulldozer`/`piledriver`/`steamroller`/`excavator`; keys 83→**84**.
- Verification: red phase `test_lang_asm` 46/12114 and `test_lang_disasm` 19/6713 failures with `tc212-*` matrix mismatches; green phase **12160** / **6866** all green, matrix 1091→**1118** entries (1094 `same`, zero mismatches); mnemonics 1594→**1625**, forms 3375→**3422**, `insns.dat` 4086→**4138** lines; audit successes 1187→**1218**, candidates 91→**60**, undecided 599 with `--check` byte-identical; Debug/Release each **284/284**. 80 representative forms agree three ways with NASM 3.02 and iced-x86 1.22.

## 2026-12-01: HINT_NOP Wrap-Up (TC-209 / ADR-0152)

- Add 63 rows / 21 mnemonics: `hint_nop0` at `0F18 /0`, `hint_nop44`–`47` at `0F1D /4`–`/7`, `hint_nop48`–`55` at `0F1E /0`–`/7`, and `hint_nop56`–`63` at `0F1F /0`–`/7`; one row each for `SSE.66.0F` / `SSE.NP.0F` / `SSE.W.NP.0F`, with empty capability key `-` and xref class `a`.
- The acceptance criterion is upgraded from "NASM manual's 1–43 list" to "NASM 3.02's actual accepted set 0–63": `preinsns.pl` generates 0–63 and `hint_nop64` is measured as rejected.
- `hint_nop0` and `prefetchnta` (`0F18 /0`, memory-only and NP) are resolved by row order: no-66 memory forms still hit `prefetchnta`, while 66-bearing memory forms and all register forms hit this family; `0F 1F /0` is SDM's multi-byte `NOP`, while `nop` continues to carry only `90`.
- Red phase `test_lang_asm` 42/11934 and `test_lang_disasm` 17/6368 failures with all 32 `tc209-*` matrix entries mismatched; green phase **11974** / **6483** all green, matrix 1038→**1070** entries (1046 `same`, zero mismatches); mnemonics 1562→**1583**, forms 3290→**3353**; audit candidates 102 and undecided 599 unchanged (`--check` consistent).

## 2026-12-01: TBM `bextr` Immediate Form (TC-215 / ADR-0157)

- Add two rows on the existing `tbm` key: `bextr r32,r32/m32,imm32` (`XOP.L0.NP.M10:10/r+id`) and `bextr r64,r64/m64,imm32` (`XOP.L0.W.NP.M10:10/r+id`), immediately after BMI1's two same-named rows (forms of one mnemonic must be contiguous); BMI1's register-control forms stay first, preserving first-match and existing bytes. When the third operand is an immediate the BMI1 row mismatches in kind and falls through to the TBM row.
- The generator adds the XOP trailing-immediate suffix `+id` (32 bits) and the type word `imm32` (`K_IMM`, `E_IMM`), with an `ibw` field on `Form`/generated `InsnForm` (trailing-immediate byte width; 1 for `+ib`/`+ib2` and 4 for `+id`); `ib` remains "trailing operand count", so `last = nops-1-ib` and the `+ib2` loop are unaffected. Generation-time validation: `+id` is XOP-only, the final operand must be `imm32`, `imm32` must carry `+id`, and `RM_TYPES` excludes `imm32`.
- The encoder generalizes `emit_trailing_imm8` to `emit_trailing_imm`, emitting by `f->ibw`; `+id` goes through `xop_imm32_operand()`: constants are range-checked as 32-bit unsigned values (`AS023` on overflow) and object-format symbol references report `AS199`. `insn_imm_selectable`'s `strict` criterion now uses `f->ibw`. The decoder's `render_kind0` reads back four bytes by `f->ibw`.
- `L0` is written explicitly (LZ): encoding always sets `L=0` and the decoder rejects `L=1` via `form_l_expected()` (iced-x86 1.22 likewise treats it as invalid). `pp=NP`, map M10, opcode `10`, vvvv reserved, `ModRM.reg`=destination, and `rm`=source.
- `xref_access.dat`'s existing `bextr - r -` covers both families (the third operand is a register in BMI1 and an immediate in TBM, neither memory-capable), so **no new row** is added; capability keys, models, and diagnostic codes are unchanged.
- Verification: red phase `test_lang_asm` 10/12278 and `test_lang_disasm` 8/7069 failures; green phase **12286** / **7115** all green, matrix 1143→**1150** entries (1126 `same`, zero mismatches); mnemonics 1647 **unchanged**, forms 3446→**3448**, `insns.dat` 4169→**4179** lines (+2 data rows, +2 comments, +5 XOP spec block, +1 type word), type words 87→**88**, keys still 84; audit 1218/60/599 **unchanged** (`bextr` not listed in the report), with `--check` content identical; Debug/Release each **284/284**. Seven representative forms agree three ways with NASM 3.02 and iced-x86 1.22 (`Code=4171/4172`).

## 2026-12-01: Intel Key Locker (TC-216 / ADR-0158)

- Add 11 rows / 11 mnemonics, all through existing `SSE` (`F3 0F 38`) legacy encoding, with **zero changes to `lang_asm.c`/`lang_disasm.c`**: `encodekey128`/`encodekey256` (`r32,r32`, `FA`/`FB`), `loadiwkey` (`xmm,xmm`, `DC`), `aesenc/dec128kl` (`xmm,m384`, `DC`/`DD`), `aesenc/dec256kl` (`xmm,m512`, `DE`/`DF`), `aesenc/decwide128kl` (`m384`, `D8 /0`/`/1`), and `aesenc/decwide256kl` (`m512`, `D8 /2`/`/3`).
- Add type word `m384` (`K_VPATH`, `F_MEM_ONLY | F_NOSHARE`, 48 bytes, `E_MEM/E_VEC_ANY/H_DWQ`): the handle of `aes*kl` is a 384-bit memory block, while `aes*256kl` reuses existing `m512`. Bare memory may omit the width prefix and an explicit width mismatch reports `AS235` (same criterion as `m512`).
- The register/memory ambiguity of `DC` is resolved by mnemonic grouping and `form_rm_ok`: `loadiwkey`'s `rm` is `xmm` (`mod=3`) and `aesenc128kl`'s `rm` is `m384` (must be memory); the decoder's `render_kind1` needs no special case, and `m384` maps to no width keyword, outputting bare `[mem]`.
- Add capability keys `kl` (`CPUID.07H:ECX[23]`), `aeskle` (`CPUID.19H:EBX[0]`, parent `kl`), and `widekl` (`CPUID.19H:EBX[2]`, parent `aeskle`); data rows are tiered per SDM: `loadiwkey` uses `kl`, `encodekey*`/`aes*kl` use `kl+aeskle`, and the four wide forms additionally use `kl+aeskle+widekl`. `CR4.KL` is an OS switch and is not modeled. Models attach only to `tigerlake`/`alderlake`/`raptorlake` with clear evidence; `sapphirerapids` awaits per-row evidence (ADR-0158 §6). Keys 84→**87**.
- `xref_access.dat` gains eight entries: four `aes*kl` are `- r` and four wide forms are `r`; `encodekey*` and `loadiwkey` have no memory-capable operand and are not registered.
- NASM 3.02 does not validate explicit width prefixes on these rows at all (accepting both `oword` and `dword`) and also accepts `cpu ivybridge` while not recognizing `tigerlake` model names; capability and width criteria follow SDM, not NASM.
- Verification: red phase `test_lang_asm` 25 FAIL and `test_lang_disasm` 17/7149 failures; green phase **12350** / **7149** all green, matrix 1150→**1166** entries (1142 `same`, zero mismatches); mnemonics 1647→**1658**, forms 3448→**3459**, `insns.dat` 4179→**4196** lines, type words 88→**89**, keys 84→**87**; audit successes 1218→**1229**, candidates 60→**49**, undecided 599 with `--check` byte-identical; Debug/Release each **284/284**. Seventeen representative forms agree three ways with NASM 3.02 and iced-x86 1.22 (`Code` 4283–4293).

## 2026-12-01: Intel AMX (TC-217 / ADR-0159)

- Add 25 rows / 25 mnemonics covering AMX-TILE, AMX-INT8, AMX-BF16, AMX-FP16, AMX-FP8, AMX-TRANSPOSE, and AMX-MOVRS. All go through the existing VEX path: three-operand forms use existing `NDS3` (`ModRM.reg`=destination, `ModRM.rm`=second source, `VEX.vvvv`=third source) and `tilestored` uses existing `/s`; only the register class, type words, and two form flags are new.
- New register class `tmm0`–`tmm7` (width 0, code 0..7, new `regs.dat` flag `T`), with a `tmm` bit added to `RegDef`; type word `tmm` (`K_TMM=15`, `F_REG_ONLY`). `k` matching also excludes `tmm` so `kand tmm0` is not accepted.
- New type word `m512sib` (`K_VPATH`, `F_MEM_ONLY | F_NOSHARE | F_SIB`, `mem_w=64`) and C-side operand flag `OPF_SIB`: addressing sets `has_sib=true` after `mem_analyze` (index=4 for no index, i.e. scale 0), while scale/displacement/REX bits follow existing logic.
- Generator and form table: the VEX spec accepts the `B64` flag (long mode only) and maps `M5`/`M6` (four FP8 forms use `C4 E5`); add form flag `R0` (ModRM fixed `mod=11`, `rm=0`, `reg`=op0, or 0 when no operand). `tilerelease` measures `C4 E2 78 49 C0` with fixed ModRM `C0`, so it is written `/n.R0`; `tilezero` is `/r.R0` (`tilezero tmm7` = `F8`). Generated `InsnForm` gains an `r0` field, and VEX `b64` reuses the existing `b64` field.
- Disassembly: `parse_vex` allows maps 5/6; `tmm` renders as `tmm%d` (cls=11, code>7 rejected); `render_kind0` adds `b64` mode validation and an `R0` branch (read and validate `mod=11` and `rm=0`, requiring `reg=0` when no operand).
- Seven capability keys added: `amx-tile` (root) and `amx-int8`/`amx-bf16`/`amx-fp16`/`amx-fp8`/`amx-transpose`/`amx-movrs` (parents `amx-tile`); models attach only the first three to `sapphirerapids`. `xref_access.dat` gains 24 entries (`tilerelease` has no operands and is not registered).
- Verification: red phase `test_lang_asm` 36 failures and all 30 `test_lang_disasm` DecCases failed; green phase **12438** / **7397** all green, matrix 1166→**1197** entries (1173 byte-identical, zero EXPECT mismatches); mnemonics 1658→**1683**, forms 3459→**3484**, `insns.dat` 4196→**4237** lines, type words 89→**91**, keys 87→**94**, registers 204→**212**; audit successes 1229→**1231**, candidates 49→**47**, undecided 599 with `--check` byte-identical; Debug/Release each **284/284**. All 30 DecCases are byte-identical to NASM 3.02.

## 2026-12-01: Intel AMX-COMPLEX and AMX-TF32 (TC-218 / ADR-0160)

- Add three rows / three mnemonics: `tcmmimfp16ps`/`tcmmrlfp16ps` (AMX-COMPLEX, `VEX.B64.NDS3.L0.66/NP.0F38:6C`) and `tmmultf32ps` (AMX-TF32, `VEX.B64.NDS3.L0.66.0F38:48`). Encoder, decoder, and generator are unchanged: reuse ADR-0159's `tmm`, `NDS3`, `B64`, and VEX map 2 (`0F38:48` is unoccupied and `0F38:6C` is only F3 for `ttdpbf16ps`).
- Correct the factual premise of ADR-0159: local NASM 3.02 can assemble all three and `ndisasm -b 64` decodes them back unchanged. NASM lacks `LONG` metadata for `tmmultf32ps` (and existing `tdpbf8ps` and `ttransposed`) and wrongly accepts `bits 16`/`bits 32`; this repo rejects them per SDM with `B64`, recorded as BUG-045.
- Add capability keys `amx-complex` and `amx-tf32` (parents `amx-tile`, `[isa]` 94→**96**) attached to no model; `sapphirerapids` still has only `amx-tile`/`amx-int8`/`amx-bf16` and rejects all three.
- Verification: red phase `test_lang_asm` eight failures and three `test_lang_disasm` DecCase failures; green phase **12466** / **7415** all green, matrix 1197→**1203** entries (1179 byte-identical, zero EXPECT mismatches); mnemonics 1683→**1684**, forms 3484→**3487**, `insns.dat` 4237→**4241** lines, type words 91 unchanged, keys 94→**96**, registers 212 unchanged; audit candidates 47, successes 1231, and undecided 599 all unchanged (the probe template has no `tmm` operands, so the three fall under "undecided"), with `--check` byte-identical.

## 2026-12-01: Intel AMX-AVX512 (TC-219 / ADR-0161)

- Add 12 rows / six mnemonics: `tcvtrowd2ps`/`tcvtrowps2bf16h/l`/`tcvtrowps2phh/phl`/`tilemovrow`, each with `zmm,tmm,r32` (GPR in `EVEX.vvvv`) and `zmm,tmm,imm8` (vvvv reserved). `zmm` is in ModRM.reg and `tmm` in ModRM.rm; all use `B64.NM` with `P2=48` (LL=2, V'=1, aaa=0).
- First use of `B64`, a GPR vvvv, and tmm rm on EVEX: the generator allows `B64` on EVEX; `emit_evex_modrm` allows `RegDef.tmm` (code≤7); the EVEX vvvv check allows `reg_is_gpr()`; the decoder's `render_reg` GPR branch rejects code>15.
- pp encoding is `00=NP/01=66/10=F3/11=F2`; measurement shows `rowd`/`bf16l` are F3, `bf16h`/`phl-imm` are F2, `phh` is NP, and `phl-reg`/`tilemovrow` are 66. The first draft reversed F2/F3 and was corrected after red-phase byte comparison.
- Capability key `amx-avx512` (parents `amx-tile,avx512f`, keys 96→**97**) attached to no model; `sapphirerapids` still rejects these forms.
- No memory operands, so no new xref entries. NASM lacks `LONG` metadata for `AMXAVX512` and wrongly accepts `bits 16/32`; this repo rejects per SDM with `B64`, recorded as BUG-046.
- Verification: red phase `test_lang_asm` 19 failures (17 positives + two capability negatives) and 12 `test_lang_disasm` DecCase failures; green phase **12520** / **7487** all green, matrix 1203→**1219** entries (1195 byte-identical, zero EXPECT mismatches); mnemonics 1686→**1692**, forms 3487→**3499**, `insns.dat` 4241→**4256** lines, type words 91 unchanged, keys 96→**97**, registers 212 unchanged; audit candidates 47, successes 1231, and undecided 599 unchanged (the probe template has no `zmm`+`tmm`), with `--check` byte-identical.

## 2026-12-01: SHA512 / SM3 / SM4 (TC-225 / ADR-0165)

- Add eight rows / eight mnemonics, all through the existing VEX path with zero encoder/decoder/generator changes: `vsha512msg1` (`ymm,xmm`, `VEX.F2.0F38:CC`), `vsha512msg2` (`ymm,ymm`, `CD`), `vsha512rnds2` (`ymm,ymm,xmm`, `VEX.NDS.F2.0F38:CB`), `vsm3msg1`/`vsm3msg2` (`xmm,xmm,xmm`, `NP`/`66`, `DA`), `vsm3rnds2` (plus imm8, `VEX.NDS.66.0F3A:DE`), `vsm4key4` (`vx,vx,vx/mvx`, `F3`), and `vsm4rnds4` (same shape, `F2`).
- Width policy: SHA512 destinations are always ymm with mixed source widths, which `vx`'s equal-width constraint cannot express, so fixed-width type words `ymm`/`xmm` are used and VEX.L is derived from the first operand; SM3 is 128-bit only, also written as fixed `xmm` to avoid wrongly accepting ymm; SM4 uses `vx` for shared width, with one row covering xmm/ymm and same-width memory.
- Measured pp is SHA512=`F2`, SM3 msg1=`NP` and msg2/rnds2=`66`, and SM4 key4=`F3` and rnds4=`F2`. The first draft wrote SHA512 as `66` and both red-phase byte comparison and iced-x86 decoding reported `(bad)`; corrected.
- Add capability keys `sha512`/`sm3`/`sm4` (parents `avx`, `[isa]` 97→**100**) attached to no model; `xref_access.dat` gains only two SM4 entries (`- r r`), since SHA512/SM3 have no memory sources.
- Two NASM 3.02 lax behaviors are not followed: it encodes `vsm4key4 zmm` as EVEX (SDM has no such form) and truncates `vsm3rnds2 ..., 0x100` to `00`; this repo reports width and range errors respectively.
- Verification: red phase all eight mnemonics `AS121`; green phase `test_lang_asm` 12610→**12674** and `test_lang_disasm` 7583→**7679**, with 16 new `tc225-*` matrix entries all `same`; mnemonics 1692→**1700**, forms 3503→**3511**, `insns.dat` 4260→**4272** lines, type words 91 unchanged, keys 97→**100**; audit candidates 44→**43**, successes 1234→**1235**, undecided 599 with `--check` consistent.

## 2026-12-01: Intel RAO-INT (TC-226 / ADR-0166)

- Add four mnemonics / eight forms, all through the existing SSE path with zero C changes: `aadd`/`aand`/`aor`/`axor` share opcode `0F 38 FC` with pp values `NP`/`66`/`F2`/`F3` respectively; each mnemonic has `m32,r32` and `m64,r64` rows, encoded as store form `/s` (ModRM.reg=source, rm=destination) with REX.W given explicitly by `SSE.W` on the 64-bit rows.
- The destination uses `m32`/`m64` (memory-only) and the source `r32`/`r64`; the memory width prefix may be omitted because width comes from the source operand, so `aadd [rax], eax` is a valid 32-bit form (consistent with NASM/iced), but a register cannot be the destination and there is no 16-bit form.
- Mode criterion: NASM 3.02 rejects `bits 32`/`bits 16` (metadata includes `LONG`), while LLVM's `i686` MC tests and iced's 16/32/64-bit decoding all accept; this repo treats the encoding as mode-unrestricted and adds no SSE `B64`.
- Add capability key `rao-int` (parent `i686`, `ortho`, `min_bits 32`, `[isa]` 100→**101**) attached to no model; `xref_access.dat` gains four `x r` entries (the destination is read then written).
- Verification: red phase all four mnemonics `AS121`; green phase `test_lang_asm` 12674→**12710** and `test_lang_disasm` 7679→**7751**, with 12 new `tc226-*` matrix entries all `same`; mnemonics 1700→**1704**, forms 3511→**3519**, `insns.dat` 4272→**4284** lines, type words 91 unchanged, keys 100→**101**; audit candidates 43→**39**, successes 1235→**1239**, undecided 599 with `--check` consistent.

## 2026-12-01: NASM Aliases and `movsxd r32` (TC-227 / ADR-0167)

- The data layer adds only one row: `movsxd gpr32,rm32 GPR.B64.NONE:63/r`, i.e. SDM's `MOVSXD r32, r/m32` (no REX.W, long mode only); complementary to `arpl`'s `N64`, `bits 32` `63 /r` still decodes as `arpl`.
- The alias layer adds six static entries in `lang_asm.c`: four width-fixing aliases (`movsxb`/`movsxw`/`movzxb`/`movzxw`) fill the source operand's `width` to 1 or 2 before matching (memory sources equivalently write `byte`/`word`, and register sources are checked for equal width), and two pure-rename aliases (`salx`→`shlx` and `vbcstnebf16ps`→`vbcstnebf162ps`) only swap the mnemonic and then go through existing data rows. Both are source-level only; disassembly still outputs the base mnemonic, and `lang_is_mnemonic()` recognizes them too.
- Do not register SDM-undefined `MOVSX/MOVZX r16, r/m16`: although `movsx ax, bx` (`66 0F BF`) is accepted by NASM and iced, Intel SDM has no such form, so `movsxw ax, *`/`movzxw ax, *` report `AS105` and the two 16-bit-destination audit cases remain candidates.
- Accountability: NASM encodes `bswap ax` as `86 C4` (`xchg al, ah`) and `jmpe ax` as `66 0F 00 F0` (`0F 00 /6` is unallocated and iced decodes `(bad)`), recorded as BUG-048 in `docs/external-tools/nasm-bugs.md`; this repo maintains rejection.
- Verification: red phase six aliases `AS121` and `movsxd eax` `AS105`; green phase `test_lang_asm` 12710→**12771** and `test_lang_disasm` 7751→**7763**, with 15 new `tc227-*` matrix entries all `same`; mnemonics 1704 unchanged, forms 3519→**3520**, `insns.dat` 4284→**4287** lines, type words 91 unchanged, keys 101 unchanged; audit candidates 39→**34**, successes 1239→**1244**, undecided 599 with `--check` consistent.
## 2026-12-01: Three Future ISA Items: MSR Access and Bit Reverse (TC-229 / ADR-0169)

- Add three data rows: `urdmsr r64,r64 SSE.F2.0F38:F8/s` (first operand in ModRM.rm) and `uwrmsr r64,r64 SSE.F3.0F38:F8/r` (first operand in ModRM.reg), attached to the existing `x86-64` key, with opposite directions and only F2/F3 differing; and `vbitrev vzx,vzx/mvzx EVEX.NP.M6:81/r.TFV` on the new `avx512bmm` key. Encoder, decoder, and lexer are unchanged.
- Add capability key `avx512bmm` (manual F.1.115; `CPUID.(EAX=7,ECX=1):EAX[6]`) with dual parents `avx512f,avx512vl`: `vbitrev`'s `vzx` covers xmm/ymm, and attaching only `avx512f` would report "requires AVX-512VL" under `cpu avx512bmm` (isomorphic to `avx10-1`). The key must be written at the end of `[isa]` (after `rao-int` and before `[cpu]`), since inserting it in the middle would reorder all later mask bits and enlarge the generated diff. No existing CPU model carries it.
- `vbitrev`'s disp8 scales by TFV (for xmm/ymm/zmm, `[rax+128]` gives disp8 `08`/`04`/`02` respectively) and `{k}{z}` is carried by EVEX.aaa/z with no `NM`; `xref_access.dat` records `w r`.
- `URDMSR reg64,imm32` and `UWRMSR imm32,reg64` are VEX-encoded with the immediate first, a direction the form model cannot express and the audit templates do not cover, so they are left unimplemented.
- Verification: red phase 12 assembly failures and all 11 `tc229-*` matrix entries mismatched; green phase `test_lang_asm` 12815→**12848** and `test_lang_disasm` 7763→**7816**, matrix 1296→**1307** (1283 `same`, zero mismatches); mnemonics 1704→**1707**, forms 3520→**3523**, keys 101→**102**; audit candidates 23→20 and successes 1255→1258, undecided 599 with `--check` consistent.

## 2026-12-02: Four APX EVEX map4 Forms (TC-230 / ADR-0170)

- The first batch only handles R0–R15 forms of `push2`/`push2p`/`pop2`/`pop2p`: `EVEX.LIG.NDD.B1.[W.]NP.M4:FF/6` (push) and `8F/0` (pop), with the W bit distinguishing the p suffix. Add the `apx` key (parent `x86-64`, no model attached) at the end of `[isa]`. The generator's `MAP`/`ENC_EVEX_RE` allow `M4`; `parse_evex()` no longer rejects `mm==4`, and `BUCKET_MAPS=11` already covers map4 with no expansion needed.
- `NDD` (role=2) matches the measured field assignment: vvvv=first operand and ModRM.rm=second; fixed `/6`/`/0` cannot be written as `/r`. **Two flags added during implementation**: `B1` makes EVEX.b always 1 (NASM measurement shows P2=`18`, neither broadcast nor rounding), adding an `evexb` field to `InsnForm` and preventing the disassembler from rendering `{sae}`; `LIG` prevents GPR operands from being derived as LL=0 and wrongly requiring AVX-512VL. Only B1 rows output the new field, keeping the generated-table diff small.
- The REX2 `D5 <payload> <opc>` path for `pushp`/`popp` and EGPR R16–R31 are separate batches; colon aliases (`pop2 rax:rbx` has different bytes from the comma form) and explicit `{evex}`/`{rex2}` are left for later.
- Verification: red phase eight assembly failures, six disassembly failures, and all six `tc230-*` matrix entries mismatched; green phase `test_lang_asm` 12848→**12881** and `test_lang_disasm` 7816→**7865**, matrix 1307→**1313** (1289 `same`, zero mismatches); mnemonics 1707→**1711**, forms 3523→**3527**, keys 102→**103**, `insns.dat` 4292→**4300** lines; audit 1258/20/599→**1262/16/599** with `--check` consistent.

## 2026-12-02: Two APX REX2 Forms (TC-231 / ADR-0171)

- Add a **twelfth encoding kind** `kind=12` (`REX2.<base>/r`), corresponding to `D5 <payload> <base|reg3>`: payload bit3 is W (always 1), bit0 is reg's bit3, and the opcode's low three bits are reg's bits 2:0. One row each for `pushp`/`popp` (`opc` stores base opcodes `50`/`58`), attached to the existing `apx` key with a single `r64` operand, with no new capability key or `InsnForm` field.
- The generator adds `ENC_REX2_RE` and validation for kind 12; the encoder's `emit_rex2_form()` emits only in 64-bit mode and checks `code < 16` (the EGPR batch is not open, so silent truncation is forbidden). The decoder's `parse_rex2()` strictly accepts payload `08`/`09`, normalizing `c->opc` to the **base opcode** before bucket lookup; because `50`/`58` overlap with legacy push/pop, `BUCKET_CLASSES` expands from four to five with kind 12 exclusively in class 4, and `render_kind12()` uses `render_reg()` to render r64 without ModRM.
- Evidence collection (`temp/probe_rex2.py`): `pushp rax`=`d5 08 50`, `pushp r8`=`d5 09 50`, `popp r15`=`d5 09 5f`; `pushp r16`=`d5 18 50` shows payload bit4 is reg[4], rejected per ADR-0171 D4 (`db`) and left to the EGPR batch. NASM's two-operand `pushp rax,rbx` is actually a `push2p` rename, outside the audit templates and registered as a known deviation.
- Verification: red phase eight assembly failures, six disassembly failures, and all six `tc231-*` matrix entries mismatched; green phase `test_lang_asm` 12881→**12911** and `test_lang_disasm` 7865→**7923**, matrix 1313→**1319** (1295 `same`, zero mismatches); mnemonics 1711→**1713**, forms 3527→**3529**, keys still 103, `insns.dat` 4300→**4302** lines; audit 1262/16/599→**1264/14/599** with `--check` consistent; Debug/Release each **284/284**, zero warnings.

## 2026-12-02: APX EGPR R16–R31 (TC-232 / ADR-0172)

- Add only data rows and extension bits, with no new mnemonic/form/capability key: `tools/regs.dat` gains 16 rows `r16`–`r31` (width 8, codes 16–31, fifth column `apx`), increasing generated `REGS[]` from 212 to **228** registers. To allow "no flags but a cpu column", `gen_cpu_tables.py` accepts `-` as a no-flag placeholder (same convention as `xref_access.dat`). Do not register `r16d`/`r16w`/`r16b`: NASM rejects them in this family and `regs.dat` is a global name table, so adding them would open unintended encoding paths in other instructions.
- EVEX map4's extension-bit placement differs from vector forms (NASM 3.02 measurement): vvvv bit4 is still carried by P2 bit3 (V', complemented), while ModRM.rm's bit4 lands in **P0 bit3** (B4, **not complemented**: 1 for `r16`/`r31` and 0 for `rax`), with X3 (bit6) always set under this mapping. `emit_evex_prefix()`'s P0 mask is `0xF8` when `map == 4` and remains `0xF0` otherwise (bit3 always 0, unchanged bytes); `parse_evex()` symmetrically allows bit3 only for map4 and restores rm's bit4 from it.
- REX2 high registers are opened up: the payload formula adds `(code >> 4) << 4`, i.e. `08/09` (R0–15) and `18/19` (R16–31); the decoder's `parse_rex2()` accepts both and restores `reg = (opc & 7) | ((payload & 1) << 3) | (payload & 0x10)`.
- The disassembler allows GPR `code > 15` only in APX contexts: a new `render_reg_apx()` is used in one place each for `kind=12` and map-4 GPR paths, while `render_reg()`'s 0..15 criterion and all existing call sites are unchanged — otherwise ordinary decoding would turn illegal bytes into `r16`–`r31`, breaking "decoded results can be re-encoded".
- Memory addressing remains unsupported (ADR-0172 §6): `emit_modrm()` emits only `code & 7`, so using an EGPR as a base/index would silently encode the wrong address. `dispatch_insn()` intercepts at the unified entry and reports the new diagnostic `AS264` (only for GPR widths 1/2/4/8; VSIB vector indices can reach 31 and are unaffected).
- Verification: red phase 11 matrix mismatches, 23 assembly failures, and eight disassembly failures; green phase `test_lang_asm` 12911→**12949** and `test_lang_disasm` 7923→**8023**, matrix 1319→**1330** (1306 `same`, zero mismatches); mnemonics 1713 and forms 3529 unchanged, `insns.dat` still 4300 lines, keys still 103, diagnostic codes 504→**505** (coverage 882/882); audit 1264/14/599 and `--check` unchanged (templates use only R0–R15); Debug/Release each **284/284**, zero warnings.

## 2026-12-02: r16 Destination Forms of `movsx` / `movzx` (TC-233 / ADR-0173)

- Only two data rows are added: `movsx gpr16,rm16 GPR.0F:BF/r i386` and
  `movzx gpr16,rm16 GPR.0F:B7/r i386`, each placed immediately after the
  `gpr16,rm8` row of the same mnemonic to preserve the generator constraint that
  forms of one mnemonic stay adjacent. Forms 3529→**3531**, mnemonics remain 1713,
  capability keys remain 103, and `insns.dat` grows 4302→**4307** lines (including
  two comment blocks). The encoder path needs no change: a 16-bit destination
  already goes through the existing 0x66 prefix logic (`movsx ax, bl` was verified
  earlier).
- A hard-coded rejection in the width-alias branch of `src/lang_asm.c` is removed;
  its comment claiming "SDM has no r16,r/m16 form" was **false** — the MOVSX/MOVZX
  entries in SDM Vol.2B explicitly list `0F BF /r MOVSX r16, r/m16` and
  `0F B7 /r MOVZX r16, r/m16`, and the NASM manual appendix F and the actual bytes
  agree on all three points. Keeping it contradicted the data table (a form exists
  but the assembler rejects it) and kept the two aliases `movsxw`/`movzxw`
  misreporting.
- The disassembler matcher is unchanged: the new rows hit `width_ok(2)` in pass one.
  Previously `66 0F BF C3` matched no row in pass one and fell through to pass two,
  which treated `66` as a pure prefix and matched `gpr32,rm16`, emitting
  `movsx eax, bx` and re-encoding to `0F BF C3` — a **broken round-trip**. With the
  new rows the same bytes decode as `movsx ax, bx` and the round-trip is restored.
  This defect was fixed incidentally in this batch and has a dedicated round-trip
  case.
- Two old assertions based on the same false premise are flipped in the same batch:
  `movzx ax, ax` (previously judged "destination width must exceed source width")
  and `movsxw ax, bx`/`movzxw ax, bx` (previously judged "SDM has no such form").
  NASM encodes `movzx ax, ax` as `66 0F B7 C0`: the spelling is pointless but the
  encoding is legal and conflicts with no "same-width extension" criterion.
- Bare memory still requires an explicit width word: `movsx ax, [rbx]` reports
  `AS119` (with a 16-bit destination both rm8 and rm16 are possible and must be
  disambiguated), consistent with NASM's `invalid operand sizes`; no inference of
  source width from destination width is performed.
- Verification: red phase eight assembly failures, 16 disassembly failures
  (including two broken round-trips) and nine matrix mismatches; green phase
  `test_lang_asm` 12949→**12981** and `test_lang_disasm` 8023→**8090**, matrix
  1330→**1340** (1316 `same`, 1320 NASM passes, zero mismatches); audit
  1264/14/599→**1268/10/599** with `--check` consistent; diagnostic call sites
  882→**881** (one `AS105` call site removed, coverage still 100%), codes still 505;
  Debug/Release each **284/284**, zero warnings.

## 2026-12-02: EVEX Forms of APX Integer `add` and `{evex}`/`{nf}` (TC-235 / ADR-0174)

- On the generator side `B1` is withdrawn and `EVEX.b` is derived from role:
  `evexb=1` only when `kind == EVEX && role == NDD && map == M4`. Previously setting
  it for `role == NDD` alone would have wrongly hit the AVX-512 NDD group forms
  (`vprold`/`vpslld` and 25 others, whose b must be 0); restricting to map4 leaves
  `evexb = 1` on only the four rows `push2`/`push2p`/`pop2`/`pop2p`.
- Two row flags and two `InsnForm` fields are added: `NFOK` (this form allows
  `EVEX.aaa` bit 2) and `SEL` (selectable only by an explicit decorator; skipped by
  implicit matching). `SEL` addresses the hazard of "same mnemonic, same operand
  signature, distinguished only by row order": APX rows follow legacy rows as the
  generator requires, so implicit matching normally hits the legacy row first — but
  whenever the legacy row fails on mode, CPU gating or operands (such as an EGPR),
  matching continues and **silently emits APX bytes**. With `SEL` these eight rows
  participate only with `{evex}`/`{nf}`, so row order no longer carries semantics
  (and the safety boundary of INV-04 becomes explicit).
- `add` is split out of `$group arith`: a group macro expands interleaved by
  "member × template" and cannot place one member's EVEX rows next to that
  member's legacy rows — inserting before the group reports
  `forms of 'add' must be consecutive`, and after it reports
  `EVEX form ... must follow the non-EVEX form`. After the split the 11 legacy
  forms are written explicitly row by row (isomorphic to the templates), followed
  immediately by the eight EVEX rows. The cost is that form indices after `add`
  all shift (about 2100 lines of generated diff, semantically comparable).
- Widths are written **level by level**: `gprW`/`gprmW` do not work on the EVEX path
  (the latter cannot recover register width in disassembly), and `rm64` reports
  `AS120` for explicit `qword`. Loads use `r64/m64` and stores use `m64`; explicit
  width words are accepted in both directions. Eight rows = four loads
  (`02`/`03`, with `66` and W distinguishing widths) plus four stores
  (`00`/`01` + `/s`).
- Disassembly interprets NF from `aaa` bit 2 only on map4: AVX-512's `aaa` is a
  full three-bit mask and treating it wholesale would degrade the bytes for
  `{k7}` (`62 B2 FD 47 C7 34 38`) into a five-byte `db`. The `nomask` test and mask
  rendering change in sync to `nf ? 3 : 7`. Rendering: `nf` → `{nf} `; otherwise
  map4 with non-`evexb` and at most two operands → `{evex} ` (without it the bytes
  cannot round-trip because re-assembly falls back to the legacy row).
- New diagnostics `AS265` (`{nf}` on a row without the flag) and `AS266`
  (`{evex}` on a mnemonic with no EVEX form); both dialect spellings are accepted
  for `{evex}`/`{nf}` (disassembly output must re-assemble in the default dialect),
  while `{vex}` stays NASM-only. Decorators are accepted in both positions
  (statement head and immediately after the mnemonic), with the latter implemented
  by slicing forward, so `AS122` is no longer reported.
- Verification: `test_lang_asm` 12991→**13026**, `test_lang_disasm` 8099→**8140**,
  matrix 1343→**1355** (1324 `same`, zero mismatches); forms 3531→**3539**,
  mnemonics 1713 and keys 103 unchanged; diagnostic codes 505→**507** (coverage
  883/883); audit 1268/10/599 with `--check` consistent; Debug/Release each
  **284/284**, zero warnings.

## 2026-12-02: APX Three-Operand ND and `NOOPT` (TC-236 / ADR-0175)

- Roles expand to six values: `4 = NDD3` (`vvvv=op0`, `reg=op1`, `rm=op2`) and
  `5 = NDM` (`vvvv=op0`, `rm=op1`, `reg=op2`). The encoder and disassembler each had
  their own index derivation; this batch unifies them as "derive from role":
  `rm_idx` shifts forward one slot for roles 3/5, `reg_idx` takes 1 for role 4 and
  the last slot for role 5, and `vvvv_idx` takes `op0` for roles 2/4/5.
  `reg_field` correspondingly changes from `ops[0]` to `ops[reg_idx]` — the only
  "one-line change affecting all VEX/EVEX forms" in this batch, with regression
  coverage from the 1340 NASM-passing matrix cases.
- The ND criterion for `EVEX.b` expands from `role == NDD` to
  `role in (NDD, NDD3, NDM)` (still limited to `map == M4`). The disassembler's
  `bcst` path must exclude ND as well: `add rax, [rbx], rcx`
  (`62 f4 fc 18 01 0b`) has b=1 and a memory rm, so the broadcast interpretation
  would demand an `m64` with a BC marker and the whole instruction would degrade
  into a five-byte `db`. `rnd` already excluded `f->evexb`; `bcst` is fixed here.
- The new row flag `NOOPT` is negative: APX three-operand forms **do not take part
  in** NASM's elidable-operand rule (ADR-0074 D3). That rule triggers on "a form
  exists with `nops == n + 1` and `role != 0`" and rewrites the operand list
  **before** matching — without `NOOPT`, `add rax, rbx` would be expanded to
  `add rax, rax, rbx`, silently emitting `62 f4 fc 18 03 c3` where NASM gives
  `48 01 d8`. Neither row order nor `SEL` can help (the former is not involved;
  the latter means "selected only by a decorator").
- Boundary of the fallback criterion: the plan originally said "`role != 0` +
  three operands + `op0` is a GPR", but measurement showed this would wrongly hit
  BMI2 — `bzhi`/`sarx`/`shlx` have exactly that shape and **legitimately depend** on
  the elision rule (`shlx rax, rbx` ≡ `shlx rax, rax, rbx`). The fallback becomes
  "`kind == EVEX && map == M4 && role != 0 && operands ≥ 3`", covering APX only.
- `xref_access.dat` must be split by operand count: when `add` has both two- and
  three-operand forms it reports `'add' has 2 operand counts; write 'add:<n>'`,
  fixed as `add:2  x r` and `add:3  x r r`. The memory-access classification table is
  a hard generator input; think about this bit before adding a form.
- Verification: forms 3539→**3547**; `test_lang_asm` 13071 and
  `test_lang_disasm` 8219; matrix 1370 (1335 `same`, zero mismatches);
  Debug/Release each 284/284, zero warnings; audit 1268/10/599 with `--check`
  consistent.

## 2026-12-02: Automatic REX2 and EGPR Selection (TC-239 / ADR-0177)

- REX2 **adds no forms**: it replaces the REX prefix of the same legacy form
  (`D5 payload`, where `payload = M0 R4 X4 B4 W R3 X3 B3`), with `0x66` still
  before `D5`. Therefore `add`'s 8/16/32/64-bit, register/memory/accumulator/`ibs`/
  `iz` optimizations all automatically reuse the existing row order; form count
  3561, mnemonics 1713 and capability keys 103 are all unchanged.
- `InsnForm` gains an `r2ok` field and GPR specifications gain an `R2OK` flag; this
  batch marks only the 11 legacy rows of `add`. Two matching rules: `{rex2}` admits
  only `r2ok` forms; when an EGPR appears (GPR `code >= 16`), forms that are
  non-EVEX, not kind 12 and not `r2ok` are skipped. The latter makes
  `add rax, r16` land on REX2 (`D5 48 01 C0`) and changes `mov rax, r16` /
  `push r16` from silently encoding `r8` to reporting `AS269`.
- The encoder branches in `emit_gpr_form()` on `enc_rex2 || EGPR present`:
  `build_rex()` is used only for W/high-byte decisions and the actual emission is
  `D5` plus the payload; high-byte registers always report `AS166` (REX2 likewise
  takes away ah/bh/ch/dh), REX2 is allowed only in 64-bit mode (`AS270`), and an
  explicit `{rex2}` additionally requires `cpu apx`.
- The disassembler's `parse_rex2()` expands from "fixed payload + opcode 50–5F" to
  general REX2 (this batch accepts only `M0=0`): it synthesizes `c->rex` (the low
  four bits mirror REX) and `ext4_r`/`ext4_x` (R4/B4), reusing the existing
  `decode_modrm()`/width/rendering paths; general REX2 goes to the class-0 legacy
  bucket and to class 4 only when the `payload` shape belongs to `pushp`/`popp`.
  Candidates admit only `r2ok` forms; kind-4 REX2 text always carries `{rex2} `
  (even when all operands are r0–r15), and memory operands carrying B4/X4 (EGPR
  base/index) degrade directly to `db`.
- New diagnostics `AS267` (`{rex2}` with no REX2 form of matching operand count),
  `AS268` (conflict with `{evex}`/`{nf}`), `AS269` (EGPR with no REX2 form),
  `AS270` (non-64-bit mode); diagnostic codes 507→**511**, coverage 892/892.
- During evidence collection it was found that ADR-0175 §6 recorded the target bytes
  for `add rax, r16` as `D5 18 03 C0` (the `03/r` load direction), whereas tatum's
  existing first choice for `add rax, rbx` is `01/s` (`48 01 D8`) and NASM 3.02
  also emits `D5 48 01 C0`. Under ADR-0002 (row order is semantics) and ADR-0054
  (bytes follow NASM), this batch adopts `D5 48 01 C0`; the old ADR is frozen and
  the difference is registered in ADR-0177 §2.
- Verification: `test_lang_asm` 13026→**13211**, `test_lang_disasm` 8140→**8436**;
  matrix 1355→**1419** (1368 `same`, 1383 NASM passes, zero mismatches);
  Debug/Release each **284/284**, zero warnings; audit 1268/10/599 with `--check`
  consistent (templates contain no EGPR/REX2).

## 2026-12-02: EVEX and REX2 Expansion for the Remaining APX arith Members (TC-240 / ADR-0178)

- `$group arith` is split into `arithnf` (`or`/`and`/`sub`/`xor`, EVEX rows with
  `NFOK`) and `arithcc` (`adc`/`sbb`, without), each with 11 legacy + 30 EVEX
  templates; `cmp`'s 11 legacy rows are written explicitly with no new EVEX.
  Because group macros expand interleaved by "member × template", forms of one
  mnemonic remain contiguous; the two groups do not overlap with `cmp`, so the
  binary-search precondition of `INSN_DEFS` is preserved.
- Opcode placeholders in templates use `{p}`/`{p+1}`/`{p+2}`/`{p+3}`, and the
  immediate group number must be written `{p//8:X}` (`or`=/1, `adc`=/2,
  `sbb`=/3, `and`=/4, `sub`=/5, `xor`=/6, `cmp`=/7); copying `add`'s `/0`
  passes generation and is exposed only by byte-level cross-checking.
- `xref_access.dat`: `or`/`and`/`sub`/`xor`/`adc`/`sbb` all have both two- and three-operand forms and are split per TC-236's precedent into `adc:2  x r` and `adc:3  x r r`; `cmp` still has only two operands.
- `R2OK` extends from `add` to the 11 legacy rows of seven arith mnemonics (77 rows total), with zero encoder/decoder REX2-path changes, so `cmp {rex2}` becomes available.
- Verification: forms 3561→**3741**, mnemonics 1713 and capability keys 103 unchanged; `test_lang_asm` 13211→**13307** and `test_lang_disasm` 8436→**8641**; matrix 1419→**1470** (1410 `same`, 1427 NASM passes, zero EXPECT mismatches); iced 276 cases, 0 mismatch; Debug/Release each **284/284**, zero warnings; audit `--check` consistent.

## 2026-12-02: APX Unary and Shift EVEX Forms (TC-241 / ADR-0179)

- `$incdec` gains four EVEX templates (`FE`/`FF` `/p`, `NFOK`+`SEL`); `$negnot`
  splits into explicit `neg` (`NFOK`) and `not` (no `NFOK`) with two legacy and four EVEX rows each;
  `$shift4` and `$rot` each gain 12 EVEX templates, with `sal` receiving 12 matching rows.
- The twelve shift shapes are three count tiers × four widths: `cl` (`D2`/`D3`), implicit 1
  (`D0`/`D1` + `n1`), and imm8 (`C0`/`C1` + `ibu`); `D0/D1` rows come before
  `C0/C1` so `shl {evex} rax, 1` selects the shorter implicit-1 form.
- **rm first, `cl` last**: the existing EVEX path assumes "the final operand is rm". This batch aligns three places to one criterion — the generator's `rm_idx` skips a trailing `cl` during validation; `emit_evex` uses `rm_last` to locate ModRM.rm; EVEX decoding likewise uses `rm_last` while rendering still covers
  `cl`. `n1` writes no byte at encoding time and reads no byte at decoding time, directly outputting `1` (consistent with legacy `roles_of`).
- EVEX encoding specs gain `+ibu`/`+n1` suffixes (previously only `+ibs`/`+iz`), sharing validation branches with ADR-0176's `+ibs`/`+iz`; `n1`'s `ib` is still 1 (participating in rm location), with the byte count zeroed by `imm == IMM_N1`.
- Verification: forms 3741→**3853**, mnemonics 1713 and capability keys 103 unchanged;
  `test_lang_asm` 13307→**13423** and `test_lang_disasm` 8641→**8861**;
  matrix 1470→**1524** (1455 `same`, 1479 NASM passes, zero EXPECT mismatches,
  including three `diff` and four `gap` entries); iced 276 cases, 0 mismatch;
  Debug/Release each **284/284**, zero warnings; audit `--check` consistent.

## 2026-12-02: REX2 Expansion for APX `mov`/`jmp`/`call` (TC-242 / ADR-0180)

- Mark `mov`'s 12 legacy GPR rows and `jmp rm64`/`call rm64` with `R2OK`; forms
  3853, mnemonics 1713, and capability keys 103 are unchanged, and forms with
  `r2ok` set go 88→**102** (ADR-0180 originally wrote 77→91, missing `add`'s 11 rows; the generated table measurement is authoritative).
- The encoder changes only in the elf64 `mov r64, sym` movabs special case: with
  `{rex2}` or an EGPR, replace `48 B8` with `D5 <08|B3|B4> B8`, leaving the 8-byte field and
  `R_X86_64_64` relocation unchanged; the general GPR path is untouched.
- Three decoder additions: the `/o` opcode register's bit4 comes from payload.B4; `imm_len` gains
  `idz` → 4; `idz` is valid only under REX2 with W=0 and no `0x66`, with the immediate printed
  unsigned (`D5 10 B8 FF FF FF FF` → `{rex2} mov r16, 0xffffffff`) so re-encoding
  lands back on the same `idz` row. Non-REX2 `B8` is still taken first by `gpr32,imm`, and `REX.W B8` still uses
  `io`, leaving existing bytes unaffected.
- Leftover: EGPR memory bases (`AS264`), `mov`'s segment-register rows, `{rex2} jmp rel`
  (`AS105`), and legacy `push`/`pop` REX2; `M0=1` `D5` bytes are first taken by legacy
  `aad` (`D5 /n+ib`), which is existing behavior.
- Verification: `test_lang_asm` 13423→**13505** and `test_lang_disasm` 8861→**9090**,
  `test_lang_obj` 702→**713**; matrix 1524→**1558** (1488 `same`, 1513
  NASM passes, zero EXPECT mismatches, including three `gap` entries); iced all green;
  Debug/Release each **284/284**, zero warnings; audit `--check` consistent.

## 2026-12-02: REX2 Expansion for Legacy `push`/`pop` (TC-243 / ADR-0181)

- Mark `push`/`pop`'s eight legacy rows (gpr16, gpr64, m16, m64) with `R2OK`;
  forms 3853, mnemonics 1713, and capability keys 103 are unchanged, and forms
  with `r2ok` set go 102→**110**.
- Pure data rows: zero encoder/decoder changes. The general REX2 branch follows D64/D16 to emit W=0,
  and `/o`'s low three opcode bits plus payload.B3/B4 were made ready by TC-242; the decoder still goes
  through class 0's `f->r2ok` gate. Legacy `push`/`pop` (W=0) and `pushp`/`popp`
  (W=1, kind=12) are separated by payload bit3.
- Leftover: `push`/`pop` immediates (`{rex2} push 1` = `D5 00 6A 01`, rejected here with
  `AS105`), segment-register `FIXED` rows, and EGPR memory bases (`AS264`).
- Verification: `test_lang_asm` 13505→**13555** and `test_lang_disasm` 9090→**9214**;
  matrix 1558→**1578** (1507 `same`, 1533 NASM passes, zero EXPECT mismatches,
  including existing `gap` and `diff` entries); iced 276 cases, 0 mismatch; Debug/Release each
  **284/284**, zero warnings; audit `--check` consistent.

## 2026-12-02: REX2 M0=1 0F Map and Same-Family Expansion (TC-244 / ADR-0182)

- Mark 16 legacy rows of `test`/`imul`/`mul`/`div`/`idiv` and four gpr64 rows of
  `mov cr/dr` with `R2OK`; forms 3853, mnemonics 1713, and capability keys 103 unchanged,
  with `r2ok` forms going 110→**130**.
- Generator: remove the defensive check "`R2OK` only allowed on map0" (added in ADR-0177 when the decoder
  had not implemented M0=1) and allow both `NONE` and `0F` maps.
- Encoder unchanged: the general REX2 branch emits payload bit7 when `f->map != 0` and skips
  `0x0F`, with `/o`, `/N`, `/r`, `/s`, and immediate shapes all reused.
- Decoder `parse_rex2()` accepts M0=1 (`c->map = 1`); `D5 88 AF C3` →
  `{rex2} imul rax, rbx` and `D5 80 22 C0` → `{rex2} mov cr0, rax`, with the other `r2ok` gate and `{rex2}` rendering unchanged.
- `test`'s `A8`/`A9` accumulator rows are not marked `R2OK`: REX2 goes through `F6/0`/`F7/0`,
  consistent with NASM 3.02, and non-REX2 `48 A9 …` bytes are unchanged.
- Leftover and deviations: EGPR memory bases (`AS264`), and the two-operand `imul` immediate
  difference between `69/iz` and NASM's `6B/ibs` recorded as `diff` (existing shortest-form choice, ADR-0182 D7).
- Verification: `test_lang_asm` 13600→**13625** and `test_lang_disasm` 9265→**9416**;
  matrix 1578→**1607** (1534 `same`, 1562 NASM passes, zero EXPECT mismatches,
  including existing `gap`/`diff` entries); iced 276 cases, 0 mismatch; Debug/Release each
  **284/284**, zero warnings; audit `--check` consistent.

## 2026-12-02: REX2 Expansion for Legacy Unary and Shift Forms (TC-245 / ADR-0183)

- Add `R2OK` to eight rows of `inc`/`dec`/`neg`/`not` and 48 legacy GPR rows of
  `shl`/`shr`/`sar`/`sal`/`rol`/`ror`/`rcl`/`rcr`; forms 3853, mnemonics 1713, and
  capability keys 103 unchanged, with `r2ok` forms going 130→**186**.
- Encoder unchanged: these three families all have map-0 opcodes and `/X` group numbers below 8, so the general REX2 branch emits W by `width` and B3/B4 by register number, with `0x66` still before `D5`; implicit-1 `D0`/`D1` selection and the `ibu` immediate path are fully reused.
- Decoder unchanged: the map-0 path of `parse_rex2()` decodes directly; `D5 08 FF C0` →
  `{rex2} inc rax`, `D5 18 D1 E0` → `{rex2} shl r16, 1`, and `D5 08 D1 50 08`
  → `{rex2} rcl qword [rax+0x8], 1`; `sal` shares encoding with `shl` and renders as
  `shl` by row order.
- `inc`/`dec`'s `40+r` short forms are `N64` and are not marked; in long mode `inc ax` uses
  `FF /0` (`66 D5 00 FF C0`).
- Leftover and deviations: EGPR memory bases (`AS264`); `shld`/`shrd` and the `bt` family in separate batches.
- Verification: `test_lang_asm` 13625→**13723** and `test_lang_disasm` 9416→**9732**;
  matrix 1607→**1654** (1576 `same`, 1606 NASM passes, zero EXPECT mismatches,
  including existing `gap`/`diff` entries); iced 276 cases, 0 mismatch; Debug/Release each
  **284/284**, zero warnings; audit `--check` consistent.

## 2026-12-02: EGPR Memory Bases/Indices and Push Immediates (TC-246 / ADR-0184)

- Mark `push imm`'s two rows `GPR.NONE:6A/n+ibs` and `GPR.NONE:68/n+iz` with
  `R2OK`; forms 3853, mnemonics 1713, and capability keys 103 unchanged, with `r2ok`
  forms going 186→**188**. W is naturally 0 from existing width derivation (`ibs` row width 0 and `iz` row
  `imm_target_width()` yields 4 under bits 64).
- The encoder removes the entry-level `AS264` interception and instead calls
  `reg_cpu_allows()` for EGPRs used as memory bases/indices (reusing `AS085` for capability gaps); matching adds a filter allowing memory EGPRs only on kind 4 with `r2ok`, since EVEX/VEX memory bases have only three bits and must not be silently truncated. When no form matches, a memory EGPR reports `AS264` (form has no B4/X4) and a register EGPR still reports `AS269`.
- `emit_gpr_form()`'s EGPR detection extends to memory bases/indices; the payload emits B3/X3 and B4/X4 by
  `code & 8` and `code & 16` respectively (the `me.rex_b`/`rex_x` flags, which only express
  `code >= 8`, cannot be used or r16–r23 would set B3 wrongly).
  `[reg*s]` address compression and the forced disp8 when the base's low three bits are 5 are reused unchanged.
- Decoder `parse_rex2()` records payload bits 4/5 as `mem_base4`/
  `mem_index4`; `decode_modrm()` adds these bits to SIB and no-SIB bases and indices, treating an index whose low three bits are 4 as an EGPR index by X4; `render_mem()` uses `render_reg_apx()` in the REX2 context. `mod=00 rm=101 + B4` and SIB base=101 + B4 are rejected outright to avoid dropping undecodable bits.
- Leftover and deviations: EGPR memory forms of `lea`, `shld`/`shrd`, and the `bt` family;
  `push`/`pop` segment registers and 32-bit EGPR addresses (`0x67`) in separate batches.
- Verification: `test_lang_asm` 13723→**13785** and `test_lang_disasm`
  9732→**9946**; matrix 1654→**1685** (1611 `same`, 1636 NASM passes,
  zero EXPECT mismatches, including existing `gap`/`diff`); iced 276 cases, 0 mismatch;
  Debug/Release each **284/284**, zero warnings; audit `--check` consistent.

## 2026-12-02: REX2 Expansion for `lea` and the `shld`/`shrd`/`bt` Families (TC-247 / ADR-0185)

- Mark `lea gprW,memg` with one row, eight rows from `bt`/`bts`/`btr`/`btc` `/s` and
  `0F BA/4..7+ib`, and four rows from `shld`/`shrd` `/s` and `+ib` with `R2OK`;
  `R2OK` form count 188→**201**, while forms 3853, mnemonics 1713, and
  capability keys 103 remain unchanged.
- Pure data rows: all four families are legacy GPR forms with `kind == 4`, so encoder and decoder are
  unchanged. Both sides of `/s`, the imm8 of `BA/4..7`, and `cl` and immediates of `shld`/`shrd` are all already in existing emission and rendering paths; EGPR bit4 goes into payload R4/B4/X4 and the low three bits remain in ModRM/SIB.
- Decoder candidate filtering requires only `f->r2ok`, so `D5 8D` and `D5 0F A3/AB/
  B3/BB/BA/A4/A5/AC/AD` now decode to re-encodable text with `{rex2}`; `lea`'s
  `memg` width sharing still renders as `qword`.
- Leftover and deviations: `push`/`pop` segment registers, APX EVEX/NF forms of the `bt` family,
  32-bit EGPR addresses (`0x67`), and `{rex2}` combined with `{vex}`/`{evex}` in separate batches.
- Verification: `test_lang_asm` 13785→**13851** and `test_lang_disasm`
  9946→**10214**; matrix 1685→**1709** (1634 `same`, 1658 NASM passes,
  zero EXPECT mismatches, including existing `gap`/`diff`); iced 276 cases, 0 mismatch;
  Debug/Release each **284/284**, zero warnings; `check_insn_tables.py` passes.

## 2026-12-02: REX2 for Segment-Register Push/Pop (TC-248 / ADR-0186)

- Change the encoding specs of four rows — `push fs`/`push gs`/`pop fs`/`pop gs` — to
  `FIXED.R2OK.0FA0/0FA8/0FA1/0FA9`; `R2OK` forms go 201→**205**,
  with forms 3853, mnemonics 1713, and capability keys 103 unchanged.
- `R2OK` extends from a GPR flag to a FIXED prefix flag: `ENC_FIXED_RE`'s prefix group gains
  `R2OK` and requires the fixed bytes to begin with an opcode (not `0x66`/`F2`/`F3` or REX
  `0x40-0x4F`), or payload M0 and "skip 0F" would be misaligned.
- The assembler's `kind == 2` path emits `D5 <payload>`: when `fix[0] == 0x0F` the payload
  is `0x80` and that byte is skipped, otherwise it is `0x00`; `66` (if present) remains before `D5`.
- Decoder `render_kind2()` allows a synthesized REX, validates the payload as `0x80`/`0x00` by
  `fixed_split()`'s map, and prefixes text with `{rex2} `; `D5 88 A0` (W=1) still falls
  back to `db`.
- Leftover and deviations: es/cs/ss/ds do not get `R2OK` (rejected in long mode and by NASM); APX EVEX/NF forms of the
  `bt` family, 32-bit EGPR addresses, and `{rex2}` combined with `{vex}`/`{evex}` in separate batches.
- Verification: `test_lang_asm` 13851→**13871** and `test_lang_disasm`
  10214→**10257**; matrix 1709→**1715** (1639 `same`, 1663 NASM passes,
  zero EXPECT mismatches); iced 276 cases, 0 mismatch; Debug/Release each
  **284/284**, zero warnings; `check_insn_tables.py` passes.

### TC-249 / ADR-0187: 32-bit EGPR Addresses (`r16d`–`r31d` and `0x67`)

- Background: previously `regs.dat` registered only `r16`–`r31`, with a comment claiming "NASM rejects r16d";
  NASM 3.02 measurement shows it accepts `r16d`–`r31d` as GPRs and 32-bit address registers.
- Data: add 16 rows to `regs.dat` (width 4, codes 16–31, cpu `apx`) and regenerate
  `lang_cpu_tables.h` (228→**244** registers); the comment is rewritten to match.
- Assembler unchanged: address size is decided by base/index width (ADR-0023), and a 4-byte register
  makes `0x67` emit before `D5`; `R2OK` and payload B4/X4 reuse existing paths.
  `mov eax, [r16d]` = `67 D5 10 8B 00`, `mov eax, [r16d*4]` =
  `67 D5 20 8B 04 85 00000000`, and `mov r16d, eax` = `D5 10 89 C0`.
- Disassembly: `render_reg_apx()` allows `width == 4` (`r<code>d`), shared between register operands
  and 32-bit addresses; B4 on `mod=00 rm=101` is still rejected.
- Text changes: `B8+rd id` (W=0) now hits the `gpr32` form first, so
  `D5 10 B8 FF FF FF FF` changes from `{rex2} mov r16, 0xffffffff` to
  `{rex2} mov r16d, -0x1` (same criterion as `mov eax, -0x1`, with unchanged byte round-trip);
  ADR-0180 D3's idz rendering criterion is superseded by this batch.
- Leftover: APX EVEX/NF forms of the `bt` family, `r16w`/`r16b` names, and `{rex2}` combined with `{vex}`/
  `{evex}`.
- Verification: `test_lang_asm` 13871→**13923** and `test_lang_disasm`
  10257→**10348**; matrix 1715→**1726** (1672 NASM passes, 1648 byte-identical,
  zero EXPECT mismatches); iced 276 cases, 0 mismatch; Debug/Release each
  **284/284**, zero warnings; `check_insn_tables.py` passes.

### TC-250 / ADR-0188: 8/16-bit EGPR Names (`r16w`–`r31w`, `r16b`–`r31b`)

- Background: ADR-0187 D4 left `r16w`/`r16b` unimplemented; NASM 3.02 accepts both width
  names, while this repo previously reported `mov r16w, ax` as `AS105` and decoded
  `66 D5 10 89 C0` as `mov r16d, eax` after dropping `66` in pass two (round-trip
  byte loss).
- Data: `regs.dat` gains 32 rows (16 with width 2 and 16 with width 1, codes 16–31,
  cpu `apx`), and `lang_cpu_tables.h` is regenerated (244→**276** registers).
- The assembler needs no changes: the 16-bit form emits `0x66` through
  `want_size_prefix()` (before `D5`), and the 8-bit form needs no extra prefix;
  the payload sets W only when `width == 8`, and both forms always have W=0;
  `AS166` (high-8 registers are mutually exclusive with REX2) remains as before.
  `mov r16w, ax` = `66 D5 10 89 C0`, `mov r16b, al` = `D5 10 88 C0`,
  `push r16w` = `66 D5 10 50`.
- Disassembly: `render_reg_apx()` allows `width == 2` / `1` (`r<code>w` /
  `r<code>b`); this also fixes the latent round-trip defect of dropping `66` in
  pass two.
- Leftover: the `{rex2}` + `{vex}`/`{evex}` combination was defined as a conflict
  diagnostic (`AS268`) by TC-253 / ADR-0190; rows without `R2OK`, such as `xchg`,
  continue to be rejected. The `bt` family has no EVEX/NF form, see TC-251 / ADR-0189.
- Verification: `test_lang_asm` 13923→**14007** and `test_lang_disasm`
  10348→**10595**; matrix 1726→**1752** (1693 NASM passes, 1668 byte-identical,
  zero EXPECT mismatches); iced 276 cases, 0 mismatch; Debug/Release each
  **284/284**, zero warnings; `check_insn_tables.py` passes.

### TC-251 / ADR-0189: The `bt` Family Has No EVEX/NF Form (Leftover Closed)

- Background: ADR-0183 D5, ADR-0185 D5, ADR-0187 D4 and status once listed "APX
  EVEX/NF forms of the `bt` family" as a leftover / not-started item, but there was
  never any byte-level evidence.
- Evidence: the Intel APX specification **355828-007US Rev 7.0** §3.1.5 "List of
  EVEX-Promoted Intel APX Instructions" is the complete list; its `ICLASS`
  column contains no `BT`/`BTS`/`BTR`/`BTC`, and a full-text search of the
  specification for these four names and for `0F A3`/`AB`/`B3`/`BB` returns 0 hits.
  NASM 3.02 likewise rejects `{evex} bt`.
- Conclusion: the `bt` family has no EVEX/NF form; its APX support consists only of
  REX2 (ADR-0185). This repo changes no source, data or generated artifact, and
  `{evex}`/`{nf}` continue to be rejected by `AS266`.
- Tests: five `AS266` negative cases and one REX2 regression are added to
  `test_lang_asm`; five `tc251-*` entries are added to the matrix (all `nasm_err`).
- Verification: `test_lang_asm` 14007→**14019**; matrix 1752→**1757** (both sides
  reject consistently); the full Debug/Release CTest and document gates are recorded
  in the handoff note.

### TC-253 / ADR-0190: Closing the Conflict Diagnostic for `{rex2}` with `{vex}`/`{evex}`/`{nf}`

- Background: ADR-0183 D5, ADR-0185 D5, ADR-0187 D4 and ADR-0188 D4 listed "combining
  `{rex2}` with `{vex}`/`{evex}`" as a leftover. Judgement was previously scattered
  through `enc_insn_db()`: the same class of conflict landed in `AS259` (no VEX form)
  or `AS267` (no REX2 form) depending on spelling, and the `AS268` text mentioned only
  `{evex}`/`{nf}`.
- Evidence: NASM 3.02 reports `instruction has conflicting prefixes` for all six
  spellings (two orders, with and without a matching form, before and after the
  mnemonic); before the change this repo produced `AS259`×3, `AS267`×1, `AS268`×2.
- Conclusion: the conflict is a relation between decorators and does not depend on
  whether the mnemonic has a given form. The check moves forward in `encode_insn()`
  to just after `parse_operands()` and before dispatch — at that point the statement
  head and the post-mnemonic `{rex2}` are both recorded, and all database, handwritten
  and string-instruction paths are covered; `{nf}` already sets `enc_evex`, so only
  `enc_evex` is examined. The old `AS268` branch in `enc_insn_db()` is removed.
- Text: `AS268` becomes `'{rex2}' cannot be combined with '{vex}',
  '{evex}' or '{nf}'`; the description in `diag_codes.def` is updated in sync and
  `diagnostics.md` is regenerated.
- Tests: `test_lang_asm` 14019→**14029** (five combination negative cases); matrix
  1757→**1767**→**1773** in this batch, with six new `tc253-*` entries, all `nasm_err`.
- Verification: full matrix of 1773 entries, zero EXPECT mismatches; the full
  Debug/Release CTest and document gates are recorded in the handoff note.

### TC-254 / ADR-0191: k-Destination Forms of `vcmpeq_oq*` (Acceptance Gap Closed)

- Background: ADR-0118 D3 excluded the whole `eq_oq` family from the predicate alias
  table because its VEX forms are rejected by NASM 3.02; however NASM accepts the
  k-destination (EVEX) forms, producing a known acceptance gap for the four names
  `ps`/`pd`/`ss`/`sd`.
- Evidence: NASM 3.02 `-f bin` gives `62 F1 7C 08 C2 C9
  00` (ps/xmm), `62 F1 7C 28 C2 C9 00` (ps/ymm), `62 F1 FD 48 C2 D1
  00` (pd/zmm), `62 F1 7E 08 C2 C9 00` (ss), and `62 F1 FF 08 C2 D9 00`
  (sd) for the five k-destination spellings; the VEX three-operand form and both
  wrong operand counts are rejected.
- Conclusion: `eq_oq` enters the predicate table with the `CMP_TOK_KONLY` flag, and
  `InsnAlias` gains `k_only`; dispatch requires exactly three operands with the first
  being a mask register (same criterion as `OPK_KREG`), otherwise `AS121` is used as
  before and the VEX form continues to be rejected. Encoding reuses the EVEX form of
  the base `vcmpps`; `insns.dat`, the generated tables and existing bytes are unchanged.
- Tests: `test_lang_asm` 14029→**14038** (five k-destination positive cases, one
  VEX-destination negative case and a `lang_is_mnemonic` assertion); matrix
  1773→**1779** (six new `tc254-*` entries, k-destination `same` and VEX-destination
  `nasm_err`).
- Verification: full matrix of 1779 entries, zero EXPECT mismatches; the full
  Debug/Release CTest and document gates are recorded in the handoff note.

### TC-255 / ADR-0192: Scalar `vgetexpss`/`vgetexpsd` Changed to Three-Operand NDS

- Background: TC-048 registered these two as two-operand forms (vvvv reserved);
  ADR-0146 found while reviewing `vgetexpsh` that SDM and NASM both use three
  operands, but the old two entries were left for a separate batch. In this batch
  iced-x86 readback confirms that the old bytes `62 F2 7D 08 43 C1` decode as
  `vgetexpss xmm0, xmm0, xmm1`: vvvv=0 is a real source register, not "no third
  operand", so the old interpretation silently computed the wrong source.
- Data: the two rows become `xmm,xmm,xmm/m32` and `xmm,xmm,xmm/m64`, with encoding
  specifications `EVEX.NDS.LIG.SAE.NOOPT.66.0F38:43/r.T4` and
  `EVEX.NDS.LIG.W.SAE.NOOPT.66.0F38:43/r.T8`; capability keys, tuples and SAE are
  unchanged.
  `NOOPT` disables the NASM-dialect middle-operand elision (NASM rejects the
  two-operand spelling of these two).
- xref: both `- r` entries become `- - r` (operand 2 is the vvvv register source).
- Disassembly: automatically becomes three-operand with the unique source; the old
  bytes still decode and round-trip.
- Tests: `test_lang_asm` 14038→**14044** (four three-operand positive cases plus
  two two-operand negative cases); `test_lang_disasm` 10595→**10644** (four decodes
  plus one old-byte rendering, and a whole-block round-trip); matrix 1779→**1785**
  with six new `tc255-*` entries (four `same`, two `nasm_err`).
- Verification: full matrix of 1785 entries, zero EXPECT mismatches; the full
  Debug/Release CTest and document gates are recorded in the handoff note.

### TC-256 / ADR-0193: Scalar `vreduce*`/`vrndscale*` Changed to Three-Operand NDS

- Background: the six scalar reduction/rounding instructions (`vreducess/sd`,
  `vrndscaless/sd`, `vreducesh`, `vrndscalesh`) were registered with the two-operand
  interpretation of TC-048/TC-197, with vvvv fixed at 0; SDM and NASM both use
  three-operand NDS. The `--syntax nasm` "destination also serves as the middle"
  shorthand fills vvvv from the destination, which matched the old rows only when the
  destination happened to be `xmm0`. It was also found that `vgetmantss/sd/sh` and
  `vgetexpsh` were correctly written as NDS but lacked `NOOPT`, silently expanding a
  shorthand rejected by NASM into a destination source.
- Data: the six reduction/rounding rows become `xmm,xmm,xmm/m32|m64|m16,imm8` with
  `NDS` added; `vgetmantss/sd/sh` and `vgetexpsh` gain `NOOPT`. Capability keys,
  tuples, pp and W are unchanged.
- xref: six `- r -` entries become `- - r -` (operand 2 is the vvvv register source).
- Disassembly: automatically becomes four-operand with the unique source; the old
  bytes (vvvv=0) re-decode with an `xmm0` source and can round-trip.
- Tests: `test_lang_asm` 14044→**14052**; `test_lang_disasm`
  10644→**10711**; matrix 1785→**1800** with 15 new `tc256-*` entries
  (11 `same`, four `nasm_err`).
- Verification: full matrix of 1800 entries, zero EXPECT mismatches; the full
  Debug/Release CTest and document gates are recorded in the handoff note.

### TC-257 / ADR-0194: EVEX 128/256-bit Forms of VPCLMULQDQ

- Background: the EVEX row of `vpclmulqdq` was hard-coded to `zmm` and covered only
  512 bits; the EVEX forms in SDM/NASM cover 128/256/512, with 128/256 requiring
  `AVX512VL`. The related VAES family has long used a single `vzx` EVEX row for all
  three widths, so the VPCLMULQDQ model was inconsistent with it.
- Data: the EVEX row changes from `zmm,zmm,zmm/m512,imm8` to
  `vzx,vzx,vzx/mvzx,imm8`; the encoding specification `EVEX.NDS.NM.66.0F3A:44/r+ib.TFV`
  and the capability key `vpclmulqdq+avx512f` are unchanged.
- Row order: the VEX row stays first, so the default xmm/ymm first-match selects VEX;
  the `{evex}` decorator selects the EVEX row. `avx512vl` for 128/256 is appended
  automatically by the EVEX width check in `lang_asm.c` and is not written into the
  capability key.
- Disassembly: 128/256 bits can be decoded, but the text is identical to VEX and
  re-assembly falls back to VEX by default — this is the textual expressiveness
  boundary of `design-disassembler.md` §8; the tests use `no_rt` to check decoding
  only, while zmm round-trips normally.
- Tests: `test_lang_asm` 14052→**14060**; `test_lang_disasm`
  10711→**10726**; matrix 1800→**1806** with six new `tc257-*` entries (all `same`).
- Verification: full matrix of 1806 entries, zero EXPECT mismatches; the full
  Debug/Release CTest and document gates are recorded in the handoff note.

### TC-259 / ADR-0196: map4 SCC for the APX Conditional Family `ccmp`/`ctest`

- Background: `ccmp<cc>`/`ctest<cc>` are the APX conditional compare/test
  instructions, encoded in EVEX map4; `crosscheck` once recorded them as map7
  (map7 is in fact the MSR-immediate family).
- Data: `insns.dat` gains 23 rows with the base mnemonics `ccmp`/`ctest`, covering
  `gprm8,gpr8` (`38/s`, `84/s`), 16/32/64-bit `39/s`, `85/s`,
  `3A/r`, `3B/r`, and `83 /7+ibs`, `80 /7+ib`, `81 /7+iz`,
  `F6 /0+ib`, `F7 /0+iz`; the condition suffix is not part of the data row and is
  mapped to SCC by the alias table.
- Flags and type words: `gen_insn_tables.py` gains an `SCC` flag (map4 only,
  mutually exclusive with `NFOK`/role flags/`L1`/`L2`, and `pp` limited to 0/1);
  `InsnForm` gains an `scc` field; `gprm16/32/64` with shared widths are appended to
  `TYPE_WORDS`.
- Encoding: `{dfv=...}` or a first `0..15` constant is extracted as a statement-level
  `enc_dfv` and does not enter the operand list; `emit_evex_modrm()` emits
  `P1 = W|0x04|(dfv<<3)|pp` and `P2 = scc & 0x0F` for SCC forms, with all other EVEX
  decorator bits left at 0. Illegal, misplaced, missing and out-of-range DFV values
  report `AS271`–`AS274` respectively.
- Known boundary: EGPR is supported only in register form; memory base/index
  addresses such as `[r16]`/`[r31]` still report `AS264` under the existing APX EVEX
  restriction and are not extended in this batch; the `ctest /1` immediate form is
  undefined in XED, so the assembler does not generate it and disassembly keeps `db`.
- Tests: `test_lang_asm` 14060→**14202**; `test_lang_disasm`
  10771→**11073**; matrix 1806→**1835** with 29 new `tc259-*` entries
  (18 `same`, one `gap:AS271`, ten `nasm_err`);
  new goldens `golden_apx_ccmp` and `golden_apx_ccmp_listing`.
- Verification: full matrix of 1835 entries, zero EXPECT mismatches; the full
  Debug/Release CTest and document gates are recorded in the handoff note.

### TC-280 / ADR-0197: AMD FMA4 Unsuffixed Names (VEX `/is4` Four-Operand)

- Background: the 20 unsuffixed names such as `vfmaddps` are not FMA3 aliases but AMD
  FMA4: VEX map 0F3A, pp=66, four operands, with the fourth register in the trailing
  `is4` byte (`imm8[7:4]`, low four bits zero). The three-operand spelling
  `dst, src2, src3` is sugar for `src1=dst` (NDD, `vvvv=dst`).
- Generator: `IS4` is opened from XOP-only to VEX and may combine with `NDS` or `NDD`;
  it validates 3/4 operands, forbids combination with `/s`/`+ib`, requires the is4
  operand to be `vx`/`xmm` and the rm operand to be memory-accessible. The comment on
  `InsnForm.is4` becomes VEX/XOP-generic and documents the W0/W1 positions for the
  three- and four-operand cases.
- Data: 20 mnemonics × 4 forms = 80 rows; packed families use `$group` (6 groups),
  scalar families are written individually (ss uses `m32`, sd uses `m64`). The
  four-operand rows come first as the canonical disassembly form; the three-operand
  rows come after and are assembly-only.
- Gating: `[isa]` in `cpus.dat` gains `fma4`, added only to `bulldozer`/
  `piledriver`/`steamroller`/`excavator`; Zen and Intel do not get it.
  `xref_access.dat`: four operands `- - r r`, three operands `- r r`.
- Encoding/disassembly: reuses the existing `is4` logic; `rm_idx`/`is4_idx` are
  derived from W and the operand count (four operands W0: rm=op2, is4=op3; three
  operands W0: rm=op1, is4=op2; W1 reversed). Disassembly emits four-operand text
  for a three-operand source (for example `vfmaddps xmm0,xmm0,xmm1,xmm2`) and the
  bytes round-trip.
- Tests: `test_lang_asm` 14285→**14323**; `test_lang_disasm`
  11073→**11109**; matrix 1835→**1910** (11 new `tc280-*` entries,
  all `same`); `unit_tests.py` **434** cases. Generated tables 1740→**1760**
  mnemonics / 3912→**3992** forms; reserved table 587→**567**.
- Verification: the 20-mnemonic `probe_one` survey returns `same` in bits 16/32/64;
  full Debug/Release CTest 287/287 each; document gates are recorded in the handoff note.

## 2026-12-03: APX REX2 Immediate and FP16/4FMAPS/AMX Coverage (TC-276 / ADR-0201)

- A **thirteenth encoding kind** is added, `kind=13` (`REX2.<opc>+io`), corresponding
  to `D5 00 <opc> <imm64>`: the payload is always 0 (no register, W=0), followed by
  an 8-byte little-endian absolute address, and exists only in 64-bit mode; `jmpabs`
  is its first user. The generator gains `ENC_REX2_IMM_RE`, requiring exactly one
  `imm` operand; the encoder gains `emit_rex2_imm_form()`; like kind 12, kind 13 is
  selectable only in long mode.
- The disassembler's `parse_rex2()` recognizes `payload==0 && opc==0xA1` as kind 13,
  `BUCKET_CLASSES` grows from 5 to 6 with kind 13 exclusively in class 5;
  `render_kind13()` reads eight bytes and emits `jmpabs 0x…`. Ordinary REX2 bytes
  beginning `D5 00` keep the old path whenever the opcode is not `A1`.
- 26 rows / 23 mnemonics are added in the same batch: FP16 complex addition
  (`vfmaddcph/csh`, `vfcmaddcph/csh`, map6 `56/57`), `vendscaleph/sh`
  (`0F3A 08/0A`), 4FMAPS (`v4fmaddps/ss`, `v4fnmaddps/ss`, `9A/AA/9B/AB`),
  4VNNIW (`vp4dpwssd/s`, `52/53`), and ten AMX transpose/complex instructions.
  4FMAPS/4VNNIW memory is always `m128` with disp8 tuple `.T16`; FP16 complex packed
  forms carry `ER` (`!lig && l != 2` rejects rounding at 128/256); AMX reuses `B64`
  and the existing map5/`NDS3` specifications.
- Capability keys gain `avx5124fmaps` and `avx5124vnniw` (parent `avx512f`),
  104→**106** keys, appended only at the end of `[isa]`. `xref_access.dat` gains 16 rows.
- Known deviation: NASM 3.02 uses a 4-byte disp8 scale for 16-bit broadcast
  (`m16bcst`) by mistake (BUG-040); this repo follows SDM Tuple1 Scalar with N=2, and
  the matrix locks that in with the `diff` label of
  `tc276-vfcmaddcph-bcst-disp`.
- Tests: `test_lang_asm` **14395**, `test_lang_disasm` 11109→**11115**;
  matrix 2010→**2040** (30 `tc276-*` entries, 29 NASM passes, 28 `same`,
  one `diff`, one `nasm_err`); `unit_tests.py` 439→**443**. Generated tables
  1815→**1838** mnemonics / 4081→**4107** forms; reserved table 512→**489**.
  Full Debug/Release CTest 287/287 each.

## 2026-12-03: Scope Decision for System/Virtualization/Vendor Extensions (TC-277 / ADR-0202)

- 21 mnemonics / 22 rows are supported, all reusing `FIXED`/`SSE`:
  Intel `serialize`, `invpcid r32/r64`, `wbnoinvd`; AMD SVM
  `vmrun/vmmcall/vmload/vmsave/stgi/clgi/skinit/invlpga/vmgexit`;
  SGX `encls/enclu/enclv`; SEV `rmpadjust/pvalidate`; and other AMD
  `clzero/rdpru/mwaitx/monitorx`.
- `skinit` uses `FIXED.m64`; `invlpga` does not add `m64` (NASM's no-operand form
  can also be encoded in 32-bit mode). `vmgexit` accepts only `F2 0F01C1`; the `F3`
  variant is unsupported.
- The two `invpcid` rows share an encoding with `r64` first: 64-bit disassembly
  prefers rendering `rax`, while 32-bit falls back to `r32` because `r64` is
  unavailable. Accepting `invpcid eax` in 64-bit mode is a deliberate relaxation
  (NASM marks it `NOLONG`).
- Non-goals: MPX, RTM/HLE, Cyrix EMMI/SMM, VIA PadLock, 287/LOADALL,
  AMD LWP, Intel FRED/UINTR/MSRLIST/TSXLDTRK/HRESET/PCONFIG/PBNDKB/
  WRMSRNS, TXT `getsec`, SMM `rsm`, `pcommit`, and `udb/udw`. `AS121` is kept and
  recorded in `charter.md` §3. The wide Key Locker forms were implemented by TC-216 /
  ADR-0158, and ADR-0207 removes them from this list.
- Capability keys gain `invpcid`, `serialize`, `wbnoinvd`, `svm`, `sgx`,
  `sev` (parent `svm`), `clzero`, `monitorx`, and `rdpru`, 106→**115**.
- Verification: generated tables 1838→**1859** mnemonics / 4107→**4129** forms;
  reserved table 489→**470**; matrix 2040→**2071** (31 `tc277-*` entries: 22 `same`,
  one `diff`, eight `gap`); Python 443→**445**; survey `--only-missing`
  492→**473** (383 same / 83 reject / one diff / 6 no_accept).
  Full Debug/Release CTest 287/287 each.

## 2026-12-10: Explicit Operand Size for `push imm` (TC-302 / ADR-0214)

- Background: the width of `iz` came only from the mode default, and the NASM-dialect
  `word`/`dword`/`qword` declarations were treated as field-width filters; as a result
  `push dword` in `bits 16` and `push word` in `bits 32/64` missed `0x66`,
  `push word 0x1234` was wrongly reported as `AS105`, while `push qword`
  (in 16/32-bit) and `push dword` (in 64-bit) were silently accepted.
- Data: both `push imm` rows gain `STK` (`GPR.R2OK.STK.NONE`), with the form and
  mnemonic counts unchanged (1870 / 4240); the generator's `ENC_GPR_RE` and flag
  whitelist recognize `STK`, and `InsnForm` gains an `stk` field (written into the
  initializer only when true).
- Semantics: `STK` means the immediate's width declaration is the **operand size** —
  word→2, dword→4, qword→8 (the field remains imm32, with no REX.W), byte→only `6A`.
  The emitter sets `width` from the declaration and scales down the field width of
  `iz` and the value-range target width of `ibs` accordingly; without a declaration
  the existing mode default is preserved (ADR-0025 D3).
- Mode boundary: qword reports `AS185` in 16/32-bit; long mode has no 32-bit stack
  operand, so `push dword` reports the new `AS281`. NASM's value-range-dependent
  behavior is not copied (BUG-055).
- Leftover: disassembly still does not render the operand size of `push imm` (tatum
  syntax has no equivalent spelling); the round-trip gap continues to be carried by
  ADR-0181 D6.
- Verification: `test_lang_asm` **14615** passing cases; 25 new `tc302-*` matrix
  entries (22 NASM passes, 19 `same`, three `gap`, three `nasm_err`);
  `check_insn_tables.py` and `gen_diag_codes.py --check` pass;
  full Debug/Release CTest 287/287 each.
