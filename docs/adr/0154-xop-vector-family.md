---
title: P20 Batch 33: XOP vector families (VFRCZ/VPHADD/VPHSUB/VPROT/VPSHA/VPSHL)
adr_id: ADR-0154
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0154 P20 Batch 33: XOP vector families (VFRCZ/VPHADD/VPHSUB/VPROT/VPSHA/VPSHL)

- **Status**: Accepted (2026-12-01, user confirmed "start work per the plan")
- **Date**: 2026-12-01
- **Scope**: `tools/cpus.dat` (1 capability key and 4 CPU models), `tools/insns.dat` (47 forms), `tools/xref_access.dat` (31 entries), `src/lang_cpu_tables.h` and `src/lang_insn_tables.h` (regenerated), `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`, `docs/comparison/nasm-insn-coverage-audit-2026-11.md` (regenerated and `--check` re-verified), `.ai/sessions/`
- **Related**: ADR-0153 (XOP encoding-kind foundation and TBM/LWP), ADR-0074 D3 (NASM omissible-operand shorthand), ADR-0065 D3 (memory-access classification), ADR-0044 (capability keys from CPUID bits), ADR-0115 D5 (candidate gap-fill requires a separate ADR/TC)

## 1. Background and problem

ADR-0153 has established the `kind=11` (XOP) generator spec, encoder prefix and disassembler discrimination, and filled the 11 TBM/LWP mnemonics. The remaining 31 XOP-only vector mnemonics in the P19 coverage audit still report `AS121: unsupported instruction`:

- `vfrczps`/`vfrczpd`/`vfrczss`/`vfrczsd` (4)
- `vphaddbw`/`vphaddbd`/`vphaddbq`/`vphaddwd`/`vphaddwq`/`vphadddq`/`vphaddubw`/`vphaddubd`/`vphaddubq`/`vphadduwd`/`vphadduwq`/`vphaddudq` (12)
- `vphsubbw`/`vphsubwd`/`vphsubdq` (3)
- `vprotb`/`vprotw`/`vprotd`/`vprotq` (4)
- `vpshab`/`vpshaw`/`vpshad`/`vpshaq` (4)
- `vpshlb`/`vpshlw`/`vpshld`/`vpshlq` (4)

They share the `0x8F` prefix with TBM/LWP, but need three VEX-style operand roles (rm / rmv / rvm) and a `+ib` immediate; this is the batch reserved by ADR-0153 §6 review trigger 2.

## 2. Upstream basis and measured bytes

**Encoding facts** (NASM 3.02 `x86/insns.dat`, key columns quoted verbatim):

```text
VFRCZPD   xmmreg,xmmrm128*   [rm:  xop.m9.w0.l0.p0 81 /r]   AMD,SSE5
VFRCZPD   ymmreg,ymmrm256*   [rm:  xop.m9.w0.l1.p0 81 /r]   AMD,SSE5
VFRCZPS   xmmreg,xmmrm128*   [rm:  xop.m9.w0.l0.p0 80 /r]   AMD,SSE5
VFRCZPS   ymmreg,ymmrm256*   [rm:  xop.m9.w0.l1.p0 80 /r]   AMD,SSE5
VFRCZSD   xmmreg,xmmrm64*    [rm:  xop.m9.w0.l0.p0 83 /r]   AMD,SSE5
VFRCZSS   xmmreg,xmmrm32*    [rm:  xop.m9.w0.l0.p0 82 /r]   AMD,SSE5
VPHADDBD  xmmreg,xmmrm128*   [rm:  xop.m9.w0.l0.p0 c2 /r]   AMD,SSE5
...
VPHADDUWQ xmmreg,xmmrm128*   [rm:  xop.m9.w0.l0.p0 d7 /r]   AMD,SSE5
VPHSUBBW  xmmreg,xmmrm128*   [rm:  xop.m9.w0.l0.p0 e1 /r]   AMD,SSE5
VPHSUBDQ  xmmreg,xmmrm128*   [rm:  xop.m9.w0.l0.p0 e3 /r]   AMD,SSE5
VPHSUBWD  xmmreg,xmmrm128*   [rm:  xop.m9.w0.l0.p0 e2 /r]   AMD,SSE5
VPROTB    xmmreg,xmmrm128*,xmmreg   [rmv: xop.m9.w0.nds.l0.p0 90 /r]  AMD,SSE5
VPROTB    xmmreg,xmmreg*,xmmrm128   [rvm: xop.m9.w1.nds.l0.p0 90 /r]  AMD,SSE5
VPROTB    xmmreg,xmmrm128*,imm8     [rmi: xop.m8.w0.l0.p0 c0 /r ib]  AMD,SSE5
VPROTD    ... 92 /r ... c2 /r ib ...
VPROTQ    ... 93 /r ... c3 /r ib ...
VPROTW    ... 91 /r ... c1 /r ib ...
VPSHAB    xmmreg,xmmrm128*,xmmreg   [rmv: xop.m9.w0.nds.l0.p0 98 /r]  AMD,SSE5
VPSHAB    xmmreg,xmmreg*,xmmrm128   [rvm: xop.m9.w1.nds.l0.p0 98 /r]  AMD,SSE5
VPSHAD/VPSHAQ/VPSHAW    ... 9a/9b/99 ...
VPSHLB    xmmreg,xmmrm128*,xmmreg   [rmv: xop.m9.w0.nds.l0.p0 94 /r]  AMD,SSE5
VPSHLB    xmmreg,xmmreg*,xmmrm128   [rvm: xop.m9.w1.nds.l0.p0 94 /r]  AMD,SSE5
VPSHLD/VPSHLQ/VPSHLW    ... 96/97/95 ...
```

**Opcode allocation** (map 9, all L0/W=0, pp=NP):

| Family | W=0 (second source in rm, count in vvvv) | W=1 (second source in vvvv, count in rm) | map 8 immediate |
| --- | --- | --- | --- |
| `vfrczps`/`vfrczpd`/`vfrczss`/`vfrczsd` | 80/81/82/83 (no vvvv, rm is the source) | — | — |
| `vphaddbw/bd/bq/wd/wq/dq` | C1/C2/C3/C6/C7/CB | — | — |
| `vphaddubw/ubd/ubq/uwd/uwq/udq` | D1/D2/D3/D6/D7/DB | — | — |
| `vphsubbw/wd/dq` | E1/E2/E3 | — | — |
| `vprotb/w/d/q` | 90/91/92/93 (rmv) | 90/91/92/93 (rvm) | C0/C1/C2/C3 + ib |
| `vpshab/w/d/q` | 98/99/9A/9B (rmv) | 98/99/9A/9B (rvm) | none |
| `vpshlb/w/d/q` | 94/95/96/97 (rmv) | 94/95/96/97 (rvm) | none |

**NASM 3.02 measurements** (`bits 64`, `-f bin`; `67` is the address-size prefix for `[eax]`):

| Source | Bytes | Source | Bytes |
| --- | --- | --- | --- |
| `vfrczps xmm0, xmm1` | `8F E9 78 80 C1` | `vfrczps ymm0, ymm1` | `8F E9 7C 80 C1` |
| `vfrczpd xmm0, [eax]` | `67 8F E9 78 81 00` | `vfrczss xmm0, xmm1` | `8F E9 78 82 C1` |
| `vfrczsd xmm0, xmm1` | `8F E9 78 83 C1` | `vphaddbw xmm0, xmm1` | `8F E9 78 C1 C1` |
| `vphaddbd` | `8F E9 78 C2 C1` | `vphaddbq` | `8F E9 78 C3 C1` |
| `vphaddwd` | `8F E9 78 C6 C1` | `vphaddwq` | `8F E9 78 C7 C1` |
| `vphadddq` | `8F E9 78 CB C1` | `vphaddubw` | `8F E9 78 D1 C1` |
| `vphaddubd` | `8F E9 78 D2 C1` | `vphaddubq` | `8F E9 78 D3 C1` |
| `vphadduwd` | `8F E9 78 D6 C1` | `vphadduwq` | `8F E9 78 D7 C1` |
| `vphaddudq` | `8F E9 78 DB C1` | `vphsubbw` | `8F E9 78 E1 C1` |
| `vphsubwd` | `8F E9 78 E2 C1` | `vphsubdq` | `8F E9 78 E3 C1` |
| `vprotb xmm0, xmm1` | `8F E9 70 90 C0` | `vprotb xmm0, [eax]` | `67 8F E9 F8 90 00` |
| `vprotb xmm0, xmm1, xmm2` | `8F E9 68 90 C1` | `vprotb xmm0, xmm1, [eax]` | `67 8F E9 F0 90 00` |
| `vprotb xmm0, xmm1, 5` | `8F E8 78 C0 C1 05` | `vprotw/d/q` likewise (91-93 / C1-C3) | same shape |
| `vpshab xmm0, xmm1` | `8F E9 70 98 C0` | `vpshab xmm0, xmm1, xmm2` | `8F E9 68 98 C1` |
| `vpshaw` | `8F E9 70 99 C0` | `vpshad` | `8F E9 70 9A C0` |
| `vpshaq` | `8F E9 70 9B C0` | `vpshlb` | `8F E9 70 94 C0` |
| `vpshlw` | `8F E9 70 95 C0` | `vpshld` | `8F E9 70 96 C0` |
| `vpshlq` | `8F E9 70 97 C0` | | |

**The dual identity of the W bit**: for `vprot`/`vpsha`/`vpshl`, W is not a data width but a source-order selector — with W=0 the second source is in ModRM.rm and the count is in vvvv (NASM's `rmv`); with W=1 the second source is in vvvv and the count is in rm (`rvm`). The table's `8F E9 70 90 C0` (W=0, vvvv=1=xmm1, rm=0=xmm0) and `8F E9 F8 90 00` (W=1, vvvv=0=xmm0, rm=mem) are measured evidence of this rule.

**Mode and negative measurements**:

| Source | NASM result |
| --- | --- |
| `bits 32` + `vfrczps xmm0, xmm1` | accepted, `8F E9 78 80 C1` (same as 64-bit) |
| `vprotb xmm0, xmm1` (two-operand shorthand) | accepted, `8F E9 70 90 C0` ≡ `vprotb xmm0, xmm0, xmm1` |
| `vprotb eax, ebx, ecx` | rejected (operands must be vector registers) |
| `vpshab xmm0, xmm1, 5` | rejected (this family has no immediate form) |
| `vfrczps xmm0, xmm1, xmm2` | rejected (this family has only two operands) |

**Third-party cross-check**: iced-x86 1.22.0 decodes all NASM bytes in the table back to the same mnemonics and operand order (including `vprotb`'s rmv/rvm/imm8 forms and xmm/ymm widths for `vphadd*`, `vphsub*`, `vfrcz*`); guesses about map 8 immediate encodings for `vpsha`/`vpshl` (`8F E8 78 C8..CB`) all decode as `(bad)`, and `CC..CF` decode as `vpcom*`, agreeing with NASM's rejection — **those two families have no immediate form**.

**Capability requirement** (CPUID `8000_0001H:ECX`): `xop` = bit 11; present in AMD Family 15h (Bulldozer/Piledriver/Steamroller/Excavator), removed starting with Zen.

## 3. Decisions

**D1 Add capability key `xop`**, attached to CPUID bit 11 with `ortho`, `min_bits=32`, appended to the end of `[isa]` (83→84); `bulldozer`/`piledriver`/`steamroller`/`excavator` gain `xop`. Do not reuse `tbm`/`lwp`: the three are independent CPUID bits and do not imply one another.

**D2 Data: 31 mnemonics / 47 forms**:

```text
vfrczps   vx,vx/mvx            XOP.NP.M9:80/r   xop
vfrczpd   vx,vx/mvx            XOP.NP.M9:81/r   xop
vfrczss   xmm,xmm/m32          XOP.NP.M9:82/r   xop
vfrczsd   xmm,xmm/m64          XOP.NP.M9:83/r   xop
vphaddbw  xmm,xmm/m128         XOP.NP.M9:C1/r   xop
... (12 vphadd* forms, C1/C2/C3/C6/C7/CB/D1/D2/D3/D6/D7/DB)
vphsubbw  xmm,xmm/m128         XOP.NP.M9:E1/r   xop
... (3 vphsub* forms, E1/E2/E3)
vprotb    xmm,xmm/m128,xmm     XOP.NDS3.NP.M9:90/r    xop   ; rmv，W=0
vprotb    xmm,xmm,xmm/m128     XOP.NDS.W.NP.M9:90/r   xop   ; rvm，W=1
vprotb    xmm,xmm/m128,imm8    XOP.NP.M8:C0/r+ib      xop
... (w/d/q likewise: 91-93 / C1-C3)
vpshab    xmm,xmm/m128,xmm     XOP.NDS3.NP.M9:98/r    xop
vpshab    xmm,xmm,xmm/m128     XOP.NDS.W.NP.M9:98/r   xop
...（w/d/q：99/9A/9B）
vpshlb    xmm,xmm/m128,xmm     XOP.NDS3.NP.M9:94/r    xop
vpshlb    xmm,xmm,xmm/m128     XOP.NDS.W.NP.M9:94/r   xop
...（w/d/q：95/96/97）
```

- `vfrczps`/`vfrczpd` use one `vx,vx/mvx` row to cover xmm and ymm (L derived from operand width), matching the existing VEX `vphaddw vx,vx,vx/mvx` criterion; no two rows.
- `vfrczss`/`vfrczsd` have fixed m32/m64 memory widths; `vphadd*`/`vphsub*` are 128-bit only.
- The `vprot` rmv row uses `NDS3` (second operand in rm, third in vvvv), and the rvm row uses `NDS` + `W`; **the rmv row must precede the rvm row** so that the register-register three-operand spelling picks W=0, matching NASM bytes.
- Forms of one mnemonic are declared consecutively; the three signatures (rmv/rvm/rmi) are mutually distinct, so there is no ambiguous row.

**D3 Two-operand shorthand works automatically, with no code change**. The existing ADR-0074 D3 rule "`f->nops == ol->n + 1` and `role != 0`" also holds for kind 11: `vprotb xmm0, xmm1` copies the destination into the second operand, hits the rmv row and encodes as `8F E9 70 90 C0`, exactly matching NASM. `vprotb xmm0, [eax]` fails the rmv row because its third operand must be a register, then falls to the rvm row and encodes as `67 8F E9 F8 90 00`.

**D4 No structural disassembly change needed**. ADR-0153 already provides `parse_xop()`, `kind_class(11)=1`, `BUCKET_MAPS=11`, `render_kind0()` and rendering for role 3 / `+ib`; this batch only supplies data for those mechanisms. The W bit is filtered by form matching (`f->w != rex_w(c)` means no match), so the rmv/rvm rows for one opcode separate naturally by W. The red stage first adds a DecCase in `test_lang_disasm` proving the bytes currently cannot be decoded; the green stage should pass with zero code changes. If a gap appears in measurement, stop per AGENTS §10, write it back into the design and only then change `lang_disasm.c`.

**D5 Memory-access classification**: all source operands are read-only. Two-operand families (`vfrcz*`, `vphadd*`, `vphsub*`) get `- r`; three-operand families (`vprot*`, `vpsha*`, `vpshl*`) get `- r r` — across the three forms memory can appear in the second or third position, and `- r r` makes both positions count as read. The generator only requires that a memory-capable position not be `-`; extra letters in non-memory positions do not participate in xref.

**D6 Not in this batch**: `/is4` four-operand forms (`vpcmov`/`vpmac*`/`vpperm`), TBM `bextr`, XOP's `vpcom*` compare family, KeyLocker and AMX. Each needs its own ADR/TC.

## 4. Rejected alternatives

| Alternative | Why rejected |
| --- | --- |
| Write separate xmm and ymm rows for `vfrczps`/`vfrczpd` | Inconsistent with the existing VEX family's `vx` single-row criterion, and two rows with the same signature make first-match depend on row order; `vx` already derives L from operand width |
| Add map 8 immediate rows for `vpsha`/`vpshl` | No such hardware encoding: NASM 3.02 rejects it and iced-x86 decodes `8F E8 78 C8..CB` as `(bad)`; writing the rows would emit illegal bytes |
| Use one `NDS` row for all three-operand families | W=0/W=1 source orders are two hardware-defined criteria that one row cannot express; keeping only one row would mis-encode memory positions such as `vprotb xmm0, [eax]` |
| Put the rvm row before the rmv row | Register-register spellings would hit W=1 first, producing bytes different from NASM (`8F E9 E8` vs `8F E9 60`) |
| Record all `vprot`/`vpsha`/`vpshl` accesses as `- r -` | In the rvm form the memory position is the third operand, so the generator would reject `-` in a memory-capable position; `- r r` is needed to cover both source orders |
| Reuse `tbm` or `lwp` gating | The three CPUID bits do not imply one another; reuse would let `cpu tbm` wrongly allow XOP vector instructions |
| Do the `/is4` family (`vpcmov`/`vpmac*`/`vpperm`) simultaneously | Four-operand `/is4` needs a new allocation of the immediate's high four bits and doubles the criterion surface, conflicting with "one family, one card" |

## 5. Verification and risks

- **Red stage**: `test_lang_asm` reports `AS121` for a representative form of each of the 31 mnemonics; `test_lang_disasm` DecCases and round trips fail; matrix `tc212-*` is rejected on the tatum side.
- **Green stage**: 47 data rows + 31 xref entries + 1 key and 4 models; regenerate with `gen_insn_tables.py` and `gen_cpu_tables.py`, and `check_insn_tables.py` passes.
- **Unit tests**: at least one positive case for each of the 31 mnemonics (bytes from the §2 table); cover `vfrczps` xmm/ymm, `vfrczss`/`vfrczsd` m32/m64, `vphadd*` memory forms, `vprot`'s three forms (rmv/rvm/imm8) and two-operand shorthand, and `vpsha`/`vpshl` rmv/rvm; negative cases: `vpshab xmm0, xmm1, 5`, `vprotb eax, ebx, ecx`, `vfrczps xmm0, xmm1, xmm2`, missing `xop` gating (`cpu sse2`).
- **Disassembly**: DecCases cover `8F E9 78 80 C1`, `8F E9 7C 81 C1`, `8F E9 78 C1 C1`, `8F E9 70 90 C0`, `8F E9 E8 90 08`, `8F E8 78 C0 C1 05`, `8F E9 60 98 C1` and full round trips; `8F C0` (`pop ax`) and existing TBM/LWP cases stay unchanged.
- **Matrix**: add `tc212-*` to `nasm_syntax_matrix.py`, expected all `same`.
- **Audit**: template `bits 64` defaults to `cpu all`, so 31 candidates move to success on both sides; expected 1187/91/599 → 1218/60/599 (use `--check` measurement).
- **Risk**: W is reused as a source-order selector for `vprot`/`vpsha`/`vpshl`; interpreting W as data width in disassembly would select the wrong form. The `f->w` guard in `render_kind0` prevents this, and tests cover both W values.
- **Risk**: the multi-shape xref key (`- r r`) for three-operand families relies on the existing behaviour of ignoring letters in non-memory positions; the red stage first verifies with `check_insn_tables.py` that it is not rejected.

## 6. Review triggers

1. If a separate syntax switch for NASM two-operand shorthand is introduced in the future, or the NASM dialect is disabled, review D3's scope.
2. When doing the `/is4` family (`vpcmov`/`vpmac*`/`vpperm`), review allocation of XOP immediate bits 7:4 and coexistence with `vprot` map 8 rows.
3. If AMD manuals or iced-x86 are updated to confirm immediate encodings for `vpsha`/`vpshl`, open a separate card to add rows based on the new evidence.
4. If a new CPU model with XOP (non-Family 15h) is added, review `xop` key attachment on that model.
