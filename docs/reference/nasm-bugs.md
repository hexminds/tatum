---
title: NASM External Tool Defect Log
doc_id: NASM-BUGS
version: 1.7
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
source_of_truth: true
---

# NASM External Tool Defect Log (NASM Bug Log)

> This file records defects in external tools such as NASM only (not defects in this repository's code). Numbering follows the project-level BUG-NNN sequence in `tracking/bug-log.md`, so historical references stay valid; once assigned, a number is never changed and never reused.
>
> The entry format matches `tracking/bug-log.md`: symptom / trigger / root cause / fix / verification / lessons. This file is append-only.

## BUG-015 Two encoding defects in NASM 3.02: `smsw` omits `0x66`, and the 64-bit descriptor forms lose `REX.W`

- **Date**: 2026-11-18T07:10:30+08:00
- **Category**: Environment / external tool (S-02 NASM 3.02, `nasm -v` reports `NASM version 3.02 compiled on Jun 28 2026`) — **not a defect in this repository's code**. It is logged because an unreliable differential baseline makes later judgements come down on the wrong side.
- **Symptom** (`bits 64` unless noted):
  1. `smsw ax` encodes to `0F 01 E0`. In 64-bit mode that string is `smsw eax` (iced decodes it as such), i.e. the source says 16-bit and the output switches to a 32-bit destination; `smsw ax`/`smsw eax`/ `smsw rax` all **encode to the very same three bytes**. The same defect exists under `bits 32` (`smsw ax` → `0F 01 E0`, i.e. `smsw eax`).
  2. `sldt rax` encodes to `0F 00 C0` (no `REX.W`) and iced decodes it as `sldt eax`; `smsw rax` likewise encodes to `0F 01 E0` (`smsw eax`). Both are **silent downgrades**, not errors.
  3. The 16-bit forms in the same family are correct: `sldt ax` = `66 0F 00 C0`, `str ax` = `66 0F 00 C8` (all three widths 16/32/64 are right) — so the defect is **local**, not "the whole family omits `66`".
  4. The memory forms are correct too: `smsw word [rax]` and `smsw [rax]` are both `0F 01 20` (SDM: SMSW's m16 is independent of operand size and never encodes a 32/64-bit width).
  5. None of the above produces a **warning**, and `-w+all` still exits 0; while `lmsw rax`, `smsw dword [rax]` do error (`invalid combination of opcode and operands` / `invalid operand sizes for instruction`), so validation only runs on some paths.
- **Trigger / reproduction**:
  ```
  printf 'bits 64\nsmsw ax\nsmsw eax\nsmsw rax\nsldt rax\n' > n.asm
  nasm -w+all -f bin -o n.bin n.asm && od -An -tx1 -v n.bin
  # 0f 01 e0 0f 01 e0 0f 01 e0 0f 00 c0
  ```
  Case by case (`bits 64`; NASM and tatum both measured locally, bytes judged by decoding with iced-x86 1.22.0
  in 64-bit mode):

  | Source | NASM 3.02 | iced decode | tatum | Verdict |
  | --- | --- | --- | --- | --- |
  | `sldt ax` | `66 0F 00 C0` | `sldt ax` | same | agree |
  | `smsw ax` | `0F 01 E0` | `smsw eax` | `66 0F 01 E0` (`smsw ax`) | NASM wrong |
  | `smsw eax` | `0F 01 E0` | `smsw eax` | same | agree |
  | `sldt rax` | `0F 00 C0` | `sldt eax` | `48 0F 00 C0` (`sldt rax`) | NASM wrong |
  | `smsw rax` | `0F 01 E0` | `smsw eax` | `48 0F 01 E0` (`smsw rax`) | NASM wrong |
  | `smsw word [rax]` | `0F 01 20` | `smsw word [rax]` | same | agree |
  | `lldt rax` | `0F 00 D0` | `lldt ax` | errors | convention difference (see below) |
- **Root cause**: third-party implementation, not located by reading NASM sources. From the bytes, the encoding paths for
  `0F 01 /4` (`smsw`) and `0F 00` (`sldt`/`str`) emit neither `0x66` when "operand width ≠ mode default
  width" nor `REX.W` for a 64-bit destination; yet the 16-bit forms of `sldt`/`str` do carry `66`, so the two
  paths are implemented inconsistently. Historical trace: the NASM mailing list already debated in 2003 whether
  "`SMSW eax` and `SMSW ax` encode the same"; the conclusion was that `0x66` distinguishes them — compared with
  current behaviour, this is a long-standing blind spot rather than a new regression.
- **Fix**: **do not fix** (third-party tool; this repository has neither the right nor the need). The handling is to pin S-02
  to "differential only, never a standard":
  - This project judges by SDM + iced-x86. ADR-0011 decision 3 already records `smsw ax`
    emitting `66` and `smsw rax` keeping `REX.W` as a **deliberate deviation**, in
    `docs/syntax-v0.1.md` §9.6 (TC-008 is Done); this round adds that `sldt rax`
    belongs to the same deviation.
  - The S-02 row in `docs/reference/sources.md` and §3 "key conclusions" each gain a
    pointer, so newcomers do not "fix" tatum back to NASM behaviour.
- **Incidental observation (not a defect, only a convention difference)**: `lldt rax`/`ltr rax`/`verr rax`/
  `verw rax` are all accepted by NASM and encoded as r/m16 forms (`lldt rax` = `0F 00 D0`,
  iced decodes `lldt ax`). In SDM these four have no r/m64 form, so tatum reports
  `'lldt' requires a 16-bit register`. That is a **strictness difference**, not a defect;
  do not relax it just because "NASM can assemble it".
- **Verification**: NASM 3.02 (locally at `~/AppData/Local/Programs/NASM`) measured case by case under
  `bits 16`/`bits 32`/`bits 64`; every byte difference judged by decoding with
  iced-x86 1.22.0 at the corresponding width; tatum-side bytes from
  `temp/build-v2/bin/Debug/tatum.exe --frontend lang` (after TC-008 closed,
  `b85f771`). The reproduction script stays in `temp/nasmbug/` (gitignored).
- **Lessons**:
  1. **When a byte difference appears in a differential run, assign responsibility before touching code**. The tools are
     "decode back at the corresponding width + the SDM encoding tables", not "whichever side looks reasonable".
     This round NASM was the wrong side — copying its bytes would have written "source says 16-bit, encodes 32-bit"
     into this repository.
  2. NASM's defects are **local** (`sldt`/`str` 16-bit forms are right, memory forms are
     all right), so one untrustworthy case must not invalidate a whole differential batch; the correct move is to label
     each difference with "who is wrong, on what basis" and record it in the deviation list, rather than saying
     "NASM is unreliable" in general.
  3. Acceptance criteria must never say "matches NASM", only "matches SDM, and decoding back reproduces the source
     spelling". S-02's reliability is recorded as "high (differential only, not a standard)", and this entry is that
     sentence being cashed in.

## BUG-033 Two address-size defects in NASM 3.02: 16-bit `movdir64b` encodes the wrong base, 32-bit `enqcmd` is rejected

- **Date**: 2026-11-30T12:11:18+08:00
- **Category**: Environment / external tool (S-02 NASM 3.02, `nasm -v` reports
  `NASM version 3.02 compiled on Jun 28 2026`) — **not a defect in this repository's code**.
  Logged for the same reason as BUG-015: an unreliable baseline makes later judgements come down on the wrong side.
- **Symptom**:
  1. Under `bits 16`, `movdir64b eax, [bx]` encodes to
     `67 66 0F 38 F8 07` (exit 0, no warning). `67` switches the address size to 32 bits, so
     ModRM `07` decodes as `[edi]` under 32-bit addressing (iced-x86 1.22.0 reads it back as
     `movdir64b eax,[edi]`), which contradicts the source's `[bx]`. In the same mode
     `movdir64b ax, [bx]` is correct (`66 0F 38 F8 07`), so the defect is confined to
     the pairing "r32 destination + 16-bit source address", and NASM neither errors nor
     consistency-checks it.
  2. Under `bits 32`, `enqcmd eax, [ebx]` and `enqcmds eax, [ebx]` make NASM
     report `error: invalid 16-bit effective address` (exit 1) and refuse;
     the same mode's `enqcmd ax, [bx]` is fine (`67 F2 0F 38 F8 07`). SDM's
     ENQCMD entry states the register width follows the address size (32-bit when CS.D=1),
     and iced-x86 1.22.0 also decodes `F2 0F 38 F8 03` as `enqcmd eax,[ebx]` in 32-bit mode —
     i.e. the form should be accepted.
  3. What the two share is "treating address size and operand width as one thing": one emits `0x67`
     from the destination register without checking the base, the other mistakes a legal r32 spelling
     for a 16-bit effective address.
- **Trigger / reproduction**:
  ```
  printf 'bits 16\nmovdir64b eax, [bx]\n' > a.asm
  nasm -f bin -o a.bin a.asm && od -An -tx1 -v a.bin
  # 67 66 0f 38 f8 07    ← after 67 addressing is 32-bit, so this is actually [edi]

  printf 'bits 32\nenqcmd eax, [ebx]\n' > b.asm
  nasm -f bin -o b.bin b.asm
  # error: invalid 16-bit effective address
  ```
  Case by case (measured locally; byte differences judged by reading back with iced-x86 1.22.0 at the corresponding width):

  | Source | NASM 3.02 | iced read-back | tatum | Verdict |
  | --- | --- | --- | --- | --- |
  | `bits 16` `movdir64b eax, [bx]` | `67 66 0F 38 F8 07` | `[edi]` | reports `AS258` | NASM wrong |
  | `bits 16` `movdir64b ax, [bx]` | `66 0F 38 F8 07` | `[bx]` | same | agree |
  | `bits 32` `enqcmd eax, [ebx]` | error, refused | `enqcmd eax,[ebx]` (32-bit decode) | `66 0F 38 F8 03` | NASM wrong (false rejection) |
  | `bits 32` `enqcmd ax, [bx]` | `67 F2 0F 38 F8 07` | 16-bit addressing `[bx]` | same | agree |
- **Root cause**: third-party implementation, not located by reading NASM sources. From the behaviour, the first case picks an address
  size from the destination register (r32) and emits `0x67`, yet still evaluates the memory operand with the source's
  16-bit base, with no check that "the address size must be consistent within one instruction"; the second
  wrongly routes the r32 form through the 16-bit effective-address path in 32-bit mode, rejecting
  `enqcmd r32, m512` even though it is legal.
- **Fix**: **do not fix** (third-party tool). The handling is to pin both cases into "differential only,
  never a standard":
  - This project judges by SDM + iced-x86. TC-174 / ADR-0126 make
    `movdir64b eax, [bx]` report `AS258` (the 32-bit address size selected by the destination register
    disagrees with the memory's 16-bit address) and produce no `[edi]`; under `bits 32`,
    `enqcmd eax, [ebx]` encodes `66 0F 38 F8 03` normally.
  - `nasm_syntax_matrix` takes only the 19 combinations NASM actually gets right; the two
    spellings above stay out of the `same` criterion, and the detail is locked by `test_lang_asm`
    negative cases and disassembly round-trip cases.
  - The S-02 row in `docs/reference/sources.md` and the §3 conclusion table gain pointers.
- **Verification**: NASM 3.02 (locally at `~/AppData/Local/Programs/NASM`) measured case by case under
  `bits 16`/`bits 32`/`bits 64`; byte differences judged by decoding with iced-x86 1.22.0
  at the corresponding width. tatum side: `test_lang_asm` 9258→**9327**,
  `test_lang_disasm` 1789→**1969**, `nasm_syntax_matrix` 306→**325**
  (all 19 `same`), `nasm_diff` 306 / `iced_check` 276 with zero mismatches.
- **Lessons**:
  1. **Address size, operand width and `0x67` are three quantities that must be checked together**. Looking only at the destination
     register (first case) or only at the source's literal width (second case) lets the inconsistency slip
     through; the right move is, as `AS258` does, aligning each memory operand's `mem_addr_bits()` with the
     instruction-level `ia` before emitting.
  2. The differential matrix takes only combinations "NASM actually gets right"; spellings where NASM is known
     to be wrong are listed separately as negative cases, with "who is wrong, on what basis" stated in the entry;
     never loosen this repository's checks just to turn everything green.

## BUG-038 NASM 3.02 fails to register the {er}/{sae} decorators for vcvt{s,d}2usi and vcvtt{s,d}2usi
- **Date**: 2026-11-30T17:10:00+08:00
- **Category**: Third-party tool (NASM 3.02's decorator table) — not a defect in this project, but it keeps the differential matrix from covering decorator spellings.
- **Symptom**: `vcvtsd2usi rax, xmm0, {rn-sae}` and `vcvttsd2usi eax, xmm0, {sae}` make NASM 3.02 report
  `error: {{rn-sae}} is not an expected decorator` and `error: {{sae}} is not an expected decorator` respectively;
  the same mnemonics without decorators assemble normally.
- **Trigger**: assembling the AVX-512 unsigned-conversion embedded-rounding/SAE forms (`vcvt*2usi` / `vcvtt*2usi`, 8 mnemonics) with NASM 3.02.
- **Root cause**: NASM's decorator table registers no ER/SAE for these 8 mnemonics; the signed members of the family
  (`vcvtss2si`/`vcvtsd2si`) do accept decorators.
  Third-party defect, not located by reading NASM sources.
- **Fix / handling**: NASM is not changed. Judgement follows SDM + iced-x86: with bit `b` in EVEX P2 set,
  iced-x86 1.22 decodes opcode `79` as `{rne-sae}` and `78` as `{sae}`; the raw bytes NASM emits match tatum.
  `nasm_syntax_matrix` takes only the decorator-free spellings; decorator bytes are pinned by `test_lang_asm`
  unit tests (`62 F1 FF 18 79 C0`, `62 F1 7F 18 78 C0` and so on), and the NASM entry in `docs/reference/sources.md` gains a pointer.
- **Verification**: NASM 3.02 measured case by case (locally at `~/AppData/Local/Programs/NASM`); iced-x86 1.22.0 read-back;
  on the tatum side `test_lang_asm` 9652 checks, `test_lang_disasm` 2513 checks, `nasm_syntax_matrix` 439 entries
  (417 byte-identical, 0 disagreeing with EXPECT).
- **Lessons**:
  1. Decorator legality follows SDM / iced-x86; NASM's decorator table is not a specification.
  2. When a third-party tool rejects a spelling, first separate "missing registration at the syntax layer" from "inconsistent bytes"; here the bytes agree and only decorator parsing rejects.
  3. The matrix criterion takes only spellings both sides can assemble; decorator shapes are held by unit tests, and coverage is never dropped just to turn cases green.

## BUG-040 NASM 3.02 uses a 4-byte disp8 scale for AVX512-FP16 scalar and 16-bit broadcast forms
- **Date**: 2026-11-30T21:40:00+08:00
- **Category**: Third-party tool (NASM 3.02's EVEX tuple table) — not a defect in this project, but it makes the
  FP16 differential matrix show byte differences at non-zero displacements.
- **Symptom**: `vaddph zmm1, zmm2, word [rax+2]{1to32}` encodes under NASM 3.02 as
  `62 F5 6C 58 58 88 02 00 00 00` (disp32), and `word [rax+4]{1to32}` as
  `62 F5 6C 58 58 48 01`; `vmaxsh xmm1, xmm2, word [rax+2]` likewise falls back to disp32,
  while `[rax+4]` gives disp8=01. Per SDM Tuple1 Scalar / 16-bit broadcast (N=2),
  `+2` should be disp8=01 and `+4` disp8=02.
- **Trigger**: NASM 3.02 assembling AVX512-FP16 `vmaxsh`/`vminsh`/`vsqrtsh`
  scalar forms, and every `*ph` `m16bcst` broadcast form, with a non-zero displacement.
- **Root cause**: NASM's EVEX tuple table compresses these forms as 4-byte elements (equivalent to T4), while
  SDM/iced-x86 use 2 bytes (T2). The same family's `vaddsh`/`vsubsh`/`vmulsh`/`vdivsh`
  scale correctly under NASM (+2→01, +4→02), so this is a local table-entry error rather than a global rule.
  Third-party defect, not located by reading NASM sources.
- **Fix / handling**: NASM is not changed. tatum encodes with `.T2` per SDM: `+2`→`48 01`,
  `+4`→`48 02`; iced-x86 1.22 decodes both byte sequences tatum produces to the correct address
  (`word [rax+2]` / `word [rax+4]`, broadcast as `word bcst`). The matrix explicitly registers `diff:` for the two
  non-zero-displacement cases (`avx10-vaddph-bcst-disp2`, `avx10-vmaxsh-disp4`), so once NASM is fixed the tag fails and asks
  for an update; the remaining FP16 cases avoid non-zero displacements or use register forms.
- **Verification**: NASM 3.02 measured case by case (locally at `~/AppData/Local/Programs/NASM`,
  bits 64); iced-x86 1.22.0 reads back tatum's bytes; `nasm_syntax_matrix` 471 entries
  (447 byte-identical, 2 registered as diff, 0 disagreeing with EXPECT).
- **Lessons**:
  1. A tuple scale cannot be settled by "one side can assemble it"; element width must go back to the SDM tuple type.
  2. When some mnemonics in one family are right and others wrong, suspect a local table entry in the differential tool first,
     then judge with a second baseline (iced-x86), rather than bending our implementation to match.
  3. A known byte difference must be registered explicitly as `diff:` with "who is right, and why"; it must not sink into the details.

## BUG-041 AVX512-FP16 conversion-table gaps in NASM 3.02 (128-bit broadcast / unsigned ER)
- **Date**: 2026-11-30T23:10:00+08:00
- **Category**: Third-party tool (NASM 3.02's AVX512-FP16 conversion instruction table) — not a defect in this project,
  but it leaves "NASM rejects, tatum accepts" one-sided cases in the FP16 conversion differential matrix.
- **Symptom**: NASM 3.02 errors on the following 10 forms, which both SDM and iced-x86 1.22 support:
  1. `vcvtph2pd xmm0, word [rax]{1to2}`
  2. `vcvtph2qq xmm0, word [rax]{1to2}`
  3. `vcvtph2uqq xmm0, word [rax]{1to2}`
  4. `vcvttph2qq xmm0, word [rax]{1to2}`
  5. `vcvttph2uqq xmm0, word [rax]{1to2}`
  6. `vcvtuqq2ph xmm0, qword [rax]{1to2}`
  7. `vcvtuqq2ph xmm0, qword [rax]{1to4}`
  8. `vcvtuqq2ph xmm0, qword [rax]{1to8}`
  9. `vcvtudq2ph ymm0, zmm1, {rn-sae}`
  10. `vcvtuqq2ph xmm0, zmm1, {rn-sae}`
- **Trigger**: NASM 3.02 assembling the 128-bit `m16bcst` broadcasts above (first 5),
  all broadcast widths of `vcvtuqq2ph` (6–8), and the 512-bit ER of two unsigned conversions
  (9–10). Plain register forms, the other widths and the other mnemonics are all fine.
- **Root cause**: NASM 3.02's FP16 conversion table registers `{er}` incompletely for 128-bit broadcasts and
  unsigned variants; the signed versions of the same family (such as `vcvtqq2ph`) work in the same spelling.
  Third-party defect, not located by reading NASM sources.
- **Fix / handling**: NASM is not changed. tatum encodes per SDM/iced:
  - the first 5 128-bit broadcasts as `62 F5 7D 18 xx 00` (`5A/7B/79/7A/78`),
  - the three `vcvtuqq2ph` broadcasts as `62 F5 FF 18/38/58 7A 00`,
  - the two ER forms as `62 F5 7F 18 7A C1` and `62 F5 FF 18 7A C1`.
  The matrix excludes these 10 from the `same` criterion (following the BUG-038 precedent, with a comment saying
  the unit tests cover them by iced bytes); the table-driven unit cases assert the bytes above one by one.
- **Verification**: NASM 3.02 measured case by case; the iced-x86 1.22 encoder supplies the expected bytes;
  `nasm_syntax_matrix --filter avx10-vcvt` gives 85 byte-identical entries, 0 disagreements;
  the full matrix has 652 entries with 0 disagreements; `test_lang_asm` passes 10284,
  `test_lang_disasm` passes 4013.
- **Lessons**:
  1. When "all signed pass, a few unsigned are rejected" within one family, judge by iced/SDM first;
     do not delete legal forms to make the matrix green.
  2. 128-bit broadcast is the weak spot of NASM's FP16 conversion table; when adding conversion families later, probe
     L0 broadcasts first instead of testing only L2.
  3. Defective NASM cases must not be registered as `gap:` (that means a tatum gap); they are excluded from
     `same` and kept as unit-test byte assertions.

## BUG-042 NASM 3.02 likewise uses a 4-byte disp8 scale for AVX10.2 16-bit scalar/broadcast forms
- **Date**: 2026-11-30T23:55:00+08:00
- **Category**: Third-party tool (NASM 3.02's AVX10.2 table) — the same defect as BUG-040,
  not a defect in this project.
- **Symptom**: the following spellings encode with disp8 one step larger than the SDM tuple rule
  (compressed as 4-byte elements), or fall back to disp32 outright:
  1. `vaddbf16 zmm0, zmm1, [rax+0x08]{1to32}` → `62 F5 75 58 58 40 02`
     (SDM says `... 40 04`, `T2`)
  2. `vaddbf16 zmm0, zmm1, [rax+0x40]{1to32}` → `62 F5 75 58 58 40 10`
     (SDM says `... 40 20`)
  3. `vaddbf16 xmm0, xmm1, [rax+0x40]{1to8}` → `62 F5 75 18 58 40 10`
     (SDM says `... 40 20`)
  4. `vcomisbf16 xmm0, [rax+0x02]` → `62 F5 7D 08 2F 80 02 00 00 00`
     (under `T2` 0x02 compresses to disp8=01; NASM judges it uncompressible at a 4-byte scale)
  5. `m16` and `m16bcst` forms of `vminmaxsh`/`vminmaxph`/`vcomxsh` are affected the same way.
- **Trigger**: AVX10.2 scalar memory operands with 16-bit elements and
  `m16bcst` broadcasts; register forms and 32/64-bit elements are unaffected.
- **Root cause**: same as BUG-040 — when compressing disp8, NASM takes a
  4-byte tuple scale for `b16`/`m16`. NASM's own AVX10.2 operand templates say `b16`,
  so its intent is still 16-bit broadcast; the compression table and the operand table disagree.
- **Handling**: NASM is not changed. tatum's data rows write `.T2` for `m16bcst` and `m16`
  (ADR-0138 D2), i.e. `disp8 = displacement/2`; the matrix uses only zero displacement for 16-bit
  broadcast/scalar, keeping NASM's scaling error out of the `same` criterion; unit tests assert tatum's `T2`
  bytes explicitly (`vaddbf16 zmm0, zmm1, [rax+0x40]{1to32}`=`... 40 20`,
  `vcomisbf16 xmm0, [rax+0x02]`=`... 40 01`).
- **Verification**: NASM 3.02 measured case by case; `iced-x86` 1.22 reports `(bad)` for all AVX10.2 bytes,
  so responsibility is judged from SDM's Tuple1 Scalar (16-bit elements, N=2) and the existing conclusion in BUG-040,
  not from "NASM can assemble it, so it is right". `test_lang_asm` passes 11006;
  `test_lang_disasm` passes 4854; of the full 774-entry matrix 750 are byte-identical and
  0 disagree with EXPECT.
- **Lessons**:
  1. The same third-party defect recurs in new instruction families; when adding a family, probe the disp8 of 16-bit
     scalar/broadcast first instead of assuming only FP16 is affected.
  2. With no second baseline (iced does not recognise AVX10.2), responsibility goes back to SDM tuple types,
     citing the sibling BUG; NASM's bytes are never the standard.
  3. Unit tests may assert SDM bytes while the matrix avoids undecided non-zero displacements; the division of labour must be stated.

## BUG-044 NASM 3.02 gates Key Locker and validates operand width incorrectly

- **Date**: 2026-12-01T00:00:00+08:00
- **Category**: Environment / external tool (S-02 NASM 3.02, `nasm -v` reports
  `NASM version 3.02 compiled on Jun 28 2026`) — **not a defect in this repository's code**.
  Logged for the same reason as BUG-015: an unreliable baseline makes later judgements come down on the wrong side.
- **Symptom** (all `bits 64`, measured with `-f bin`):
  1. **Explicit width prefixes are not validated**. `aesenc128kl xmm0, oword [rax]`,
     `aesenc128kl xmm0, dword [rax]` and the prefix-free `[rax]` all encode to the same
     `F3 0F 38 DC 00`; `aesencwide128kl oword [rax]` and
     `aesencwide128kl qword [rax]` both encode to `F3 0F 38 D8 00`.
     That operand is a 384-bit Key Locker handle (SDM writes `m384`),
     so `dword`/`qword`/`oword` are all illegal widths, and NASM simply ignores them.
  2. **Wrong CPU level**. Under `cpu nehalem`, `encodekey128 eax, ebx` reports
     `no instruction for this cpu level`, yet under `cpu ivybridge` the same source is accepted and
     encodes to `F3 0F 38 FA C3`. Key Locker is an extension introduced with Tiger Lake
     (`CPUID.07H:ECX[23]`); Ivy Bridge cannot possibly support it.
- **Basis for judgement**: SDM Vol.2A's `AESENC128KL`/`AESENCWIDE128KL` entries state the operand
  is `m384`, with CPUID columns `AESKLE` (`CPUID.19H:EBX[0]`) and
  `WIDE_KL` (`CPUID.19H:EBX[2]`), and the `#UD` conditions of `ENCODEKEY*` include
  the `KL` bit. Both width and capability contradict NASM's behaviour; the fault is not in this repository.
- **This repository's stance** (ADR-0158):
  1. The type word `m384` has `mem_w=48`; an explicit width other than 48 reports `AS235`
     (`aesenc128kl xmm0, qword [rax]` → `48-byte memory operand`).
  2. Capability follows SDM: `loadiwkey` uses `kl`, `encodekey*`/`aes*kl` use
     `kl+aeskle`, the four `wide` forms add `widekl`; models carry only
     `tigerlake`/`alderlake`/`raptorlake`. **NASM's cpu hierarchy is not followed.**
- **Verification**: NASM 3.02 measured case by case (the bytes and error text above); `test_lang_asm`
  12350 entries and the 1166-entry matrix (1142 byte-identical, 0 disagreements) both pass.
- **Lessons**:
  1. "NASM accepted it" does not mean "the spelling is legal": explicit widths and CPU levels of a new family must be
     checked against SDM separately; NASM's leniency is not a standard.
  2. Doubts raised about NASM during one forensic pass must be re-checked item by item. An early AMX batch draft treated
     `C4 E2 7B 4B 04 1C` for `tileloadd tmm0, [rsp+rbx]` as "missing disp32"; after re-checking SIB table 2-2 and
     iced-x86 (the same string decodes as `tileloadd tmm0,[rsp+rbx]`, length 6) it was confirmed that **NASM was right**:
     with SIB, base=100 means RSP, and the no-base special case is base=101. That misjudgement was withdrawn in
     ADR-0159 §2 and §4 and never logged as a defect.
  3. The judging order is fixed as "SDM text → a second decoder → measured bytes"; when the three disagree,
     suspect your own reading first.

## BUG-045 NASM 3.02 lacks LONG/PROT metadata for AMX-FP8/AMX-TF32/AMX-TRANSPOSE

- **Date**: 2026-12-01T00:00:00+08:00
- **Category**: Environment / external tool (S-02 NASM 3.02, `nasm -v` reports
  `NASM version 3.02 compiled on Jun 28 2026`) — **not a defect in this repository's code**.
- **Symptom** (measured with `-f bin`): under `bits 16` and `bits 32`, the following AMX instructions are accepted
  and encode to exactly the same bytes as `bits 64`:
  1. `tmmultf32ps tmm0, tmm1, tmm2` → `C4 E2 69 48 C1`;
  2. `tdpbf8ps tmm0, tmm1, tmm2` → `C4 E5 68 FD C1`;
  3. `ttransposed tmm0, tmm1` → `C4 E2 7A 5F C1`.
  The same family's `tcmmimfp16ps`/`tcmmrlfp16ps`, `tdpfp16ps`, `tdpbf16ps` and
  `tileloaddrs` are correctly rejected under `bits 16`/`bits 32`
  (`instruction not supported in ... mode`).
- **Basis for judgement**: SDM Vol.2A's AMX chapter states these instructions are legal only in 64-bit mode
  (`tmm` registers exist only in 64-bit mode); in NASM manual F.1.102,
  `TCMMIMFP16PS`/`TCMMRLFP16PS` carry `LONG,PROT,X86_64` while
  `TMMULTF32PS`, `TDPBF8PS` and `TTRANSPOSED` lack `LONG`/`PROT`;
  NASM is faithfully executing its own incomplete metadata.
- **This repository's stance** (ADR-0159, ADR-0160): every AMX form carries `B64`, so `bits 16`/`bits 32`
  are always rejected; NASM's acceptance range is not followed.
- **Verification**: NASM 3.02 measured case by case (the bytes and error text above); `ndisasm -b 64` decodes the
  `bits 64` bytes back unchanged.
- **Lessons**:
  1. NASM's `LONG` metadata can be inconsistent within one family; a new mode-sensitive family must be checked
     under `bits 16`/`bits 32` item by item, not by sampling one representative.
  2. "NASM accepted it" does not mean "the mode is legal"; AMX mode criteria follow SDM.

## BUG-046 NASM 3.02's AMX-AVX512 lacks LONG/PROT metadata

- **Date**: 2026-12-01T00:00:00+08:00
- **Category**: Environment / external tool (S-02 NASM 3.02) — **not a defect in this repository's code**;
  the same class as BUG-045 but a different feature family.
- **Symptom** (measured with `-f bin`): under `bits 16` and `bits 32`, the following AMX-AVX512
  instructions are accepted, with bytes identical to `bits 64`:
  1. `tcvtrowd2ps zmm0, tmm1, eax` → `62 F2 7E 48 4A C1`;
  2. `tilemovrow zmm0, tmm1, 3` → `62 F3 7D 48 07 C1 03`.
- **Basis for judgement**: SDM Vol.2A's AMX chapter states AMX instructions are legal only in 64-bit mode
  (this combination of `tmm` and `zmm` is no exception); NASM manual F.1.102 marks these rows only
  `AMXAVX512`, lacking `LONG`/`PROT`/`X86_64`.
- **This repository's stance** (ADR-0161): all 12 AMX-AVX512 forms carry `B64` and
  `bits 16`/`bits 32` are always rejected; NASM's acceptance range is not followed.
- **Verification**: NASM 3.02 measured case by case; `ndisasm -b 64` decodes the 64-bit bytes back unchanged.
- **Lessons**: taken together with BUG-045, the mode metadata of NASM's AMX family is inconsistent family by family;
  every new AMX family must be checked separately under `bits 16`/`bits 32`.

## BUG-047 NASM 3.02's validation gaps for SHA512 / SM3 / SM4 (SM4 accepts zmm, SM3 truncates the immediate)

- **Date**: 2026-12-01T00:00:00+08:00
- **Category**: Environment / external tool (S-02 NASM 3.02) — **not a defect in this repository's code**.
- **Symptom** (`-f bin`, `bits 64`, all rc=0 with no warning):
  1. `vsm4key4 zmm0, zmm1, zmm2` → `62 F2 76 48 DA C2`;
     `vsm4rnds4 zmm0, zmm1, zmm2` → `62 F2 77 48 DA C2`;
  2. `vsm3rnds2 xmm0, xmm1, xmm2, 0x100` → `C4 E3 71 DE C2 00`;
     `vsm3rnds2 xmm0, xmm1, xmm2, 0x1FF` → `C4 E3 71 DE C2 FF`.
- **Basis for judgement**: SDM's SHA512/SM3/SM4 are VEX-only (SM4 up to 256 bits,
  SHA512/SM3 have their own width limits), with no EVEX/zmm; iced-x86 1.22 decodes
  `62 F2 76 48 DA C2` as `(bad)`. NASM silently truncates out-of-range imm8 instead of erroring
  as it does for other immediates.
- **This repository's stance** (ADR-0165): SM4 accepts only xmm/ymm and reports a width error for zmm;
  `vsm3rnds2`'s imm8 reports a range error when out of bounds; neither follows NASM.
- **Verification**: NASM 3.02 measured case by case (the bytes and rc above); tatum's matching negative cases all reject;
  iced-x86 decoding confirms the EVEX forms are invalid.
- **Lessons**: a coverage audit cannot take "NASM accepts it" as evidence of legality; the width ceilings and
  immediate bounds of a new family need their own negative cases, especially the zmm and out-of-range values that
  templates will not cover.

## BUG-048 NASM 3.02 encodes `bswap ax` as `xchg` and `jmpe ax` as an unallocated opcode

- **Date**: 2026-12-01T00:00:00+08:00
- **Category**: Environment / external tool (S-02 NASM 3.02) — **not a defect in this repository's code**.
- **Symptom** (`-f bin`, `bits 64`, all rc=0 with no warning):
  1. `bswap ax` → `86 C4`; iced-x86 1.22 decodes `xchg al, ah` (`86 /r`
     is the 8-bit `xchg`), which is neither `bswap` nor any 16-bit exchange;
  2. `jmpe ax` → `66 0F 00 F0`; `0F 00 /6` is unallocated in the `0F 00` group,
     and iced-x86 decodes `(bad)`.
- **Basis for judgement**: SDM's `BSWAP` has only 32/64-bit forms (`0F C8+rd` plus `REX.W`),
  with no 16-bit form; the `0F 00` group defines only `/0`–`/5` (`sldt`/`str`/`lldt`/`ltr`/
  `verr`/`verw`), leaving `/6` unallocated. Both are defects in NASM's own encoding table,
  not missing forms in this repository.
- **This repository's stance** (ADR-0167): `bswap ax` keeps reporting `AS105` (the destination must be a 32-bit
  general-purpose register), `jmpe` keeps reporting `AS121` (not registered). The coverage audit closes both
  candidates as "external tool defect" without adding forms.
- **Verification**: NASM 3.02 measured case by case (the bytes and rc=0 above); iced-x86 1.22 decodes
  `86 C4` → `xchg al, ah` and `66 0F 00 F0` → `(bad)`; tatum's matching negative cases still reject.
- **Lessons**: an audit's "NASM accepts it" only says NASM is willing to assemble, not that the encoding is legal;
  for shapes such as a 16-bit `bswap` or `0F 00 /6`, decode with iced-x86 to assign responsibility first,
  then decide between adding a form and logging a defect.

## BUG-052 NASM 3.02 writes a non-canonical NaN shape instead of Inf on 80/128-bit float overflow

- **Date**: 2026-12-03T00:00:00+08:00
- **Category**: Environment / external tool (S-02 NASM 3.02) — **not a defect in this repository's code**.
- **Symptom** (`-f bin`, `bits 64`, rc=0, no warning):
  1. `dt 2e4932` → `cd f6 7e 5c a9 b2 2c d7 ff 7f`; `do 2e4932` →
     `75 4b d0 e3 37 d0 99 ed fd b8 52 65 59 ae ff 7f`. The exponent field is already
     `0x7FFF` while the mantissa keeps a non-canonical value, so it is neither Inf (`80 ff 7f` / `ff 7f`)
     nor a normal finite number;
  2. `dt 1.1898e4932`, `dt 1.2e4932`, `do 1.2e4932` likewise write
     `exp=0x7FFF` plus an arbitrary mantissa;
  3. but `dt 1e4933`, `do 1e4933` and `dt 2e4933` write a correct Inf —
     so the defect only triggers for the stretch of decimal inputs "just past the maximum finite value",
     and it is not a uniform overflow policy.
- **Basis for judgement**: both IEEE 754's 80-bit extended and 128-bit quad formats define
  `exp=all ones and zero mantissa` as Inf; an input exceeding the maximum finite value by half an ulp
  must round to Inf. NASM writes `exp=all ones + non-zero mantissa`, which is a NaN shape,
  not a legal result of any rounding direction. tatum's arbitrary-precision prototype (ADR-0199) agrees with
  NASM on `dt/do 1e4932`, `1e4933`, the maximum-finite boundary and 172 random vectors; only these two
  overflow defects differ — the difference is produced solely on NASM's side.
- **This repository's stance** (ADR-0199 D2): write Inf per IEEE; the matrix registers it with
  `diff:` tags `tc281-dt-overflow-nasm-garbage` / `tc281-do-overflow-nasm-garbage`
  and does not imitate NASM.
- **Verification**: `nasm -f bin` measured case by case (the bytes and rc=0 above); `tatum --syntax nasm -f bin` writes
  `00 … 80 ff 7f` / `00 … ff 7f` for the same input;
  the two agree byte for byte at the non-overflow boundaries (maximum finite, `1e4933`, subnormal, underflow).
- **Lessons**: on an overflow boundary, a differential run must not default to "NASM's side is right"; derive the
  rounding from IEEE first, then use several boundary vectors to tell a systematic defect from a single-input problem.

## BUG-053 NASM 3.02 uses the wrong opcode for the two-operand source-omitted `vmaxsh`
- **Date**: 2026-12-03T00:00:00+08:00
- **Category**: Third-party tool (NASM 3.02's AVX512-FP16 optional-source expansion) — not a defect in this repository.
- **Symptom** (`-f bin`, `bits 64`):
  - `vmaxsh xmm0, xmm1` → `62 F5 7E 08 57 C1`;
  - `vmaxsh xmm0, [rax]` → `62 F5 7E 08 57 00`.
  iced-x86 1.22.0 decodes both as `(bad)`. The same mnemonic's three-operand form
  `vmaxsh xmm0, xmm1, xmm2` / `[rax]` encodes as `62 F5 7E 08 5F C1` / `5F 00`,
  which iced decodes as a legal `vmaxsh`.
- **Root cause**: on the "middle source omitted" expansion path NASM picks `57` (the opcode of the same family's
  `vmaxss`), while M5's `VMAXSH` is `5F`. Third-party defect,
  not located by reading NASM sources.
- **This repository's stance**: tatum's two-operand `vmaxsh` goes through the `NDD` expansion of `M5:5F`
  (`vvvv=destination`), bytes `62 F5 7E 08 5F C1`; NASM's `57` is not imitated.
  The form audit records that row as `diff` and logs the judgement here.
- **Verification**: NASM 3.02 and iced-x86 1.22.0 measured case by case (the bytes above);
  tatum's three- and two-operand register and memory forms all decode as a legal `vmaxsh`.
- **Lessons**: the optional-source expansion path and the explicit three-operand path can pick different table entries;
  when a differential run shows "3 operands right, 2 operands wrong", judge with the second baseline first.

## BUG-054 21 AMX rows in NASM 3.02 are missing `LONG`, so 32-bit mode accepts them loosely

- **Date**: 2026-12-03T21:40:46+08:00
- **Category**: Environment / external tool (S-02 NASM 3.02) — **not a defect in this repository's code**.
  Triggered by ADR-0204's review trigger (the form audit's 21 AMX 32-bit `AS234` rows);
  logged after the user chose a read-only review.
- **Symptom** (`nasm -f bin`, rc=0 with no warning under `bits 32`, and equally accepted under `bits 64`):
  1. `t2rpntlvwz0 tmm0,[eax]` → `c4 e2 78 6e 04 20`;
     `t2rpntlvwz0rs`, `tconjtfp16 tmm0,tmm1`, `tdpbf8ps tmm0,tmm1,tmm2`,
     `tmmultf32ps tmm0,tmm1,tmm2`, `ttransposed tmm0,tmm1` are accepted the same way.
  2. These 21 are exactly the 21 rows where tatum reports `AS234` in the form audit:
     `t2rpntlvwz*` 8, `tconj*`/`tt*` 9, `td*f8ps` 4,
     `tmmultf32ps` / `ttransposed` 1 each.
  3. **Contrast**: the same family's correctly marked `tdpbssd`, `tilezero` and
     `ldtilecfg` report `instruction not supported in
     32-bit mode` (rc=1) under `bits 32` — so the defect is **row-by-row missing metadata**, not NASM
     opening 32-bit mode for AMX as a whole.
- **Root cause**: in NASM sources `~/github/netwide-assembler/nasm/x86/insns.dat`,
  the 21 AMX rows at lines 5408–5440 carry flags `NEVER` / `AMXTRANSPOSE` /
  `AMXFP8` / `AMXTF32` and **omit `LONG`**; `x86/iflags.py` defines `LONG`
  as "Long mode", and `asm/assemble.c` returns `MERR_BADMODE` on `IF_LONG` when `bits==32`. In the same file, lines 5391–5398,
  the AMX-INT8 rows such as `tdpbssd` do carry `LONG` and are therefore rejected correctly. The source was
  traced; this is not speculation.
- **Fix**: NASM upstream needs to add `LONG` to these 21 rows (this repository does not change NASM).
  It does not imitate them either: `B64` gating keeps reporting `AS234` in 32-bit mode (ADR-0204 §decision
  1), and the audit classifies the 21 as NASM leniency without adding forms or dropping `B64`.
- **Verification**: three sources agree —
  - S-01: the `64/32 bit Mode Support` column of AMX instruction pages reads `V/N.E.`
    (64-bit supported, 32-bit not encodable), as in the `TDPBSSD/…` pages and
    the Intel AMX instruction set reference (319433-057 chapter 3);
  - S-09: the PATTERNs of XED's `datafiles/amx-*` AMX entries all carry
    `mode64` (check `LDTILECFG`, `TDPBF8PS`, `TDPBSSD`);
  - S-02: 6 representative cases out of the 21 are all accepted under `bits 32`, and 3 contrast
    cases are all rejected (the bytes and rc above).
- **Lessons**: "NASM accepts it" in `gap_reject` only says NASM is willing to assemble, not that the form exists
  architecturally; when a whole family appears "accepted in 32-bit mode", check whether the rest of the family is
  correctly rejected, then adjudicate with SDM's `64/32 bit Mode Support` and XED's `mode64`
  together; do not treat an external tool's missing metadata as grounds for adding encodings. The review's origin is
  ADR-0204 §review trigger; this round did not trigger a reversal.

## BUG-055 NASM 3.02 contradicts itself on `push dword` in 64-bit mode according to value range

- **Date**: 2026-12-10
- **Category**: Environment / external tool (S-02 NASM 3.02) — **not a defect in this repository's code**.
  Came out of ADR-0214's forensic work (`push imm` explicit operand size).
- **Symptom** (`nasm -f bin`, all `bits 64`):
  1. `push dword 5` → rc=1, `error: instruction not valid with 32-bit
     operand size`; `push dword 0` / `-5` error the same way.
  2. `push dword 0x7fffffff` → rc=0, encoding `68 FF FF FF 7F`
     (actually a qword stack operand plus imm32, the opposite of the "32-bit operand size is illegal"
     conclusion); `push dword sym` (a label) is accepted the same way.
  3. `push dword 0x80000000` → rc=0, `68 00 00 00 80`, with an additional
     `warning: signed dword exceeds bounds`.
- **Root cause**: under `bits 64`, NASM maps a `dword` declaration to "try a 32-bit
  operand size"; when the value can be restored by sign-extending imm8 it picks the `6A` short form first,
  then checks operand size on the short form and errors; when the value needs imm32 it switches to `68`,
  and that path skips the operand-size check, so the same declaration swings between "error" and "accepted"
  by value range. SDM's `PUSH` page gives only 16/64-bit long-mode operands, with no 32-bit
  stack operand, so the two paths cannot both be right.
- **Fix**: NASM upstream should reject `push dword` uniformly in long mode (this repository does not change NASM).
  It does not imitate the swinging behaviour either: `push dword` under `bits 64` always reports `AS281`
  (ADR-0214 D4), and `tc302-b64-push-dword-long` in the matrix registers `gap:`.
- **Verification**:
  - S-01: the `Operand Size` section of the `PUSH` page — long mode has only 16/64;
  - S-02: the three groups above measured (`temp/pushprobe/probe5.py`, rerunnable);
  - this repository: `push dword 5` / `push dword 0x7fffffff` / `push dword sym`
    all report `AS281`, consistently for short and long values.
- **Lessons**: a conclusion about an external assembler's "rejects/accepts" must also be sampled across the
  **value range**; verifying at one value misreads a defect where "the check sits after the short form" as a rule. When a differential
  script sees the two sides disagree on one spelling, add a short and a long value before assigning responsibility.

## BUG-016 NASM 3.02 `group` does not accept section names with a leading dot

- **Date**: 2026-12-11T10:00:00+08:00
- **Category**: Environment / external tool (S-02 NASM 3.02, `nasm -f obj`) — **not a defect in
  this repository's code**.
- **Symptom**: `group dgroup .data .bss` reports `undefined segment` (or
  `parser: instruction expected`) even when `.data`/`.bss` are defined by
  `section .data` / `section .bss`; switching to dot-free section names
  (`section data` / `section bss` plus `group dgroup data bss`) produces `GRPDEF` normally.
- **Trigger**: NASM 3.02 parses `group` member names as bare identifiers; `.` is not on
  the section-name lookup path.
- **Root cause**: NASM's `group` syntax does not accept dotted section names (inconsistent with
  `section`'s namespace).
- **Fix**: NASM is not fixed; this repository's `group` accepts both dotted and dot-free section names
  (ADR-0223 D9). The NASM differential fixtures switch to dot-free names; that limitation must not be mistaken for
  a Tatum limitation.
- **Verification**: `-f obj` measured in `build/nasm_group_probe/` (not tracked);
  the group fixture in `tests/link/dos_omf_e2e.py` assembles with Tatum.
- **Lessons**: an external tool's "not supported" may be a syntax-layer restriction rather than a semantic one;
  differential fixtures should be maintained separately instead of reusing this repository's sources.

## BUG-090 iced-x86 1.22.0 macOS `universal2` wheel ships an arm64-only native extension

- **Date**: 2027-01-02T00:26:00+08:00
- **Category**: Environment / external tool (iced-x86 1.22.0, PyPI wheel
  `iced_x86-1.22.0-cp311-abi3-macosx_11_0_universal2.whl`) — **not a defect in this repository's code**.
- **Symptom**: On macOS 11.7.11 x86_64 with Python 3.13.12, `python -m pip install --user
  iced-x86==1.22.0` succeeds and `importlib.metadata.version('iced-x86')` returns `1.22.0`,
  but `import iced_x86` fails with `ImportError: dlopen(.../_iced_x86_py.abi3.so, 2): ...
  mach-o, but wrong architecture`. `lipo -info` reports `Non-fat file: ... is architecture: arm64`;
  `ctest -R iced_check_8086` therefore SKIPs 77.
- **Trigger**:
  ```sh
  python -m pip install --user iced-x86==1.22.0
  python -c "import iced_x86"
  ```
- **Root cause**: The single PyPI wheel for 1.22.0 is tagged `macosx_11_0_universal2` but
  contains only an arm64 `_iced_x86_py.abi3.so`; no x86_64 wheel exists for this release.
- **Fix**: iced-x86 is not fixed here. `tools/doctor.py` now checks `import iced_x86` (not just
  package metadata) so the false `OK` becomes `WARN` with a pointer to this bug;
  `iced_check_8086` remains SKIP 77 on macOS x86_64 until an x86_64-compatible iced-x86
  release is available.
- **Verification**: `python tools/doctor.py` reports `iced_x86 WARN`; `ctest --test-dir
  build/debug -R "^iced_check_8086$"` SKIPs 77 with `SKIP: 未安装 iced-x86`. Source: TC-519.
- **Lessons**: environment diagnostics must verify that a Python package is actually importable
  on the host architecture, not merely that its metadata is installed; a `universal2` wheel
  tag is not proof of x86_64 slices.

