---
title: Disassembler Design (P12)
doc_id: DESIGN-DISASM
version: 0.36
status: Draft
owner: funnyddq
last_reviewed: 2027-01-02
category: design
source_of_truth: false
---

# Disassembler Design (P12)

> **Readers**: developers implementing and testing the disassembler. Decision basis is in [`adr/0053-disassembler-shared-tables.md`](./adr/0053-disassembler-shared-tables.md); the authoritative definition of text syntax remains [`syntax-v0.1.md`](./syntax-v0.1.md), and this document only specifies the algorithm and trade-offs for "restoring that syntax from bytes".
>
> **Status**: design finalized. The first batch and both VEX/EVEX batches have landed (TC-063…066); reporting of unrecognized causes is in §8.2 (ADR-0058 / TC-082).

## 1. Goals and non-goals

**Goal**: given a byte sequence and a mode (`bits 16/32/64`), restore instruction by instruction into text that **Tatum itself can reassemble into the same bytes**. This is the **round-trip criterion**, the sole core acceptance standard of this module:

```
bytes --disasm--> text --assemble--> bytes'    requires bytes' == bytes
```

**Non-goals**:

- No symbolication of instruction text. The decoder looks only at bytes, never reads symbol tables to restore relocations or replace operands — `jmp 0x107` rather than `jmp label` (round-trip criterion). Opt-in `ADDR  NAME:` label rows are emitted by `--disasm-symbols` in container mode ([ADR-0305](./adr/0305-disasm-symbol-labels.md), `TC-520`), without demangling or operand substitution; on PE32/PE32+ images the named exports of the export directory (`.edata`) and the CodeView `S_LABEL32` records of the `.debug$S` section are additional label sources ([ADR-0308](./adr/0308-pe-export-symbol-labels.md), `TC-523`; [ADR-0309](./adr/0309-pe-codeview-symbol-labels.md), `TC-524`).
- No control-flow analysis (does not distinguish code from data); `U` splits by length from the given address.
- No support for 16-bit object files (unsupported by the project itself). Flat binaries and interactive session images remain the default input; automatic Mach-O / ELF / PE(COFF) container code-section detection is added as a separate opt-out path by [ADR-0304](./adr/0304-disasm-container-format-detection.md) (`TC-517`), with opt-in symbol label rows added by [ADR-0305](./adr/0305-disasm-symbol-labels.md) (`TC-520`).
- No Intel/MASM dual syntax; emits only Tatum syntax.

## 2. Single data source and indexing

The data source is **the same as the assembler's**: `tools/insns.dat` → `gen_insn_tables.py` → `lang_insn_tables.h`'s `INSN_FORMS[]` / `INSN_DEFS[]`. The disassembler adds no data file and no generated artifact; it builds an in-memory index on first use:

```
bucket key = (class, map, opc)      class: 0=legacy, 1=VEX, 2=EVEX, 3=3DNow!
bucket value = a chain in the edge table   edge = (form_idx, next), table order preserved within a bucket
```

**One form may land in multiple buckets**, so the index is not "form → next form" but "(form, bucket) → an edge":

| Case | Why multiple buckets |
| --- | --- |
| `/o` forms (`90+rd`, `B0+rb`, `B8+rd`) | Low 3 bits are the register number, occupying 8 consecutive opcodes; hanging only on the base would leave `93` with no bucket |
| Short branch forms (`EB`, `70+cc`) | Share a data row with the long form, short opcode in `opc2`, bucketed at `(map=0, opc2)` |
| x87 | Opcode is escape bytes `D8–DF`, with the ModRM group number in the `opc` field |
| 3DNow! | `0F 0F` overlaps the legacy map in bytes, separated by `class` |

Using "form → chain pointer" would mean a form's insertion into a second bucket changes its `next`, handing the first bucket's entire chain to the other bucket (the `E9` bucket would jump onto `EB`'s chain). The edge table keeps each bucket's chain fully independent, at the cost of a few thousand edges at 8 bytes each.

`INSN_FORMS` has only 2458 entries, so index construction is a one-time O(n) scan; there is no need to put it in a generated file (that would make "adding one instruction requires regenerating two tables" a new drift source). `InsnForm` does not carry a mnemonic, so a reverse lookup `form_idx → InsnDef` must also be built (one pass filling by `first_form`/`n_forms`).

## 3. Decode steps

```
decode(buf, len, bits, base) -> {len, text}

1  prefix loop (max 15 bytes):
     26/2E/36/3E/64/65 → segment prefix (record the last)
     66 → opsz = 16 (reversed to mean 32 when bits=16)
     67 → adsz toggled
     F0 → lock; F2/F3 → rep/repne candidates (whether truly prefixes see §4)
     40–4F → REX (bits=64 only)
2  opcode: fetch 1 byte opc first; when opc=0x0F set map=1 and fetch another byte;
   when map=1 and second byte is 0x38/0x3A set map=2/3 and fetch another byte
3  take candidates: filter in table order in bucket (class, map, opc):
     legacy SSE forms: require pp to match the actual value of 66/F2/F3
     GPR/FIXED/x87/BR/FAR/MOFFS/ENTER: pp must be empty (66 already used for width)
4  try each candidate in turn (see §4), the first "self-consistent" candidate wins
5  render (see §5, §6)
6  all fail → output `db 0xXX`, length 1 (see §8)
```

Operand width and address width: `bits=16` defaults opsz=16, adsz=16; `bits=32` defaults opsz=32, adsz=32; `bits=64` defaults opsz=32, adsz=64 (`67` changes to 32, `66` to 16, REX.W to 64). This is consistent with the assembler's `mem_addr_bits`/`want_size_prefix` conventions, differing only in direction.

## 4. Candidate adjudication: what "self-consistent" means

A candidate matches only if it satisfies four conditions simultaneously; failure of any one moves to the next:

1. **ModRM presence and group match**: `modrm=0` (`/n`) requires `ModRM.reg == ext`; `modrm=1` (`/r`) any; `modrm=3` (`/s`) requires `seg = reg & 7` (far pointer); `modrm=4` (`/o`) requires `reg == 0` (the `mod` group of `0F 01`); `modrm=5` (`/f`) is x87's bidirectional group, with the low 3 bits being the opcode extension. `kind=0` VEX forms additionally validate by `role`/`vvvv` (second batch).
2. **Operand literal length computable**: immediate determined by `imm` (`ib`=1, `iw`=2, `id`=4, `is`=2/4/8 per opsz, `io`=opsz/8, `iz`=2 or 4, `n1`=0); `FAR` adds 2/4 bytes offset + 2 bytes segment; `MOFFS` adds adsz/8 bytes; `ENTER` adds 2+1; `3DNow!` adds 1-byte suffix. The computed total length must be `<= len` (truncation handled per §8).
3. **Width and bit-width self-consistency**: the form's implied operand width (`r16` requires opsz=16, `r32` requires opsz=32 or zero-extension at 64, …) agrees with actual opsz; `d64` (default 64-bit) requires REX.W absent, with `b16`/`b32`/`b64`/`d16` synonymous.
4. **Direction self-consistency**: the relationship between `store` and `ModRM.mod` — `store` forms require the reg field to be the destination and rm the source; non-store the reverse. For mnemonics like `mov`/`add` where "either operand could be the direction", this alone separates `88 /r` from `8A /r`.

**Ambiguity adjudication**: among multiple candidates take the **first in table order** (consistent with the assembler's "table order is priority"). Table order is itself validated by the generator (duplicate signatures, narrower ranges first), so this adjudication is deterministic and reproducible, with no heuristic scoring.

**The dual identity of `66`/`F2`/`F3`**: first match strictly as "mandatory prefixes" (SSE forms); **only if the first pass finds nothing** step back and retry treating `66` as operand width and `F2`/`F3` as `rep`/`repne`. Reversing the order (width first) would parse `66 0F 6F` into a nonexistent form; unconditionally running the second pass would replace the correct first-pass answer with a same-encoding form that drops `66` (`66 90` used to become `nop`, reassembling to `90`). If `F2`/`F3` are ultimately not consumed by any form, they are output as text prefixes (`rep movsb`), written by family: `movs`/`stos`/`lods` only recognize `rep`, while `cmps`/`scas` repetition prefixes must be written `repe`/`repne`.

**Mandatory prefixes compared in order**: `decode` records the **order of occurrence** of `66`/`F3`/`F2` (`Ctx.pfx[]`), and SSE forms compare bit by bit against the data row's `pp`. The data table contains both `F3+66` (`popcnt r16`) and `66+F2` (`crc32 r32,r16`), which cannot be distinguished by "whether these prefixes are present"; otherwise `F3 66 0F B8` would be assigned to the row with `pp = 1` and the whole thing would fall back to `db`.

**`REX.W` is part of the form**: `SSE.W` rows and same-encoding rows without W are separated by the W bit (`popcnt r64` vs `popcnt r32`, `movq xmm,r64` vs `movd xmm,r32`, `cmpxchg16b` vs `cmpxchg8b`), so `kind=1` also strictly compares `f->w`. Legacy SSE has no "WIG" notion as VEX does; in the data table W absent means "must not be present".

**Mode-limit flags validated one by one**: `kind=4`'s `N64`/`B64`/`B16`/`B32` and `kind=2`'s same-named flags are hard constraints. Missing them would let `41 50` fall to `push r32` (N64 only constrains non-64-bit modes, so that row should not be selectable in long mode) and decode as `push r8d`.

**FIXED rows do not accept non-embedded prefixes**: `FIXED` is an "exact byte string", and `66`/`F2`/`F3`/`REX` are part of the instruction only when written into the pattern (`pause`'s `F390`, `cdqe`'s `4898`). All other prefixes make the form not match — so `41 90` is not stolen by `nop` (it is `xchg r8d, eax`), `66 9C` falls to `pushfw`, and `F3 90` falls to `pause`.

## 5. Operand rendering

Rendering emits text item by item according to `InsnForm.ops[]` type words, with **width words written only when the assembler needs them** (extra words do not affect correctness, but the round-trip criterion requires re-assemblable text, so prefer fewer):

| Form | Text |
| --- | --- |
| `r8` / `r16` / `r32` / `r64` | `al` / `ax` / `eax` / `rax` (ModRM.reg or rm) |
| `r16/m16` with `mod=3` | register name directly |
| `r16/m16` with `mod<3` | `word [bx+si+0x4]` — for `m16` and when the assembler requires a width, `word` must be written |
| `m8`/`m16`/`m32`/`m64`/`m` | `byte`/`word`/`dword`/`qword [ … ]`; `m` writes no width |
| `imm8`/`imm16`/imm32`/`imm64` | `0x…` (never octal/decimal, to avoid reassembly ambiguity) |
| `rel8`/`rel16`/`rel32` | **absolute address** `0x…` (`base + offset`), see §6 |
| `moffs` | `[0x1234]` (absolute offset, width determined by the operand) |
| `far` (`m16:16`/`m16:32`) | `far word [bx]` / `far dword [bx]` |
| immediate far pointer | `jmp 0x1234:0x5678` (**offset first, segment second in text**, same as the assembler) |
| `st`/`st0`/`st1`…`st7` | `st0`…`st7` (syntax-v0.1 specifies this form for disassembly text) |
| `mm0`–`mm7` / `xmm0`–`xmm15` | register name directly |
| `enter`'s double immediate | `enter 0x10, 0` |

**Where width words come from**: priority is "the type word's own width → shared width given by the caller". `mem_w > 0` is used directly; **fixed-width sources** (`rm8`/`rm16`/`rm32`, `OPF_FIXED_SRC`) have `mem_w = 0` in the data table — `mem_w` only serves the vector family's "can it be memory" decision, while the gpr family's width is recorded in `reg_w` — so they must fall back to `reg_w`. Missing this step would follow the shared width: `movzx rax, byte [rax]` would be written as `qword`, and `pextrb byte [rax], xmm0` as `dword`.

Memory operands are restored from `mod`/`rm`/SIB:

- `mod=0, rm=5` (16/32-bit) → pure displacement `[0x1234]`; likewise at 64 bits without SIB.
- `mod=0` and `rm=4` (SIB): `base=5` means no base, emit only `[index*scale+disp32]`; otherwise `[base+index*scale+disp8]`.
- `rm=6`/`rm=7` (16-bit) → combinations like `[bp+si]`, with `mod=0` being pure displacement.
- Displacement 0 with `mod=0` does not write `+0`; `mod=1/2` displacement is written even when 0 (otherwise reassembly would choose a shorter form, breaking the round trip).
- Non-default segment prefixes are written: `mov ax, fs:[bx]`.

## 6. Branches: absolute addresses

`rel8`/`rel16`/`rel32` are always rendered as the **target absolute address**:

```
target = base + (current instruction end offset) + rel
```

The reason is bidirectional self-consistency: Tatum's `jmp 0x105` under `org 0x100` is measured to encode as `EB 03` (treating the value as an absolute address and automatically choosing the shortest form), so "disassemble to absolute address → reassemble" returns to the same bytes, provided **the target falls within the same segment base**. `base` is given by the caller: `tatum-dbg` uses the session's `org`, `--disasm` uses `--base` (default 0).

On overflow (target beyond the 64-bit address space or unsigned wraparound), fall back to a `db` sequence without guessing.

## 7. Scope and batches

| Batch | Coverage | Basis |
| --- | --- | --- |
| First batch | `kind` 1 legacy SSE, 2 FIXED, 3 x87, 4 GPR, 5 BR, 7 FAR, 8 MOFFS, 9 ENTER, 10 3DNow! | All 16-bit DOS scenarios are here; about 47% of the data table |
| Second batch part 1 | `kind` 0 VEX (`C4`/`C5`, TC-064 landed) | Four `role`s, `/s`, `L0`/`L1`/`L_AUTO`, `ib` |
| Second batch part 2 | `kind` 6 EVEX (`62`, TC-065 landed) | Additionally needs disp8×N compression, rendering of mask/broadcast/rounding decorators |

All three batches have landed; serial scanning no longer has encoding families that "degrade into `db` in swathes". Residual `db` is only of two kinds: those not in the data table (§8) and illegal combinations the data table explicitly excludes (such as `mm == 0` or no permission for the `b` bit).

> **First-batch clearance (TC-066)**: when the first batch landed, a full-corpus statement-by-statement round trip found 133 inconsistencies among 4622 statements. Categorizing one by one revealed 131 were **real defects** (not the previously assumed "known non-defects"), all in the legacy map: `REX.W` not participating in form matching, the dual identity of `F2`/`F3`, mode-limit flags not validated, wrong width word for fixed sources, `n1` immediates, x87 WAIT variants, missing render branches for special register operands (`cr`/`dr`/`sreg`), among **twelve groups**. After TC-066 fixed each group, 12 remained, belonging to text expressiveness boundaries, see §8.1; subsequently TC-070 (ADR-0054 D8) eliminated 7 of the "immediate-selection" cases, leaving **5** today.

Unrecognized `C4`/`C5`/`62` are still output as `db` sequences (never silently skipped). The engine returns only bytes and a `known` flag, and **never inserts annotations into text** — hinting "this is VEX/EVEX, not bad bytes" is the upper layer's job; disassembler text must always be re-assemblable.

### 7.1 The three families that bypass the table

Three instruction families are **not in `insns.dat`** — the assembler uses hand-written paths in `lang_asm.c`, and `dispatch_insn` falls back to them only after table lookup fails. The disassembler must mirror each, otherwise all these families degrade to `db`:

| Family | Encoding | Assembler side | Disassembler side |
| --- | --- | --- | --- |
| String | `A4`–`AF` `movs/stos/lods/cmps/scas` × b/w/d/q | `STR_INSNS[]` | `try_string_insn()` |
| `in`/`out` | `E4`–`E7` (immediate port), `EC`–`EF` (`dx`) | `enc_in_out()` | `try_io_insn()` |
| Descriptor group | `0F 00 /0–5`, `0F 01 /0–7` (`sldt`/`str`/`lldt`/`ltr`/`verr`/`verw`/`smsw`/`lmsw`/`sgdt`/`sidt`/`lgdt`/`lidt`/`invlpg`) | `enc_desc_rm()` / `enc_desc_mem()` | `try_desc_family()` + `DESC_FORMS[]` |

These three families are tried **before** the candidate loop: the descriptor group's 32-bit form depends on `0x66` and mode together, and going through two candidate passes would have `0x66` stripped as an SSE mandatory prefix. Changing the hand-written path in `lang_asm.c` requires synchronously changing the mirror table — the round-trip test will go red.

### 7.2 Second batch: VEX and EVEX operand roles

VEX/EVEX operands no longer rely entirely on ModRM for positioning; `vvvv` is a second "hidden operand". The encoder-side rules (`lang_asm.c`'s `enc_vex_form` / `enc_evex_form`) reversed are the decode rules, field by field:

| Field | Encoder-side meaning | Decoder-side use |
| --- | --- | --- |
| `role` = 0 | no `vvvv` (reserved value) | `reg = ops[0]`, `rm = last non-immediate` |
| `role` = 1 (NDS) | `vvvv = ops[1]` | second source is in `vvvv`; `reg = ops[0]`, `rm = last` |
| `role` = 2 (NDD) | `vvvv = ops[0]`, `reg` takes fixed `ext` | destination is in `vvvv`; `rm = last`, `reg` is `ext` and not written to text |
| `role` = 3 (NDS3) | `vvvv = ops[2]`, `rm` shifts forward one | `reg = ops[0]`, `rm = ops[1]`, `vvvv = ops[2]` |
| `store` (`/s`) | destination in `rm`, `reg` takes the last | `rm = ops[0]`, `reg = last` |
| `l` = `0xFF` | width follows the vector operand (`L_AUTO`) | do not validate `L`, infer from rm/reg vector width |
| `tuple` | disp8 × N compression tuple; 0 = no compression | displacement restored to real byte count by `disp8 × N` |
| `nomask` (`NM`) | accepts no decorators | `aaa` and `b` must be 0, else this form does not match |
| `lig` | `L` bit ignored | do not validate `LL` |
| `bcst` / `er` / `sae` | permissions for broadcast / rounding / bare `sae` | decides whether the `b` bit renders as `{1toN}` or `{rn-sae}` |

VEX prefix:

```
C5:       R̄ vvvv L pp                    (map=1 only, W=0, no X/B)
C4:       R̄X̄B̄ mmmmm | W vvvv L pp
```

EVEX prefix:

```
62: P0 = R̄X̄B̄R̄' 0 0 mm            mm is map (1..3)
     P1 = W vvvv 1 pp
     P2 = z L'L b V' aaa
```

`vvvv` is stored **bitwise inverted** (`~vvvv & 0xF`), so decoding inverts again; EVEX's fifth bit is in `P2.V'`, combined as `vvvv | (V' << 4)`.

Six semantics encountered during EVEX implementation (see `parse_evex()` / `render_kind6()`):

- **`LL = 11` is not "length 512 or above" but a borrowed rounding code**: when `P2.b = 1` and rm is a register, the three `LL` bits instead encode the rounding mode (`00`=rn, `01`=rd, `10`=ru, `11`=rz), and vector width is always 512. Therefore prefix parsing **must not** fail because `LL = 11` — at that point it is not yet known whether rm is a register or memory; the criterion is in `render_kind6()`: with `b = 0`, `LL = 11` is illegal, and with `b = 1` but rm is memory (broadcast) it is also illegal.
- **Reserved-value validation looks at "the inverted low 4 bits"**: for forms not using `vvvv`, the SDM requires the raw field to be all 1s; the encoder passes `vvvv = 0` for `role 0`, stores `0xF`, and decoding inverts back to `0`. VSIB (gather/scatter)'s `V'` is borrowed for index register bit4, so only the low 4 bits are validated.
- **`N` of `disp8 × N` comes from `tuple`, and `255` is `.TFV`**: `0` = no compression, `255` = whole vector (`16 << LL`), otherwise the byte count. `Ctx.disp8_scale` must be set **before** `decode_modrm()`, or the read displacement will not be scaled; it must be reset for each candidate form.
- **`N` of `{1toN}` comes from the data row's `BC<N>`**: half-width conversion's `zmm, m32bcst` is `{1to8}`, while computing "vector width / element width" would give 16. The encoder records `BC<N>` on `f->bcst`, and decoding prefers it; the formula is used only when the data row has no `BC`.
- **Register and memory forms with the same encoding must be adjudicated by bytes**: the data table writes `vpmovdb xmm,zmm` and `vpmovdb m128,zmm`, `vmovsd xmm,xmm,xmm` and `vmovsd xmm,m64` as two rows, and operand count cannot separate them. The criterion is in `form_rm_ok()`: `flags & 4` (memory only) requires memory, and having a register width with `mem_w == 0` (register only) requires a register. A wrong decision produces not a wrong name but a **wrong tuple** (`vpmovdb`'s register row has `tuple = 0`, so displacement `+0x10` would decode as `+0x1`).
- **`role 0` with only a fixed group number has rm itself as destination**: prefetch forms like `vgatherpf0dps vsibz` have neither a `reg` destination nor `vvvv`, so `dest_idx` falls back to `rm_idx` (so the mask attaches correctly).

Three semantics encountered during VEX implementation (see `parse_vex()` / `render_kind0()`):

- **`C5` is not always VEX**: in 16-bit mode `C5` is `LDS` and `C4` is `LES`; in 32-bit mode only when the high two bits of the following byte are `11` is it VEX (Intel SDM). Both criteria sit at `parse_vex()`'s entry, and on failure the cursor is rewound to `C5` and handed to the legacy map.
- **`W` is part of the form and cannot be ignored as `WIG`**: `vpermq` only has `W1`, `vpshufb` only `W0`, and `vzeroupper`/`vzeroall` are distinguished by `W`. So `f->w` must strictly equal the W bit; the cost is that when other assemblers emit `W1` for WIG instructions we degrade to `db` (see §8), in exchange for "never decoding two different instructions into the same name".
- **`/s` before group-number validation**: `/s`'s `ext` is also 0, so checking `ModRM.reg == ext` first would reject `vmovss m32, xmm` (the `reg` field holds the source register, not a group number).
- **Vector width follows `L`**: type words of the `vx` kind have `reg_w` = 0, and width is given by `VEX.L` (0→xmm, 1→ymm), so they cannot always be rendered as `xmm`.

Decorator rendering positions (one-to-one with the assembler's accepted positions; wrong positions cannot be reassembled):

| Decorator | Source | Position |
| --- | --- | --- |
| `{k1}`–`{k7}` | `P2.aaa` (0 = no mask) | immediately after the **destination** operand |
| `{z}` | `P2.z` | after `{k1}`, still on the destination operand |
| `{1toN}` | `P2.b` with rm memory and the form having `bcst` | immediately after the **memory** operand, `N` from the data row's `BC<N>` |
| `{rn-sae}` etc. | `P2.b` with rm register and `LL` encoding rounding | immediately after the **rounded** operand (`reg` side preferred, otherwise destination) |
| `{sae}` | `P2.b` and the form marks only `sae` | same as above |

`tatum`'s accepted surface is limited: rounding like `{rn-sae}` is only allowed on 512-bit forms, and `{sae}` written separately from the data operand must be its own group (`vcmpps k1, zmm2, zmm3, {sae}, 0`). The decoder only judges permissions by the `er`/`sae` fields, without guessing.

**The `{evex}` prefix (ADR-0195)**: for EVEX 128/256-bit with no `{k}`/`{z}`/`{1toN}`/`{sae}` decorators, if the same mnemonic has a signature-compatible VEX row **preceding this row** in the data table, write `{evex} ` before the text. The assembler matches undecorated input by first row in order (INV-04), so omitting it would fall back to VEX and change bytes. Signature compatibility is compared conservatively by `INSN_OP_DESCS` (type family, vector/GPR width, fixed register code, memory permission): shapes only EVEX can encode such as `vcmpps k0, …`, high registers `xmm16`–`zmm31`, 512-bit and decorated text are not written; when the EVEX row precedes the VEX row (e.g. `vpdpbssd`), EVEX is already the default and nothing is written.

### 7.3 APX SCC: `ccmp`/`ctest` (ADR-0196)

`ccmp`/`ctest` use EVEX map4, but P1/P2 are reinterpreted: P1's
`VEXDEST3/210` is a 4-bit default flag value (DFV, bit order OF,SF,ZF,CF, direct value not complemented),
and P2 = `0b000 d ssss`, whose low 4 bits are the SCC condition code. `parse_evex()` records
`evex_dfv = (P1 >> 3) & 0xF`, `evex_scc = P2 & 0xF` and
`evex_scc_ok = (P2 & 0xF0) == 0`; when `render_kind6()` hits `f->scc` it
skips the normal validation of vvvv / mask / broadcast / NF / LL and outputs
`<base mnemonic><canonical suffix> {dfv=...} operands…`.

- Canonical suffixes for the 16 SCCs: `o,no,c,nc,z,nz,na,a,s,ns,t,f,l,nl,ng,g`;
  aliases (`b/nae`, `e`, `ne`, `be/nbe`, `nge/ge`, `le/nle`) are normalized on decode.
- DFV is emitted in `cf,zf,sf,of` order; 0 writes `{dfv=}`, non-zero e.g. `{dfv=cf,zf}`.
  This corresponds one-to-one with the assembler's `{dfv=...}` syntax, ensuring re-assemblability.
- When P2's high 4 bits are nonzero (ND / reserved bits occupied), this form does not match and the whole instruction falls to `db`.

## 8. Unknown and truncated

- **Unknown opcode**: `db 0xXX`, length 1.
- **Truncated after prefixes** (cannot read an opcode, insufficient immediate): output all bytes read so far byte by byte as `db`, length = number of bytes read. Never output "half an instruction".
- **Never fails**: the disassembler has no "error" exit, only "I don't recognize this section". This is the opposite direction from the assembler, and is why it can be used directly for `U` dumps.
- **`db`'s byte range** is the whole "prefix + opcode" (`48 A1` → `db 0x48, 0xA1`), not expanded byte by byte: a single linear scan does not resynchronize in the middle of an instruction.
- **Legal encodings Tatum cannot produce** also go to `db`: typically MOFFS-64 (`REX.W` + `A1`/`A2`/`A3`) — the source language requires moffs addresses ≤ 32 bits, so the assembler cannot write such bytes at all, and there is no re-assemblable text to give. Such gaps do not affect the round-trip criterion (they are not Tatum artifacts in the first place), but are written here to avoid being mistaken for decode bugs.
- **APX `ctest`'s `/1` immediate form** (`F7 /1`) likewise goes to `db`: XED does not define the form and NASM defaults to `/0`, so the assembler does not produce such bytes; reassembly could only fall back to `/0`, failing the round trip, so no text is fabricated (ADR-0196).
- **`WIG` instructions with `W1`**: the data table strictly compares `W` as part of the form (§7.2), so when other assemblers emit `W1` for "W-ignored" VEX instructions, this side does not recognize them and degrades to `db`. Tatum itself does not emit such bytes, so the round-trip criterion is unaffected.
- **When one text corresponds to two encodings, only the one "selected under the default cpu" is recognized**: typically `vfmadd132ss xmm1, xmm2, xmm3` — the VEX form requires `fma`, the EVEX form requires `avx512vl`; under `cpu avx512f` neither works and only the EVEX row remains (in the data table the EVEX row's cpu is `avx512f` while the VEX row's is `fma`), producing `62 F2 6D 08 99 CB`. The disassembled text is character-for-character identical to the VEX version, and reassembly can only return to VEX (`C4 E2 69 99 CB`). **Decorators and operands carry no "cpu gating" information** — a text expressiveness boundary, not a decode defect. In the full scan only 1 case of this kind exists ([`plan/roadmap.md`](plan/roadmap.md) §12 registers the count).

### 8.1 Text expressiveness boundaries (5 cases)

After TC-066 fixed each group, the full round trip (3116 sources in `test_lang_asm.c` = 4622 statements, of which 1930 are data pseudo-ops) left **12** inconsistencies; **TC-070 fixed 7**, **TC-258 / ADR-0195 fixed 1 cpu-gated case**, leaving **4** today. Their common feature is that **the decoded text itself is correct** — only "a different one among synonymous encodings was chosen" or "the bytes carry no such information at all", so reassembled bytes are legal but unequal.

| Class | Count | Symptom | Why not fixed |
| --- | --- | --- | --- |
| rip-rel | 4 | `48 8B 05 01 00 00 00` (`mov rax, [rel table]`) decodes as `mov rax, [rip+1]`-like text, which reassembles only to the same address; the symbol information after `[rel]` is not in the bytes | The disassembler does not know the load address and has no symbol table; all text can express is the displacement value |

> `push imm`'s `0x66` used to be another round-trip gap: after TC-302 let the assembler produce `66 6A/68`, the text still could not express operand size. TC-303 / ADR-0215 added bare width prefixes and `strict word/qword` for the default dialect, and the disassembler now emits a size word for `6A/68` with `0x66` (adding `strict` when the value fits `int8`), so the table above remains at 4 cases and has not grown.

> **The cpu-gated class has been eliminated by ADR-0195**: `62 F2 6D 08 99 CB` now decodes as `{evex} vfmadd132ss xmm1, xmm2, xmm3`, and reassembly is byte-identical; `{evex}` makes the default choice no longer depend on "which form is available under the current cpu".

> **The cell previously recorded as "7 immediate-selection cases" has been entirely eliminated by TC-070** (ADR-0054 D8). It actually conflated two classes: **true selection 3 cases** (long immediate forms of `add`/`push`/`imul` were shortened by selection, and disassembly just adds `strict dword` to restore) and **symbolic immediate 4 cases** (the symbol name of `add rax, sym` is not in the bytes). The latter was treated as a boundary, but the round-trip criterion only looks at **bytes**: once `strict` pins the width, using a numeric value instead of the symbol name still reassembles to the same encoding. The criterion is "byte count > 1 + value fits in `int8` + operand compatibility with the same-family `ibs` form", with the third computed by the generator as `InsnForm.imm_short` and only the first two checked at runtime.
>
> One convention is also corrected here: **`mov eax, 5` cannot be marked strict** — its `B8 05 00 00 00` has no imm8 form that could accept it (`C6 /0 ib` only takes `gprm8`), so marking it is pure noise and would distort disassembly output across the board.

Encodings **not present at all in the data table** (such as the MOFFS-64 family) go to `db` and do not count as round-trip failures: the criterion only holds for "bytes Tatum can produce" (§8 item 5). The 32/64-bit forms of `8C`/`8E` used to be such a gap; after TC-067 filled them, `8C C0`/`48 8C C0` now restore normally.

### 8.2 Reporting unrecognized causes (ADR-0058 / TC-082)

"Never fails" means **the engine has no error exit**, not "does not tell the user why". The engine writes four internal paths faithfully into `LangDisasmInsn.reason` (`OK` / `UNKNOWN` / `TRUNCATED` / `PREFIX_ONLY` / `UNENCODABLE`), with the semantics of returned length and `known` unchanged; **whether to output, how many, and in what form are all decided by the exit layer** — the engine does not even include `diag.h`.

The criteria and codes for the four classes:

| `reason` | Trigger path | Code |
| --- | --- | --- |
| `UNKNOWN` | No form in the bucket matches | `DS001` |
| `TRUNCATED` | Hit end of input while trial-decoding (`Ctx.oob` or cursor already at `avail`) | `DS002` |
| `PREFIX_ONLY` | `scan_prefixes()` failed: prefixes but no opcode | `DS003` |
| `UNENCODABLE` | Decode succeeded but `store_mem_width_differs()`, assembler cannot write the same bytes | `DS004` |
| — | End-of-run summary (byte count, percentage, per-class counts) | `DS005` |

`UNENCODABLE` takes precedence over `TRUNCATED`: `unrep_len` is raised only when "bytes are sufficient but assembly cannot reproduce them". The `TRUNCATED` criterion cannot look only at the two `goto trunc` sites — `B8 01 00` failing to read imm32 happens inside `render_form()`, and was once reported as "no form matched 0xB8", so bytes unreadable during trial decoding must leave a trace on `Ctx.oob` (implementation detail of §4 item 2).

The exit layer's convention is **on by default, report only the first of each class, one summary line at the end**; classes suppressed by `--suppress` are neither reported nor counted (so do not appear in the summary). The first version of `tatum-dbg`'s `U` does not emit these diagnostics: an 8-line dump already shows `db` and bytes, and adding aggregate lines would pollute the fixed layout in §9.

### 8.3 Throughput baseline (measured 2026-11-21, TC-087)

§8.1 and §8.2 discuss "how to present unrecognized cases"; this section records "how fast recognition is". The trigger was TC-086 noticing while measuring memory that "64 MB of fully random bytes takes 45 seconds", but that tier **cannot represent typical input** — the four input classes here break that vague observation into measurable pieces.

The script `tools/bench/bench_disasm.py` (**not in CTest**, Release, 5 runs per class taking the median, stdout redirected to a file so formatting and disk writes are counted). Construction of the four inputs is in the script docstring.

| Input class | Size | Median time | Throughput | Output lines | `db` line share |
| --- | --- | --- | --- | --- | --- |
| `roundtrip` (800k lines assembled by Tatum) | 2.2 MB | 0.92s | **2.4 MB/s** (815k insns/s) | 750 000 | **0.0%** |
| `known-repeat` (repeated `endbr64`) | 16.0 MB | 2.36s | **6.8 MB/s** (1.78M insns/s) | 4 194 304 | 0.0% |
| `random` (uniform random bytes) | 16.0 MB | 10.37s | **1.5 MB/s** (633k insns/s) | 6 564 863 | 13.4% |
| `prefix-dense` (`66 67 F2 F3` loop) | 16.0 MB | 1.29s | **12.4 MB/s** | 1 (one `db` for the whole span) | 100% |

Four conclusions:

1. **Cost is a fixed per-instruction overhead, not "whether this byte is recognized"**. By bytes, `roundtrip` is only **1.6×** faster than `random` (2.4 vs 1.5 MB/s), and by instructions only **1.3×** (815k vs 633k insns/s). In other words "recognized real code" has no order-of-magnitude advantage over "random garbage" — both pay for form matching and rendering.
2. **Form-search depth is not the main variable** (TC-088 corrected this item: it was originally attributed to "bucket length", and isolation experiments disproved it, see §8.4). Bucket length only explains the `nop` class (5 attempts per instruction); typical real-code forms try only **1** time per instruction, and what is slow is **the single render** itself. Speedups must look at rendering, not buckets.
3. **Random bytes are not "almost all `UNKNOWN`"** (this corrected the initial guess in TC-086's log): measurements show only **13.4%** of bytes degrade to `db` lines, and the other 86.6% decode to legal instructions, at **2.56 bytes/insn** on average — x86 instruction density is inherently high. So the 45 seconds for 64 MB is caused by **instruction count** (about 26M instructions × 630k/s ≈ 41s, extrapolation consistent with measurement), not "byte-by-byte retry".
4. **Prefix garbage is fast, but output explodes**. A 16 MB `66 67 F2 F3` loop is treated as one prefix sequence in its entirety (§8's convention: a single linear scan does not resynchronize mid-instruction), producing only **one line** of `db` at 12.4 MB/s. It is fast because there is no per-instruction rendering; the cost is that the line contains 16 million `0x..` items, with zero output deduplication for prefix garbage. This is a §8 shape issue, not a performance defect, but should be expected when scanning non-code files with `--disasm`.

**This section gives only a baseline, not a target**: when it was written [`requirements.md`](requirements.md) had no disassembly performance NFR, so "is 1.5 MB/s slow" had no criterion. That state was changed by ADR-0066's **NFR-08**: the criterion gives only a reproducible methodology (four tiers + `--shapes`, Release median, three quantities together, byte-identical text), with **no absolute numeric threshold** (machine-dependent, invalid on a different machine). The four-tier numbers in this section are **TC-087's historical baseline**; current measured values after the improvements are in §8.8; the two must not be mixed.

### 8.4 Cost broken down to "single render": candidate-pruning measurements and rejection of a form index (TC-088)

§8.3 could only show "payment by instruction count". This section uses a **single-shape probe** (`bench_disasm.py
--shapes`: fill 8 MiB with one instruction class) to break the cost down further, and to overturn the attribution in §8.3 conclusion 2.

**Baseline (master, Release, median of 3)**:

| Shape | Bytes/insn | Bucket length | Insns/sec | Bucket walk / trial renders (pruned probe, 1 MiB) |
| --- | --- | --- | --- | --- |
| `nop` | 1 | 8 | 342k | walk 8, trial render 5 |
| `push rbp` | 1 | 3 | 2.107M | walk 3, trial render 3 |
| `mov rax, rbx` | 3 | 1 | 1.734M | 1 |
| `movzx ecx, byte [rax]` | 3 | 3 | 1.520M | 1 |
| `endbr64` | 4 | 1 (FIXED) | 1.715M | 1 |
| `mov [rax+8], rbx` | 4 | 1 | 1.341M | 1 |
| `mov rdx, [rbx+rcx*4]` (SIB) | 4 | 1 | 1.320M | 1 |
| `lea rsi, [rdi+16]` | 4 | 1 | 1.346M | 1 |
| `add rax, 1` | 4 | 8 | 359k | walk 8, **trial render 1** |

`add rax, 1` and `mov rax, rbx` have the **same number of trial renders (both 1)** but differ **4.8×** in speed — this one case refutes "candidate count determines speed". Isolating by shape (4 MiB input, median of 3; "attempts/insn" measured on the pruned version by a temporary probe, deleted before commit):

| Shape | Attempts/insn | Before pruning | After pruning |
| --- | --- | --- | --- |
| `add rax, rbx` (`48 03 C3`, reg/reg) | 1 | 1.798M | 1.868M |
| `add rax, rbx` (`48 01 D8`, store form) | 1 | 1.768M | 1.894M |
| `add rax, 1` (`48 83 C0 01`, **group extension + imm8**) | 1 | 377k | 434k |
| `add al, 1` (`80 C0 01`, **group extension + imm8**) | 1 | 338k | 424k |
| `add rax, imm32` (`48 81 C0 …`, **group extension + imm32**) | 1 | 338k | 385k |
| `add rax, imm32` (`48 05 …`, accumulator) | 3 | 1.186M | 1.177M |

Conclusion: **what is expensive is the single render of the "group extension + immediate" form family** (about 4× reg/reg), not the candidate chain; bucket length is the main factor only in shapes like `nop` where "one byte is contested by 8 forms". When comparing across shapes, note **output volume**: a 1-byte instruction produces 4× as many listing lines as a 4-byte one (8 MiB input ≈ 420 MB vs 105 MB), so this section only does **same-shape A/B**, not cross-shape conclusions like "one instruction is faster than another".

> **The attribution was corrected by §8.5**: "immediate" is only a concomitant. The real lever is **"how many different `InsnDef`s fall into the bucket"** — group-extension families like `83`/`80`/`81` have 8 different mnemonics in one bucket (add/or/adc/sbb/and/sub/xor/cmp), while `48 05` (accumulator form) has only 1. `shl rax, 1` (`48 D1 E0`, **no immediate**) is likewise 4× slower — a counterexample.

The only change landed was one equivalence-preserving pruning (`src/lang_disasm.c`): after finding a rank=1 winner, skip trial renders of subsequent non-FIXED candidates (`rank < best_rank` is always false for them, so rendering is certainly wasted; FIXED can still overturn with rank 0, so it is allowed through). Semantically this equals "rendered but not adopted", and `truncated`/`unrep_len` are read only when there is "no winner", so the two paths do not intersect.

| Metric | Before pruning | After pruning | Change |
| --- | --- | --- | --- |
| `roundtrip` (one of four tiers) | 2.4 MB/s | **2.6 MB/s** | +8% |
| `known-repeat` | 6.8 MB/s | 7.1 MB/s | +4% |
| `random` | 1.5 MB/s | **1.8 MB/s** | +20% |
| `prefix-dense` | 12.4 MB/s | 13.3 MB/s | +7% |
| `nop` (single shape) | 342k insns/s | 471k insns/s | 1.38x |
| `fadd st0, st1` (x87, bucket 35) | 545k insns/s | 667k insns/s | 1.22x |
| `vaddps ymm0, ymm1, ymm2` (VEX) | 560k insns/s | 659k insns/s | 1.18x |

The gain is **small but real**: 4–20% across the four tiers, 1.2–1.4× in the worst shapes. Semantic invariance is proven by `test_lang_disasm` (1602 items, including full round trip) and 262 cases each in Debug and Release all green.

**A "form index" (splitting buckets one more level by `ModRM.reg`) was therefore rejected** — because the data, not intuition, rules: after pruning to "1 attempt per instruction", there are no candidates left in the bucket to save; splitting further would save only the difference between 0 and 1 attempts, while requiring rework of `index_build()`/`bucket_head()`'s slots and edge table (`/o`'s multi-key insertion, x87's escape buckets, VEX/EVEX maps all recomputed). The real 4× is in the **single render** of different forms, and what should be changed is `render_kind4`'s "group extension + immediate" path (not done, left to the next experiment; before doing it, first establish a requirement or at least isolation data like this section).

### 8.5 The real source of the 4× gap: `def_of_form()`'s linear scan (experiment 2026-11-21)

§8.4 attributed the 4× gap to "single render of group extension + immediate" and prepared to split `render_kind4`. **An isolation experiment before splitting overturned that attribution**: what is slow is not rendering, but a **full-table linear scan done for every edge** in the candidate loop.

**Method**: temporary probes added in `lang_disasm.c` (enabled by `TATUM_DISASM_PROBE` env var, printed at `atexit`, **deleted before commit**), three kinds of measurements:

1. Counters: `insns` / `edge` (bucket walk steps) / `try` (`render_form` calls) / `ok` (successful renders) / `fmt` / `str`;
2. `__rdtsc()` segments: whole `lang_disasm_one`, candidate loop (including rendering), rendering;
3. `def_of_form()`'s **cache misses** and **scan steps**.

Input is one instruction class filling 1 MiB, Release, single run.

**Cycle breakdown** (cycles/insn; "outside loop" = `all − loop`, including prefix scanning, width computation, the three hand-written family trials and `apply_prefixes`):

| Shape | Bytes/insn | Bucket walk | Trial renders | Insns/sec | Outside loop | Candidate loop | Of which render | **Non-render in loop** |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `mov rax, rbx` | 3 | 1 | 1 | 1.64M | 79 | 221 | 134 | **87** |
| `add rax, rbx` | 3 | 1 | 1 | 1.67M | 81 | 224 | 136 | **88** |
| `add rax, 0x12345678` (`48 05`) | 6 | 3 | 3 | 1.13M | 87 | 472 | 329 | **143** |
| `imul rdx, rbx, 5` | 4 | 1 | 1 | 1.39M | 88 | 385 | 295 | **90** |
| `push rbp` | 1 | 3 | 3 | 2.16M | 73 | 278 | 142 | **136** |
| `inc rax` (`48 FF C0`, `/0`) | 3 | 17 | 1 | 870k | 87 | 2042 | 94 | **1948** |
| `add rax, 1` (`48 83 C0 01`) | 4 | 8 | 1 | 480k | 89 | 4767 | 259 | **4508** |
| `shl rax, 3` (`48 C1 E0 03`) | 4 | 8 | 1 | 340k | 92 | 7487 | 263 | **7224** |
| `shl rax, 1` (`48 D1 E0`, **no immediate**) | 3 | 8 | 1 | 350k | 88 | 7278 | 127 | **7151** |

Three readings:

1. **Rendering is not the main cause**. In the two most expensive shapes rendering is only 127 / 263 cycles, 3%; `shl rax, 1` has `fmt/insn = 0.00` (not a single formatting) yet is as slow as the slowest `shl rax, 3` — the "immediate/formatting" hypothesis dies on the spot.
2. **Outside loop is constant** (73–92 cycles), independent of shape; so the difference is entirely inside the candidate loop.
3. **Trial-render counts do not explain it**: `add rax, 1` and `mov rax, rbx` both have 1 trial render, yet non-render cost in the loop differs by **52×** (4508 vs 87). Nor is bucket-walk steps a monotonic main factor: `inc rax` walks 17 steps for only 1948, while `shl` walks 8 steps for 7224.

**The real variable is "how many different `InsnDef`s fall into the bucket"**:

| Shape | Bucket walk | Distinct defs | `def_of_form` misses | Scan steps | Non-render cycles | Cycles/scan step |
| --- | --- | --- | --- | --- | --- | --- |
| `mov rax, rbx` / `add rax, rbx` | 1 | 1 | 0 (cache hit) | 0 | 87–88 | — |
| `imul` / `push rbp` / `48 05` | 1–3 | 1–3 | 0 (cache hit) | 0 | 90–143 | — |
| `inc rax` (`FF` group 5) | 17 | 5 | 5 | 1268 | 1948 | 1.54 |
| `add rax, 1` (`83` group 1) | 8 | 8 | 8 | 3038 | 4508 | 1.48 |
| `shl rax, {1,3}` (`C1`/`D1` group 2) | 8 | 8 | 8 | 4986 | 7151–7224 | 1.43–1.45 |

**Cycles/scan step is stable at 1.43–1.54**, independent of shape — that is the cost of the linear scan itself, nothing else. The root cause is in `def_of_form()`:

```c
static const InsnDef *def_of_form(int form) {
    static const InsnDef *cache = NULL;          /* single-entry cache */
    static int cache_lo = -1, cache_hi = -1;
    if (form >= cache_lo && form < cache_hi) return cache;
    for (int i = 0; i < n; i++) {                /* scan from 0 to hit */
        if (form >= lo && form < hi) { ...; return ...; }
    }
}
```

Two compounding problems:

- **Single-entry cache**: the 8 edges of a group-extension family each belong to a different def, so the cache necessarily misses every time;
- **Call too early**: `def_of_form()` is called **unconditionally** in the edge loop (`!d` is only defensive), so even edges about to be rejected by `(c->reg & 7) != (f->ext & 7)` first scan the whole table.

`INSN_DEFS` has 1204 entries in alphabetical order — mnemonics toward the end like `cmp`/`shl`/`shr`/`sar` scan nearly 1000 steps to hit, so "group 2 (shifts)" is more expensive than "group 1 (arithmetic)" (4986 vs 3038 steps), while `inc`/`dec`/`push` early in the `FF` group spend only 1268 steps for the same 8 mnemonics.

**Fix candidates**, ordered by cost (**D1 landed via TC-090, measurements in §8.6**):

| Option | Approach | Expected | Risk |
| --- | --- | --- | --- |
| **D1 table lookup (landed)** | Build an `int32_t form→def` flat table in `index_build()` alongside the edge table (2462 entries ≈ 10 KB), reducing `def_of_form` to one lookup | The 4508–7224 cycles above essentially vanish; 2–4× for group-extension shapes | Low: purely derived index, zero semantic change |
| D2 binary search | `first_form` monotonically increasing, binary search to def | From ~1000 steps to ~11 | Low, but still branch-prediction burden |
| D3 defer call | Move `def_of_form()` after the ext check, taking def only for edges to be rendered | Saves scans for rejected edges (`83` saves 7 of 7) | Low, but meaningless when combined with D1 |
| ~~Larger cache~~ | Multi-entry / LRU | **Rejected**: all 8 defs in the bucket are distinct, so any cache with capacity <8 always misses; capacity ≥8 equals D1 but slower | — |

**No code change this round (TC-089)**: the experiment only answers "where the money goes". D1 is L1 (pure derived index, zero semantic change, requiring a task card not an ADR per [`change-control.md`](process/change-control.md) §1) and was landed via TC-090, with numbers in §8.6. **Note**: [`requirements.md`](requirements.md) still has no disassembly performance NFR, so these gains were "obtained for free", not "achieved against a target".

### 8.6 Table lookup landed (TC-090)

`InsnIndex` gains an `int32_t *form_def` (`[nforms]`, form → `INSN_DEFS` index, `-1` for no owner), built in the same pass as the edge table in `index_build()`: initialize the whole table to `-1`, then fill each def's contiguous `first_form`/`n_forms` range. `def_of_form()` therefore degrades to "one load + one indirection".

Three implementation details:

1. **Do not call `index_build()` inside `def_of_form()`**. Its only call site is in the candidate edge loop, right after `bucket_head()`, so the index must already be built; adding that call measured **1–3%** slower on `known-repeat` (single def, one lookup per instruction). If some future call site uses it before index construction, `form_def` will still be NULL and naturally fall back to scanning — **slow, not wrong**.
2. **Keep the linear scan as fallback**. `index_build()`'s existing convention is "allocation failure sets a null pointer, each caller degrades", and `def_of_form()` must follow: when `form_def == NULL`, fall back to the original implementation. The fallback is not dead code; do not delete it.
3. **`int32_t` rather than `int16_t`**: same type as `head`/`edge_form`/`edge_next`, avoiding sign extension; 2462 × 4 B ≈ 10 KB, nothing to squeeze. (TC-089's estimate wrote `int16_t`; implementation changed the type per this item, an implementation detail not affecting conclusions.)

**Same-shape A/B** (2 MiB per class, median of 3 per class, old/new binaries with the same script):

| Shape | Distinct defs in bucket | Before (insns/s) | After (insns/s) | Ratio |
| --- | --- | --- | --- | --- |
| `nop` | 3 | 608k | **2.261M** | **3.72x** |
| `add rax, 1` (`83`) | 8 | 419k | **1.532M** | **3.66x** |
| `add rax, 0x12345678` (`81`) | 8 | 396k | **1.224M** | **3.09x** |
| `shl rax, 3` (`C1`) | 8 | 291k | **1.528M** | **5.25x** |
| `shl rax, 1` (`D1`, no immediate) | 8 | 304k | **1.851M** | **6.10x** |
| `inc rax` (`FF`) | 5 | 810k | **1.831M** | 2.26x |
| `mov rax, rbx` | 1 | 1.807M | 1.836M | 1.02x |
| `mov [rax+8], rbx` | 1 | 1.396M | 1.438M | 1.03x |
| `mov rdx, [rbx+rcx*4]` (SIB) | 1 | 1.337M | 1.360M | 1.02x |
| `lea rsi, [rdi+16]` | 1 | 1.390M | 1.431M | 1.03x |
| `movzx ecx, byte [rax]` | 3 | 1.629M | 1.639M | 1.01x |
| `push rbp` | 3 | 2.292M | 2.319M | 1.01x |
| `endbr64` (FIXED) | 1 | 1.747M | 1.846M | 1.06x |

**The gap between group-extension families and single-def shapes disappeared**: before, 290–420k vs 1.33–1.80M (4–6×); after, 1.22–1.85M vs 1.36–2.32M (same tier). This shows the "4×" in §8.4 had only one cause, with no second hotspot hiding behind it.

**Four tiers** (16 MiB synthetic inputs / 2.2 MB roundtrip corpus, median of 5 each):

| Metric | Before | After | Change |
| --- | --- | --- | --- |
| `roundtrip` | 2.6 MB/s | **4.7 MB/s** | **+81%** |
| `random` | 1.8 MB/s | **3.4 MB/s** | **+89%** |
| `prefix-dense` | 12.5 MB/s | 13.1 MB/s | +5% |
| `known-repeat` | 7.2 MB/s | 7.2 MB/s | 0 (single def, no scan to begin with) |

`known-repeat` is a deliberate control group: `endbr64` has only itself in its bucket and scans the table neither before nor after — that it does not move proves "the fast part came from table lookup, not something else".

**Semantic evidence**: `test_lang_disasm` 1602 items (including full round trip `ok 2719 / bad 5`), `test_lang_asm` 8588 items, golden `disasm_*` byte comparisons, and full ctest at **262/262** in both Debug and Release.

**Not investigated**: what limits `random` after reaching 3.4 MB/s — resolved by TC-097, see §8.7.

### 8.7 The `random` tier's bottleneck: output text, not decode (TC-097)

§8.6 left the question "what limits `random` after 3.4 MB/s". **Answer: limited by text generation of each output line, unrelated to the `db` path and to decoding.**

**Method** (two steps, probe only in the second):

1. Four code-untouched controls: same 16 MiB input, `stdout` redirected to a file vs to a device, measuring line count, output byte count and elapsed time;
2. Temporary probe (`TATUM_DISASM_SEG` switch + `__rdtsc()` segments + one line printed at end of run, **deleted before commit**, same technique as TC-089): separating cycles of `lang_disasm_one()` and `lang_disasm_print_row()`.

**Segmented results** (one class of 16 MiB, Release, single run; `dec` = single-instruction decode, `out` = single-line print including byte columns and text writing to disk):

| Input | Lines | Input bytes/line | `dec` cycles/line | `out` cycles/line | **`out` share** | Lines/sec |
| --- | --- | --- | --- | --- | --- | --- |
| `random` | 6 669 324 | 2.5 | 640 | 1775 | **73.5%** | 1.22M |
| `nop` (`90`) | 16 777 216 | 1.0 | 520 | 1512 | **74.4%** | 1.56M |
| `00` filled | 8 388 608 | 2.0 | 298 | 1734 | **85.3%** | 1.80M |
| `endbr64` | 4 194 304 | 4.0 | 160 | 1582 | **90.8%** | 1.74M |
| `roundtrip` corpus | 750 000 | 2.9 | — | — | — | 1.47M |

Three readings:

1. **Cost is paid per "line", not per "byte."** All four inputs' `dec + out` fall between 1.7–2.4k cycles/line, while their "bytes/line" differ fourfold from 1.0 to 4.0. So **lines/sec is the stable quantity (1.22–1.80M)**; differences in `MB/s` come mostly from "how many lines a byte buys for this input", and `random`'s 2.5 bytes/line is itself a penalty.
2. **The `db` path is not the bottleneck.** 13.4% of `random`'s lines are `db 0x..`, while the `nop`/`00` tiers with 0% `db` lines have `out` cycles/line (1512 / 1734) in the same tier (1775) — `db` just has slightly shorter text and is marginally cheaper.
3. **Decode is only 9–27%.** Even the most expensive `random` (640 cycles/line) leaves 73.5% to output; `endbr64`'s bucket has only one def, decode needs just 160 cycles, and output still needs 1582. **In other words: squeezing the decoder further has a ceiling of only 1.1–1.4×.**

**Composition of output cost**: `lang_disasm_print_row()` does at most 15 `snprintf` calls per line (one per byte in the byte column) + 3 `fprintf` calls. A three-point fit (`nop` 1 byte 1512, `00` 2 bytes 1734, `random` 2.5 bytes 1775) gives a slope of **about 150–180 cycles per byte column** and an intercept of **about 1300–1400 cycles** (the 3 `fprintf`s of a 1-byte line); `endbr64` (4 bytes 1582) deviates from this line, showing `%-*s` padding length also matters — **shorter text is cheaper, longer byte columns more expensive**, not simply linear in bytes.

**An operational fact also clarified**: with the same input, redirecting `stdout` to a **file** is **1.4×** faster than to a **character device** (`NUL`/pipe) (`random` 5.45s vs 7.63s, `nop` 10.74s vs 16.79s). The reason is CRT line-buffering for non-disk handles, making one line one write. So **`bench_disasm.py`'s file-output convention is correct** (real usage also writes to files), and numbers measured with `/dev/null` are not comparable.

**Why no code change this round**: all saveable cost is on the text-generation side — replacing the byte-column's per-byte `snprintf` with a hex lookup table + one `fwrite`, or combining the three `fprintf`s into one `snprintf` + `fwrite`, could roughly cut `out` by more than half (log/hex conversion is pure CPU, with no semantic involvement). But [`requirements.md`](requirements.md) still has **no disassembly performance NFR**, and these changes would touch the **user-visible output path** (same text, but a substantial rework surface). Per §8.6's rule: **establish the requirement first, then change**; this card delivers only attribution and an upper-bound estimate.

**Follow-up (same day)**: NFR-08 was established by ADR-0066, and the rework was landed via TC-098, with measurements better than the "cut in half" estimate here (2.6–3.2×, nearly 10× for `prefix-dense`), see §8.8.

### 8.8 Output text generation landed: hand-written concatenation + single `fwrite` (TC-098)

Per ADR-0066 D3, `lang_disasm_print_row()` was reworked: the address column is hand-written lowercase hex, the byte column uses a two-character lookup table (uppercase), and the whole line is assembled into a stack buffer followed by **one `fwrite`**. Per-byte `snprintf` and all three `fprintf`s disappeared. **Not one character of the layout changed.**

**A/B (same Release build tree, before/after, median of 5 each, 16 MiB synthetic inputs):**

| Tier | Before | After | Ratio |
| --- | --- | --- | --- |
| `roundtrip` | 4.4 MB/s | **11.3 MB/s** | **2.57x** |
| `known-repeat` | 6.6 MB/s | **21.4 MB/s** | **3.24x** |
| `random` | 3.1 MB/s | **8.5 MB/s** | **2.74x** |
| `prefix-dense` | 12.4 MB/s | **123.1 MB/s** | **9.93x** |

Lines/sec: `roundtrip` **3.75 M**, `known-repeat` **5.59 M**, `random` **3.47 M** (before 1.22–1.80 M). Single shapes (`--shapes`): `nop` 2.26M → **3.82M** insns/s, `add rax, 1` 1.53M → **3.72M**, `shl rax, 1` 1.85M → **4.63M**.

`out` cycles/line are **estimated** at about 250 (before 1512–1775): `nop` is now 3.82M insns/s and TSC ≈ 2.95 GHz → 773 cycles/line total, minus the unchanged `dec` of 520. **No new probe was run for this item** (the estimate is derived backward from rows/s, with unchanged `dec` supported by §8.7's same-shape data), a verification deviation recorded in the TC-098 card.

**The pitfall hit (the most important item this round): no upper bound on line length.** The first version used a fixed 320-byte buffer based on "x86 instructions are at most 15 bytes", and immediately crashed on real hardware: the `prefix-dense` tier's 16 MiB input has only **one line** (`db` degradation merges the whole span into one), producing `0xC0000409` (`STATUS_STACK_BUFFER_OVERRUN`, caught by `/GS`). **All goldens passing did not catch it** — no golden has a line longer than 15 bytes; it was the four tiers of `bench_disasm.py` that crashed first. Fix: flush the tail of the byte column in chunks (flush and reset when full), while instruction lines (≤15 bytes) remain a single write; **the output byte sequence is unchanged byte for byte**.

**Byte-for-byte evidence** (before/after with the same input, comparing SHA-256):

| Input | Output size | Result |
| --- | --- | --- |
| `prefix-dense` 16 MiB | single line of 50 331 861 bytes | hash identical |
| `random` 16 MiB | 390 895 498 bytes / 6 664 863 lines | hash identical |
| `golden_disasm_*` | all cases | byte-for-byte identical |

Five additional unit tests were added (`test_lang_disasm` 1602 → **1612**): 1 byte, 15 bytes + `rip-rel`, 10 bytes (crossing the 8-byte column), **300 bytes crossing the buffer boundary**, and a 191-character text. Expected values are independently reconstructed via `snprintf` along "the old implementation's path", not self-certified by the implementation under test (NFR-05).

### 8.9 Encoding anatomy spans (TC-477 / ADR-0284 D2)

- `lang_disasm_one` is a thin wrapper over `lang_disasm_one_anatomy(buf, avail, bits, base, out, anat)`; passing `anat == NULL` keeps the existing path (no span recording; `text`/`len`/`known`/`reason`/`rip_rel` unchanged).
- When an anatomy is requested, the decoder's `Ctx` records `AnatSpan {kind, start, end}` entries only on the winning candidate: legacy prefixes aggregate as `LEGACY_PREFIX` up to the REX/vector prefix; exactly one of `REX`/`REX2`/`VEX`/`EVEX`/`XOP` covers the prefix encoding; `OPCODE` covers map escape bytes (`0F`, `0F 38`, `0F 3A` included; REX2 M0=1 has no `0F`); `decode_modrm` records `MODRM`, `SIB`, and `DISP`; the winning trial's trailing bytes `[end of last recorded field, len)` become one `IMM` span (ENTER `imm16+imm8`, 3DNow! suffix, `/is4` imm8, branches, moffs, fixed tails).
- For `known == 1 && reason == OK`, `fields[0..n_fields)` are ascending, non-overlapping, each kind appears at most once, and they partition `[0, len)` exactly; `n_fields == 0` for unknown/truncated/prefix-only/unencodable (`known == 0`) and for invalid arguments. `MAX_FIELDS = 8` (largest real encoding: legacy + REX/vector + opcode + ModRM + SIB + disp + imm = 7).
- Public wrapper `tatum_embed_disasm_anatomy` copies the same `text/len/known/reason/rip_rel` as `tatum_embed_disasm_one` and adds `n_fields/fields[]`; invalid arguments zero `*out` and return 0. Static asserts lock `TATUM_EMBED_ANAT_*` to `LANG_DISASM_ANAT_*`.

### 8.10 The `lang_disasm_one_gate()` entry and the `tatum --explain` report (TC-527 / ADR-0310)

- `lang_disasm_one_gate(buf, avail, bits, base, out, anat, gate)` shares the decode core with `lang_disasm_one_anatomy`; `gate` (may be `NULL`) receives, at the winner-capture point, the union of the winning form's `InsnForm.feat` and its def's `InsnDef.feat` (the same two fields the assembler gates with) and the form's disp8×N scale derived from `InsnForm.tuple` (1 when unscaled, `16 << vl` for the tuple-255 family). Hand-written families (string/descriptor/`in`/`out`) and every miss path leave the gate zero / `disp8n == 1`; the union is computed by `insn_feat_union()` in `lang_disasm.c`.
- `tatum --explain "<text>"` / `--explain-bytes "<hex>"` (new `src/explain_cmd.c`) converge on one decode-then-render path: text mode assembles inline through `tatum_embed_assemble` (active `--syntax`; effective width from a leading `bits 16|32|64` line, else the dialect default — tatum 64, nasm/masm/asm86 16) and requires exactly one emitting statement; bytes mode parses hex tokens and decodes at `--disasm-bits`. Both render the pinned report block (`text:/bits:/length:/fields:/cpu:`) with per-kind detail from the spans plus the gate; `cpu:` lists the gate's `CPU_FEAT_NAMES` display names ascending by bit. Bytes-mode decode failure is a strict error (`CL029`), unlike fail-soft `--disasm`; usage/input failures are `CL026`–`CL029` and `CL006`. The layout is a public CLI contract locked by `explain_e2e`.

## 9. Exits

| Exit | Form | Purpose |
| --- | --- | --- |
| `tatum-dbg`'s `U` | `U [addr [n]]`, defaults to 8 entries from the last `U`/`A` position; each line `address  bytes  text` | Interactive viewing |
| `tatum --disasm` | `tatum --disasm <file> [--base 0x100] [--disasm-bits 16] [--disasm-flat] [--disasm-symbols]`; prints text line by line in the same format, `--base` affects `org` semantics; without `--disasm-bits`/`--base`/`--disasm-flat` a Mach-O / ELF / PE(COFF) container is auto-detected and its executable code sections are decoded at their virtual addresses (ADR-0304); `--disasm-symbols` optionally prepends plain `ADDR  NAME:` label rows from the container symbol table (ADR-0305; Mach-O `LC_SYMTAB`, ELF `SHT_SYMTAB`/`SHT_DYNSYM`, PE/COFF symbol table) plus named PE export-directory entries (ADR-0308) and CodeView `.debug$S` `S_LABEL32` records (ADR-0309) on PE32/PE32+ images | Batch comparison, scripting |

Both share the same rendering function, differing only in "whether to print the byte column" (`--disasm` prints it by default too). **Diagnostics are emitted only by `--disasm`**: it reports §8.2's `DS` codes on stderr, with coordinates "input file + byte offset" (`s.bin:+0x1A:`, ADR-0058 D3); `U` emits none.

## 10. Acceptance

1. **Round trip**: for native `--syntax=tatum` cases in `tests/golden` (245 cases) and SIMD fragments in the corpus, assemble → disassemble → reassemble case by case, with bytes necessarily identical; any mismatch fails and prints the first differing offset.
2. **Per-kind coverage**: at least two representative forms per `kind` (register/memory, forward/reverse store), including `B8+r` (`io`), `A0-A3` (moffs), `EA` (immediate far pointer), `FF /3` (far indirect), `D8-DF`'s `/m` and `+st(i)` paths, `0F 0F`'s 3DNow! suffix, `C8` (enter), `EB`/`E9`/`70+cc` (four branch tiers).
3. **Boundaries**: truncated input (0 bytes, prefixes only, missing immediate bytes), unknown opcodes, `66`/`F2`/`F3` dual-meaning adjudication, default segment prefix not written to text.
4. **Cross-check**: compare length and mnemonic with `iced-x86` (local Python environment only), categorizing inconsistent cases one by one; `iced` is corroboration only, not a criterion (project convention: criteria follow SDM/vendor manuals, NASM and iced serve only as comparison baselines).
5. **Diagnostics (ADR-0058)**: one case for each of the four `reason`s (`D6` / `B8 01 00` / `66 67` / `8C 00`), and assert `known == 1` ⇔ `reason == OK`; goldens compare both stdout and stderr (`golden_disasm_*`, driven by `tests/golden/run_disasm.cmake`), with stdout byte-for-byte identical to before diagnostics were added.
