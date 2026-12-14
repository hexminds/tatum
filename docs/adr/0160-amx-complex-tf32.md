---
title: P20 Batch 39: Intel AMX-COMPLEX and AMX-TF32
adr_id: ADR-0160
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0160 P20 Batch 39: Intel AMX-COMPLEX and AMX-TF32

- **Status**: Accepted (2026-12-01 user confirmed "confirmed, start implementation")
- **Date**: 2026-12-01
- **Scope**: `tools/insns.dat` (3 lines), `tools/cpus.dat` (2 `[isa]` keys),
  `tools/xref_access.dat` (3 entries), `src/lang_insn_tables.h` and
  `src/lang_cpu_tables.h` (regenerated), `tests/unit/test_lang_asm.c`,
  `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`,
  `.ai/nasm-bugs.md` (BUG-045), `docs/design-insn-tables.md`, `docs/syntax-v0.1.md`,
  `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`,
  `docs/comparison/nasm-insn-coverage-audit-2026-11.md`, `.ai/sessions/`
- **Related**: ADR-0159 (previous AMX batch, basis of this one), ADR-0001 (data-driven),
  ADR-0002 (first-match by line order), ADR-0032 (VEX batch convention), ADR-0044 (capability-key convention),
  ADR-0065 D3 (memory-access classification)

## 1. Background and problem

ADR-0159 / TC-217 added 25 AMX forms, but based on the probing conclusion at the time left AMX-COMPLEX
(`tcmmimfp16ps`, `tcmmrlfp16ps`) out of scope, on the grounds that "NASM 3.02 does not recognise these mnemonics,
so no evidence can be obtained". This round re-tested with the same NASM 3.02 (`compiled on Jun 28 2026`):
**that premise does not hold**: all three active instructions assemble, and `ndisasm` decodes them back verbatim.

The NASM manual F.1.102 was also found to mark the three instructions as:

- `TCMMIMFP16PS` / `TCMMRLFP16PS`: `LONG,PROT,AMXCOMPLEX,X86_64`;
- `TMMULTF32PS`: only `AMXTF32` (**missing `LONG`/`PROT`/`X86_64`**).

So this batch covers **3 mnemonics / 3 forms**:

1. AMX-COMPLEX: `tcmmimfp16ps`, `tcmmrlfp16ps`;
2. AMX-TF32: `tmmultf32ps`.

**Correction to an existing ADR**: the last row of the table in ADR-0159 §4 and the third item of §6 were based on
earlier probing results, and their factual premise has now been disproved. This ADR fulfils the "separate card"
mentioned in §6 and corrects that premise; no encoding decision or registered byte of ADR-0159 changes, nor is its historical body rewritten.

**NASM metadata gap**: `TMMULTF32PS` (along with the existing `TDPBF8PS` and `TTRANSPOSED`) is accepted
by NASM 3.02 under `bits 16`/`bits 32` and emits the same bytes as `bits 64`, while AMX is only legal
in 64-bit mode per the SDM. This batch follows the SDM and the existing `B64` convention, and registers
BUG-045; **NASM's acceptance range is not used as the mode criterion**.

## 2. Upstream basis and measured bytes

**NASM 3.02 `-f bin` measurement** (all `bits 64`, `C4` three-byte VEX):

| Source | Bytes | Field reading |
| --- | --- | --- |
| `tcmmimfp16ps tmm0, tmm1, tmm2` | `C4 E2 69 6C C1` | `E2`: map=2 (0F38); `69`: W=0, `~vvvv`=2, L=0, pp=66; `C1`: mod=11, reg=0, rm=1 |
| `tcmmrlfp16ps tmm0, tmm1, tmm2` | `C4 E2 68 6C C1` | same as above, only pp=NP |
| `tmmultf32ps tmm0, tmm1, tmm2` | `C4 E2 69 48 C1` | opcode `48`, pp=66, rest same as above |

Reading:

- All three are three-operand, with encoding roles identical to the existing `NDS3`:
  `ModRM.reg`=destination (op0), `ModRM.rm`=second source (op1), `VEX.vvvv`=third source (op2).
- `tcmmimfp16ps` and `tcmmrlfp16ps` share opcode `6C`, distinguished only by the mandatory prefix;
  `tmmultf32ps` uses opcode `48`. None conflicts with the existing `ttdpbf16ps` (`6C` + F3).
- `ndisasm -b 64` decodes the three byte strings back to the three mnemonics verbatim, with no ambiguity.
- NASM boundaries: `tmm8` reports `symbol 'tmm8' not defined`; two operands, a memory operand,
  or `xmm` involvement all report `invalid combination of opcode and operands`;
  `tcmm*` under `bits 16`/`bits 32` reports `instruction not supported in ... mode`;
  **`tmmultf32ps` is accepted under `bits 16`/`bits 32`** (NASM metadata lacks `LONG`, BUG-045).
- Third-party cross-check: iced-x86 1.22 predates these encodings and was not used as a criterion; the criteria are
  "the SDM Vol.2A AMX encoding tables + NASM measured bytes + `ndisasm` round-trip".

## 3. Decision

**D1: 3 data lines** (all with `B64`, reusing the existing `VEX`/`NDS3`/`tmm`)

```text
tcmmimfp16ps     tmm,tmm,tmm       VEX.B64.NDS3.L0.66.0F38:6C/r  amx-complex
tcmmrlfp16ps     tmm,tmm,tmm       VEX.B64.NDS3.L0.NP.0F38:6C/r  amx-complex
tmmultf32ps      tmm,tmm,tmm       VEX.B64.NDS3.L0.66.0F38:48/r  amx-tf32
```

**D2: 2 capability keys** (appended at the end of `[isa]`, keys 94→96, parent `amx-tile`)

```text
amx-complex    AMX-COMPLEX    amx-tile     ortho 32
amx-tf32       AMX-TF32       amx-tile     ortho 32
```

**Do not attach the new keys to any model** (including `sapphirerapids`): there is no per-item data-table evidence
that any current model supports AMX-COMPLEX / AMX-TF32, so per the AGENTS "do not guess" principle only explicit
keys are provided. The parent `amx-tile` is a prerequisite closure and does not automatically grant the child keys.

**D3: cross-references**: append 3 entries `w r r` to `xref_access.dat` (destination written, two sources read).

**D4: zero encoder and disassembler changes**: `tmm` rendering, `B64` mode check, VEX map 2, the `NDS3` role and
three-operand `reg/rm/vvvv` were all landed by ADR-0159; this batch is expected to change only data, generated
artefacts and tests. If implementation reveals that C code must change, update this ADR and the task card before touching code.

**D5: generated artefacts and docs**: only run `tools/gen_insn_tables.py` and `tools/gen_cpu_tables.py`
to regenerate the two headers and validate with `tests/check_insn_tables.py`; sync the key-name lists in
`design-insn-tables.md` and `syntax-v0.1.md`, `roadmap.md`, `development-status.md`, `development-log.md`,
the audit report and the ADR index.

## 4. Rejected alternatives

| Alternative | Reason for rejection |
| --- | --- |
| Attach the 3 lines to the existing `amx-tile` or `amx-transpose` key | AMX-COMPLEX / AMX-TF32 are separate features in both the SDM and NASM; reuse would make `sapphirerapids` (which has `amx-tile`) wrongly accept them, violating INV-01 |
| Attach by codename to `graniterapids`/`diamondrapids` | No per-item data-table evidence; deferred for review per the AGENTS "do not guess" principle |
| Add a new encoding kind or `NDS4` role | Measured bytes match the existing `NDS3` field-by-field; adding one would only duplicate the prefix/ModRM path, violating "data-driven, no duplicated paths" |
| Reuse the `6C` line of `ttdpbf16ps` or make a mnemonic alias | Different prefixes (66/NP/F3) and different mnemonics; an alias would make disassembly non-uniquely recoverable, violating INV-01 |
| Also add NASM's OBSOLETE TRANSPOSE aliases (`ttcmmimfp16ps`, `ttmmultf32ps`, `ttdpfp16ps`, etc.) | The manual explicitly marks them `OBSOLETE,NEVER`, with no architectural-state evidence; out of this batch's scope |
| Follow NASM in allowing `tmmultf32ps` encoding under `bits 16`/`bits 32` | AMX is only legal in 64-bit mode per the SDM; following would break the existing `B64` convention and constitute a language-behaviour error |
| Add new type words or memory forms for the three | All three are pure `tmm,tmm,tmm` register forms, with no new operand kind |

## 5. Verification and risks

- **Red phase**: the 3 positive cases of `test_lang_asm` currently report `AS121` (unknown mnemonic);
  the 3 DecCases of `test_lang_disasm` degrade to `db` or have wrong length;
  the `tc218-*` matrix cases fail on the tatum side.
- **Green phase**: D1–D5 landed, two headers regenerated,
  `python tests/check_insn_tables.py` passes.
- **Positive cases**: at least one per mnemonic; covering `tmm7` and different register combinations.
- **Negative cases**: `tmm8`, two operands, a memory operand, `xmm` involvement; under `bits 32`/`bits 16` all
  three rejected (`B64`); `cpu nehalem` missing the key; `cpu sapphirerapids` missing
  `amx-complex`/`amx-tf32` is rejected.
- **Disassembly**: 3 DecCases plus full round-trip; all three pp readings of `6C` (66/NP/F3) covered.
- **Matrix**: `tc218-*` covers the 3 mnemonics and register boundaries, all `same`.
- **Audit**: candidates stay at 47, both-sides-success at 1231, undetermined at 599. These three are grouped as
  "undetermined" in the audit script's probe template (the template has no `tmm` operand); adding data lines does
  not change audit counts, and the regenerated report is byte-identical to the committed version (measured).
- **Generated artefacts**: mnemonics 1683→1686, forms 3484→3487, capability keys 94→96;
  type words 91 and registers 212 unchanged (expected; generator measurement prevails).
- **Risks**: purely incremental data; existing mnemonics, bytes, diagnostic codes and CLI contract unchanged;
  the only behavioural difference is the acceptance set of the two new keys. NASM's `LONG` metadata gap is
  recorded as BUG-045, with the SDM explicitly prevailing.

## 6. Review triggers

- Once per-item data-table evidence for AMX-COMPLEX / AMX-TF32 from models such as Granite Rapids / Diamond
  Rapids is obtained, add the corresponding model rows.
- Once NASM fixes the `LONG` metadata of `TMMULTF32PS`/`TDPBF8PS`/`TTRANSPOSED`, recheck BUG-045 and the
  16/32-bit negative cases.
- Once iced-x86 adds these encodings, add a third-party decode cross-check.
- When the SDM extends AMX-COMPLEX (beyond two instructions) or changes the encodings, open a separate batch.
