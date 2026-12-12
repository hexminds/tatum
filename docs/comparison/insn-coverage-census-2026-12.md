---
title: Instruction Mnemonic Census (2026-12-02)
doc_id: COMPARE-INSN-CENSUS
version: 0.8
status: Archived
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: false
---

# Instruction Mnemonic Census: NASM 3.02 / MASM 14.52 vs tatum

> **This document is a read-only evidence snapshot, not an authoritative source for current behavior.** Behavior follows
> [`../syntax-v0.1.md`](../syntax-v0.1.md), `design-*.md`, the code and
> `tests/`; regression numbers are maintained only by [`../development-status.md`](../development-status.md).
> This document answers "what the 2026-12-02 census measured".
>
> Evidence timestamp: 2026-12-02. Under test: `build/bin/Release/tatum.exe`.
> Reproduction script: [`../../tools/probes/insn_census.py`](../../tools/probes/insn_census.py).

## 1. Summary of Conclusions

| Question | Conclusion |
| --- | --- |
| Is the 16/32/64-bit instruction set complete? | **Complete under the current three criteria; incomplete under a NASM full-mnemonic census.** Of the 615 NASM-only mnemonics, 246 are byte-identical, **363 can be assembled by NASM but not by tatum** (77 silently emit 0 bytes, 286 report `AS121`), and 6 miss every template (including 2 pseudo-instructions). |
| What is missing, mainly? | AVX-512's `vpcmp* imm`, `vptestm/n`, `vpermb/w/i2/t2`, `vblendm*`, `vpabsq`/`vpmin/max q`, the broadcast family; VEX-ified legacy SSE; four operand-less x87 instructions; `movntps/pd`; MPX, RTM, SGX/SEV/SVM, Cyrix, LWP, PadLock; FMA permutation aliases and data-width pseudo-instructions. |
| How does this relate to MASM? | MASM 14.52 accepts most of these encodings (`movntps/pd`, `vpcmpb`, `vpermb`, `vpabsq`, `vptestmb`, `vblendmps`, `vpandnd`, `serialize`, `xabort`, `encls`, `jmpabs`, etc.), so these are **gaps against NASM and MASM alike**. MASM's unique surface is instruction-level macros/pseudo-instructions, not encodings. |
| Why didn't the existing audit find this? | [`nasm-insn-coverage-audit-2026-11.md`](./nasm-insn-coverage-audit-2026-11.md) used fixed templates and tried only `bits 64`, so it could not reach masked destinations, pure-immediate forms or operand-less shapes; its **599 "undetermined"** rows are exactly where most of this batch's gaps were hiding. |

## 2. Criteria and Corpus

- Candidate universe: NASM 3.02 source `x86/insns.dat`, **1996 mnemonics**.
- tatum set: [`../../tools/insns.dat`](../../tools/insns.dat) after expanding `$group`, **1715 mnemonics**.
- Templates: operand-less, GPR8/16/32/64, MMX, XMM/YMM/ZMM, K, BND, TMM,
  segment/control/debug registers, explicit-width memory, immediates, `{k}`/`{z}`, broadcast,
  `xmm0, k1`, `k1, xmm0, xmm1, 1`, `$`, and so on.
- For each mnemonic take NASM's **first successful form** in `bits 16/32/64`, then run
  `tatum --syntax nasm -f bin` and **compare output byte by byte**.
- Read-only probe: no changes to the instruction tables, tests or product code. The script does not enter CTest.

## 3. Ledger (2026-12-02)

| Category | Count |
| --- | ---: |
| NASM-only mnemonics | 615 |
| tatum assembles **identical bytes** | 246 |
| tatum exits 0 but **emits 0 bytes** (`diff`) | 77 |
| tatum explicitly reports `AS121` (`reject`) | 286 |
| No template matched (`no_accept`) | 6 |
| **NASM assembles, tatum does not (`diff` + `reject`)** | **363** |

The 6 `no_accept` rows: `equ`, `incbin` (pseudo-instructions, supported by tatum through the preprocessor/data layer);
`rsldt`/`rsts`/`svldt`/`svts` (marked `NEVER` by NASM itself, and the local NASM rejects them too).

## 4. Gap Classification (363 rows)

| Category | Count | Representatives |
| --- | ---: | --- |
| FMA permutation/aliases | 80 | `vfmadd123ps`, `vfmadd312ps`, `vfmadd321ps`, the digitless `vfmaddps` (the digitless names are actually FMA4, see §4.1) |
| `vpcmp* imm` family | 76 | `vpcmpb k1,xmm0,xmm1,1`, `vpcmpequb`, `vpcmpgeuw` |
| AVX-512 test/permute/blend/min-max | 23 | `vptestmb`, `vpermb`, `vpermi2b`, `vblendmps`, `vpabsq`, `vshuff32x4`, `vpandnd` |
| Broadcast / masked broadcast | 14 | `vbroadcastf32x4`, `vbroadcasti64x4`, `vpbroadcastmb2q` |
| VEX-ified legacy SSE | 18 | `vblendps/pd`, `vdpps/dppd`, `vpextrb/w/d/q`, `vpinsrb/w/d/q`, `vpmovmskb`, `vphminposuw` |
| `vpblendm*` | 4 | `vpblendmb/md/mq/mw` |
| AVX512-FP16 / 4FMAPS / 4VNNIW | 10 | `vfcmaddcph/csh`, `vendscaleph/sh`, `v4fmaddps/ss`, `vp4dpwssd/s` |
| AMX transpose/complex | 10 | `t2rpntlvwz0rs`, `tconjtfp16`, `ttcmmimfp16ps` |
| MPX | 7 | `bndcl/bndcn/bndcu/bndldx/bndmk/bndmov/bndstx` |
| Cyrix EMMI/SMM | 19 | `paddsiw`, `pmachriw`, `rdsdc/svdc`, `rdshr/wrshr` |
| RTM/HLE | 3 | `xabort`, `xend`, `xtest` (`xbegin` is already counted under `reject`) |
| x87 operand-less / 287 | 10 | `fptan`, `ftst`, `fxam`, `fxtract`, `ffreep` |
| SSE non-temporal stores | 2 | `movntps`, `movntpd` |
| AMD LWP | 2 | `lwpins`, `lwpval` |
| Aliases / miscellany | 17 | `brkpt`, `int01/03`, `nop2`, `ud0/ud1/ud2a/b`, `jmpabs`, `vldqqu` (the base name is `vlddqu`, see §4.1) |
| Data-width pseudo-instructions | 4 | `reso/rest/resy/resz` (registered unimplemented by [ADR-0078](../adr/0078-cond-misc-directives.md)) |
| System/virtualization/SGX/SEV/PadLock/other | 64 | `invpcid`, `invlpga`, `vmrun/vmload/vmsave/vmmcall`, `encls/enclu/enclv`, `serialize`, `wbnoinvd`, `clzero`, `rdpru`, `mwaitx`, `rmpadjust`, `pvalidate` |

## 4.1 Alias/Mapping Errata from Evidence (2026-12-03)

This report is a mnemonic-level snapshot: its category names only say "which names are missing" and **define no alias mapping**. While implementing TC-278 each candidate was looked up in NASM's `x86/insns.dat` and measured byte by byte, correcting three points:

| Original TC-278 card inference | Measured | Evidence |
| --- | --- | --- |
| `vldqqu` → `vmovdqu` | `vldqqu` → `vlddqu` | NASM encodes it as `F2 0F F0` (the 256-bit form of VLDDQU); `vmovdqu` is `F3 0F 6F` |
| The digitless `vfmaddps` etc. are aliases of 132/213/231 | They are AMD FMA4 | 4 operands, VEX map3 + `/is4`; `vfmaddps xmm0,xmm1,xmm2` → `C4 E3 79 68 C1 20` |
| `123/312/321` require operand reordering | Pure renaming, no reordering | `vfmadd312ps` and `vfmadd132ps` both encode as `C4 E2 71 98 C2` |

**Rule**: an alias/mapping must cite the NASM data row (operand signature + encoding fields + operand count) and must not be inferred from the name; a census report's category names cannot be used directly as a plan.

### 4.2 Follow-up Re-runs (2026-12-03)

TC-273 turned the 77 silent-0-byte cases into `AS121`; TC-274 and TC-278 together converted about 94 mnemonics to byte-identical. Re-running the same script with the current binary (`--only-missing`): of the 590 awaiting census, **316 same / 268 reject / 6 no_accept**, plus a width-level `66` prefix byte difference for `SMSW`. The TC-275 re-run (2026-12-03, binary containing 55 new data rows) brought it down to **515: 383 same / 125 reject / 1 diff / 6 no_accept**; the 64 predicate aliases fronted by this card are already `same`, and the 55 data-row mnemonics no longer appear in the gap corpus because they are now in the instruction table. The TC-276 re-run (`--only-missing`, binary containing 26 new rows) brought it to **492: 383 same / 102 reject / 1 diff / 6 no_accept**, with all 23 of this card's mnemonics `same`. The TC-277 re-run (`--only-missing`, binary containing 22 new rows) brought it to **473: 383 same / 83 reject / 1 diff / 6 no_accept**; all 21 rows in the supported family are `same` (`rdpru` is absent from the corpus because NASM 3.02 does not recognize it, and `monitorx` goes through a macro and does not enter the corpus), while non-target families stay `reject` per ADR-0202. The TC-282 re-run (`--only-missing`, binary containing 16 new rows) brought it to **462: 383 same / 72 reject / 1 diff / 6 no_accept**, with all 11 of this card's mnemonics `same`. Gap classification and hand-off are in §4 and §11.

## 5. The Most Serious Class: Silent 0-Byte Output (77 rows)

`--syntax nasm` treats an unrecognized **operand-less** mnemonic as a label: exit code 0, but no bytes
emitted. The same source reports `AS121` normally on the `lang` front end. This means a source file
"assembles successfully" while the instruction is dropped.

| Source | NASM bytes | tatum |
| --- | --- | --- |
| `fptan` | `D9 F2` | empty |
| `ftst` | `D9 E4` | empty |
| `fxam` | `D9 E5` | empty |
| `fxtract` | `D9 F4` | empty |
| `encls` | `0F 01 CF` | empty |
| `vmrun` | `0F 01 D8` | empty |
| `serialize` | `0F 01 E8` | empty |
| `xtest` | `0F 01 D6` | empty |
| `xend` | `0F 01 D5` | empty |
| `wbnoinvd` | `F3 0F 09` | empty |

The 77 cluster in: x87 operand-less/287, system/virtualization/SGX/SEV/PadLock, RTM,
Cyrix, VIA PadLock, the `loadall` family, `ud0/ud1`, and aliases (`brkpt`, `int01/03`,
`nop2`). The full list is in the script's `diff` section.

## 6. Viewed by 16 / 32 / 64 Bits

| Mode | Assessment |
| --- | --- |
| 16-bit | Basic integers, strings, segment registers and addressing are complete; gaps are `salc`, `loadall/loadall286`, the four operand-less x87 instructions, and Cyrix. **No missing 16-bit-specific encodings/prefixes were found.** |
| 32-bit | Beyond the common gaps, mainly MPX, Cyrix EMMI, `salc`, `ud0/ud1` and system/VM instructions. **No gaps in address size or 32-bit encodings themselves.** |
| 64-bit | Most gaps: several whole AVX-512 families, VEX-ified legacy SSE, APX `jmpabs`, RTM, SGX/SEV/SVM, system instructions. |

Conclusion: **no gaps were found in the mode engine** — `bits`, `0x66/0x67`, REX2, EVEX and the like —
what is missing is mnemonic/encoding-family coverage.

## 7. Sampled Cross-Check against MASM 14.52

Testing the same statements with `ml64 14.52.37025`, those MASM **accepts** while tatum rejects include:

`movntps/pd`, `vpcmpb`, `vpermb`, `vpermi2b`, `vpabsq`, `vptestmb`,
`vblendmps`, `vshuff32x4`, `vpandnd`, `vpmovmskb`, `vphminposuw`,
`vpextrb`, `serialize`, `wbnoinvd`, `xabort`, `xtest`, `vfcmaddcph`,
`jmpabs`, `bndcl`, `lwpins`, `clzero`, `rdpru`, `encls`.

So these are not "NASM dialect preferences" but feature gaps against both mainstream assemblers.
MASM's unique surface is `PROC`/`STRUCT`/`INVOKE`/`ASSUME`/`TYPEDEF` and similar
macros and pseudo-instructions, not instruction encodings; tatum positions itself as NASM dialect + its own `lang`,
with no promise of MASM syntax.

## 8. Relationship to the Existing Audits

- The 10 candidates in [`nasm-insn-coverage-audit-2026-11.md`](./nasm-insn-coverage-audit-2026-11.md)
  still stand; this report does not overturn it, it merely turns a batch of the 599 "undetermined"
  rows into decidable items.
- The "complete under the current three criteria" claim in
  [`instruction-coverage-probe-2026-11.md`](./instruction-coverage-probe-2026-11.md)
  still stands; this report states that conclusion's **criteria boundary** and it must not be extrapolated to "full NASM mnemonic coverage".
- The numbers here and the regression numbers in `development-status.md` are different scopes and
  must not overwrite each other.

## 9. Reproduction

```sh
python tools/probes/insn_census.py --only-missing \
  --nasm "$LOCALAPPDATA/Programs/NASM/nasm.exe" \
  --insns "$HOME/github/netwide-assembler/nasm/x86/insns.dat" \
  --tatum build/bin/Release/tatum.exe
```

The script outputs four groups — `same` / `diff` / `reject` / `no_accept` — with the source under test and diagnostics;
JSON lands in `temp/probes/insn_census.json`. It must be re-run after a template or NASM version change; the numbers here
track the script output (the report keeps only one snapshot).

## 10. Scope Boundaries

- This is a **mnemonic-level** census: each mnemonic contributes only one representative form per bit width; a mnemonic
  may be "partially usable", and this document records `same` when "at least one form is byte-identical".
- `reject` only means tatum reports `AS121`; it makes no judgment about whether the instruction deserves support.
  Whether to implement it or declare it a non-target is decided by task cards/ADRs.
- Registered deliberate deviations ([ADR-0074](../adr/0074-nasm-syntax-mode.md) §4.2,
  [ADR-0078](../adr/0078-cond-misc-directives.md)) are not rewritten by this document.
- This report modifies no product code, instruction table, test or generated artifact.

## 11. Where the Conclusions Went

| Conclusion | Carried by |
| --- | --- |
| Silent 0-byte output | TC-273 |
| x87 / SSE / VEX standard gaps | TC-274 |
| AVX-512 common families | TC-275 (L2, needs an ADR) |
| FP16/4FMAPS/4VNNIW/AMX transpose + APX `jmpabs` | TC-276 completed (ADR-0201) |
| System/virtualization/vendor extensions | TC-277 completed (ADR-0202: 21 supported, the rest non-target) |
| Census residual VEX blend / 3DNow / x87 / AVX512BMM | TC-282 completed |
| FMA aliases and miscellany aliases | TC-278 |
| Data-width pseudo-instructions | TC-279 (L2, carries ADR-0078) |
