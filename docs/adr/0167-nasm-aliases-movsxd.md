---
title: P20 Batch 44: NASM aliases and the movsxd r32 gap
adr_id: ADR-0167
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0167 P20 Batch 44: NASM aliases and the movsxd r32 gap

- **Status**: Accepted (2026-12-01 user selected "alias and small-gap batch" via option card)
- **Date**: 2026-12-01
- **Scope**: `src/lang_asm.c` (alias resolution and `lang_is_mnemonic`),
  `tools/insns.dat` (1 line), `src/lang_insn_tables.h` (regenerated),
  `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`,
  `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/syntax-v0.1.md`,
  `docs/design-insn-tables.md`, `docs/plan/roadmap.md`,
  `docs/development-status.md`, `docs/development-log.md`,
  `docs/comparison/nasm-insn-coverage-audit-2026-11.md`, `.ai/nasm-bugs.md`,
  `.ai/sessions/`
- **Related**: ADR-0115 (coverage audit), ADR-0001 (data-driven), ADR-0002 (first-match by line order),
  ADR-0031 D4 (movsxd alias), ADR-0074 D3 (width declarations in the NASM dialect),
  ADR-0118 / ADR-0121 (source-level alias precedents)

## 1. Background and problem

Of the 39 remaining P20 audit candidates, 7 are NASM **source-level aliases or small gaps**; all report
`AS121` in this repo (or `AS105` for `movsxd`):

| Candidate | Nature |
| --- | --- |
| `movsxb eax, [ebx]` | NASM fixed-width alias: equivalent to `movsx eax, byte [ebx]` |
| `movsxw eax, bx` | same: equivalent to `movsx eax, bx` |
| `movzxb eax, [ebx]` | same: equivalent to `movzx eax, byte [ebx]` |
| `movzxw eax, bx` | same: equivalent to `movzx eax, bx` |
| `salx eax, ebx, ecx` | NASM pure-rename alias of `shlx` |
| `vbcstnebf16ps xmm0, [eax]` | NASM pure-rename alias of `vbcstnebf162ps` |
| `movsxd eax, ebx` | real ISA gap: SDM's `MOVSXD r32, r/m32` (`63 /r`, no `REX.W`) |

The other candidates (data directives, APX, future ISA, NASM's own bugs) are outside this batch; see §5.

## 2. Upstream basis and measured bytes

NASM 3.02 `-f bin`, `bits 64` measurement; each decoded back by `iced-x86` 1.22:

| Source | NASM bytes | iced-x86 |
| --- | --- | --- |
| `movsxb eax, [ebx]` | `67 0F BE 03` | `movsx eax, byte ptr [ebx]` |
| `movsxb eax, bl` | `0F BE C3` | `movsx eax, bl` |
| `movsxb ax, [ebx]` | `67 66 0F BE 03` | `movsx ax, byte ptr [ebx]` |
| `movsxw eax, bx` | `0F BF C3` | `movsx eax, bx` |
| `movsxw eax, [ebx]` | `67 0F BF 03` | `movsx eax, word ptr [ebx]` |
| `movsxw rax, [rbx+rcx]` | `48 0F BF 04 0B` | `movsx rax, word ptr [rbx+rcx]` |
| `movzxb eax, [ebx]` | `67 0F B6 03` | `movzx eax, byte ptr [ebx]` |
| `movzxw eax, bx` | `0F B7 C3` | `movzx eax, bx` |
| `movzxw rax, [rbx+rcx]` | `48 0F B7 04 0B` | `movzx rax, word ptr [rbx+rcx]` |
| `movsxd eax, ebx` | `63 C3` | `movsxd eax, ebx` |
| `salx eax, ebx, ecx` | `C4 E2 71 F7 C3` | same encoding as `shlx` |
| `salx rax, rbx, rcx` | `C4 E2 F1 F7 C3` | same as above |
| `vbcstnebf16ps xmm0, [eax]` | `67 C4 E2 7A B1 00` | same encoding as `vbcstnebf162ps` |
| `vbcstnebf16ps ymm0, [eax]` | `67 C4 E2 7E B1 00` | same as above |

Reading:

- - `movsxb`/`movsxw`/`movzxb`/`movzxw` fix only the **source** width; otherwise they are fully isomorphic to `movsx`/`movzx`: a memory source needs
  no explicit width word (the alias carries the width), while a register source must be a same-width GPR.
- - `salx` and `vbcstnebf16ps` are pure renames, with operand count and types, CPU gating and bytes identical to the base instructions.
- - `movsxd eax, ebx` is the SDM's explicit `MOVSXD r32, r/m32` (`63 /r`, no `REX.W`, 64-bit mode
  only); this repo previously had only the `gpr64` form, so the 32-bit destination was rejected with `AS105`.
- - Counter-examples (not a basis for this batch): `bswap ax` is encoded by NASM as
  `86 C4` (`xchg al, ah`); `jmpe ax` as `66 0F 00 F0`, which iced-x86 decodes
  as `(bad)`. Both are NASM bugs, recorded in `.ai/nasm-bugs.md`, and this repo keeps rejecting them.
- - `movsx ax, bx` / `movzx ax, bx` (`66 0F BF/B7`), though accepted by NASM
  and iced, have no `MOVSX/MOVZX r16, r/m16` form in the Intel SDM; this repo uses
  the SDM as the design standard and does not register that form (see §4).

## 3. Decision

**D1 Append 1 data line**: `movsxd`'s 32-bit form, optional in 64-bit mode only.

```text
movsxd      gpr32,rm32        GPR.B64.NONE:63/r          -
```

Placed immediately after the existing `movsxd gpr64,rm32` line, keeping forms of the same mnemonic consecutive. The memory source
  follows the existing `movsxd rax, dword [rbx]` convention: an explicit width word is required (`AS119`, TC-168 / ADR-0120).

**D2 Source-level fixed-width aliases**: add a 6-entry alias table in `lang_asm.c`; on a hit, rewrite the mnemonic
to the base instruction and fix the source operand width as needed:

| Alias | Base | Fixed source width |
| --- | --- | --- |
| `movsxb` | `movsx` | 1 byte |
| `movsxw` | `movsx` | 2 bytes |
| `movzxb` | `movzx` | 1 byte |
| `movzxw` | `movzx` | 2 bytes |
| `salx` | `shlx` | none (pure rename) |
| `vbcstnebf16ps` | `vbcstnebf162ps` | none (pure rename) |

Criteria for fixed width:

- - Memory source: if `width == 0`, fill in the fixed width (equivalent to writing `byte`/`word`);
  if a width is written and disagrees with the fixed width, report `AS120` (`operand size mismatch`).
- - Register source: the width must equal the fixed width, otherwise report
  `AS105` (`operand N of '<alias>' must be a <w>-bit general register`).
- - 16-bit destinations of `movsxw`/`movzxw`: the SDM has no `r16, r/m16`
  form, so report `AS105` (`operand 1 of '<alias>' must be a
  32-bit or 64-bit general register`), not following NASM's unregistered encoding.
- - Other operand kinds (immediates, etc.) fall through to the base instruction's existing match error.

**D3 Encoding path for pure-rename aliases**: `salx`/`vbcstnebf16ps` rewrite the mnemonic and then go directly to
`insn_db_lookup()` + `enc_insn_db()`, adding no operands and copying no data lines; CPU gating, disassembly and
memory-access classification are reused from the base instruction unchanged. Disassembly still emits the base
mnemonic (consistent with ADR-0118/ADR-0121 source-level aliases).

**D4 Highlight recognition**: `lang_is_mnemonic()` gains an alias-table lookup, so the 6 aliases are treated as
mnemonics in editor highlighting; no register names are added and `lang_is_register()` is unchanged.

**D5 Audit interpretation (docs only, no behaviour change)**: this batch lands 6 aliases and `movsxd r32`;
5 corresponding audit candidates turn positive (`movsxb`, `movzxb`, `salx`, `vbcstnebf16ps`,
`movsxd eax`). The 32/64-bit destinations of `movsxw`/`movzxw` already work, but the audit template uses a
16-bit destination (`movsxw ax, bx` / `movzxw ax, bx`), so those two remain candidates. In the same batch,
`bswap ax` and `jmpe ax` are recorded as NASM bugs, and `movsx ax, bx`/`movzx ax, bx`/
`movsxw ax, *`/`movzxw ax, *` as "unregistered encodings with no SDM form"; the remaining candidates keep their
existing classification for later batches.

## 4. Rejected alternatives

| Alternative | Reason for rejection |
| --- | --- |
| Register `movsxb`/`movsxw` etc. as 6 data lines | The `rm8`/`rm16` type words require memory sources to write an **explicit** width (`OPF_FIXED_SRC`), which cannot reproduce "alias carries the width, memory width may be omitted"; adding a type word is a bigger change than a source-level alias |
| Add `movsx gpr16,rm16` / `movzx gpr16,rm16` to cover 16-bit destinations | The Intel SDM has no `MOVSX/MOVZX r16, r/m16` form; NASM accepting and iced decoding does not mean the spec defines it. This repo keeps the SDM as the design standard and retains it as a deliberate divergence |
| Write `salx`/`vbcstnebf16ps` as data lines too | The same encoding would appear under two mnemonics, requiring the disassembler to arbitrate "which name"; source-level rename is isomorphic with the existing cmp/pclmul aliases, with unchanged disassembly output |
| Allow `movsxd eax, [ebx]` to infer `dword` implicitly | Conflicts with the `AS119` convention closed in TC-168 (memory must have an explicit width); NASM's implicit inference is not a design standard |
| Follow NASM in implementing `bswap ax`/`jmpe ax` | The former encodes as `xchg al, ah`, the latter as unallocated `0F 00 /6` (iced decodes `(bad)`); implementing them means copying an external tool's bugs |

## 5. Verification and risks

- **Red phase**: the 6 aliases and `movsxd eax, ebx` above currently report `AS121`/`AS105` respectively.
- **Positive cases**: one unit test per byte string in §2's table (14), plus `movsxb ax, byte [r8]`,
  `movsxw eax, [ebx+ecx]`, `salx` at 32/64-bit and `vbcstnebf16ps` at xmm/ymm.
- **Negative cases**: `movsxb eax, bx`, `movsxw eax, bl`, `movsxb eax, word [ebx]`,
  `movsxw ax, bx`, `movzxw ax, bx`, `salx eax, ebx, 3`, `salx ax, bx, cx`,
  `movsxd eax, ebx` under `bits 32`, `movsxd eax, [ebx]` (missing width word).
- **Disassembly**: `63 C3` → `movsxd eax, ebx` (new); `63` under `bits 32` still goes to
  `arpl`; `48 63 C3` still emits `movsx rax, ebx` (first match by line order).
- **Matrix**: add `tc227-*` covering the aliases and executable `movsxd` forms, all `same`.
- **Audit**: rerun `audit_insn_coverage.py`, candidates 39→**34**, both-sides-success 1239→**1244**,
  undetermined unchanged at 599; verify the report with `--check`. `movsxw ax, bx` / `movzxw ax, bx`
  (16-bit destinations) remain candidates, for the reason in §4.
- **Generated artefacts**: forms 3519→**3520**, mnemonics 1704 unchanged (new form attached to an existing
  mnemonic), capability keys 101 unchanged; `insns.dat` 4284→**4287** lines (1 data line + comment adjustments).
- **Risks**: the alias table matches names exactly and does not conflict with the data table; the
  `movsxd gpr32` line carries `B64` and does not affect 16/32-bit `arpl`.

## 6. Review triggers

- When the Intel SDM adds `MOVSX/MOVZX r16, r/m16` forms, evaluate in a separate batch.
- When NASM corrects `bswap ax`/`jmpe ax`, update `.ai/nasm-bugs.md` and the audit interpretation.
- If aliases are later required to appear in disassembly text, a new ADR is needed (currently, consistent
  with ADR-0118/0121, aliases are accepted but not emitted).
