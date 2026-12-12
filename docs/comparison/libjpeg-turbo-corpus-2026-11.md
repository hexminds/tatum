---
title: "libjpeg-turbo NASM Corpus Measurement: End-to-End Verification of 37k Lines in 32/64-bit Modes"
doc_id: REPORT-LJT-CORPUS
version: 0.8
status: Archived
owner: funnyddq
last_reviewed: 2026-12-12
source_of_truth: false
---

# libjpeg-turbo NASM Corpus Measurement (2026-11)

> **This document is a one-off measurement report, not an authoritative source for behavior.** Preprocessor semantics follow [`../keywords.md`](../keywords.md), [`../macro-system.md`](../macro-system.md) and [`../language-specification.md`](../language-specification.md); encoding rules follow [`../syntax-v0.1.md`](../syntax-v0.1.md) and [`../design-insn-tables.md`](../design-insn-tables.md). Regression numbers have their single source in [`../development-status.md`](../development-status.md); the numbers here are **single measurements** on a different scope, and the two must not overwrite each other.
>
> The corpus is at [`../../tests/corpus/libjpeg-turbo-simd/`](../../tests/corpus/libjpeg-turbo-simd/UPSTREAM.md) (a verbatim upstream copy, zlib License; version and content-tree hash in its `UPSTREAM.md`), and the scripts are in [`../../tools/e2e/`](../../tools/e2e/); neither **enters CTest** (the criteria depend on an external NASM and real executables).

## 1. Conclusions

End-to-end verification with libjpeg-turbo's SIMD assembly (32-bit `simd/i386` and 64-bit `simd/x86_64`, 91 files / 36,881 lines of NASM source in total):

| Criterion | Result |
| --- | --- |
| Corpus fed **as-is** (after ADR-0040 landed) | **71 / 71**, allocatable sections byte-identical, 348,544 bytes cumulative, zero warnings |
| 32-bit (`elf32`) | 44 / 44, 16,747 source lines, 57,348 lines after expansion |
| 64-bit (`elf64`) | 27 / 27, 9,494 source lines, 36,939 lines after expansion |
| Before the fix (historical) | 0 / 71: all 71 files blocked by the same syntax gap |

That is: **the preprocessing chain has no semantic errors on real code**. In the first measurement the only blocker was one NASM 3.x spelling — the `.nolist` qualifier after a `%macro` / `%imacro` parameter count (`error: unexpected token after parameter count`) — plus two classes of pure-noise warnings. Those three items were fixed by ADR-0040 / TC-041, and with **not one character of the corpus changed** the result is 71/71 byte-aligned (94,287 expanded lines, with `%if`/`%rep`/`times`/`equ`/nested `%include` all exercised).

There was also one **non-canonical encoding** (`vmovq`; semantics proven identical by executing on real hardware, see §6.3), fixed by TC-044 / ADR-0042 (§6.4) — the per-instruction `bytes_diff` is now 0.

## 2. The Corpus: Why This One

`libjpeg-turbo`'s `simd/` is one of the few public NASM projects meeting every condition at once:

| Condition | How this corpus satisfies it |
| --- | --- |
| Really written for NASM | The file headers state `should be assembled with NASM (Netwide Assembler) or Yasm`; no cpp or custom preprocessor |
| Both 32- and 64-bit | One set each in `simd/i386/` (56 `.asm` files, 44 of them independently assemblable) and `simd/x86_64/` (35 files, 27 independently assemblable); the same algorithms in two implementations sharing the macro layer |
| Over ten thousand lines | 36,881 lines (32-bit 22,989 / 64-bit 13,892), 94,287 lines after expansion |
| The macro system is stressed | `jsimdext.inc` uses `%imacro`/`%define`/`%if`/`%ifdef`/`%include`/`times`/`equ`/`%undef` throughout, plus nested includes and "the same macro name choosing one of two definitions by bit width" |
| Output is cross-checkable | Assembles to `elf32`/`elf64` object files, comparable section by section with NASM's own output |

Version and provenance:

| Item | Value |
| --- | --- |
| Repository | `https://github.com/libjpeg-turbo/libjpeg-turbo` |
| Commit | `ab2cb1a978682036a203e8d0745db39747e15eca` (2026-11-16) |
| License | The SIMD assembly is explicitly under the **zlib License** (`LICENSE.md` §Component Licenses), redistributable as-is |
| Committed location | `tests/corpus/libjpeg-turbo-simd/` (only `simd/{i386,x86_64,nasm,common}`, 98 files / 1,449,400 bytes) |
| Bit-width switch | 64-bit activates the `%ifdef __x86_64__` branch of `jsimdext.inc` via `-D__x86_64__`; 32-bit uses `-D__i386__` |

**Only 71 of the 91 files assemble standalone**: the other 20 are fragments such as `jc*ext-*.asm` / `jd*ext-*.asm` that exist only to be `%include`d, and assembling them alone reports `symbol 'RGB_RED' not defined before use` (NASM reports the same error). Their content is **already counted** in the 94,287 expanded lines when included by their parent files; they are not skipped.

## 3. Method

Each file goes through three steps, with the criterion resting on **bytes** rather than text:

```
baseline  nasm -f elf32|elf64 -I simd/nasm -I simd/<bits> -D__<bits>__ src -o ref.o
under test  tatum --frontend=preproc  the same -I/-D                   src -o pp.asm
cross     nasm -f elf32|elf64                                         pp.asm -o tat.o
criterion  ref.o and tat.o have identical bytes in every SHF_ALLOC PROGBITS section
```

Three design choices:

- **Compare bytes, not text.** Preprocessor output may differ in whitespace and comments ([`../language-specification.md`](../language-specification.md) §3 states "unmodified lines are output verbatim", and only macro-rewritten lines are re-rendered); textual comparison yields many false positives. Assembling both sides into object files with the same NASM version reduces the difference to semantic difference.
- **Compare allocatable sections only.** Symbol tables, section-header order and relocation entries are produced by NASM and are irrelevant to whether preprocessing is equivalent; a whole-file `cmp` would count NASM's own timestamp-like differences as defects.
- **Count only files NASM itself can assemble.** Fragments that fail at baseline are not Tatum's problem.

## 4. Result A: End-to-End Preprocessing

### 4.1 Before the Fix: 0 / 71 (Historical)

Before ADR-0040, all 71 files stopped at the same line:

```
simd/nasm/jsimdext.inc:342: error: unexpected token after parameter count in %imacro
```

`jsimdext.inc` has 9 `%macro` / `%imacro` definitions carrying a `.nolist` qualifier:

```nasm
%imacro ALIGNZ 1.nolist
    align       %1, db 0
%endmacro
```

`.nolist` is NASM 3.x's modifier meaning "do not write this macro's expansion into the listing", and it may follow the parameter count directly (it may also follow a range, before the default value: `%imacro ALIGNX 1-2.nolist 0xFFFF`). Tatum's parser stopped right there, so not one line of the whole corpus came out — **0 / 71 is not 71 distinct problems but one problem reproduced 71 times**.

### 4.2 After the Gap Was Fixed: 71 / 71

Before ADR-0040, the 9 `.nolist` occurrences in `jsimdext.inc` had to be deleted first (leaving every other byte untouched, done with [`../../tools/e2e/patch_nolist.py`](../../tools/e2e/patch_nolist.py)) to measure the table below. After ADR-0040 landed **that variant is no longer needed**, and the as-is corpus gives the same result:

| Bit width | Files | Source lines | Expanded lines | Allocatable section bytes | Result |
| --- | --- | --- | --- | --- | --- |
| 32-bit `elf32` | 44 | 16,747 | 57,348 | 171,360 | 44 / 44 identical |
| 64-bit `elf64` | 27 | 9,494 | 36,939 | 177,184 | 27 / 27 identical |
| Total | 71 | 26,241 | 94,287 | 348,544 | 71 / 71 identical |

Constructs covered (all from real code, not constructed cases):

- `%imacro` with default values and ranges: `%imacro ALIGNX 1-2 0xFFFF`
- `%if` nested inside `%if`, branching per parameter on `%1 > N` (`COLLECT_ARGS`)
- `%define` with parameters, the same macro name repeatedly `%undef`'d and redefined (`jccolor-sse2.asm` has 6 `%undef RGB_RED` plus 7 repeated `%include`s of the same fragment)
- `times N dw ...` data expansion, `equ` constants participating in shift and multiply-add expressions
- Nested `%include` (main file → `jsimdext.inc` → `jdct.inc`/`jcolsamp.inc`)

## 5. Gaps Exposed by Result A

### 5.1 P1 (Blocking, **fixed**): `.nolist` After the `%macro` / `%imacro` Parameter Count

| Item | Content |
| --- | --- |
| Symptom | `%macro foo 1.nolist` and `%imacro bar 1.nolist` both report `unexpected token after parameter count in %macro` / `… in %imacro` |
| NASM behavior | Allowed; `.nolist` only affects listing output, not expansion |
| Impact | As soon as any include layer uses it, the whole translation unit produces not one line of output |
| Criterion | Consistent with this project's other handling of "listing/diagnostic modifiers do not change semantics": accept and **ignore** (Tatum produces no listing, so `.nolist` has no corresponding semantics) |
| Status | **Fixed** (TC-041 / ADR-0040 D1): a `.nolist` immediately after the parameter count or the `MIN-MAX` range is removed from the token stream, case-insensitively; a misplaced or misspelled one still errors |

Reproduction before the fix (two lines suffice, no corpus needed; it now exits 0):

```nasm
%macro foo 1.nolist
db %1
%endmacro
foo 1
```

`tatum --no-config -o out.txt q.asm` → `error: unexpected token after
parameter count in %macro`.

### 5.2 P3 (Noise, **fixed**): Two Spellings NASM Does Not Warn About but Tatum Did

| Spelling | Tatum | NASM 3.02 | Occurrences |
| --- | --- | --- | --- |
| `%undef PIC` (`PIC` was never defined) | `warning: macro 'PIC' is not defined` | silent | 71 / 71 files, once per file |
| `%define mmA xmm0` redefining a macro of the same name | `warning: macro 'mmA' redefined` | silent | 35 times |

`%undef PIC` at `jsimdext.inc:268` is standard practice ("ensure it is undefined first, then `%ifdef PIC`"), and `jcolsamp.inc`'s repeated redefinition of `mmA` is deliberate too (a different register alias each time). Neither changes the output, but they would wedge a real project whose build treats warnings as failures, and 71×N noise lines bury the real errors.

**Fixed** (TC-041 / ADR-0040 D2, D3): single-line macro redefinition and `%undef` of an undefined macro became silent, while multi-line macro redefinition still warns (as NASM does). After the fix this corpus produces **0** warnings.

## 6. Result B: Instruction-Mix Cross-Check (Derived Probe)

§4 only verifies "is the text transformation equivalent". Instruction-encoding correctness gets a separate probe: the 94,287 expanded lines are extracted line by line, deduplicated, and only lines **not depending on external symbols** are kept (operands contain no identifiers besides registers and width words); each is assembled once under `bits 32` and once under `bits 64`.

| Item | Value |
| --- | --- |
| Instruction lines extracted | 39,138 |
| Distinct forms after deduplication | 5,551 |
| Skipped for depending on `equ`/external symbols | 6,726 (cannot be assembled outside their context) |

### 6.1 Distribution

| Criterion | bits 32 | bits 64 |
| --- | --- | --- |
| Byte-identical | 3,529 (63.6%) | 4,386 (79.0%) |
| **Bytes differ** | 10 (0.2%) | 20 (0.4%) |
| tatum rejects | 752 (13.5%) | 1,128 (20.3%) |
| Illegal at this bit width anyway (NASM rejects too) | 1,260 (22.7%) | 17 (0.3%) |

`bits 32` has more `nasm_reject` rows because the probe extracts lines from both source sets mixed together, and 64-bit-only spellings simply do not assemble under `bits 32` (NASM reports `instruction not supported in 32-bit
mode`) — not a Tatum problem. Taking "both sides can assemble" as the denominator:

| Criterion | bits 32 | bits 64 |
| --- | --- | --- |
| Comparable | 4,291 | 5,534 |
| Identical | 3,529 (**82.2%**) | 4,386 (**79.3%**) |
| Different | 10 (0.2%) | 20 (0.4%) |

**All 30 differences are the same mnemonic, `vmovq`**; the other 7,885 comparable forms are byte-identical.

### 6.2 Classification of Rejections (17–20%)

| Category | Count | Typical | Judgment |
| --- | --- | --- | --- |
| `unsupported register expression in memory operand` | 1,152 | `mov ecx, dword [(eax) + 8]` | **Syntax difference**: `lang` does not accept NASM's parenthesized group expressions; not an encoding defect |
| `size prefix requires a memory operand` | 382 | `sub esp, byte 4` | **Syntax difference**: `lang`'s width words constrain memory operands only, and immediates do not accept a `byte` hint |
| 3DNow! | 140 | `pfadd mm6, mm2`, `pi2fd`, `femms`, `pfsubr` | Known unimplemented (`plan/roadmap.md` §12 P11) |
| Missing SSE/AVX table rows | 196 | `pinsrw xmm0, word [..], 2`, `pmovmskb edi, xmm2`, `vpalignr`, `prefetch` | **Real coverage gaps**, see below |
| NASM two-operand shorthand | 10 | `vpor ymm0, ymm1`, `vpsrldq xmm0, imm` | NASM-only shorthand (omitting the source identical to the destination); `lang` requires the full form |

Two **data-table gaps** deserve their own items (both are real libjpeg-turbo usage, where `insns.dat` registers only the MMX form):

| Mnemonic | Registered | Missing | NASM reference bytes |
| --- | --- | --- | --- |
| `pinsrw` | `mm,r32/m16,imm8` (`0F C4`) | `xmm,r32/m16,imm8` (`66 0F C4`) | `66 0F C4 C0 02` |
| `pmovmskb` | `r32,mm` (`0F D7`) | `r32,xmm` (`66 0F D7`) | `66 0F D7 C0` |

### 6.3 `vmovq`: Judging the 30 Byte Differences

| Spelling | NASM | Tatum |
| --- | --- | --- |
| `vmovq xmm1, [esi+ecx]` | `C5 FA 7E 0C 0E` (VEX2, `F3.0F.WIG 7E`) | `C4 E1 F9 6E 0C 0E` (VEX3, `66.0F.W1 6E`) |
| `vmovq [edi], xmm0` | `C5 F9 D6 07` (VEX2, `66.0F.WIG D6`) | `C4 E1 F9 7E 07` (VEX3, `66.0F.W1 7E`) |

Two grounds for the judgment, and the order matters:

1. **First check whether it is a semantic error.** In the SDM, `66.0F.W1 7E /r` is registered only for `r64` destinations, and the specified encoding for a memory destination is `66.0F.WIG D6`; Tatum used `7E` for the memory destination. Such "outside the registry" encodings cannot be settled by decoder inference — iced decodes both byte sequences as `vmovq qword ptr [rdi], xmm0` (a store), but decoder tolerance is not hardware tolerance.
2. **Then judge with a real CPU.** Assemble each encoding into `movq xmm0, rdx; vmovq [rax], xmm0; ret`, allocate an executable page with `VirtualAlloc` and call it directly ([`../../tools/e2e/vmovq_exec.py`](../../tools/e2e/vmovq_exec.py)): both encodings write `0x1122334455667788` to the target address, so **the semantics are identical**.

So this is not a correctness defect but a **non-canonical form + 1–2 extra bytes**: `7E/s` should become `D6`, and `66.0F.W1 6E` should follow `F3.0F.WIG 7E` as a 2-byte VEX. It belongs to the "encoding length not optimized" class, the same class as T6 in [`nasm-gap-analysis-2026-11.md`](./nasm-gap-analysis-2026-11.md) §2.3, not a new defect.

### 6.4 Follow-up: `vmovq` Closed Out (TC-044 / ADR-0042)

The "30 differences" of §6.1 and the judgment in §6.3 record the state **before TC-044**. On 2026-11-19 the VEX part of `vmovq` was split into five rows per the SDM (GPR forms separated from memory forms, the latter going through `WIG`), and the same committed corpus was re-run row by row:

| Criterion | Before TC-044 (§6.1) | After TC-044 |
| --- | --- | --- |
| `bytes_diff` | 30 | **0** |
| `same` | 7,885 | **8,113** |
| Comparable forms | 7,915 | 8,113 |

`same` gained 228 rows: 30 from this section's `vmovq` batch, the rest from P2 (the xmm forms of `pinsrw`/`pextrw`/`pmovmskb` added by TC-042). The file-level criterion is unchanged (71/71).

**The criterion is now a clean "zero byte difference"**: with `instr_mix.py`'s `bytes_diff` at zero, any new byte difference means the encoding really went wrong, and `vmovq` noise no longer has to be excluded by hand.

## 7. Boundaries: What This Did Not Prove

- **The `lang` front end's NASM compatibility was not verified.** Per [`../language-specification.md`](../language-specification.md) §1, `lang` is a separate language unrelated to NASM; most rejections in §6 are syntax differences (parenthesized groups, immediate width words, two-operand shorthand) and must not be read as "Tatum cannot assemble these instructions".
- **The 71/71 in §4 cannot be extrapolated to "Tatum can assemble NASM source".** NASM is still the assembler on this chain and Tatum only preprocesses; what it proves is **preprocessor semantic equivalence**.
- **16-bit and real mode were not covered.** The corpus has no 16-bit code; `bits 16` correctness is covered by the 306-case matrix in `tests/compare_nasm/`.
- **No performance conclusions were drawn.** The expanded line counts in §4 serve only to size the work; timings were not collected and are not compared with ADR-0038's numbers.

## 8. Reproduction

The corpus **ships with the repository**, so no clone is needed: [`../../tests/corpus/libjpeg-turbo-simd/`](../../tests/corpus/libjpeg-turbo-simd/UPSTREAM.md) is a verbatim copy of `simd/{i386,x86_64,nasm,common}` at commit `ab2cb1a9` (98 files / 1,449,400 bytes, zlib License, content-tree sha256 recorded in `UPSTREAM.md`).

```bash
export PATH="$HOME/AppData/Local/Programs/NASM:$PATH"
export TATUM_BIN=temp/build-v2/bin/Debug/tatum.exe

# 1. End-to-end (omitting --corpus uses the committed corpus; --work is the scratch directory)
python tools/e2e/corpus_diff.py --work temp/corpus/work --label "as-is"

# 2. Instruction-mix cross-check (reuses step 1's expansion)
python tools/e2e/instr_mix.py --work temp/corpus/work

# 3. Real-hardware judgment of the two vmovq encodings (optional; needs x86-64 and an executable stack)
python tools/e2e/vmovq_exec.py
```

To reproduce "0/71 before ADR-0040", two things are needed at once: roll the working tree back to before ADR-0040, and give the corpus its `.nolist` back (the as-is corpus passes straight through, which is exactly the fix's result):

```bash
mkdir -p temp/corpus/ljt-nolist
cp -r tests/corpus/libjpeg-turbo-simd/simd temp/corpus/ljt-nolist/simd
python tools/e2e/patch_nolist.py temp/corpus/ljt-nolist   # strip .nolist
git stash                                                     # roll back to before ADR-0040
python tools/e2e/corpus_diff.py --corpus temp/corpus/ljt-nolist \
    --work temp/corpus/w_old --label "before fix"              # expect 0/71
git stash pop
```

Scratch artifacts live in `temp/` (inside `.gitignore`), scripts in `tools/e2e/`, and they **do not enter CTest**: the criterion depends on an external NASM and real executables, verifying that "a real program runs through", which is a different line from the per-case regression gate in `tests/compare_nasm/`.

One constraint that committing the corpus introduces: changing any byte under `tests/corpus/libjpeg-turbo-simd/` makes the numbers in §4 incomparable. To change versions, follow the process in `UPSTREAM.md` and update §2 and §4 in the same batch.

## 9. Recommended Next Steps

| Priority | Action | Status |
| --- | --- | --- |
| P1 | Accept and ignore the `.nolist` qualifier on `%macro`/`%imacro` | **Landed** (TC-041 / ADR-0040 D1) |
| P1 | Make `%undef` of an undefined macro and `%define` redefinition silent (matching NASM) | **Landed** (TC-041 / ADR-0040 D2, D3) |
| P2 | Add `pinsrw xmm,r32/m16,imm8` and `pmovmskb r32,xmm` | **Landed** (TC-042) |
| P3 | Switch `vmovq` to `D6` / the 2-byte VEX form | **Landed** (TC-044 / ADR-0042, see §6.4) |
| — | Wire `tools/e2e/` into an optional manual acceptance run (not into CTest) | Pending (currently run by hand when needed) |

The first two items have landed, and this corpus is now a **repeatable acceptance baseline**: fed as-is it gives 71/71, and any regression shows up immediately in §4's numbers. The remaining two items affect only "how many spellings can be assembled" and "output length", not this report's core criterion.
