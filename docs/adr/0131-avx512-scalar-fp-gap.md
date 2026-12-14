---
title: AVX-512 scalar floating-point gap-fill (vfixupimmss/sd, vfpclassss/sd, vgetmantss/sd) and vrcp28sd/vrsqrt28sd tuple correction
adr_id: ADR-0131
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0131 AVX-512 scalar floating-point gap-fill

- **Status**: Accepted (2026-11-30, user selected "confirm and start implementation (including BUG-037)" on the plan-confirmation card)
- **Date**: 2026-11-30
- **Scope**: `tools/insns.dat` (6 new rows + 2 tuple corrections), `tools/xref_access.dat` (6 memory-access classifications), `src/lang_insn_tables.h` (generated artifact), `tests/compare_nasm/nasm_syntax_matrix.py`, `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c`, `.ai/bug-log.md`, `docs/design-insn-tables.md`, audit report (`--check`)
- **Related**: ADR-0130 (previous batch, AVX-512 floating-point four groups), ADR-0129 (integer gap-fill), ADR-0124 (P20 gap-fill batching), ADR-0115 D5 (gap-fill requires a separate ADR/TC), ADR-0074 D3 (NASM omitted middle operand), ADR-0053 (assembler and disassembler share the data table)

## 1. Background and problem

After the P20 tenth batch (TC-186 / ADR-0130), the audit report `comparison/nasm-insn-coverage-audit-2026-11.md` still has 259 candidates and 599 "undetermined". After merging by family, three packed EVEX instructions already have full vector forms in the table, but their **scalar counterparts hit zero rows across the whole table**:

| Existing packed family | Missing scalar mnemonics |
| --- | --- |
| `vfixupimmps` / `vfixupimmpd` | `vfixupimmss` / `vfixupimmsd` |
| `vfpclassps` / `vfpclasspd` | `vfpclassss` / `vfpclasssd` |
| `vgetmantps` / `vgetmantpd` | `vgetmantss` / `vgetmantsd` |

ADR-0130 D6 has explicitly left `vfixupimmss/sd` to this batch. All three families are independent SDM instructions whose operand shapes differ from the packed forms (the scalar third source is `xmm/m32`/`xmm/m64`, `LIG`, element-byte tuple), not "narrowing the packed row".

Measured bytes from NASM 3.02 and iced-x86 (`bits 64`):

| Source | NASM 3.02 bytes | iced-x86 readback |
| --- | --- | --- |
| `vfixupimmss xmm0, xmm1, xmm2, 3` | `62 F3 75 08 55 C2 03` | same-name readback |
| `vfixupimmss xmm0, xmm1, [rax+4], 3` | `62 F3 75 08 55 40 01 03` | same as left |
| `vfixupimmss xmm0, xmm1, [rax+64], 3` | `62 F3 75 08 55 40 10 03` | same as left |
| `vfixupimmss xmm0{k3}{z}, xmm1, xmm2, 3` | `62 F3 75 8B 55 C2 03` | same as left |
| `vfixupimmsd xmm0, xmm1, [rax+8], 3` | `62 F3 F5 08 55 40 01 03` | same as left |
| `vfixupimmsd xmm0, xmm1, [rax+64], 3` | `62 F3 F5 08 55 40 08 03` | same as left |
| `vfixupimmsd xmm0{k3}{z}, xmm1, xmm2, 3` | `62 F3 F5 8B 55 C2 03` | same as left |
| `vfpclassss k1, xmm2, 3` | `62 F3 7D 08 67 CA 03` | same as left |
| `vfpclassss k1, [rax+4], 3` | `62 F3 7D 08 67 48 01 03` | same as left |
| `vfpclassss k1, [rax+64], 3` | `62 F3 7D 08 67 48 10 03` | same as left |
| `vfpclasssd k1, xmm2, 3` | `62 F3 FD 08 67 CA 03` | same as left |
| `vfpclasssd k1, [rax+8], 3` | `62 F3 FD 08 67 48 01 03` | same as left |
| `vfpclasssd k1, [rax+64], 3` | `62 F3 FD 08 67 48 08 03` | same as left |
| `vfpclassss k2{k1}, [rax+8], 3` | `62 F3 7D 09 67 50 01 03` | same as left |
| `vgetmantss xmm0, xmm1, xmm2, 3` | `62 F3 75 08 27 C2 03` | same as left |
| `vgetmantss xmm0, xmm1, [rax+4], 3` | `62 F3 75 08 27 40 01 03` | same as left |
| `vgetmantss xmm0, xmm1, [rax+64], 3` | `62 F3 75 08 27 40 10 03` | same as left |
| `vgetmantsd xmm0, xmm1, [rax+8], 3` | `62 F3 F5 08 27 40 01 03` | same as left |
| `vgetmantsd xmm0, xmm1, [rax+64], 3` | `62 F3 F5 08 27 40 08 03` | same as left |
| `vfixupimmss xmm16, xmm17, xmm18, 3` | `62 A3 75 00 55 C2 03` | same as left |
| `vfpclassss k1, xmm18, 3` | `62 B3 7D 08 67 CA 03` | same as left |
| `vgetmantsd xmm16, xmm17, xmm18, 3` | `62 A3 F5 00 27 C2 03` | same as left |
| `vrcp28sd xmm0, xmm1, [rax+8]` | `62 F2 F5 08 CB 40 01` | same as left |
| `vrcp28sd xmm0, xmm1, [rax+64]` | `62 F2 F5 08 CB 40 08` | same as left |
| `vrsqrt28sd xmm0, xmm1, [rax+8]` | `62 F2 F5 08 CD 40 01` | same as left |
| `vrsqrt28sd xmm0, xmm1, [rax+64]` | `62 F2 F5 08 CD 40 08` | same as left |

Four encodings that must be pinned down:

1. **The scalar `vgetmant` opcode is `27`, not the packed `26`**: `vgetmantps/pd` uses `0F3A:26`, while `vgetmantss/sd` is `0F3A:27`. Copying the packed row would assemble a different instruction that neither NASM nor iced recognizes.
2. **Tuple compresses by element byte**: `ss` is `T4` (`[rax+4]`→`01`, `[rax+64]`→`10`), `sd` is `T8` (`[rax+8]`→`01`, `[rax+64]`→`08`), same encoding as the existing `vaddss/sd` and `vrcp14ss/sd`.
3. **W bit splits by element width**: `ss` is W0, `sd` is W1; all six rows use `LIG` (scalar, LL is ignored by hardware and always encoded as 0).
4. **`vfpclass` has no NDS**: the destination is `k`, and the operands are the three "k, source, imm8"; `vfixupimmss/sd` and `vgetmantss/sd` are four operands "destination, source 1, source 2/memory, imm8", with the second source written to vvvv (`NDS`).

**An existing defect found during probing (BUG-037)**: in `tools/insns.dat`, the `vrcp28sd` and `vrsqrt28sd` rows write the tuple as `T4`, so tatum emits `disp8=02` for `[rax+8]` and `10` for `[rax+64]`; NASM and iced measure `01` and `08` respectively (`T8`). The `T4` of the same-family `vrcp28ss`/`vrsqrt28ss` is correct. This is a byte-level defect, not an encoding disagreement.

## 2. Decision

### D1 Data rows (6 new rows)

Appended consecutively by mnemonic at the end of `tools/insns.dat`:

```
vfixupimmss xmm,xmm,xmm/m32,imm8  EVEX.NDS.LIG.66.0F3A:55/r+ib.T4    avx512f
vfixupimmsd xmm,xmm,xmm/m64,imm8  EVEX.NDS.W.LIG.66.0F3A:55/r+ib.T8  avx512f
vfpclassss  k,xmm/m32,imm8        EVEX.LIG.66.0F3A:67/r+ib.T4        avx512dq
vfpclasssd  k,xmm/m64,imm8        EVEX.W.LIG.66.0F3A:67/r+ib.T8      avx512dq
vgetmantss  xmm,xmm,xmm/m32,imm8  EVEX.NDS.LIG.66.0F3A:27/r+ib.T4    avx512f
vgetmantsd  xmm,xmm,xmm/m64,imm8  EVEX.NDS.W.LIG.66.0F3A:27/r+ib.T8  avx512f
```

- `vfixupimmss/sd` and `vgetmantss/sd` are gated by `avx512f`; `vfpclassss/sd` are gated by `avx512dq` (consistent with the packed `vfpclass`).
- Explicit `LIG` and tuple `T4`/`T8`; do not use `vzx` (scalar has no 128/256/512 carrier distinction), and do not reuse the packed row.

### D2 Memory-access classification

Append 6 entries to `tools/xref_access.dat` (destination first):

```
vfixupimmss / vfixupimmsd  - - r -
vfpclassss  / vfpclasssd   - r -
vgetmantss  / vgetmantsd   - - r -
```

The third operand of `vfixupimm`/`vgetmant` may access memory (read); the second operand of `vfpclass` may access memory (read); the `k` destination and imm8 are written as `-`.

### D3 Generator, encoder, and disassembler unchanged

- The tuple `T4`/`T8`, `LIG`, `NDS`, `/r`, `+ib`, and type words `k`/`xmm/m32`/`xmm/m64` all already exist, so `tools/gen_insn_tables.py` is unchanged line-by-line.
- The disassembler shares the same data table (ADR-0053), so this batch does not change `src/lang_disasm.c`.
- Only regenerate `src/lang_insn_tables.h` (forms 2582 → **2588**, mnemonics 1290 → **1296**); `src/lang_cpu_tables.h` unchanged.

### D4 NASM omitted middle operand

- The three-operand shorthand of `vfixupimmss/sd` (`vfixupimmss xmm0, [rax+4], 3`) is accepted by NASM 3.02 and measures as equivalent to copying the destination into vvvv; tatum's existing rule (ADR-0074 D3, the omitted-middle expansion in `enc_insn_db`) catches it automatically, so no matcher change is needed.
- The three-operand shorthand of `vgetmantss/sd` is **rejected** by NASM 3.02, but the same generic rule makes tatum accept it. This is a superset of the existing rule (consistent for all `NDS` four-operand forms); this batch does not special-case or narrow it, only registers it as a known difference, and the matrix does not treat this syntax as a `same` case.

### D5 Existing defect correction (BUG-037)

- In `tools/insns.dat`, change the tuple of the `vrcp28sd` and `vrsqrt28sd` rows from `T4` → `T8`.
- Append BUG-037 to `.ai/bug-log.md` (symptom / trigger condition / root cause / fix / verification / lesson).
- Regression evidence: the matrix adds four `same` cases for `[rax+8]` and `[rax+64]` of `vrcp28sd`/`vrsqrt28sd`; unit tests pin `disp8=01/08`. Before the fix these four were red.

### D6 Acceptance criteria

- `nasm_syntax_matrix` adds about 18 cases (register, `disp8×4/8`, mask/zero-merge, high registers, `vfixupimmss/sd` three-operand shorthand, BUG-037 regression); every syntax NASM accepts is `same`.
- Unit tests cover the 6 rows of D1 and the four encodings of §1 byte-by-byte; negative cases: missing imm8, memory width not matching the form, `zmm` carrier used for scalar, `vfpclassss` destination written as xmm.
- Disassembler unit tests: rendering assertions and full-segment round-trip for the new encodings.
- Audit rerun `--check`: **counts unchanged** (both sides succeed 1019, candidates 259, undetermined 599). Reason: the audit template set is of the `zmm0, [eax], 1` kind, so the `k` destination of `vfpclassss/sd` and the imm8 shape of the three scalar groups are outside the template coverage; NASM fails on all templates, so they are recorded as "undetermined" regardless of whether tatum supports them. This batch's evidence comes from the matrix and unit tests.
- `check_insn_tables.py` passes; Debug/Release CTest all green, build with zero warnings.

### D7 Not done in this batch

- `vroundss/sd`: the VEX (AVX1) form of SSE4.1, belongs to another encoding-kind batch.
- `vcvtsd2usi`/`vcvtss2usi` and their truncating/`{sae}` variants: GPR destination + rounding control, different operand shape.
- The whole FMA3 family (`vfmadd*`/`vfmsub*`/`vfnmadd*`/`vfnmsub*` and `*sub` variants): a separate large batch.
- AVX10.2 BF16/FP16, AMX, Key Locker, AMD XOP/TBM, APX.
- Audit template extension (requires bumping `TEMPLATE_VERSION`, belongs to ADR-0115 criteria adjustment).

## 3. Alternatives and reasons for rejection

| Alternative | Reason for rejection |
| --- | --- |
| Reuse the packed `0F3A:26` for `vgetmantss/sd` | NASM and iced measure the scalar as `27`; reuse would assemble a different instruction (or be judged unknown), an outright wrong instruction rather than a byte deviation |
| Use `vzx` + `LIG` uniformly for all six rows | Scalar has only the `xmm` carrier; `vzx` would pull in 256/512-bit forms that do not exist in the SDM and conflict with the `xmm/m32`/`xmm/m64` width constraints |
| Also add `NDS` to `vfpclassss/sd` | The SDM has no vvvv source for this instruction; adding it would write the destination into vvvv of `k1, xmm2, 3`, producing bytes different from NASM |
| Use `T1` (the new word from TC-185) to unify all scalar | NASM measures element-byte compression (`T4`/`T8`); using `T1` would change `disp8` |
| Keep the `T4` of `vrcp28sd`/`vrsqrt28sd` as existing behavior | NASM and iced both measure `T8`; keeping it is a known byte difference, violating "the cross-check must be byte-identical" |
| Fill `vroundss/sd` in the same batch | The encoding kind is VEX (AVX1), with different criteria and tuple encoding; mixing batches would blur the boundary |
| Extend audit templates to cover scalar/k-destination shapes | Template changes require bumping `TEMPLATE_VERSION` and rerunning the full audit, belonging to ADR-0115 criteria adjustment and handled separately |
| Reject the three-operand shorthand for `vgetmantss` in the matcher | Violates INV-03; the behavior comes from the generic omission rule, and special-casing would introduce mnemonic-level branches |

## 4. Consequences

- The audit report's grouped counts stay unchanged this batch, and the 6 mnemonics including `vfixupimmss/sd` remain "undetermined"; this family's evidence exists only in the matrix and unit tests, so the audit dimension's persuasiveness is incomplete.
- The three-operand shorthand of `vgetmantss/sd` works under tatum but is rejected by NASM 3.02, a known superset; users migrating between the two assemblers may encounter source code that "tatum can assemble but NASM cannot".
- Fixing BUG-037 changes the bytes of the two existing `vrcp28sd`/`vrsqrt28sd` forms (`disp8` scale changes from 4 to 8); it is a visible change for users who generated object files with these two forms, but the original bytes did not match NASM/hardware semantics.

## 5. Review triggers

- After a NASM or iced-x86 upgrade, any byte, tuple, or W bit in the §1 table shows a difference.
- The audit `TEMPLATE_VERSION` is bumped, adding templates that cover `k` destination or scalar imm8 shapes.
- An SDM revision changes the scalar tuple or gating extension of `vfixupimm`/`vfpclass`/`vgetmant`.
- The AVX10/APX batch introduces similar scalar forms of 256-bit EVEX.
