---
title: P20 Batch 34: XOP compare family (VPCOM)
adr_id: ADR-0155
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0155 P20 Batch 34: XOP compare family (VPCOM)

- **Status**: Accepted (2026-12-01, user confirmed "start work per the plan")
- **Date**: 2026-12-01
- **Scope**: `tools/insns.dat` (8 forms), `tools/xref_access.dat` (8 entries), `src/lang_insn_tables.h` (regenerated), `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/design-insn-tables.md`, `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`, `docs/comparison/nasm-insn-coverage-audit-2026-11.md` (regenerated and `--check` re-verified), `.ai/sessions/`
- **Related**: ADR-0153 (XOP encoding-kind foundation and TBM/LWP), ADR-0154 (XOP vector families), ADR-0074 D3 (NASM omissible-operand shorthand), ADR-0065 D3 (memory-access classification), ADR-0044 (capability keys from CPUID bits), ADR-0115 D5 (candidate gap-fill requires a separate ADR/TC)

## 1. Background and problem

Only 20 XOP candidates remain in the P19 coverage audit: this batch takes the 8 `vpcom*` compare mnemonics, while the 12 `/is4` four-operand mnemonics (`vpcmov`, `vpperm`, `vpmacssww/sswd/sdwd/ssdwd/usww/uswd/udwd/usdwd`) get a separate card.

`vpcomb`/`vpcomw`/`vpcomd`/`vpcomq` and the unsigned `vpcomub`/`vpcomuw`/`vpcomud`/`vpcomuq` currently report `AS121: unsupported instruction`, and disassembly records `8F E8 70 CC` as `DS001: no instruction matches` and outputs it as data bytes.

They share the `0x8F` prefix and `kind=11` with ADR-0154's vector family, but have a different shape: three operands plus an `imm8` predicate, with **no** W=1 source-order variant and **no** 256-bit form. This is an independent batch split out beyond ADR-0154 §6 review trigger 2, under the "one family, one card" rule.

## 2. Upstream basis and measured bytes

**Encoding facts** (AMD SSE5/XOP, `XOP.NDS.NP.M8:<opc>/r ib`, `L=0`, `W=0`, `pp=NP`):

| Mnemonic | Opcode | Mnemonic | Opcode |
| --- | --- | --- | --- |
| `vpcomb` | `CC` | `vpcomub` | `EC` |
| `vpcomw` | `CD` | `vpcomuw` | `ED` |
| `vpcomd` | `CE` | `vpcomud` | `EE` |
| `vpcomq` | `CF` | `vpcomuq` | `EF` |

Operand roles: the destination goes in ModRM.reg, the second source in vvvv (NDS), the third source in ModRM.rm, and the `imm8` predicate follows.

**NASM 3.02 measurements** (`bits 64`, `-f bin`; `67` is the address-size prefix for `[eax]`):

| Source | Bytes |
| --- | --- |
| `vpcomb xmm0, xmm1, xmm2, 3` | `8F E8 70 CC C2 03` |
| `vpcomw xmm0, xmm1, xmm2, 3` | `8F E8 70 CD C2 03` |
| `vpcomd xmm0, xmm1, xmm2, 3` | `8F E8 70 CE C2 03` |
| `vpcomq xmm0, xmm1, xmm2, 3` | `8F E8 70 CF C2 03` |
| `vpcomub xmm0, xmm1, xmm2, 3` | `8F E8 70 EC C2 03` |
| `vpcomuw xmm0, xmm1, xmm2, 3` | `8F E8 70 ED C2 03` |
| `vpcomud xmm0, xmm1, xmm2, 3` | `8F E8 70 EE C2 03` |
| `vpcomuq xmm0, xmm1, xmm2, 3` | `8F E8 70 EF C2 03` |
| `vpcomb xmm0, xmm1, [eax], 3` | `67 8F E8 70 CC 00 03` |
| `vpcomb xmm0, xmm1, xmm2, 255` | `8F E8 70 CC C2 FF` |
| `vpcomb xmm0, xmm2, 3` (second source omitted) | `8F E8 78 CC C2 03` |
| `vpcomb xmm0, [eax], 3` (second source omitted) | `67 8F E8 78 CC 00 03` |
| `vpcomq xmm0, xmm5, 0x7F` (second source omitted) | `8F E8 78 CF C5 7F` |

**Field interpretation**: the third prefix byte `70` = W=0, vvvv field `0xE` inverted gives xmm1, L=0, pp=00 (NP); when the second source is omitted, `78` has vvvv = xmm0 (destination copy). ModRM `C2` = reg xmm0, rm xmm2.

**Mode and negative measurements**:

| Source | NASM result |
| --- | --- |
| `bits 32` + `vpcomb xmm0, xmm1, xmm2, 0` | accepted, bytes same as 64-bit |
| `vpcomb xmm0, xmm1, xmm2` (missing imm8) | rejected with `invalid combination of opcode and operands` |
| `vpcomb ymm0, ymm1, ymm2, 3` | rejected (this family is 128-bit only) |
| `vpcomb xmm0, xmm1, xmm2, 256` | accepted with warning `byte exceeds bounds` (truncated); tatum reports an error under the existing `imm8` range criterion |

**Third-party cross-check**: iced-x86 1.22.0 decodes all `CC`–`CF` and `EC`–`EF` bytes above back to `vpcom*` (displaying predicate aliases such as `vpcomge*` for imm8=3); register, memory and omitted-second-source spellings preserve operand order.

**Capability requirement** (CPUID `8000_0001H:ECX`): `xop` = bit 11, carried by the `xop` key established in ADR-0154; this batch adds no key and changes no model.

## 3. Decisions

**D1 Data: 8 mnemonics / 8 forms**, all `xmm,xmm,xmm/m128,imm8` under `xop`:

```text
vpcomb    xmm,xmm,xmm/m128,imm8   XOP.NDS.NP.M8:CC/r+ib   xop
vpcomw    xmm,xmm,xmm/m128,imm8   XOP.NDS.NP.M8:CD/r+ib   xop
vpcomd    xmm,xmm,xmm/m128,imm8   XOP.NDS.NP.M8:CE/r+ib   xop
vpcomq    xmm,xmm,xmm/m128,imm8   XOP.NDS.NP.M8:CF/r+ib   xop
vpcomub   xmm,xmm,xmm/m128,imm8   XOP.NDS.NP.M8:EC/r+ib   xop
vpcomuw   xmm,xmm,xmm/m128,imm8   XOP.NDS.NP.M8:ED/r+ib   xop
vpcomud   xmm,xmm,xmm/m128,imm8   XOP.NDS.NP.M8:EE/r+ib   xop
vpcomuq   xmm,xmm,xmm/m128,imm8   XOP.NDS.NP.M8:EF/r+ib   xop
```

- One row covers both register and memory third sources; do not split into two. `xmm/m128` is an existing type word.
- All are `W=0`, `L=0`; do not write the `W`/`L0` flags, and let L be derived from `xmm` width. Although `xmm0`–`xmm15` have the same bytes in x86-64 and 32-bit mode, `L0` is omitted to stay consistent with existing `xmm` rows.
- Do not write 256-bit rows: there is no such hardware encoding, and both NASM and iced reject it.

**D2 Zero encoder change**. The existing `XOP.NDS` convention is exactly "second operand in vvvv, last non-immediate operand in ModRM.rm": `last = nops-1-ib = 2` puts rm at the third operand, `reg_idx = 0` at the destination, and `emit_trailing_imm8()` appends the predicate. The red stage uses `test_lang_asm` to show the current `AS121`; the green stage should pass by adding data only.

**D3 Omitted second source works automatically via the existing ADR-0074 D3 rule**. `vpcomb xmm0, xmm2, 3` (3 operands) hits "`f->nops == ol->n + 1` and `role != 0`", copies the destination into the second operand and encodes as `8F E8 78 CC C2 03`, matching NASM; `vpcomb xmm0, [eax], 3` encodes as `67 8F E8 78 CC 00 03`. The rule also holds for four-operand forms and needs no new flag or matcher change.

**D4 No structural disassembly change needed**. ADR-0153's `parse_xop()` already recognizes map 8, and `render_kind0()` already renders by `role` and `f->ib`; `f->w=0` and `f->l=0` are enforced by form filtering so only this batch's rows match. The red stage uses a `test_lang_disasm` DecCase to show the bytes currently cannot be decoded (measured `DS001`); the green stage is expected to need zero code changes. If a gap appears, stop per AGENTS §10, write it back into the design and only then change `lang_disasm.c`.

**D5 Memory-access classification**: `vpcomb - - r -` and the other 7 entries. Only the third operand can be memory and is read; the destination and second source are always registers, and `imm8` is always immediate. The key is the bare mnemonic (each mnemonic has only one operand count).

**D6 Not in this batch**: `/is4` four-operand families (`vpcmov`/`vpperm`/`vpmac*`), TBM `bextr`, KeyLocker and AMX. `/is4` interprets the high four bits of `imm8` as a fourth register number, which is a new encoding role and needs its own ADR/TC.

## 4. Rejected alternatives

| Alternative | Why rejected |
| --- | --- |
| Merge with the `/is4` family in one card | `/is4`'s `imm8[7:4]` is a fourth register (`vpcmov` etc.), not a predicate; encoding roles and criteria differ, violating "one family, one card" |
| Split each mnemonic into register and memory rows | `xmm/m128` already accepts both in one row, and NASM registers only one form; splitting makes first match depend on row order |
| Use `NDS3` or `NDS.W` | Hardware defines only the W=0 "second source in vvvv" shape for this family; W=1 `CC`–`CF` is decoded by iced as another form of the same instruction but is not emitted by NASM |
| Write the predicate as named aliases (`eq`/`lt`…) or a new type word | NASM accepts only numeric imm8, and tatum's XOP family also renders numeric values; adding a predicate vocabulary expands the language surface and belongs to another decision layer |
| Reuse `sse5` gating | The actual CPUID bit is `xop` (bit 11); `sse5` is not an available capability key, and reuse would disconnect gating from real hardware capability |
| Add 256-bit rows or `ymm` forms | NASM 3.02 rejects them and iced-x86 has no decoding; writing them would emit illegal bytes |
| Reuse ADR-0154's `- r r` xref key for `vpcom` | Memory can only be in the third position in this family; `- - r -` is more precise, and the generator only requires non-`-` in memory-capable positions |

## 5. Verification and risks

- **Red stage**: `test_lang_asm` reports `AS121` for all 8 mnemonics (`vpcomb` already measured); `test_lang_disasm` reports `DS001` and outputs data for `8F E8 70 CC C2 03` (already measured); matrix `tc213-*` is rejected on the tatum side.
- **Green stage**: 8 data rows + 8 xref entries; `gen_insn_tables.py` regenerates the table and `check_insn_tables.py` passes; `src/lang_asm.c` and `src/lang_disasm.c` are expected to need zero changes.
- **Unit tests**: one register positive case for each mnemonic (bytes from the §2 table); memory third source (`[rax]`; tatum does not support size prefixes such as `oword`, see TC-193 deviation); one register and one memory case with the second source omitted; `imm8` boundaries `0`/`255`; negative cases: missing `imm8`, `vpcomb ymm0, ymm1, ymm2, 3`, `vpcomb eax, ebx, ecx, 0`, and `vpcomb xmm0, xmm1, xmm2, 3` under `cpu sse2` (missing `xop`).
- **Disassembly**: DecCases cover `8F E8 70 CC C2 03`, `8F E8 70 CD C2 03`, `8F E8 70 CE C2 03`, `8F E8 70 CF C2 03`, `8F E8 70 EC C2 03`, `8F E8 70 ED C2 03`, `8F E8 70 EE C2 03`, `8F E8 70 EF C2 03`, `67 8F E8 70 CC 00 03` and full round trips; expected text follows existing rendering as `vpcomb xmm0, xmm1, xmm2, 0x3`.
- **Matrix**: add `tc213-*` to `nasm_syntax_matrix.py` (8 register forms, 2 memory forms, 2 omitted-second-source forms, 1 `bits 32`), expected all `same`.
- **Generated artifacts and numbers**: mnemonics 1625→**1633**, forms 3422→**3430**, `insns.dat` 4138→**4149** lines (including the added blank line and two section comment lines), capability keys unchanged at 84 (subject to generator measurement).
- **Audit**: counts **unchanged** (1218/60/599). The coverage audit's tentative template set (`TEMPLATE_VERSION=1`) has only zero-to-three-operand shapes and no four-operand template like `xmm,xmm,xmm/m128,imm8`, so `vpcom*` falls in "undetermined (template not covered)" both before and after gap-fill; `--check` is byte-for-byte identical. This batch does not change the template set merely to manufacture a count change (template changes require a `TEMPLATE_VERSION` bump and are a separate audit-scope decision).
- **Regression**: the `0x8F` `pop r/m` path and existing ADR-0153 TBM/LWP and ADR-0154 vector-family DecCases stay unchanged.
- **Risk**: omitted second source relies on the matcher's existing "insert destination before matching" behaviour; red/green stages verify bytes case by case against NASM, and if the matcher has side effects on multi-form mnemonics, stop per AGENTS §10 and write back the design.
- **Risk**: for out-of-range `imm8` (`256`), NASM only warns and truncates while tatum reports an error under the existing `check_value` criterion; this case is not registered in the matrix, and the deviation follows the existing imm8 family criterion.

## 6. Review triggers

1. When doing the `/is4` family (`vpcmov`/`vpperm`/`vpmac*`), review `imm8[7:4]` as a fourth register encoding role and how it is distinguished from this batch's predicate `imm8`.
2. If a future NASM version adds 256-bit or W=1 forms for `vpcom*`, review D1 against the new evidence.
3. If predicate alias syntax (`eq`/`lt` etc.) is introduced, review D1 and disassembly rendering; a separate ADR is required.
