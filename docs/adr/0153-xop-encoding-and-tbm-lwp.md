---
title: P20 Batch 32: XOP encoding-kind foundation and the TBM/LWP instruction families
adr_id: ADR-0153
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0153 P20 Batch 32: XOP encoding-kind foundation and the TBM/LWP instruction families

- **Status**: Accepted (2026-12-01, user confirmed "start work per the plan")
- **Date**: 2026-12-01
- **Scope**: `tools/gen_insn_tables.py` (new encoding kind), `tools/cpus.dat` (2 capability keys and 4 CPU models), `tools/insns.dat` (22 forms), `tools/xref_access.dat` (9 entries), `src/lang_insn_tables.h` and `src/lang_cpu_tables.h` (regenerated), `src/lang_asm.c`, `src/lang_disasm.c`, `tests/check_insn_tables.py`, `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`, `docs/comparison/nasm-insn-coverage-audit-2026-11.md` (regenerated and `--check` re-verified), `.ai/sessions/`
- **Related**: ADR-0043 (precedent for adding encoding kind=10), ADR-0053 (VEX/EVEX decoding), ADR-0054 (evidence hierarchy for encoding facts), ADR-0065 D3 (memory-access classification), ADR-0125 (`CpuFeat` extended to 128 bits), ADR-0133 (precedent for extending map 5/6 values), ADR-0115 D5 (candidate gap-fill requires a separate ADR/TC)

## 1. Background and problem

Among the 102 candidates in the P19 coverage audit, one group can only be encoded by an **AMD XOP prefix**: 9 TBM bit-manipulation mnemonics (`blcfill`/`blci`/`blcic`/`blcmsk`/`blcs`/`blsfill`/`blsic`/`t1mskc`/`tzmsk`) and LWP's `llwpcb`/`slwpcb`. Under `bits 64`, they all currently report `AS121: unsupported instruction` on the tatum side.

What is missing at the encoding layer is **the prefix itself**. XOP has the same prefix structure as VEX, but with a leading byte of `0x8F` and map field values 8/9/10:

```
8F  R̄X̄B̄.mmmmm | W.vvvv.L.pp
```

In tatum, `0x8F` currently has only one identity: `pop r/m16` (`GPR` `/0`). The two do not conflict: legal `pop` always has ModRM.reg = 0, so the low five bits of the second byte are always 0–7; XOP maps 8/9/10 force the low five bits to be ≥ 8. The criterion agrees with AMD APM's statement that XOP uses maps 8, 9 and 10.

NASM 3.02 registers this family as `xop.m9.w#` / `xop.m10.w#` (see §2); this batch takes measured NASM bytes as the criterion. The XOP vector family (`vfrcz*`, `vphadd*`, `vprot*`, etc.) needs `+ib` and more operand roles, and is deferred to a later batch.

## 2. Upstream basis and measured bytes

**Encoding facts** (AMD APM Vol. 3 XOP prefix and TBM/LWP chapters, NASM 3.02 source `x86/insns.dat`):

| Instruction | NASM spec | Forms |
| --- | --- | --- |
| `blcfill` | `xop.ndd.lz.m9.w# 01 /1` | `r32,r32/m32`, `r64,r64/m64` (W bit) |
| `blsfill` | `xop.ndd.lz.m9.w# 01 /2` | same |
| `blcs` | `xop.ndd.lz.m9.w# 01 /3` | same |
| `tzmsk` | `xop.ndd.lz.m9.w# 01 /4` | same |
| `blcic` | `xop.ndd.lz.m9.w# 01 /5` | same |
| `blsic` | `xop.ndd.lz.m9.w# 01 /6` | same |
| `t1mskc` | `xop.ndd.lz.m9.w# 01 /7` | same |
| `blcmsk` | `xop.ndd.lz.m9.w# 02 /1` | same |
| `blci` | `xop.ndd.lz.m9.w# 02 /6` | same |
| `llwpcb` | `xop.m9.w0/w1.l0.p0 12 /0` | `r32`, `r64` (register, no memory) |
| `slwpcb` | `xop.m9.w0/w1.l0.p0 12 /1` | same |

`ndd` means the destination goes in `vvvv`; `lz` means L=0; `w#` means 32-bit and 64-bit forms. TBM has no 16-bit form — NASM measurement reports `invalid combination of opcode and operands` for `blcfill ax, bx`.

**NASM 3.02 measurements** (`bits 64`, `-f bin`; the sole source of byte-for-byte criteria for this batch):

| Source | Bytes |
| --- | --- |
| `blcfill eax, ebx` | `8F E9 78 01 CB` |
| `blcfill rax, rbx` | `8F E9 F8 01 CB` |
| `blcfill eax, [rbx]` | `8F E9 78 01 0B` |
| `blcfill rax, [rbx]` | `8F E9 F8 01 0B` |
| `blci eax, ebx` | `8F E9 78 02 F3` |
| `blcic eax, ebx` | `8F E9 78 01 EB` |
| `blcmsk eax, ebx` | `8F E9 78 02 CB` |
| `blcs eax, ebx` | `8F E9 78 01 DB` |
| `blsfill eax, ebx` | `8F E9 78 01 D3` |
| `blsic eax, ebx` | `8F E9 78 01 F3` |
| `t1mskc eax, ebx` | `8F E9 78 01 FB` |
| `tzmsk eax, ebx` | `8F E9 78 01 E3` |
| `blcfill eax, r8d` | `8F C9 78 01 C8` (B̄=0) |
| `blcfill r8d, eax` | `8F E9 38 01 C8` (vvvv=r8d) |
| `llwpcb eax` | `8F E9 78 12 C0` |
| `llwpcb rax` | `8F E9 F8 12 C0` |
| `llwpcb r8d` | `8F C9 78 12 C0` |
| `slwpcb eax` | `8F E9 78 12 C8` |
| `slwpcb rax` | `8F E9 F8 12 C8` |
| `slwpcb r8d` | `8F C9 78 12 C8` |

Mode and negative measurements:

| Source | NASM result |
| --- | --- |
| `bits 16` + `blcfill eax, ebx` | accepted, bytes same as `8F E9 78 01 CB` |
| `bits 32` + `blcfill eax, ebx` | accepted, bytes same as 64-bit |
| `bits 32` + `blcfill eax, [ebx]` | accepted, `8F E9 78 01 0B` |
| `bits 32` + `blcfill rax, rbx` | rejected (`instruction not supported in 32-bit mode`) |
| `bits 64` + `llwpcb [eax]` | rejected (no two-operand/memory form) |
| `bits 64` + `blcfill ax, bx` | rejected (no 16-bit form) |

**Third-party cross-check**: iced-x86 1.22.0 decodes all TBM and LWP bytes in the table (32/64-bit register and memory forms of `blcfill`, each `/N` variant, and `llwpcb`/`slwpcb` with `eax`/`rax`/`r8d`), matching NASM 3.02 byte for byte.

**Capability requirements** (CPUID `8000_0001H:ECX`):

| Key | Bit | Description |
| --- | --- | --- |
| `tbm` | bit 21 | TBM; AMD Family 15h (starting with Bulldozer) |
| `lwp` | bit 15 | Lightweight Profiling; also Family 15h |

NASM's gating annotations for these mnemonics are not trustworthy (TBM rows are marked only `OBSOLETE,TBM,SM`, and LWP rows have no CPU level at all); following the project's existing criterion (ADR-0044 and similar), keys are built from CPUID bits.

## 3. Decisions

**D1 Add a new encoding kind `kind=11` (XOP)**. The generator adds the spec `XOP.[NDS|NDD|NDS3|W|L0|L1].<pp>.<map>:<opc>(/r|/N)`; map notation reuses the `M` prefix and adds `M8`/`M9`/`M10`, compiled into the existing `InsnForm.map` (whose 5-bit field already accommodates 8/9/10). No new struct field. The reason for a new kind rather than reusing `kind=0` is in §4: the `{vex}` forced prefix (ADR-0143) scans `kind==0`, and reuse would misidentify XOP as VEX.

**D2 Data: 11 mnemonics / 22 forms**:

```text
blcfill  r32,r32/m32  XOP.NDD.NP.M9:01/1    tbm
blcfill  r64,r64/m64  XOP.NDD.W.NP.M9:01/1  tbm
...
llwpcb   r32          XOP.NP.M9:12/0        lwp
llwpcb   r64          XOP.W.NP.M9:12/0      lwp
slwpcb   r32          XOP.NP.M9:12/1        lwp
slwpcb   r64          XOP.W.NP.M9:12/1      lwp
```

The 9 TBM mnemonics each have 2 rows (`r32,r32/m32`, `r64,r64/m64`), with a register destination and a memory-capable source; row order has no conflict with existing forms, so they go in a new section at the end of `insns.dat`. `lz` is `L0`, and `p0` is `NP`.

**D3 Emission follows VEX's ModRM path, changing only the prefix**. Add `emit_xop_prefix()` (3 bytes: `8F`, `R̄X̄B̄|map`, `W|v̄vvv|L|pp`), and add an `xop` parameter to `emit_vex_modrm()` to decide which prefix emitter to call. XOP R/X/B bits are inverted with the same meaning as VEX, reusing existing `emit_modrm` and `mem_analyze`. XOP emits no additional REX.

**D4 Disassembly identifies XOP by "low five bits of the second byte ≥ 8"**. After `0x8F`, read the second byte: if the low five bits are 8/9/10, parse as XOP (3-byte prefix plus opcode); otherwise fall back to the existing `pop r/m` path. XOP forms are grouped into the existing VEX index class (`kind_class(11) == 1`), with buckets still separated by `(class, map, opc)`; `BUCKET_MAPS` expands from 7 to 11. Rendering reuses `render_kind0()` (XOP vvvv/ModRM/L/pp semantics are the same as VEX), and the second-pass skip condition for "66 as width" gains `kind == 11`.

**D5 Gating uses two new keys, not a single `xop` key**. `tbm` and `lwp` each attach to their CPUID bit; CPU presets `bulldozer`/`piledriver`/`steamroller`/`excavator` gain `tbm,lwp` (present in Family 15h, removed starting with Zen). This batch does not create an `xop` key — XOP is an encoding prefix, not an ISA name; the next batch's XOP vector family will create a key from CPUID bit 11.

**D6 Memory-access classification**: TBM always has a register destination and a memory-capable source, recorded as `- r`; `llwpcb`/`slwpcb` have only register operands, so per the xref rules they need no entry.

**D7 Not in this batch**: XOP vector families (`vfrcz*`/`vphadd*`/`vphsub*`/`vprot*`/`vpsha*`/`vpshl*`, needing `+ib` and rmv/rvm roles), TBM's `bextr` (`xop.m10` plus an `id` immediate, sharing the mnemonic with existing BMI1 `bextr`), and `/is4` four-operand forms (`vpcmov`/`vpmac*`/`vpperm`). Each gets its own card.

## 4. Rejected alternatives

| Alternative | Why rejected |
| --- | --- |
| Reuse `kind=0` plus an `InsnForm.xop` flag | The `{vex}` forced prefix (ADR-0143) scans `kind==0` over forms, and would misclassify XOP-only mnemonics as "having a VEX form"; a new prefix should be its own kind, as with 3DNow! (ADR-0043 precedent) |
| Carry XOP in an `SSE.` encoding kind | SSE's MAP/pp combinations cannot emit `0x8F`, and it treats pp as a forced prefix whereas XOP's pp is in the third byte |
| Use a single `xop` capability key for uniform gating | TBM/LWP have independent CPUID bits, and the `xop` bit (bit 11) does not imply them; one key would make `cpu xop` wrongly allow or miss them |
| Add no capability key, matching NASM's empty gating | The project criterion is "NASM gating is not trustworthy; use SDM/CPUID"; empty gating would let `cpu 8086` accept XOP instructions |
| Do the XOP vector family in this batch | That family needs `+ib` (or `/is4`) and two source positions, rmv/rvm; doubling the criterion surface conflicts with the "one family, one card" batch convention |
| Do TBM `bextr` in this batch | NASM encodes it as `xop.m10` + `id`, requiring 32-bit immediate support for XOP, and it shares a mnemonic and name with BMI1 `bextr`; mixing would change two criteria sets at once |
| Add `r16/m16` forms | NASM measurement rejects `blcfill ax, bx`; TBM has only 32/64-bit data widths |
| Forbid XOP under `bits 16` | NASM measurement accepts `blcfill eax, ebx` under `bits 16` with the same bytes as 64-bit; XOP's W bit is mode-independent, so restricting it only creates a difference |

## 5. Verification and risks

- **Red stage**: new assembly cases report `AS121`; disassembly DecCases and round trips fail; new matrix entries are rejected on the tatum side.
- **Green stage**: 22 forms + 9 xref entries + 2 keys and 4 models; regenerate with `gen_insn_tables.py` and `gen_cpu_tables.py`, and `check_insn_tables.py` passes. Unit tests cover both TBM widths, memory forms, REX-extended `r8`, LWP register forms and negative cases (16-bit width, memory operand, missing `tbm`/`lwp` gating); disassembly covers register/memory/`r8` extension/N-DD text and full round trips.
- **Third-party cross-check**: bytes for all 22 forms are decoded back with iced-x86 1.22 and agree with NASM 3.02.
- **Matrix**: add `tc210-*` to `nasm_syntax_matrix.py`, expected all `same`.
- **Audit**: template `bits 64` defaults to `cpu all`, so TBM/LWP move from candidate to success on both sides; expected 1187 / 91 / 599 (use `--check` measurement).
- **Regression**: the existing `0x8F` `pop r/m` path must be guarded by existing cases (`pop word [rax]`, `pop r8`, etc., with unchanged bytes and disassembly).
- **Known boundary**: the matching layer shared by VEX and XOP currently **does not reject `r64` operands by mode** (`blcfill rax, rbx` under `bits 32` is accepted while NASM rejects it; existing VEX forms such as `andn rax, rbx, rcx` behave the same). This is a general pre-existing gap, not fixed here, and is recorded in the handoff for a separate case.
- **Risk**: expanding `BUCKET_MAPS` from 7 to 11 adds 4×256×4 classes to the disassembly index; this is a constant-size memory increase and does not affect output bytes. XOP/`pop` discrimination applies only when the low five bits of the second byte are ≥ 8; `8F C0`–`8F C7` and all memory `pop` forms stay on the original path.

## 6. Review triggers

1. When the `r64` mode check in the VEX/XOP matching layer is fixed, add `bits 32` negative cases and related regressions from this table at the same time.
2. When doing the XOP vector family, review `/is4`, rmv/rvm roles and reuse of `+ib`.
3. When TBM `bextr` is requested, decide separately how `xop.m10` + `id` coexists with existing BMI1 `bextr`.
4. If a real `0x8F` instruction is found to conflict with XOP discrimination (for example a new `pop` extension), re-evaluate the low-five-bit rule against the byte criterion.
