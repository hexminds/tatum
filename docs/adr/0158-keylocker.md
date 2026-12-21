---
title: P20 Batch 37: Intel Key Locker (kl/aeskle/widekl)
adr_id: ADR-0158
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-21
source_of_truth: false
---

# ADR-0158 P20 Batch 37: Intel Key Locker (kl/aeskle/widekl)

- **Status**: Accepted (2026-12-01, user confirmed "start work per the plan")
- **Date**: 2026-12-01
- **Scope**: `tools/insns.dat` (11 rows), `tools/cpus.dat` (3 `[isa]` keys and 3 model rows), `tools/gen_insn_tables.py` (type word `m384`), `tools/xref_access.dat` (8 rows), `src/lang_insn_tables.h` and `src/lang_cpu_tables.h` (regenerated), `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/design-insn-tables.md`, `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`, `docs/comparison/nasm-insn-coverage-audit-2026-11.md` (regenerated and `--check` re-verified), `.ai/sessions/`
- **Related**: ADR-0001 (data-driven), ADR-0002 (row-order first match), ADR-0044 (capability keys from CPUID bits), ADR-0065 D3 (memory-access classification), ADR-0144 (evidence criterion for VEX data batches), ADR-0157 (previous batch, starting point of this batch)

## 1. Background and problem

The candidate gaps in `docs/comparison/nasm-insn-coverage-audit-2026-11.md` include 11 Key Locker mnemonics, NASM 3.02 accepts all of them and tatum reports `AS121` for all:

```
encodekey128 encodekey256 loadiwkey
aesenc128kl aesdec128kl aesenc256kl aesdec256kl
aesencwide128kl aesdecwide128kl aesencwide256kl aesdecwide256kl
```

This batch addresses three things:

1. **Missing type word `m384`**: the handle of `aesenc/dec*k l` is a 384-bit (48-byte) memory block, `aes*wide*k l`
   is also; the existing vocabulary goes up to `m512` (`movdir64b` etc. before ADR-0156) but has no 384-bit tier.
2. **Three missing capability keys**: SDM uses `KL` (CPUID.07H:ECX[23]), `AESKLE`
   (CPUID.19H:EBX[0]) and `WIDE_KL` (CPUID.19H:EBX[2]) to gate different subsets.
3. **Form-model differences**: `encodekey*` accepts only two `r32`s; `loadiwkey` accepts only two `xmm`s;
   `aesenc/dec*k l` are `xmm, m384/m512`; the four `wide` forms have **only a memory operand**,
   `ModRM.reg` is opcode extension `/0`–`/3`, with no explicit vector operand (implicit `XMM0-7`).

## 2. Upstream basis and measured bytes

**SDM CPUID and modes** (Felix Cloutier mirror, 2023-12 edition, same text as SDM Vol.2A):

| Mnemonic | Form | 64/32-bit mode | CPUID column | `#UD` see also |
| --- | --- | --- | --- | --- |
| `ENCODEKEY128/256` | `r32, r32` | V/V | AESKLE | KL, CR4.KL |
| `LOADIWKEY` | `xmm1, xmm2` | V/V | KL | CR4.KL |
| `AESENC/DEC128KL` | `xmm, m384` | V/V | AESKLE | KL, CR4.KL |
| `AESENC/DEC256KL` | `xmm, m512` | V/V | AESKLE | KL, CR4.KL |
| `AESENC/DECWIDE128KL` | `m384` | V/V | AESKLE, WIDE_KL | KL, CR4.KL |

`CR4.KL` is an OS switch and a runtime state that `cpu` models cannot express; `AESKLE` and `WIDE_KL`
are CPUID hardware bits and can be modeled.

**NASM 3.02 measurements** (`-f bin`; `F3 0F 38` three-byte map, `pp=F3`):

| Source | Bytes |
| --- | --- |
| `bits 64` / `encodekey128 eax, ebx` | `F3 0F 38 FA C3` |
| `bits 64` / `encodekey128 r8d, r9d` | `F3 45 0F 38 FA C1` |
| `bits 64` / `encodekey256 eax, ebx` | `F3 0F 38 FB C3` |
| `bits 64` / `loadiwkey xmm1, xmm2` | `F3 0F 38 DC CA` |
| `bits 64` / `loadiwkey xmm8, xmm9` | `F3 45 0F 38 DC C1` |
| `bits 64` / `aesenc128kl xmm0, [rax]` | `F3 0F 38 DC 00` |
| `bits 64` / `aesenc128kl xmm8, [rax]` | `F3 44 0F 38 DC 00` |
| `bits 64` / `aesenc128kl xmm0, [r8+16]` | `F3 41 0F 38 DC 40 10` |
| `bits 64` / `aesdec128kl xmm0, [rax]` | `F3 0F 38 DD 00` |
| `bits 64` / `aesenc256kl xmm0, [rax]` | `F3 0F 38 DE 00` |
| `bits 64` / `aesdec256kl xmm0, [rax]` | `F3 0F 38 DF 00` |
| `bits 64` / `aesencwide128kl [rax]` | `F3 0F 38 D8 00` |
| `bits 64` / `aesdecwide128kl [rax]` | `F3 0F 38 D8 08` |
| `bits 64` / `aesencwide256kl [rax]` | `F3 0F 38 D8 10` |
| `bits 64` / `aesdecwide256kl [rax]` | `F3 0F 38 D8 18` |
| `bits 32` / `aesencwide128kl [eax+ebx*4]` | `F3 0F 38 D8 04 98` |
| `bits 16` / `encodekey128 eax, ebx` | `F3 0F 38 FA C3` |
| `bits 16` / `aesencwide128kl [bx+si]` | `F3 0F 38 D8 00` |

Reading notes: `FA`/`FB` are `encodekey128/256`; `DC`–`DF` are `aesenc/dec 128/256kl`
(`DC` is shared with `loadiwkey`, distinguished by `mod` for register/memory); `D8`'s `ModRM.reg`
is the extension number `0`–`3` for the four `wide` forms. None of the three modes emits `0x66` for 32-bit registers.

**Third-party cross-check**: iced-x86 1.22 decodes the 11 representative byte groups above into 11 distinct `Code`
values (4283–4293), lengths 3–6, `AES*128KL` memory size 384 and `AES*256KL` 512;
`loadiwkey`'s two operands are both XMM registers.

**Two NASM caveats not to copy** (see BUG-044):

- Explicit width prefixes are **not validated**: `aesenc128kl xmm0, oword [rax]`, `dword [rax]` and
  `aesencwide128kl oword [rax]` are all accepted with unchanged bytes. This implementation judges width by type word,
  and reports `AS235` for any explicit width mismatch (the existing `m512` criterion).
- `cpu` gating is at the wrong level: `cpu nehalem` rejects, `cpu ivybridge` accepts;
  model names such as `cpu tigerlake`/`alderlake` are unknown to NASM 3.02. Capabilities are still defined from SDM,
  not from NASM.

**Negative measurements**: `encodekey128 rax, rbx`, `encodekey128 eax, [rax]`, `loadiwkey xmm1, [rax]`,
`aesenc128kl xmm0, xmm1` and `aesencwide128kl xmm0, [rax]` are all rejected by NASM;
under `bits 32`, `aesenc128kl xmm8, [eax]` is rejected (no `XMM8+` in 32-bit mode).

## 3. Decisions

**D1 Add three capability keys, layered by CPUID bits** (`tools/cpus.dat` `[isa]`, appended at the end):

```text
kl        KeyLocker    -        ortho  32
aeskle    AESKLE      kl       ortho  32
widekl    WIDE_KL     aeskle   ortho  32
```

- `kl`: CPUID.07H:ECX[23], the common `#UD` prerequisite for `LOADIWKEY` and `ENCODEKEY*`/`AES*KL`.
- `aeskle`: CPUID.19H:EBX[0], the CPUID column requirement for `ENCODEKEY*` and `AESENC/DEC*KL`.
- `widekl`: CPUID.19H:EBX[2], required additionally by the four `*WIDE*` forms.
- Model rows attach only the three with explicit evidence: `tigerlake` (SDE 8.59.0 explicitly added Key Locker emulation),
  `alderlake` and `raptorlake` (Intel datasheets' "Supported Technologies / KeyLocker
  Technology"). All three gain `kl,aeskle,widekl`.
- **Do not attach `sapphirerapids`**: no item-by-item datasheet evidence for `WIDE_KL` from 4th-generation Xeon;
  leave it as a review trigger (§6), with no inference from the codename.
- `CR4.KL` is an OS switch and is not modeled, consistent with not modeling `CR4.OSFXSR` for existing SSE/AVX.

**D2 Add type word `m384`** (end of `TYPE_WORDS` in `tools/gen_insn_tables.py`):

```text
("INSN_OP_M384", "384-bit memory block (width prefix may be omitted)",
 K_VPATH, F_MEM_ONLY | F_NOSHARE, -1, 0, 48, E_MEM, E_VEC_ANY, H_DWQ)
```

- `mem_w=48`: bare memory is allowed during matching, and an explicit width other than 48 reports `AS235`;
- `F_MEM_ONLY`: register forms do not match (`AES*KL`'s source must be memory);
- `F_NOSHARE`: does not participate in destination-width inference (an `xmm` destination and a 48-byte source do not share a width).

**D3 Data: 11 rows** (`tools/insns.dat`, after the AES-NI group, one row per mnemonic):

```text
encodekey128      r32,r32   SSE.F3.0F38:FA/r    kl+aeskle
encodekey256      r32,r32   SSE.F3.0F38:FB/r    kl+aeskle
loadiwkey         xmm,xmm   SSE.F3.0F38:DC/r    kl
aesenc128kl       xmm,m384  SSE.F3.0F38:DC/r    kl+aeskle
aesdec128kl       xmm,m384  SSE.F3.0F38:DD/r    kl+aeskle
aesenc256kl       xmm,m512  SSE.F3.0F38:DE/r    kl+aeskle
aesdec256kl       xmm,m512  SSE.F3.0F38:DF/r    kl+aeskle
aesencwide128kl   m384      SSE.F3.0F38:D8/0    kl+aeskle+widekl
aesdecwide128kl   m384      SSE.F3.0F38:D8/1    kl+aeskle+widekl
aesencwide256kl   m512      SSE.F3.0F38:D8/2    kl+aeskle+widekl
aesdecwide256kl   m512      SSE.F3.0F38:D8/3    kl+aeskle+widekl
```

- The `SSE` spec's `/r` already means "`reg=op0`, `rm=op1`"; `/N` means "`ModRM.reg=N`",
  so the encoder and generator need no new branch.
- The two `DC` rows are distinguished by operand kind: `loadiwkey`'s `rm` is `xmm` (`mod=3`),
  `aesenc128kl`'s `rm` is `m384` (`mod!=3`). The mnemonics differ, and table lookup groups by name first.
- Mnemonics match NASM; no aliases added.

**D4 Memory-access classification: 8 rows** (`tools/xref_access.dat`):

```text
aesenc128kl  -  r
aesdec128kl  -  r
aesenc256kl  -  r
aesdec256kl  -  r
aesencwide128kl  r
aesdecwide128kl  r
aesencwide256kl  r
aesdecwide256kl  r
```

`encodekey128/256` and `loadiwkey` have no memory operand and need no entry under the existing rules.

**D5 Disassembly and docs**:

- `src/lang_disasm.c` **zero change**: the `SSE` branch's `render_kind1` already dispatches on `/r`, `/N`,
  `form_rm_ok` uses the type word to decide register/memory; `m384`'s `mem_w=48`
  falls through to no width keyword in `render_reg_or_mem`, emitting bare `[mem]`, matching NASM.
  The `DC` register/memory ambiguity is resolved by the candidate loop validating `form_rm_ok` one by one.
- `insns.dat`'s type-word header and `docs/design-insn-tables.md` are updated in sync with `m384`,
  the three capability keys and this batch's evidence conclusion.
- No new diagnostic code, register class, CLI change or existing data-row change.

## 4. Rejected alternatives

| Alternative | Why rejected |
| --- | --- |
| Add only `kl` and `widekl`, folding `AESKLE` into `kl` | SDM explicitly lists `AESKLE` as an independent CPUID bit participating in `#UD`; `LOADIWKEY` checks only `KL`, `ENCODEKEY`/`AES*KL` checks `AESKLE`; merging would make the capability description inconsistent with the spec (INV-01) |
| Add only `kl` and special-case `wide` in code | Violates INV-03; the extra capability requirement for `wide` belongs in data rows, not in a C branch on mnemonic |
| Use `m` or `m512` for the 384-bit handle | `m` does not validate width and would allow wrong widths such as `oword [rax]`; `m512`'s 64-byte criterion would describe 48 bytes as 64, breaking diagnostics and disassembly |
| Invent an explicit `xmm0` operand for `wide` forms | There is no such field in the encoding (implicit `XMM0-7`); inventing an operand changes syntax and round-trip text |
| Create a new encoding kind | Everything falls within existing `SSE` (`F3 0F 38` legacy map); a new kind would only duplicate prefix/ModRM logic |
| Follow NASM in accepting explicit width prefixes | NASM does not validate width at all for these rows; this project's `m512` has established the strict "explicit width must match" criterion, which cannot be rolled back |
| Attach models from NASM's `cpu` results | NASM accepts Key Locker under `cpu ivybridge` and does not recognize model names such as `tigerlake`, so it cannot be evidence for model ownership |
| Attach `sapphirerapids` too | Only product pages and codenames are available, with no item-by-item datasheet evidence; per AGENTS "do not guess", it is left for review |
| Do AMX in this batch too | It needs a `tmm` register class and special base+stride addressing, with entirely different risk and change surface; it should have its own card |

## 5. Verification and risks

- **Red stage**: all 18 positive cases in `test_lang_asm` currently report `AS121`; representative bytes in `test_lang_disasm`
  currently degrade to `db`; matrix `tc216-*` fails on the tatum side. Write cases first and retain failure output.
- **Green stage**: data only (11 rows + 8 xref rows + 3 keys + model rows) and one type word;
  regenerate both headers; `python tools/check_insn_tables.py` passes.
- **Byte sources**: NASM 3.02 measurements (§2 table) + iced-x86 1.22 reverse check (`Code` 4283–4293).
- **Unit-test positives**: `eax/ebx`, `r8d/r9d`, `xmm/xmm`, `xmm,[rax]`, `xmm8,[rax]`,
  `[r8+16]`, `bits 32` SIB, `bits 16` `[bx+si]`; one for each of the four `wide` extension numbers.
- **Unit-test negatives**: `encodekey128 rax, rbx`, `encodekey128 eax, [rax]`,
  `loadiwkey xmm1, [rax]`, `aesenc128kl xmm0, xmm1`, `aesencwide128kl xmm0, [rax]`,
  `qword` width mismatch (`AS235`), missing key under `cpu nehalem` (`requires KeyLocker…`).
- **Disassembly**: 15 DecCases (including `bits 32`/`bits 16`) and full round trips;
  `DC /3` decodes as `loadiwkey`, `DC /0` as `aesenc128kl`, `D8 /0..3` as the four wide forms.
- **Matrix**: `tc216-*` covers 11 mnemonics and two modes, all `same`.
- **Audit**: expected candidate gaps 60 → 49, success-on-both-sides 1218 → 1229, undetermined unchanged at 599;
  use the regenerated measurement and pass `--check`.
- **Risk**: model ownership covers only the three Intel models with explicit evidence; if the target CPU is
  Sapphire Rapids, add model evidence first (§6). Other risks are low: no C code path change.

## 6. Review triggers

- After obtaining item-by-item datasheet evidence for `KeyLocker Technology` and `WIDE_KL` from 4th/5th-generation Xeon,
  add model rows such as `sapphirerapids`.
- If runtime states such as `CR4.KL` or `CPUID.19H:ECX` (KeySource) are needed in the future,
  write a separate ADR and do not extend this batch.
- If NASM corrects this batch's width-prefix validation or `cpu` level, recheck §2's criterion differences.
