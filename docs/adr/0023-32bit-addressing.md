---
title: "80386 instruction-set completion (stage four: 32-bit addressing)"
adr_id: ADR-0023
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0023 80386 instruction-set completion (stage four: 32-bit addressing)

- **Status**: Accepted (approved and implemented 2026-11-18, card TC-023 is Done; §7 records the four implementation deviations)
- **Date**: 2026-11-18
- **Impact**: `src/lang_asm.c` (address-register validation in the parser, `mem_analyze`, statement-level prefix emission), `tests/unit/test_lang_asm.c`, `tests/compare_nasm/` (new comparison cases), `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, `docs/development-{status,log}.md`
- **Prerequisite**: ADR-0020 (S1) is Accepted; this stage is decoupled from S2/S3

## 1. Context and problem

**S4** of ADR-0020 §1.1: the `0x67` address-size prefix plus 32-bit addressing (`[eax]`, `[eax+ecx*4]`, SIB). It is the only one of the five stages that **adds no instruction and only adds addressing modes** - not a single data row changes; what changes is how an operand becomes ModRM/SIB.

Today "address size = code mode": the parser accepts only `bx/bp/si/di` under `bits 16`, `mem_analyze` picks a branch on `a->bits == 16`, and the byte `0x67` appears nowhere in the repository.

### 1.1 Measured today (`temp/build-v2`, 2026-11-18, `bits 16`)

| Source | Tatum (now) | NASM 3.02 |
| --- | --- | --- |
| `mov eax, [eax]` | `address register must be bx, bp, si or di in 16-bit mode` | `67 66 8B 00` |
| `mov eax, [eax+4]` | same | `67 66 8B 40 04` |
| `mov eax, [eax+ecx]` | same | `67 66 8B 04 08` |
| `mov eax, [eax+ecx*4]` | same | `67 66 8B 04 88` |
| `mov eax, [ecx*4]` | same | `67 66 8B 04 8D 00 00 00 00` |
| `mov eax, [esp]` | same | `67 66 8B 04 24` |
| `mov eax, [ebp]` | same | `67 66 8B 45 00` |
| `mov eax, [eax+0x1234]` | same | `67 66 8B 80 34 12 00 00` |
| `mov ax, [eax]` | same | `67 8B 00` |
| `mov byte [eax], 1` | same | `67 C6 00 01` |
| `lea eax, [eax+ecx*2]` | same | `67 66 8D 04 48` |
| `jmp [eax]` | same | `67 FF 20` |
| `mov eax, es:[eax]` | same | `26 67 66 8B 00` |
| `lock add dword [eax], 1` | same | `67 F0 66 83 00 01` |
| `mov eax, [esp*2]` | same | `error: invalid 32-bit effective address` |
| `mov eax, [bx+eax]` | same | `error: impossible combination of address sizes` |
| `mov eax, [rax]` (`bits 16`) | same | `error: invalid operands in 16-bit mode` |

`bits 64`:

| Source | Tatum (now) | NASM 3.02 |
| --- | --- | --- |
| `mov rax, [eax]` | `address register must be 64-bit` | `67 48 8B 00` |
| `mov eax, [ebx+ecx*4]` | same | `67 8B 04 8B` |
| `mov rax, [eax+0x10]` | same | `67 48 8B 40 10` |

### 1.2 Three existing defects found along the way (silent wrong encodings / false rejections)

None of these is "missing 32-bit addressing", but all three sit in the code this stage must touch, and left alone they would be amplified by the 32-bit addressing cases.

1. **`[rax+rsp]` silently drops the index**: Tatum gives `48 8B 04 20` - the SIB index field is 4, and 4 means "no index" in SIB, so it decodes back to `[rax]`. NASM gives `48 8B 04 04` (base=rsp, index=rax). **The same wrong encoding would appear identically on `[eax+esp]`** (32-bit addressing uses the same SIB table).
2. **`[rax+r12*2]` is wrongly rejected**: Tatum reports `rsp/r12 cannot be an index
   register`. The test is written as `(code & 7) == 4`, conflating r12 with rsp.
   In fact r12 is perfectly legal as an index (`REX.X` supplies the fourth bit; NASM gives `4a 8B 04 60`); only `code == 4` (esp/rsp) means "no index".
3. **The hand-written encoding paths drop the segment prefix**: `bits 16` / `cpu 386` / `sgdt fs:[bx]` gives `0F 01 07` where NASM gives `64 0F 01 07`. The cause is that `emit_seg_prefix` is called only inside `enc_insn_db` (the data-table path); the hand-written paths (`enc_desc_mem`/`enc_desc_rm`/`enc_moffs` and others) never look at `op->seg`. **Inserting `0x67` the same way would reproduce this defect.**

## 2. Decision

### D1 The operand decides the address size; the mode only supplies the default

Three address sizes: 16 (writable only under `bits 16`), 32 (any mode), 64 (only under `bits 64`). The rules:

| Source | Address size |
| --- | --- |
| has a base | `base->width * 8` |
| no base, has a non-VSIB index | `index->width * 8` |
| neither (pure displacement / moffs / RIP-relative) | mode default: `bits 16` → 16, `bits 32` → 32, `bits 64` → 64 |

The criterion for `0x67` is one sentence: **address size ≠ the mode's default address size**. That is isomorphic to `want_size_prefix` but with a different default - **the operand size defaults to 32 in 64-bit mode while the address size defaults to 64**, so `0x67` is triggered only by 32-bit addressing. Written as `want_addr_prefix(a, abits)`, S5 (`bits 32`) will not need to change this spot.

### D2 `0x67` is emitted at statement level, ordered seg → 67 → rep/lock → 66

The prefix bytes are a property of the whole instruction, not of some encoder. The existing structure happens to already have a prefix confluence point at statement level (`rep`/`lock` are written there), but `emit_seg_prefix` sits inside `enc_insn_db`, so the hand-written paths cannot reach it (§1.2 defect 3).

The change: move `emit_seg_prefix` out of `enc_insn_db` to statement level, right after `prefix_byte`; `0x67` goes after the segment prefix and before `0x66`:

```
[rep/lock] [segment prefix] [0x67] [0x66] [REX] [opcode] [ModRM/SIB/disp] [imm]
```

Measured against NASM (`bits 16`):

| Source | NASM | This ADR |
| --- | --- | --- |
| `mov eax, es:[eax]` | `26 67 66 8B 00` | same |
| `es mov eax, [eax]` | `26 67 66 8B 00` | same |
| `lock add dword [eax], 1` | `67 F0 66 83 00 01` | `F0 67 66 83 00 01` (**different**) |

The order of `lock`/`rep` relative to `0x67` is architecturally meaningless (the legacy prefix groups are unordered), and this repository's existing rule puts statement-level prefixes first (consistent with `cs movsd` → `2E 66 A5`), so `rep/lock` stays first, this byte difference is recorded, and nothing changes.

Cost and benefit: after promoting `emit_seg_prefix` the **existing output changes not at all** - the segment prefix already came after `rep/lock` and before `0x66`, so only "which function writes it" changes; and §1.2 defect 3 gets fixed on the way.

The spot: in the statement emitter, after `put8(b, prefix_byte(pfx))`, the relocation offset and the `resolve_rip_fixes` adjustment move from "prefix present ? +1" to "the number of prefix bytes actually emitted". That code already has `reloc_base` and `pfx != PFX_NONE ? 1 : 0` twice over, which becomes a single `shift` variable.

### D3 `mem_analyze` branches on address size, not on code mode

`mem_analyze` currently picks a branch on `a->bits == 16`. Instead compute `abits` first; `abits == 16` uses the 16-bit table (leaving the existing code untouched), otherwise the 32/64-bit table (likewise untouched). **Not one line of the 16-bit mod/rm computation changes** (ADR-0017's warning).

32-bit addressing runs through the existing 32/64-bit code; the only difference is that `rex_b`/`rex_x` must be 0 under `bits 16`, and the parser already rejects address registers with `code >= 8` (D5), so no extra test is needed.

### D4 esp/rsp position correction, and narrowing the `r12` test

SIB's index field is 3 bits and `100` means "no index", so **esp/rsp cannot be an index**. But `[eax+esp]` is a natural thing for users to write (pointer arithmetic by subtraction) and must encode:

- **Parser**: in `[base+index]`, if the index is esp/rsp and the base is not, swap them (`[eax+esp]` → base=esp, index=eax). If both are esp/rsp, error (NASM rejects it too).
- **Narrowing the test**: the test behind `rsp/r12 cannot be an index register` changes from `(code & 7) == 4` to `code == 4`. r12 as an index is legal (`REX.X`); this is §1.2 defect 2.
- `r12` as a base is unaffected (`49 8B 04 24` is already correct).

### D5 Capability gating applies only to 32-bit addressing under `bits 16`

- `bits 16` + address size 32 → reuse `width_needs_i386(a, 4)`: `cpu 8086`/ `286` error, `386` and later pass. The message is distinct from the existing "32-bit operand" one: `32-bit addressing requires 80386 or later`.
- `bits 16` + address size 64 → the parser rejects it outright (`64-bit address register is
  not available in 16-bit mode`).
- `bits 64` + address size 32 → **no extra gating** (`0x67` is baseline capability in long mode and NASM supports it unconditionally); being able to encode 64-bit code already implies its prerequisite.

### D6 Three diagnostic messages

| Situation | Message |
| --- | --- |
| `[rax]` under `bits 16` | `64-bit address register is not available in 16-bit mode` |
| `[ax]` under `bits 16` (not bx/bp/si/di) | `address register must be bx, bp, si or di in 16-bit mode` (existing) |
| `[al]` under `bits 16` | `address register must be a 16- or 32-bit general register in 16-bit mode` |
| `[r8d]` under `bits 16` | `register 'r8d' is not available in 16-bit mode` |
| `[es]` under `bits 16` | `segment registers cannot be used as address registers` |
| mixing 16-bit and 32-bit address registers (`[bx+eax]`) | `address registers in a memory operand must have the same size` |
| `[bx]` under `bits 64` | `16-bit addressing is not available in 64-bit mode` |
| `[al]` under `bits 64` | `address register must be a 32- or 64-bit general register` |
| `[esp*2]` under `bits 16` (scaled index) | the existing `rsp/r12 cannot be an index register` (after narrowing, only triggered for esp/rsp) |
| `[esp+esp]` | `esp/rsp cannot appear twice in a memory operand` |

## 3. Out of scope

1. **No `bits 32`** (S5 / roadmap G4). The `want_addr_prefix` written here leaves the room, but `bits 32`'s default sizes, default segment widths and the rest are untouched.
2. **No 32-bit addressing for moffs**: `mov eax, [0x12345678]` under `bits 16` goes through the `A1` moffs16 form and currently reports "out of range". Supporting it needs a spelling that forces a 32-bit absolute address (something like `[dword 0x...]`), and this repository has no such syntax. On this point NASM **truncates silently** (giving `66 A1 78 56`), which we do not follow.
3. **No replication of NASM's "base-less index" decomposition optimisation**: NASM encodes `[eax*2]` as `[eax+eax*1]` (8 bytes), while this repository encodes it per the SDM's SIB base=101 + disp32 (9 bytes). The semantics are identical and the latter is kept under the "agree with the SDM" rule.
4. **No 16-bit addressing under `bits 64`**: long mode has none and the parser rejects it outright.
5. **No touching far pointers (`ptr1616`) or `far`'s segment selector**: those are immediate semantics and have nothing to do with address size.

## 4. Alternatives rejected

| Alternative | Why rejected |
| --- | --- |
| Insert `0x67` separately in every encoder | that is exactly the cause of §1.2 defect 3: miss one hand-written path and you get a silent wrong encoding, and the VEX/EVEX paths would need it a third time |
| Control the address size with a new pseudo-instruction outside `bits` (e.g. `a32`) | adds a unit at the syntax layer, and the source could no longer be assembled by NASM; the address size is already decided by the operand |
| Make `[eax+esp]` an error (turn today's silent wrong encoding into an explicit rejection) | it is a natural user spelling that NASM supports, and swapping base/index takes two lines |
| Keep the loose `(code & 7) == 4` test and only reject, never swap | that turns `[rax+rsp]` from a "silent wrong encoding" into a "false rejection", still wrong |
| Leave `emit_seg_prefix` in `enc_insn_db` and add one copy per hand-written path | more than five duplications, exactly the shape this round exists to eliminate |

## 5. Verification plan

1. **Case-by-case comparison** (one directory per case): every positive case in the two §1.1 tables plus negative cases such as `[esp*2]`/ `[esp+esp]`/`[bx+eax]`/`[rax]`, against NASM 3.02. Negative cases are judged as "both sides reject", with no requirement that the wording match.
2. **Existing bytes change not at all**: every 16-bit addressing case under `bits 16`, every 64-bit addressing case under `bits 64`, and the existing segment-prefix cases.
3. **Prefix order**: `es:[eax]` → `26 67 66`; `lock add dword [eax], 1` → `F0 67 66` (differing from NASM's `67 F0 66` in the position of lock, recorded and not changed).
4. **Unit tests**: positive cases (the addressing shapes above × `bits 16`/`bits 64`), negative cases (mixed sizes, esp as index, 16-bit addressing under `bits 64`), gating (32-bit addressing on `cpu 8086`/`286`) and regression tests for the existing defects (`[rax+rsp]`, `[rax+r12*2]`, `sgdt fs:[bx]`).
5. **Regression**: `nasm_diff_8086` (303 cases) and `iced_check_8086` (276 cases) with zero mismatches - both run `cpu 8086`, where 32-bit addressing is rejected by the gate.
6. **Full ctest**: 232 cases each in Debug and Release, all passing.
7. **The four documentation gates** plus `doc_version --bump`.

## 6. Landing order

1. Parser: open 32-bit address registers (`bits 16`) and narrow them (`bits 64`), size consistency, the esp/rsp swap, the `code == 4` test.
2. `mem_analyze`: the `abits` branch + `MemEnc.addr_pfx` (or computed at statement level directly).
3. Statement level: promote `emit_seg_prefix` + `emit_addr_prefix` + `shift` normalisation (relocations and RIP fixups).
4. Add unit tests → case-by-case comparison → four-way verification → docs sync → commit.

## 7. Implementation deviations (2026-11-18, TC-023)

Four. The first two are the ADR being wrong or incomplete (corrected by measurement); the last two are "consistency fixed along the way". The direction is unchanged.

### Deviation 1: the mode's default address size is "16/32/64", not "16/32"

The original D1 table said "neither → mode default: `bits 16` → 16, otherwise 32". That is wrong for `bits 64`: **long mode's default address size is 64**, and 32-bit addressing is the side that needs `0x67`. Implemented as written, `mov rax, [rbx]` would emit a superfluous `0x67` while `mov rax, [eax]` would emit none.

During implementation the default was factored out as `mode_addr_bits(a)` (16/32/64), and `0x67` is emitted only when `abits != mode_addr_bits(a)`. ADR D1 has been corrected to match measurement.

**This is also the note that "`want_addr_prefix` and `want_size_prefix` are isomorphic but must not share a default"**: the former follows the address size and the latter the operand size, and in 64-bit mode the two defaults differ by one step (64 vs 32).

### Deviation 2: `[reg*1]` is encoded as a base (not mentioned in the ADR)

The original plan never mentioned the "no base + scale 1" spelling. Measurement showed it taking the base-less branch: `[rax*1]` → `48 8B 04 45 00 00 00 00` (SIB base=101 + disp32, 8 bytes), whereas it is a synonym for `[rax]`, for which NASM gives `48 8B 00`.

The parser gained one line: when `scale == 1 && !op->base`, put the register in the base slot. The bytes go from 8 to 3, and spellings like `[rsp*1]` turn from "error" into a correct encoding (they used to hit the "esp cannot be an index" test, which does not arise when encoding as a base).

**Genuine** base-less scaled indexing such as `[reg*2]` still follows the SDM (SIB base=101 + disp32 with a 4-byte zero displacement), unlike NASM's "decompose into `[reg+reg*1]`", kept under ADR §3 item 3's existing rule.

### Deviation 3: segment registers as address registers get their own message

The original D6 listed only five items such as "16/32-bit mixing". Measurement showed `[es]` landing on `address register must be bx, bp, si or di in 16-bit mode` - it neither says "segment registers do not work" nor stays truthful once 32-bit addressing is opened up. It became a separate check before the width decision:

```
segment registers cannot be used as address registers
```

Both `[es]` and `[fs]` go through it (`[fs:bx]` is a segment override, not an address register, and is unaffected).

### Deviation 4: the two `bits 64` address-register messages are split

There used to be a single `address register must be 64-bit` covering both "wrote `[bx]`" and "wrote `[al]`". After opening 32-bit addressing the two must be distinguished:

| Source | Message |
| --- | --- |
| `bits 64` / `mov rax, [bx]` | `16-bit addressing is not available in 64-bit mode` |
| `bits 64` / `mov rax, [al]` | `address register must be a 32- or 64-bit general register` |

The `bits 16` side splits likewise into `64-bit address register is not available in
16-bit mode` and `address register must be a 16- or 32-bit general register in 16-bit mode`. ADR D6 has been completed with these four.
