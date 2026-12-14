---
title: P20 Batch 43: Intel RAO-INT instruction family
adr_id: ADR-0166
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0166 P20 Batch 43: Intel RAO-INT instruction family

- **Status**: Accepted (2026-12-01 user selected "RAO-INT instruction family" via option card)
- **Date**: 2026-12-01
- **Scope**: `tools/insns.dat` (8 lines), `tools/cpus.dat` (1 `[isa]` key),
  `tools/xref_access.dat` (4 entries), `src/lang_insn_tables.h` and
  `src/lang_cpu_tables.h` (regenerated), `tests/unit/test_lang_asm.c`,
  `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`,
  `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, `docs/plan/roadmap.md`,
  `docs/development-status.md`, `docs/development-log.md`,
  `docs/comparison/nasm-insn-coverage-audit-2026-11.md`, `.ai/sessions/`
- **Related**: ADR-0115 (coverage audit), ADR-0001 (data-driven), ADR-0002 (first-match by line order),
  ADR-0065 D3 (memory-access classification)

## 1. Background and problem

In the P20 audit, the four candidates `aadd`/`aand`/`aor`/`axor` were probed (`[eax], eax`) and all report
`AS121` in this repo. They are the four mnemonics of **Intel RAO-INT** (Remote Atomic Operations):
a memory read-modify-write destination with a GPR source, with the prefix distinguishing the four operations. They are a
real ISA gap, not an alias or syntax sugar.

## 2. Upstream basis and measured bytes

NASM 3.02 `-f bin`, `bits 64` measurement, decoded back identically by `iced-x86` 1.22:

| Source | Bytes |
| --- | --- |
| `aadd [rax], rax` | `48 0F 38 FC 00` |
| `aadd [eax], eax` | `67 0F 38 FC 00` |
| `aand [rax], rax` | `66 48 0F 38 FC 00` |
| `aand [eax], eax` | `67 66 0F 38 FC 00` |
| `aor [rax], rax` | `F2 48 0F 38 FC 00` |
| `aor [eax], eax` | `67 F2 0F 38 FC 00` |
| `axor [rax], rax` | `F3 48 0F 38 FC 00` |
| `axor [eax], eax` | `67 F3 0F 38 FC 00` |
| `aadd [rax+8], rbx` | `48 0F 38 FC 58 08` |
| `axor [eax+16], ecx` | `67 F3 0F 38 FC 48 10` |

Reading:

- - The four mnemonics share one opcode `0F 38 FC`, differing only
  in mandatory prefix: `aadd` none (NP), `aand` = `66`, `aor` = `F2`,
  `axor` = `F3`; isomorphic to the legacy `0F 38` mapping of `sha1msg1`.
- - The destination is always **memory** , the source a same-width GPR; ModRM.reg holds the
  source and rm the destination, so the encoding spec uses the store form `/s`.
- - One line per width: `m32,r32` and `m64,r64`; the 64-bit line's REX.W is
  given explicitly by `SSE.W` (as in `crc32`'s `SSE.W.F2...`), not inferred from operand width.
- - Mode convention: NASM 3.02 under `bits 32`/`bits 16` reports "instruction not supported
  in 32-bit mode", but LLVM's `i686` MC tests cover `aaddl`, and iced-x86 decodes
  in all three modes (16/32/64). This batch treats "encoding has no mode restriction",
  without adding SSE's `B64` mechanism; the `rao-int` key's `min_bits` is 32 (consistent
  with `movdir`), used only for consistency checks in the `cpu` model table.
- - `aadd [rax], eax` (64-bit address + 32-bit operand) is a legal 32-bit form (`0F 38
  FC 00`): memory width is inferred from the source operand, so the `m32`/`m64` prefix may be
  omitted. This repo encodes a 32-bit operation consistently with NASM/iced, without additionally requiring a `dword` prefix.

## 3. Decision

**D1 Append 8 data lines**

```text
aadd  m32,r32  SSE.NP.0F38:FC/s     rao-int
aadd  m64,r64  SSE.W.NP.0F38:FC/s   rao-int
aand  m32,r32  SSE.66.0F38:FC/s     rao-int
aand  m64,r64  SSE.W.66.0F38:FC/s   rao-int
aor   m32,r32  SSE.F2.0F38:FC/s     rao-int
aor   m64,r64  SSE.W.F2.0F38:FC/s   rao-int
axor  m32,r32  SSE.F3.0F38:FC/s     rao-int
axor  m64,r64  SSE.W.F3.0F38:FC/s   rao-int
```

**D2 Append the capability key**

```text
rao-int  RAO-INT  i686  ortho  32   # CPUID.(EAX=7,ECX=1):EAX[3]
```

Only appended to the end of `[isa]`. The parent is `i686`: the encoding is based on `0F 38`, and any processor
supporting RAO-INT necessarily has the P6 baseline; thus `cpu rao-int` can be enabled alone and also passes
the `cpu` baseline consistency check. Current models have no per-item RAO-INT evidence, so per the "do not
speculatively add models" policy no model is attached; tests enable it explicitly with `cpu rao-int`.

**D3 Memory-access classification**: all four forms have a memory destination that is read then written;
append `aadd x r`, `aand x r`, `aor x r`, `axor x r` to `xref_access.dat`.

**D4 Zero code changes**: encoding, matching and disassembly all reuse the existing SSE paths, `/s` store form
and `m32`/`m64` type words; the generator, `lang_asm.c` and `lang_disasm.c` are unchanged.

## 4. Rejected alternatives

| Alternative | Reason for rejection |
| --- | --- |
| Follow NASM in restricting RAO-INT to 64-bit | LLVM's i686 tests and iced's 16/32-bit decoding both show no mode restriction on the encoding; the SSE encoding kind has no `B64` flag either, so a new mechanism is not worth it |
| Use `r32/m32` to allow a register destination | The SDM and NASM both accept only a memory destination; `r32/m32` would wrongly allow `aadd eax, ebx` |
| Use `memg` to share the source width | Behaviour is close to `m32`/`m64`, but `memg` is designed for `lea`'s "address only" semantics; reuse would make classification and width inference harder to read; two `m` lines are more direct |
| Compress the four mnemonics into one `$group` template | Different prefixes with the same opcode suit a template, but each has only two width lines with no repeated structure, so the template's benefit is below its readability cost |
| Require an explicit `dword`/`qword` prefix on memory | The existing semantics of `m32`/`m64` are "width prefix may be omitted", with width from the source operand; an added restriction would be inconsistent with other `mK` lines |
| Attach `rao-int` to `sapphirerapids` or `graniterapids` | No per-item evidence, and neither model is currently registered in `[cpu]`; violates "do not speculatively add models" |
| Also add APX's `push2`/`pop2` | Requires a REX2 prefix and a new encoding path, out of this batch's scope; separate batch |

## 5. Verification and risks

- - **Red phase** : all four mnemonics currently report `AS121`.
- - **Positive cases** : one unit test per byte string in the table above (10), plus
  `aadd [rax], eax` / `aand [rax], eax` as two 32-bit forms, covering 32/64-bit, four prefixes,
  `disp8` and high registers; plus a positive case for the `cpu rao-int` capability key.
- - **Negative cases** : `aadd eax, ebx` (destination must be memory), `aadd
  [rax], ax` (no 16-bit form), three operands, missing capability key.
- - **Disassembly** : at least two DecCases per mnemonic (32/64-bit) and full round-trip.
- - **Matrix** : add `tc226-*` covering the 8 forms, all `same`.
- - **Audit** : rerun `audit_insn_coverage.py`, candidates 43→**39**, both-sides-success 1235→**1239** (four candidates
  turn positive), undetermined stays 599; verify the report with `--check`.
- - **Generated artefacts** : forms 3511→**3519**, mnemonics 1700→**1704**, capability keys 100→**101**, type words
  91 unchanged; `insns.dat` 4272→**4284** lines (8 data lines + 4 comment lines).
- - **Risks** : the new key is appended at the end of `[isa]`, so existing bit order is unchanged; the four mnemonics do not conflict with existing lines.

## 6. Review triggers

- When the Intel SDM clarifies RAO-INT's mode restriction (if it is 64-bit only), open a batch to add the SSE
  `B64` support and tighten this batch.
- When a model datasheet explicitly lists `rao-int`, attach models per evidence (separate card).
- When APX lands formally, `push2`/`pop2` etc. get a separate batch.
