---
title: AVX-512 general-family closure (VPCMP/VPTEST/VPERM/BLEND/min-max/broadcast)
adr_id: ADR-0200
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: false
---

# ADR-0200 AVX-512 general-family closure

- **Status**: Accepted (2026-12-03 the user chose "confirm, all 119 rows")
- **Date**: 2026-12-03
- **Impact**: `tools/insns.dat` (89 rows), `tools/xref_access.dat`,
  `src/lang_asm_names.c`, `src/lang_asm_internal.h`,
  `src/lang_asm_encode.c`, generated artefacts, `tests/`, `docs/`
- **Related**: ADR-0129 (AVX-512 tuples and the `T1` sentinel), ADR-0167 (the NASM alias layer),
  ADR-0191 (`vcmpeq_oq*` k-destination aliases), ADR-0053 (shared disassembly data table),
  ADR-0125 (128-bit capability mask)

## 1. Background

The 2026-12 census compared the 1996 NASM 3.02 mnemonics with tatum byte for byte and
found **119 `reject` rows** still under the `vpcmp*`, `vptest*`, `vperm*`, `vblendm*`,
`vpabsq`, `vpmin/max q`, `vshuff*`, `vbroadcast*`, `vpshufbitqmb`, `vcvtudq2ps`,
`vcvtusi2sd/ss` and `vpandnd` prefixes. Checking each row against the NASM data lines
and against measured bytes split them into three tiers:

| Tier | Count | Nature |
| --- | ---: | --- |
| Base `vpcmp{b,w,d,q,ub,uw,ud,uq}` (with imm8) | 8 mnemonics / 12 rows | real encoding rows |
| `vpcmp<predicate><type>` | 64 mnemonics | base rows + source-level aliases with a fixed imm8 |
| Remaining AVX-512 families | 43 mnemonics / 73 rows | real encoding rows |
| VEX-ified SSE4.2 `vpcmpestr/istr{i,m}` | 4 mnemonics / 4 rows | real encoding rows |

Fixed-predicate names such as `vpcmpeqb`/`vpcmpgt{b,w,d,q}` **already exist**; what is missing is
the `0F3A 3E/3F/1E/1F` imm8 forms plus the aliases. The census files those
4 VEX SSE4.2 rows under the `vpcmp*` bucket at mnemonic granularity, so this batch closes them as well.

## 2. Decision

### D1 Data rows: 55 mnemonics / 89 rows

Append to `tools/insns.dat`, written contiguously per family. Key points:

- `vpcmp*`: `k,vzx,vzx/mvzx,imm8` (`.TFV`); `d/ud` add
  `k,vzx,m32bcst,imm8` (`.T4`), `q/uq` add `m64bcst` (`.T8`).
- `vptestm{b,w}` and `vptestnm{b,w}` have no broadcast; `vptestnmd/mq` each get a broadcast row.
- `vpermb`, `vpermi2b/w`, `vpermt2b/w`, `vblendm*`, `vpblendm*`,
  `vpabsq`, `vpmin/max{s,u}q`, `vpshufbitqmb` and `vpandnd` use the `vzx`
  form plus the broadcast rows the SDM allows.
- `vshuff32x4/64x2` exist only at 256/512 bits: use explicit `ymm`/`zmm` tiers,
  with no `vzx`, so the 128-bit forms are not accepted.
- `vbroadcastf32x2/f64x2/i32x2/i64x2/f32x4/i32x4` use explicit
  `ymm`/`zmm` (`i32x2` has three tiers); `f32x8/i32x8/f64x4/i64x4` are `zmm` only;
  `vbroadcastf128/i128` are the old VEX 256-bit forms.
- `vcvtudq2ps`: `vzx,vzx/mvzx` (`ER` at 512 bits) + `m32bcst`.
- `vcvtusi2sd/ss`: mirror the four rows of `vcvtsi2sd/ss` (`m32!`/`r32`/`m64!`/`r64`).
- Gating uses existing keys only: `avx512f/bw/dq/vbmi/bitalg/cd`, `avx`, `avx2`.
  The 128/256-bit `avx512vl` is appended automatically by the existing check in `enc_insn_db`.

**Tuple mapping** (the trap): `disp8 × N` scales by **memory bytes**, not by element count.
`vbroadcast*X4` (128-bit memory) and `*X2` (128-bit memory) use `T16`;
`*X8` (256-bit memory) and `*X4` (256-bit memory) use `T32`;
`f32x2/i32x2` (64-bit memory) use `T8`. This keeps ADR-0129's sentinel semantics and
adds no new tuple word.

### D2 64 predicate aliases: the parser runs after the data-table lookup

New `int_cmp_alias_parse()` (`src/lang_asm_names.c`, declared in
`src/lang_asm_internal.h`) recognises `vpcmp<predicate><type>`:

- Predicate to imm8: `eq→0`, `lt→1`, `le→2`, `neq→4`, `nlt→5`,
  `nle→6`, `ngt→2`, `ge→5`, `gt→6` (measured against NASM; `ngt` is not 5).
- Type: `b/w/d/q`, `ub/uw/ud/uq`, mapped to the same-named base mnemonic
  `vpcmp<type>`.
- Only three operands (`k, src1, src2`) are accepted; imm8 is injected by the parser.

**The order is a hard constraint**: in `src/lang_asm_encode.c` the alias parser must
be called only after `insn_db_lookup(mn)` has failed. `vpcmpeqb` and
`vpcmpgt{b,w,d,q}` are base rows and also match that parser; parsing aliases first
would mis-encode them into the `0F3A` form. Table lookup first keeps the existing base rows on their original encoding.

Aliases are accepted at the source level only; disassembly prints the base mnemonic (consistent with ADR-0167/0191).
`lang_is_mnemonic()` takes the new parser in as well, so the display layer can reuse it for colouring.

### D3 The four VEX-ified SSE4.2 rows

`vpcmpestrm/i`, `vpcmpistrm/i` use `xmm,xmm/m128,imm8` with
`VEX.66.0F3A:60..63/r+ib`, gated by `avx` (NASM's rule). They are independent encodings, separate from the existing
legacy `pcmpestri`, which they neither override nor rename.

### D4 No generator contract or CPU-table changes

This batch needs no new operand-type word, tuple word or encoding kind, and no new
`cpus.dat` key. Generated artefacts are regenerated only, never hand-edited. `xref_access.dat` gains 55 rows in
destination-first order (four-operand `- - r -`, three-operand `- - r`,
two-operand `- r`).

### D5 Disassembly and listing

Assembler and disassembler share the data table (ADR-0053): new rows gain disassembly
support automatically, so the bytes that used to fall back to `db` now print normally. Aliases do not enter
disassembly. The listing takes its memory-access class from the base row's `InsnDef`; alias rows are not registered separately.

### D6 Verification

- Regenerate + `check_insn_tables.py` + `gen_nasm_unimplemented.py --check`.
- `tests/unit_tests.py` byte goldens cover the key combination of each family (mask, broadcast,
  128/256/512, r32/r64, VEX).
- About 40 `same` rows in `nasm_syntax_matrix.py`, byte-identical to NASM 3.02.
- At least one disassembly round trip per family.
- Rerun the census: all 119 rows land in `same`.
- Full Debug/Release CTest; every documentation gate passes.

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Write one data row per alias, 64 rows | Duplicates the base-row encoding and copies every broadcast combination twice; violates INV-01/INV-03 |
| Parse aliases before the table lookup | Shadows `vpcmpeqb`/`vpcmpgtb`, so the bytes become a different instruction |
| Assemble the imm8 from the name in C and emit directly | Violates INV-03 and bypasses the mask/broadcast/width checks |
| Use `vzx` for `vshuff32x4/64x2` and `vbroadcast*X2` | Accepts 128-bit forms that the SDM does not have |
| Reuse `T4`/`T8` for 128-bit memory broadcast | `disp8` scaling is then computed from the element count, so the length differs from NASM |
| Generate from the NASM table at build time | Violates INV-05 and the self-contained build |
| Do AVX-512 only and skip the four VEX SSE4.2 rows | The census's `vpcmp*` bucket keeps reject rows, so acceptance does not close |

## 4. Consequences

**Positive**: the 119 census rows close; the `vpcmp` predicate aliases give 64 names without duplicated
encoding definitions; common AVX-512 families such as `vpcmp`/`vptest`/`vperm`/`vblendm` become usable.

**Negative**: `lang_asm_names.c` gains a prefix parser whose call order becomes an
implicit contract (it must follow the table lookup), pinned by a comment and a unit test; the four VEX SSE4.2 rows
take this card outside the pure AVX-512 scope.

**Known not done**: the broadcast forms of `vpcmpeqq`, `vpcmpgtd/q` and `vptestmd/mq` are
accepted by NASM but are not registered here; the census already calls the register forms `same`, and this card does not change
the acceptance surface of the existing mnemonics.

**Review triggers**: (1) an existing `vpcmpeq*`/`vptestm*` needs a broadcast form;
(2) NASM changes the integer-comparison predicate numbering; (3) a new tuple is needed for 128-bit memory broadcast.

## 5. Acceptance

All 119 census rows byte-identical; at least one example each of mask/broadcast/128/256/512;
existing goldens and `--show-config` unchanged; Debug/Release CTest green;
disassembly round trips consistent; `nasm_unimplemented.dat` drops by 55 rows.
