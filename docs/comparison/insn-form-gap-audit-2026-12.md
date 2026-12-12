---
title: Form-Level Gap Audit (2026-12-03)
doc_id: COMPARE-INSN-FORM-GAP
version: 0.11
status: Archived
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: false
---

# Form-Level Gap Audit: Each NASM Operand Signature vs tatum

> **This document is a read-only evidence snapshot, not an authoritative source for current behavior.** Behavior follows
> [`../syntax-v0.1.md`](../syntax-v0.1.md), `design-*.md`, the code and
> `tests/`. This document answers "what the 2026-12-03 form-level audit measured".
>
> Evidence timestamp: 2026-12-03. Under test: `build/bin/Release/tatum.exe`.
> Reproduction script: [`../../tools/probes/insn_form_census.py`](../../tools/probes/insn_form_census.py).

## 1. Summary of Conclusions (Closed Out 2026-12-03)

> This audit was closed out by TC-291: of the 337 candidate gaps, every real gap has been filled, and the
> remaining 86 `gap_reject` rows were confirmed by three-way evidence to be NASM permissiveness, **with no open items**.
> The table below keeps the initial-run (earlier on 2026-12-03) conclusions as historical evidence; current numbers are in §11.

| Question | Initial conclusion (TC-283) | Closing conclusion (TC-291) |
| --- | --- | --- |
| Is every NASM form of a supported mnemonic covered? | **No.** 4063 signatures generate 11374 variants: 10503 byte-identical, 337 rejected by tatum, 50 with different bytes; plus 156 where NASM itself rejects the generated source and 11 signatures that cannot be mapped (undetermined bucket). | All real gaps filled: same **10784**, reject **86**, diff 20, nasm_fail 156. All 86 are NASM permissiveness, **with no real gaps**. |
| What is missing, mainly? | MMX forms (19 mnemonics / 73 rows), x87 explicit operands, implicit-`xmm0` aliases, VEX/AVX2 forms and widths, a few AVX-512 variants, APX ND and MSR imm32. | Filled in batches by TC-284…TC-288, TC-290 and TC-291; per-batch numbers in §11 and `../development-log.md`. |
| Which are not gaps? | NASM permissive/extended spellings and encoding-optimization differences. | The 86 NASM-permissive rows (including the 21 AMX 32-bit rows / BUG-054, `pop cs`, and relaxed r64/r8/r16 source widths) and the 20 diff rows (optimization differences) are all left unfixed, per ADR-0123/0204/0206. |
| How does this relate to the mnemonic-level census? | The mnemonic-level census records `same` when "at least one form matches"; this audit shows there can still be form-level gaps under `same` — the two are different scopes and do not cover each other. | The scope difference still holds; this audit's remaining 86 are no longer open items. |

## 2. Criteria and Corpus

- Input: lines in NASM 3.02 `x86/insns.dat` whose **mnemonic already appears** in
  [`../../tools/insns.dat`](../../tools/insns.dat), **4063 signatures** in total.
- Generation: each signature maps to concrete registers/memory/immediates; `rm`/`xmmrm` classes also generate
  register and memory variants, `*`-marked optional sources additionally generate omitted variants; decorators
  (`|mask`/`|z`/`|b32`/`|sae`/`|er`/`|to`) are stripped and an undecorated source is generated.
- Bit width: one pass each for `bits 64` and `bits 32` by default; signatures containing a 64-bit GPR token or an
  **EVEX encoding** run only under `bits 64` (this repository restricts EVEX to long mode, and
  `bits 32` reports `AS234`).
- Exclusions: direct branches (`jmp`/`jcc`/`call`/`loop*`) are covered by the existing cross-check cases;
  `meta`/pseudo-instructions are not in the corpus.
- Decision: assemble once with NASM and once with tatum, then compare byte by byte; a tatum rejection or differing bytes is a
  candidate gap. Byte differences must then be adjudicated per bit width by decoding with iced-x86.

## 3. Ledger (2026-12-03)

| Category | Count |
| --- | ---: |
| Signatures generated | 4063 |
| Concrete variants (signature × variant × bit width) | 11374 |
| Byte-identical `same` | 10503 |
| Rejected by tatum `gap_reject` | 337 |
| Both pass but bytes differ `gap_diff` | 50 |
| Generated source rejected by NASM (undetermined) | 156 |
| Signature cannot be mapped (undetermined) | 11 |

This audit's "gaps" are **candidates** and do not all need fixing: whether to support them is decided by task cards / ADRs.

## 4. Candidate Gap Classification

### 4.1 Real Gaps (a separate card is recommended)

| Family | Evidence | Count | Note |
| --- | --- | ---: | --- |
| MMX forms missing | `AS108`, source contains `mm0/mm1` | 73 rows / 19 mnemonics | `paddq`/`psubq`/`pabsb/d/w`/`pshufb`/`palignr`/`phadd*`/`phsub*`/`pmaddubsw`/`pmulhrsw`/`psign*` have only `xmm` rows; NASM also has `mmxreg,mmxrm` |
| x87 explicit operands | `AS081` | about 40 rows / 16 mnemonics | `fxch st0,st1`, `fcom st0,st1`, `fucom`, `fcomp`, `fcmovb`…`fcmovu`; tatum accepts only the operand-less form |
| Implicit-`xmm0` three-operand aliases | `AS081` | 16 rows / 4 mnemonics | `blendvps/pd xmm,mem,xmm0`, `pblendvb`, `sha256rnds2`; NASM allows writing the implicit `xmm0` explicitly |
| System instructions with explicit operands | `AS081` | 6 rows | `mwait eax,ecx`, `mwaitx`, `tpause`, `umwait`; NASM accepts explicit register spellings, tatum accepts only the operand-less form |
| XOP optional-source three-operand | `AS081` | about 30 rows | The `xmmreg,xmmreg*,xmmrm` forms of `vfrcz*`, `vphadd*`, `vphsub*`; tatum accepts only two operands |
| AVX2 VEX forms missing | `gap_diff` / `AS234` | `vpsllvq`, `vpsrlvq` 18 each | tatum has EVEX rows only; NASM's AVX2 VEX form encodes as `C4 E2 F9 47 …` |
| VEX memory width type error | `gap_diff` / `AS235` | 8 rows | The `ymm` rows of `vpmovsxbd/bq/wq` and `vpmovzxbd/bq/wq` declare the source as `xmm/m128`, whereas NASM's VEX form is `m64`, so tatum ends up on EVEX |
| AVX-512 variable shifts | `AS096` | 9 rows | `vpslld/vpsllq/vpsrld/vpsrlq/vpsrad/vpsraq zmm,zmm,xmm/m128` (the non-immediate form) |
| AVX-512 SM4 zmm | `AS118` | 4 rows | The zmm forms of `vsm4key4`/`vsm4rnds4` |
| `vcmpph` memory source | `AS109` | 3 rows | `vcmpph k, [mem], imm`; tatum's row accepts registers only |
| `vldmxcsr`/`vstmxcsr` explicit width | `AS120` | 4 rows | `vldmxcsr dword [rax]`; the `m` type does not accept an explicit `dword` |

### 4.2 NASM-Side Problems (tatum is not changed)

| Symptom | Evidence | Judgment |
| --- | --- | --- |
| 32-bit mode accepts 64-bit GPRs | `AS234` 35 rows (`vpinsrq`, AMX `t2rpntlvwz0`, etc.) | NASM permissiveness; tatum's `AS234` is correct. Of these, the 21 AMX rows were confirmed in a 2026-12-03 read-only review as NASM 3.02 data tables missing the `LONG` marker (BUG-054): the SDM's `64/32 bit Mode Support` is `V/N.E.`, XED marks the whole family `mode64`, and the `LONG`-marked `tdpbssd` in the same NASM family is correctly rejected in 32-bit mode; the judgment stands and no support is added |
| r64 forms of `movd`/`vmovmskpd`/`extractps` | `AS105`, `MOVD`/`MOVMSKPD`/`EXTRACTPS` | NASM's `o64` extension; `movd r64` is equivalent to `movq` |
| `pinsrw`/`pextrw`/`vpinsrb` accept 8/16-bit GPRs | `AS105` | NASM does not validate the source register width |
| `crc32 rax, r/m8` omits `REX.W` | `gap_diff` 4 rows | iced: NASM `F2 0F 38 F0` = `crc32 eax,bl`, tatum `F2 48 …` = `crc32 rax,bl`; tatum is correct |
| `pop cs` | `AS105` | NASM accepts the 8086 shape; out of scope |
| `bswap ax` | `AS105` | Already registered in ADR-0074 §4.2 (deliberate deviation) |

### 4.3 Encoding-Optimization / Form-Selection Differences (pending judgment, not necessarily bugs)

| Symptom | Evidence | Note |
| --- | --- | --- |
| `movsx ax,al`→`66 98`, `movsx eax,ax`→`98`, `movsx rax,eax`→`48 98` | `MOVSX`/`MOVSXD` 6 rows | NASM optimizes to `cbw`/`cwde`/`cdqe`; tatum emits the canonical `0F BE/BF/63`, semantically identical |
| `xchg eax,eax`→`87 C0` vs `90` | 1 row | tatum picks `nop`, NASM picks `xchg` |
| `popcnt ax,bx`→`66 F3` vs `F3 66` | 4 rows | Mandatory prefix order differs; decoding is identical |
| AVX-VNNI/VCVTSI2S*: NASM picks EVEX, tatum picks VEX | about 30 rows | Both encodings are valid; whether to unify depends on the optimization policy |
| `vcvtqq2ps xmm,[mem]` bare memory takes LL=1 vs LL=0 | 4 rows | Bare-memory width ambiguity; an explicit width word removes it |
| EVEX/VEX form selection for `vpdpbusd` and similar | dozens of rows | Same origin as the previous row |

## 5. Undetermined Bucket

| Reason | Count |
| --- | ---: |
| Signature cannot be mapped: `reg64:reg64` 8, `reg_treg` 2, `rm_sel` 1 | 11 |
| Generated source rejected by NASM (mostly signatures needing an explicit width word, special registers or labels) | 156 |

The undetermined bucket counts as neither "covered" nor "gap"; it can shrink later by extending the mapping.

## 6. Where the Conclusions Went

| Conclusion | Recommended carrier |
| --- | --- |
| MMX forms missing (19 mnemonics / 73 rows) | TC-284 |
| x87 explicit operands + XOP optional-source three-operand | TC-285 |
| Implicit `xmm0` aliases, the `mwait` family's explicit operands | TC-285 (same-family cleanup) |
| AVX2 VEX forms missing, `vpmovsx*` VEX width type | TC-286 |
| AVX-512 variable shifts/SM4/`vcmpph` memory source/`vldmxcsr` explicit width | TC-287 |
| NASM-side problems and optimization differences | Don't change tatum; register a `diff` label in the matrix when needed |

## 7. Reproduction

```sh
python tools/probes/insn_form_census.py \
  --nasm "$LOCALAPPDATA/Programs/NASM/nasm.exe" \
  --insns "$HOME/github/netwide-assembler/nasm/x86/insns.dat" \
  --tatum build/bin/Release/tatum.exe --jobs 24
```

JSON lands in `temp/probes/insn_form_census.json`. The script does not enter CTest; it must be re-run after a NASM
version or mapping-table change, and the numbers here track the script output (the report keeps only
one snapshot).

## 8. Scope Boundaries

- Each signature generates only one set of representative operands; value ranges, broadcast/mask decorators
  and register numbers within a signature are not exhaustively enumerated.
- `gap_diff` only says the two sides chose different encodings; it does not directly say who is wrong. Adjudication requires
  iced-x86 and the SDM.
- This report modifies no product code, instruction table, test or generated artifact.

## 9. Follow-up Re-run (TC-284)

After TC-284 filled in the MMX forms of 18 mnemonics, re-running the same script gave: same 10503→10575,
reject 337→265. Of the 73 MMX-related rows, 72 turned `same`; the `rm64` row of `MOVD` is
still rejected, which is NASM's `o64` extension (§4.2) and does not count as a gap. The MMX carrier in §6
is done; the other carriers are unchanged.

## 10. Follow-up Re-run (TC-285…TC-287)

After TC-285…TC-287 completed x87 explicit operands, XOP omitted sources, AVX2 VEX and the
remaining AVX-512 forms, re-running the same script gave: same 10575→10683, reject 265→187,
diff 50→20. Differences from §4.1:

- "XOP optional-source three-operand" is actually **VEX/AVX2's omitted middle source**
  (`xmmreg*`): tatum's NASM-dialect central rules can already expand
  the two-operand spellings of `vphadd*`/`vphsub*`; the omitted source of `vfrcz*` is a one-operand
  form (source and destination are the same register), and this batch filled it in with data rows, byte-identical to NASM.
- The explicit-register and implicit-`xmm0` aliases of `mwait`/`mwaitx`/`tpause`/`umwait`
  were not done: FIXED forms accept only `void` or a single fixed register, and the fixed
  `ecx`/`edx`/`xmm0` type words and the multi-operand FIXED mechanism both do not exist;
  recorded as a separate later card, not expanded in this batch.
- The remaining `MWAIT`, `PBLENDVB`, `SHA256RNDS2`, `MOVD` and similar rejects agree with
  the NASM-side/optimization differences in §4.2/§4.3 and are not part of this batch.

## 11. After TC-288 (Remaining reject Classification, corrected by TC-290)

After TC-288 fixed XOP long-form omitted sources, VEX-256/EVEX-256 insert/extract,
scalar `vmov*`/`vcmp*`/`vrcp*` three-operand and 32-bit system forms: same
10683→10753, reject 187→117, diff still 20.

TC-290 corrected this section's classification per ADR-0204: it previously read "64 permissive + 24 non-target
+ 29 later cards", but §4.2 had already judged AMX's 32-bit `AS234` and `pop cs` to be
NASM permissiveness / out of scope, so they cannot also be counted as later cards; and `pop cs` was written into the permissive
list yet not counted among those 64. Measured, the 117 rows should be classified per §4.2 as:

- **NASM permissive aliases (86 rows)**: the original 64 (`bswap ax`,
  the 8/16/64-bit GPR forms of `pextrw/pinsrw` and `vpextr*/vpinsr*`,
  `movd mm,r64`, the r64 forms of `movmskps/pd`/`vpmovmskb`,
  the reg8/16/64 forms of `vpbroadcastb/w`, the r64 forms of `extractps`/`vextractps`),
  plus the 21 AMX 32-bit `AS234` rows (`t2rpntlvwz*`/`tt*`/`td*`/
  `tconj*`/`tmmultf32ps`) and 1 `pop cs` row. Per ADR-0123 and §4.2
  they do not count as gaps in this repository.
- **Previously declared non-target (24 rows, since filled by TC-291)**: implicit-`xmm0` aliases
  (`blendvps/pd`, `pblendvb`, `sha256rnds2`) and the explicit registers of `mwait/mwaitx/
  tpause/umwait`. ADR-0206 measured that the explicit and implicit spellings are byte-identical
  (`blendvpd xmm0,xmm1,xmm0` = `66 0F 38 15 C1`,
  `mwait eax,ecx` = `0F 01 C9`), so adding 8 data rows (`ASMONLY`) suffices with no
  change to the encoding path; `K_FIXVEC` and the fixed `ecx`/`edx` type words extend the existing
  `K_FIXREG` pattern.
- **Separate later cards (7 rows, since filled by TC-290)**: 4 ND aliases for APX `push/pushp/
  pop/popp reg64,reg64`, and 3 imm32 forms for `rdmsr/urdmsr/uwrmsr`
  (VEX MAP7, ADR-0205).

After TC-290 landed, re-running gave: same 10760, reject **110**, diff 20;
110 = 86 permissive + 24 non-target, with no remaining real gaps.

After TC-291 landed, re-running gave: same 10784, reject **86**, diff 20;
all 86 are the NASM permissive aliases of §4.2 (including the 21 AMX 32-bit rows and `pop cs`),
**the 24 non-target rows are at zero, with no remaining real gaps**. Implementing the AMX 32-bit rows would require an
ADR first to revise §4.2; the other 86 are not fixed per ADR-0123/0204.

The 20 diff rows are still §4.3's optimization / NASM defects: the equivalent short
encodings of `movsx/movsxd`, `popcnt` prefix order, `xchg eax,eax`, and the LL form selection of
`vcvtqq2ps/vcvtuqq2ps`; the missing REX.W in `crc32 rax,*` and the wrong opcode (`57`, which iced decodes as `(bad)`)
used by the two-operand omitted source of `vmaxsh` are in `../external-tools/nasm-bugs.md`
BUG-015/BUG-053, and this repository's bytes are correct per the SDM.
