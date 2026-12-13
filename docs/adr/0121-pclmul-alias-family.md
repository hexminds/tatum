---
title: The PCLMULQDQ alias family (4 legacy names and 4 VEX names)
adr_id: ADR-0121
version: 1.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0121 The PCLMULQDQ alias family (4 legacy names and 4 VEX names)

- **Status**: Accepted (2026-11-30T09:55:09+08:00; the user chose "approve and implement this batch" on the option card, i.e. approved D1–D6 and TC-169 implementation)
- **Date**: 2026-11-30
- **Impact scope**: `src/lang_asm.c` (alias table and parsing, `lang_is_mnemonic()`), `tests/compare_nasm/nasm_syntax_matrix.py`, `tests/unit/test_lang_asm.c`, `docs/syntax-v0.1.md`, `docs/comparison/nasm-insn-coverage-audit-2026-11.md` (regenerated snapshot)
- **Related**: ADR-0115 (coverage audit; the report's candidate-gap section lists 8 `pclmul*` candidates), ADR-0116/0118 (predicate alias family, the same "inject imm8 at the source level" mechanism), ADR-0074 D3 (VEX omission of the middle register only holds under `--syntax nasm`), ADR-0054 (forensic tiers)

## 1. Background and problem

The TC-163 audit report lists 8 mnemonics as candidates (4 legacy + 4 VEX):

| Source | NASM 3.02 bytes | tatum |
| --- | --- | --- |
| `pclmullqlqdq xmm0, xmm1` | `66 0f 3a 44 c1 00` | `AS121 unsupported instruction 'pclmullqlqdq'` |
| `pclmulhqlqdq xmm0, xmm1` | `66 0f 3a 44 c1 01` | same as above |
| `pclmullqhqdq xmm0, xmm1` | `66 0f 3a 44 c1 10` | same as above |
| `pclmulhqhqdq xmm0, xmm1` | `66 0f 3a 44 c1 11` | same as above |
| `pclmulhqhqdq xmm0, [ebx]` | `67 66 0f 3a 44 03 11` | same as above |
| `vpclmulhqhqdq xmm0, xmm1, xmm2` | `c4 e3 71 44 c2 11` | same as above |
| `vpclmulhqhqdq ymm0, ymm1, ymm2` | `c4 e3 75 44 c2 11` | same as above |
| `vpclmulhqhqdq zmm0, zmm1, zmm2` | `62 f3 75 48 44 c2 11` | same as above |
| `vpclmulhqhqdq xmm0, xmm1` (`--syntax nasm`) | `c4 e3 79 44 c1 11` | same as above |
| `pclmulhqhqdq xmm0, xmm1, 0x11` | NASM rejects (`invalid combination`) | — |

The base-instruction bytes are identical on both sides (probe-tested `pclmulqdq xmm0, xmm1, 0` = `66 0f 3a 44 c1 00`, `pclmulqdq xmm0, [ebx], 0x11` = `67 66 0f 3a 44 03 11`, `vpclmulqdq zmm0, zmm1, zmm2, 0x11` = `62 f3 75 48 44 c2 11`, all byte-for-byte with NASM), so what is missing is **only the names**, not the encoding.

Basis for judging this an omission, not an intentional deviation:

1. The SDM defines `PCLMULLQLQDQ`/`PCLMULHQLQDQ`/`PCLMULLQHQDQ`/`PCLMULHQHQDQ` as **equivalent aliases** of `PCLMULQDQ`, with imm8 fixed at `00h/01h/10h/11h`; the VEX/EVEX versions carry the same names and rules (aliases of `VPCLMULQDQ`).
2. The base forms `pclmulqdq` (`66 0F 3A 44 /r ib`, row 2898), `vpclmulqdq` (VEX, 2899), and the EVEX 512-bit form (2903) are all already in the table, gated by `pclmul`/`avx`.
3. These names are accepted by GNU as / NASM / iced; GCC's `_mm_clmulepi64_si128(a, b, 0x11)` writes `pclmulhqhqdq` in its `-S` output.

## 2. Decisions

- **D1 Only the 8 names, no new data rows.** `insns.dat` / `xref_access.dat` / `gen_insn_tables.py` / the disassembler have zero changes; capabilities (`pclmul`, `avx`, `vpclmulqdq`) are inherited automatically from the base instruction.
- **D2 Reuse the predicate-alias injection path.** Rename `CmpAlias` to `InsnAlias` (fields unchanged: `base` / `imm` / `vex`), add `pclmul_alias_parse()`, and evaluate it alongside `cmp_alias_parse()` in `dispatch_insn()`; on a hit, append the static imm8 as an `OP_IMM` operand and proceed to `enc_insn_db(a, base, ol, ...)`. Diagnostics and the diagnostic code set are unchanged (the base instruction's diagnostics are reused; `AS081` still reports the operand count against the alias source text).
- **D3 The imm8 mapping is "first segment → bit0, second segment → bit4"**:

  | Name | imm8 |
  | --- | --- |
  | `pclmul` + `lq` + `lq` + `dq` | `0x00` |
  | `pclmul` + `hq` + `lq` + `dq` | `0x01` |
  | `pclmul` + `lq` + `hq` + `dq` | `0x10` |
  | `pclmul` + `hq` + `hq` + `dq` | `0x11` |

  Registered as a static 8-entry table (4 legacy names + 4 `v`-prefixed names), no prefix parsing: the name shape is fixed with no type suffix, so a table is more direct and greppable than parsing.
- **D4 Operand counts**: legacy names take 2 operands (+ injected imm8 = 3, aligned with `pclmulqdq xmm,xmm/m128,imm8`); VEX names take 3 (+ imm8 = 4). The two-operand VEX spelling (`vpclmulhqhqdq xmm0, xmm1`) is accepted only under `--syntax nasm`, filled in by `enc_insn_db()`'s existing "omit the middle and use the destination" rule (ADR-0074 D3); the tatum dialect rejects it with `AS081`, consistent with the `vcmp` alias approach. An explicitly written third-operand imm8 (`pclmulhqhqdq xmm0, xmm1, 0x11`) is always rejected — the alias takes no immediate operand, same as NASM.
- **D5 `lang_is_mnemonic()` recognises them too**: the colouring classifier reuses this table, avoiding a second "an alias is not an instruction" list for help/highlighting (ADR-0103 D6).
- **D6 Criteria**: 4 legacy + 5 VEX (including `zmm` and the `--syntax nasm` two-operand form) join `nasm_syntax_matrix.py`; unit tests cover bytes, the two-operand form being rejected in the tatum dialect, an explicit imm8 being rejected, and `cpu 8086` capability gating; after the audit report is regenerated the 8 candidates disappear (334→326).

## 3. Alternatives and why they were rejected

| Option | Reason for rejection |
| --- | --- |
| Write the aliases as `insns.dat` data rows | Requires a new specification kind "optional imm8 with a default" (the existing `+ib` has no default), adding one more rule to both the generator and the disassembler; injecting imm8 at the source level is already proven (ADR-0116/0118) |
| Preset the aliases with `%macro`/`%imacro` | In NASM these are built-in instructions, not macros; preset macros would pollute the user macro namespace, and `-E` expanded text and macro-matrix criteria would show user-visible differences |
| Use prefix parsing (`v?pclmul(lq|hq)(lq|hq)dq`) to produce the imm8 | A fixed 4-entry table already covers it; a parsing branch would only be more expensive. Predicate aliases needed parsing because there are 46 tokens × 4 types |
| Only record the gap, don't fill it | These 8 names are common compiler-output spellings; missing them means hitting `AS121` on the AES-GCM/CRC hot path |

## 4. Consequences

**Positive**: fills 8 common aliases with a pure source-level change, aligning assembler capability with NASM; the disassembler and generated artifacts have zero change, so the regression surface is minimal.

**Negative**: `lang_asm.c` gains one 8-entry table and one parse function; matrix and unit-test case counts grow; the documentation must register the alias family and the imm8 mapping in the instruction-coverage list.

**Review triggers**: if the encoding specification later gains "optional immediate with a default", this batch's source-level injection should be re-evaluated as a data-row expression (the alias table could then degrade into one `alias` declaration).

**Acceptance**: 9 matrix cases byte-for-byte identical; unit-test positive and negative cases pass; the audit report's 8 candidates disappear and `--check` reproduces byte-for-byte; all three criteria and the Debug/Release CTest are green with zero build warnings.
