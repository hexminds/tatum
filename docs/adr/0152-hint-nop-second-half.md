---
title: P20 Batch 31: HINT_NOP reserved NOP family completion (hint_nop0 and hint_nop44–hint_nop63)
adr_id: ADR-0152
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0152 P20 Batch 31: HINT_NOP reserved NOP family completion (hint_nop0 and hint_nop44–hint_nop63)

- **Status**: Accepted (2026-12-01, user confirmed "start work per the plan": 21 mnemonics / 63 forms, all under the empty capability key `-`)
- **Date**: 2026-12-01
- **Scope**: `tools/insns.dat` (63 forms), `tools/xref_access.dat` (21 entries), `src/lang_insn_tables.h` (regenerated), `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `tests/compare_nasm/nasm_syntax_matrix.py`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`, `docs/comparison/nasm-insn-coverage-audit-2026-11.md` (regenerated and `--check` re-verified), `.ai/sessions/`
- **Related**: ADR-0141 (family definition and 21–43), ADR-0149 (1–20 and this batch's reserved scope), ADR-0054 (evidence hierarchy), ADR-0065 D3 (memory-access classification), ADR-0115 D5 (candidate gap-fill requires a separate ADR/TC)

## 1. Background and problem

ADR-0141 established the HINT_NOP reserved multi-byte NOP family and filled 21–43; ADR-0149 filled 1–20, and explicitly reserved `hint_nop0` and `hint_nop44`–`hint_nop63` "for a separate later batch" in §3 D5. This batch completes that reservation.

NASM 3.02's `x86/preinsns.pl` generates `HINT_NOP0`–`HINT_NOP63` with `0f (0x18 + (i >> 3)) / (i & 7)`, while its manual list only goes up to 1–43. Measured NASM 3.02: `hint_nop0` and `hint_nop44`–`hint_nop63` are all accepted, and `hint_nop64` reports `instruction expected`. Under `bits 64`, all 21 of these mnemonics currently report `AS121: unsupported instruction` on the tatum side.

This batch adds **21 mnemonics / 63 forms**: each mnemonic has 3 rows, respectively `r16/m16` (`SSE.66.0F`), `r32/m32` (`SSE.NP.0F`), and `r64/m64` (`SSE.W.NP.0F`), isomorphic to TC-206. No new capability key, CPU preset, type word, `BC` flag or diagnostic code; no change to the encoder and disassembler cores.

The number-to-opcode/reg mapping (from the same source as the full-family table in ADR-0141 §2):

| Number | opcode | ModRM.reg |
| --- | --- | --- |
| 0 | `0F 18` | 0 |
| 44–47 | `0F 1D` | 4–7 |
| 48–55 | `0F 1E` | 0–7 |
| 56–63 | `0F 1F` | 0–7 |

## 2. Upstream basis and measured bytes

SDM classifies the reserved `/reg` values of `0F 18`–`0F 1F` as architectural multi-byte NOPs, explicitly stating that they do not read registers or initiate memory operations; `NP 0F 1F /0 NOP r/m16/r/m32` on the `NOP` page is only one of them. Under the evidence hierarchy of ADR-0054, the encoding family and semantics come from SDM, while mnemonic names and the byte-for-byte criterion come from NASM 3.02.

NASM 3.02 measurements (`bits 64`, `-f bin`; the sole byte source for this batch):

| Source | Bytes | Key fields |
| --- | --- | --- |
| `hint_nop0 ax` | `66 0f 18 c0` | `0F18 /0`, 66 prefix |
| `hint_nop0 eax` | `0f 18 c0` | no 66 |
| `hint_nop0 rax` | `48 0f 18 c0` | REX.W |
| `hint_nop0 [rax]` | `66 0f 18 00` | default 16-bit memory operand |
| `hint_nop0 dword [rax]` | `0f 18 00` | explicit 32-bit |
| `hint_nop0 r8w` | `66 41 0f 18 c0` | REX.B extends rm |
| `hint_nop44 ax` | `66 0f 1d e0` | `0F1D /4` |
| `hint_nop44 eax` | `0f 1d e0` | no 66 |
| `hint_nop44 rax` | `48 0f 1d e0` | REX.W |
| `hint_nop44 [rax]` | `66 0f 1d 20` | default 16-bit memory |
| `hint_nop44 dword [rax]` | `0f 1d 20` | explicit 32-bit |
| `hint_nop47 ax` | `66 0f 1d f8` | `0F1D /7` (upper bound of 44–47) |
| `hint_nop48 ax` | `66 0f 1e c0` | `0F1E /0` |
| `hint_nop48 eax` | `0f 1e c0` | no 66 |
| `hint_nop48 rax` | `48 0f 1e c0` | REX.W |
| `hint_nop48 [rax]` | `66 0f 1e 00` | default 16-bit memory |
| `hint_nop55 ax` | `66 0f 1e f8` | `0F1E /7` (upper bound of 48–55) |
| `hint_nop56 ax` | `66 0f 1f c0` | `0F1F /0` (SDM's `NOP r/m16`) |
| `hint_nop56 eax` | `0f 1f c0` | no 66 |
| `hint_nop56 rax` | `48 0f 1f c0` | REX.W |
| `hint_nop56 [rax]` | `66 0f 1f 00` | default 16-bit memory |
| `hint_nop56 dword [rax]` | `0f 1f 00` | explicit 32-bit |
| `hint_nop63 ax` | `66 0f 1f f8` | `0F1F /7` |
| `hint_nop63 eax` | `0f 1f f8` | no 66 |
| `hint_nop63 rax` | `48 0f 1f f8` | REX.W |
| `hint_nop63 [rax]` | `66 0f 1f 38` | default 16-bit memory |
| `hint_nop63 r8w` | `66 41 0f 1f f8` | REX.B |
| `hint_nop64 ax` | rejected | `instruction expected` (upper-bound evidence) |

The `eax` / `rax` / `[rax]` / `dword [rax]` forms of `hint_nop44`–`63` are isomorphic to the table above; only `/reg` and the opcode differ (all 40 measured cases byte-for-byte identical).

**Overlap with existing encodings**:

- `0F 18 /0`: occupied by `prefetchnta` (`m`, `SSE.NP`, earlier row). All three rows of this batch's `hint_nop0` include register forms; the memory form without 66 hits `prefetchnta` by row order (re-encoded bytes unchanged), while the 66 memory form and all register forms hit this batch's rows.
- `0F 1E /0`–`/7`: the existing `rdsspd`/`rdsspq` are `F3 0F 1E /1`, with a different prefix; this batch uses `NP`, so matches do not conflict.
- `0F 1F /0`: this is SDM's multi-byte `NOP r/m16`/`r/m32`; tatum's `nop` currently has only the `90` row, so this batch's three rows are a new decoding path and do not change `nop` behaviour.

## 3. Decisions

1. **Data gap-fill**: append 63 rows at the end of `insns.dat` and 21 entries to `xref_access.dat`, then regenerate `lang_insn_tables.h`; no change to encoder source.
2. **Gating `-`**: consistent with `nop` and `hint_nop1`–`hint_nop43`, no new capability key; NASM 3.02 imposes no `cpu` requirement on these mnemonics.
3. **Full widths**: three adjacent rows per mnemonic, `r16/m16`, `r32/m32`, `r64/m64`; avoid leaving byte-for-byte gaps for measured forms such as `rax`, `r8w` and explicit `dword [rax]`.
4. **Memory-access classification `a`**: SDM states explicitly that NOP initiates no memory operation, so per ADR-0065 D3 it is recorded as address-type.
5. **Acceptance-scope criterion upgraded**: ADR-0141/0149 previously used the "NASM manual list 1–43" as the scope basis; this batch upgrades the basis to "NASM 3.02's actual accepted set" — `preinsns.pl` generates 0–63, measurement accepts `0` and `44`–`63`, and rejects `64`, completing all 64 mnemonics in the family. The manual list is only a subset and is no longer grounds for excluding unnumbered members.
6. **Row order and decoding**: do not change existing row order; the no-66 memory form of `hint_nop0` continues to be carried by the earlier `prefetchnta`, `0F 1F` is carried by this batch, and `nop` keeps accepting only `90`.

## 4. Rejected alternatives

| Alternative | Why rejected |
| --- | --- |
| Fill only 44–63, not `hint_nop0` | The register forms of `hint_nop0` (`0F18 /0`) are a real gap and NASM accepts them; omitting them leaves the 0–63 family incomplete |
| Also fill `hint_nop64`–`hint_nop127` | NASM 3.02 rejects `hint_nop64`, so there is no byte-for-byte criterion, violating ADR-0054 |
| Generate all 64×3 rows with a generator template | The existing family is static data rows; adding another template mechanism would turn the single source of truth into two mechanisms and weaken per-row traceability |
| Let `nop` directly accept `0F 1F /0` | Changes an existing mnemonic's behaviour and byte criterion, beyond this batch; NASM's name for that encoding is `hint_nop56` |
| Redirect `hint_nop0` memory forms to `prefetchnta` | Loses the NASM name, so the matrix and audit criteria no longer hold; row-order arbitration already ensures round-trip bytes are unchanged |
| Create a `hintnop` capability key | No corresponding CPUID bit; NASM applies no gating, so a new key would make default assembly fail |
| Record `r`/`w` for `/reg` memory forms | SDM states NOP initiates no memory operation, so ADR-0065 D3 requires `a` |
| Adjust existing `prefetchnta`/`rdssp` row order to unify disassembly names | Would change existing mnemonics' default decoding ownership and byte provenance, violating "existing row order is semantics"; this batch does not change existing rows |

## 5. Verification and risks

- Red stage: the 21 mnemonics report `AS121` in assembly unit tests and the matrix; disassembly cases fail.
- Green stage: 63 data rows + 21 xref entries; `gen_insn_tables.py` and `check_insn_tables.py` pass; all new matrix entries are `same`; unit tests and disassembly round trips are green; negative cases (`hint_nop64`, wrong width/type/operand count) stay rejected.
- Audit: the template only registers the unnumbered `hint_nop`, so candidate and undetermined counts are expected to be unchanged; regenerate with `--check` and use the measured result.
- Risks: `0F 18 /0` overlaps `prefetchnta` and `0F 1F /0` overlaps SDM's `NOP`, so disassembly must cover three paths: "register form hits this batch's row", "no-66 memory form hits `prefetchnta`", and "`0F 1F` is carried by this batch's row".
