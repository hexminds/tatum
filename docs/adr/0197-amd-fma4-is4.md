---
title: "Complete the AMD FMA4 digit-less mnemonics (VEX `/is4` four-operand)"
adr_id: ADR-0197
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: false
---

# ADR-0197 Complete the AMD FMA4 digit-less mnemonics (VEX `/is4` four-operand)

- **Status**: Accepted (2026-12-03 the user confirmed implementation per this plan)
- **Date**: 2026-12-03
- **Impact**: `tools/insns.dat`, `tools/cpus.dat`, `tools/xref_access.dat`,
  `tools/gen_insn_tables.py`, `src/lang_insn_tables.h` (regenerated),
  `src/lang_asm.c`, `src/lang_disasm.c`, `tests/`, `docs/`
- **Related**: ADR-0001 (data-driven), ADR-0002 (first match), ADR-0003
  (generated artefacts), ADR-0074 (NASM syntax), INV-01/03/04, FR-20 (three-layer
  boundary), FR-33 (VEX-era gaps), FR-56 (the whole FMA3 family), TC-278 (FMA
  permuted aliases), `docs/design-insn-tables.md` §2, `docs/syntax-v0.1.md` §9

## 1. Background and problem

After TC-278 closed the FMA `123/312/321` permuted names as
pure renames, a census still found 20 mnemonics that `reject`:

```
vfmaddps  vfmaddpd  vfmaddss  vfmaddsd
vfmsubps  vfmsubpd  vfmsubss  vfmsubsd
vfnmaddps vfnmaddpd vfnmaddss vfnmaddsd
vfnmsubps vfnmsubpd vfnmsubss vfnmsubsd
vfmaddsubps vfmaddsubpd vfmsubaddps vfmsubaddpd
```

They are **not** FMA3 aliases but AMD FMA4:

- NASM 3.02 `x86/insns.dat:2521-2597` defines them as `vex.m3.{w0,w1}.nds.l{0,1}.p1
  <op> /r /is4`, with map 0F3A, mandatory prefix 66, and `/is4` writing
  the 4th source register into the **high 4 bits of the trailing imm8**.
- Each mnemonic has two memory positions: with W=0 the 3rd operand may
  be memory (`rvms`), with W=1 the 4th may be memory (`rvsm`). Here W
  is not the operand width but the **memory-position selection bit**.
- NASM marks the 2nd operand omittable with `xmmreg*`: the three-operand spelling
  `vfmaddps xmm0, xmm1, xmm2` means `src1 = dst`, and the encoding sets VEX.vvvv
  = dst (hence identical bytes to the four-operand form `xmm0,xmm0,xmm1,xmm2`).

tatum's VEX encoding currently supports only the `NDS/NDD/NDS3` vvvv
roles, has no `/is4` and no four-operand VEX form; `tools/cpus.dat` has
only the FMA3 `fma` key and no `fma4`. So all 20 mnemonics report `AS121`.

## 2. Decision

A new **data-driven VEX `/is4` suffix** is added, with 80 data rows
registering the four-operand and three-operand forms of the 20 mnemonics.

### 2.1 `/is4` semantics

- Only VEX is allowed; it must appear together with `/r` and may not be combined with `/s`, `/n` or `+ib`.
- Of the last two operands of the form, the **last register-only
  operand** is the is4 source; the other one is ModRM.rm.
- Emission order: VEX → opcode → ModRM → SIB/disp →
  `is4.code << 4`. The low 4 bits of the is4 byte must be 0.
- `W` is given statically by the data row: with W=0 is4 is the last operand and rm is
  the one before it; with W=1 rm is the last operand and is4 the one before. Both rows
  are listed explicitly in `insns.dat`, so the encoder never has to guess at run time.
- The is4 operand must be `vx`/`xmm` (register only); the last two operands may not
  both be memory; otherwise the existing operand-type/width diagnostics are reported.

### 2.2 Data rows

Each mnemonic gets 4 rows (four operands × 2 memory positions, three operands × 2 memory positions):

| Form | Packed operand list | Encoding spec |
| --- | --- | --- |
| four operands, memory in 3rd | `vx,vx,vx/mvx,vx` | `VEX.NDS.66.0F3A:<op>/r/is4` |
| four operands, memory in 4th | `vx,vx,vx,vx/mvx` | `VEX.NDS.W.66.0F3A:<op>/r/is4` |
| three operands, memory in 2nd | `vx,vx/mvx,vx` | `VEX.NDD.66.0F3A:<op>/r/is4` |
| three operands, memory in 3rd | `vx,vx,vx/mvx` | `VEX.NDD.W.66.0F3A:<op>/r/is4` |

For the scalar `ss`/`sd` forms `vx` becomes `xmm` and memory becomes `m32`/`m64`, with
L fixed at 0. For packed `ps`/`pd` the L bit follows the `vx` width (16→0, 32→1). Apart
from W there is no width bit in any form: FMA4 uses separate opcodes to distinguish
ps/pd/ss/sd, and W only selects the memory position. NASM accepts the same encodings
under `bits 16`/`bits 32`/`bits 64` (measured), so no `B32`/`B64` mode flag is set.

Opcodes:

| ps | pd | ss | sd |
| --- | --- | --- | --- |
| `68` vfmadd | `69` vfmadd | `6A` vfmadd | `6B` vfmadd |
| `6C` vfmsub | `6D` vfmsub | `6E` vfmsub | `6F` vfmsub |
| `78` vfnmadd | `79` vfnmadd | `7A` vfnmadd | `7B` vfnmadd |
| `7C` vfnmsub | `7D` vfnmsub | `7E` vfnmsub | `7F` vfnmsub |

`vfmaddsubps/pd` are `5C/5D`, `vfmsubaddps/pd` are `5E/5F`.

The four-operand rows come first as the canonical disassembly form; the three-operand rows are **assembly-only**
sugar and do not enter the disassembly reverse index, so one byte stream never yields two texts.

### 2.3 CPU capability

- `tools/cpus.dat` gains `fma4  FMA4  avx  ext  32` in `[isa]`.
- It is added only to the AMD Bulldozer family: `bulldozer`, `piledriver`,
  `steamroller`, `excavator`. `zen` and later, and every Intel
  model, do **not** get it (FMA4 is no longer supported from Zen on).
- The extension field of `insns.dat` rows says `fma4`; without an explicit `cpu` the existing
  "unrestricted" behaviour stays, while an explicit `cpu` rejects via the capability mask.

### 2.4 Memory-access registration

- four operands: `- - r r` (either the 3rd or the 4th position may be memory, both read-only).
- three operands: `- r r`.
- the is4 position is a register and does not take part in memory access.

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Only four-operand forms, no three-operand ones | NASM accepts the three-operand spelling and the census template uses it too; doing only four would leave 20 rows still `reject`. |
| Treat the digit-less names as FMA3 aliases | Different encoding (map 0F3A + `/is4` + 4 operands); TC-278 already proved it with NASM bytes. |
| Hard-code the 20 mnemonics in `lang_asm.c` | Violates INV-03/ADR-0001; 40 shapes hard-coded is unmaintainable. |
| Use `+ib` to let users write an immediate instead of is4 | is4 is a register encoding, not an immediate operand; it would expose internal bytes to the source. |
| Add `/is4` only for FMA4 without extracting a general mechanism | AVX's `vblendvps/vblendvpd/vpblendvb` also use `/is4`; a general suffix can be reused directly. |

## 4. Consequences

**Positive**

- 20 NASM mnemonics go from `reject` to byte-for-byte `same`, so FMA4 sources migrate directly.
- `/is4` becomes a general VEX capability, so the blends family needs no further encoder change.
- CPU gating separates `fma` (FMA3) from `fma4`, so FMA4 is never wrongly enabled for Intel/Zen.

**Negative**

- A new VEX suffix means changes in the generator, the encoder and the disassembler; the 80
  data rows need `$group` or template compression, or the instruction table keeps growing.
- Three-operand and four-operand forms share bytes, so disassembly must fix on the four-operand text; a three-operand
  source "becoming four-operand after decoding" is an acceptable text difference (the bytes are identical).
- FMA4 is AMD-only and was dropped by later architectures, so its long-term
  maintenance value is limited; but it must be kept for NASM compatibility.
- The is4 low 4 bits must be 0 and the last two operands may not both be memory, so the decoder needs extra validation.

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- NASM or the SDM changes the `/is4` semantics, opcodes or memory-position rules of FMA4.
- A second `/is4` instruction family lands and the current suffix cannot express its operand position.
- Disassembly → reassembly cannot return to the original bytes (for any FMA4 form).
- FMA4 rows in `insns.dat` exceed 100 lines without `$group` compression.

## 6. Grounds

- NASM 3.02 `x86/insns.dat:2521-2597` FMA4 `rvms`/`rvsm`
  rows; the omittable-source semantics of `xmmreg*`.
- Byte-for-byte measurement (`nasm -f bin`, same bytes for bits 16/32/64):

| Source | Bytes | Notes |
| --- | --- | --- |
| `vfmaddps xmm0, xmm1, xmm2, xmm3` | `C4 E3 71 68 C2 30` | 4 operands, W=0, is4=4th |
| `vfmaddps xmm0, xmm1, xmm2, [eax]` | `67 C4 E3 F1 68 00 20` | 4 operands, W=1, rm=4th |
| `vfmaddps xmm0, [eax], xmm2` | `67 C4 E3 79 68 00 20` | 3 operands, W=0, vvvv=dst |
| `vfmaddps xmm0, xmm1, [eax]` | `67 C4 E3 F9 68 00 10` | 3 operands, W=1, is4=2nd |
| `vfmaddps ymm0, ymm1, ymm2, ymm3` | `C4 E3 75 68 C2 30` | 256-bit, L=1 |

- `ndisasm -b64` prints four-operand text for all the bytes above (for example `vfmaddps
  xmm0,xmm0,xmm1,xmm2`), which supports the "disassembly picks four operands" decision.
- TC-278 card, "deviation 3": the digit-less names are AMD FMA4 and need a separate L2 ADR.
- The FMA classification in §4 of `docs/comparison/insn-coverage-census-2026-12.md`.
