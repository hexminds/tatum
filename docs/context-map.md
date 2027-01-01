---
title: Context Map
doc_id: DOC-CONTEXT-MAP
version: 0.27
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
category: overview
source_of_truth: false
---

# Context Map

This file answers one question: **which sections should I read for this task**. It is navigation,
not a source of truth; content and line numbers follow each document.

- **Read first at session start**: the auto-generated [`.ai/STATUS.md`](../.ai/STATUS.md) board
  (≤ 6 KB) and the latest handoff under `.ai/sessions/`; [`development-status.md`](./development-status.md)
  (≤ 24 KB) is a milestone snapshot, read on demand rather than every session.
- **Read by section**: locate the start line in this table first, then read 1–3 sections with `Read`'s
  `offset`/`limit`, never more than 150 lines at a time.
- **Never read whole**: `../tracking/development-log.md`, `test-cases.md`, `tests/test-cases.cmake`,
  `tools/insns.dat`, `src/lang_*tables.h`, Golden files, and any generated artifact.
- **Granularity**: level-two headings by default; `design-insn-tables.md` goes to level three (it is
  the largest document and is most often consulted batch by batch). For finer anchors use
  `grep -n '^### ' <doc>`.
- **`../tracking/development-log.md` is not listed here**: it has nearly 200 sections and is appended batch by
  batch; locate by date or card number with `grep -nE '^## ' tracking/development-log.md`.
- **Line numbers drift**: this table was generated from measurements taken on 2026-12-19. Line
  numbers may shift after documents change; when a heading is unchanged, relocate it with
  `grep -n '^## ' <doc>`.

## 1. Reading Recipes by Task Type

| Task type | Must read | As needed (read sections, not whole files) |
| --- | --- | --- |
| Any task (starting point) | `AGENTS.md`, `.ai/STATUS.md` (auto board), latest handoff (`development-status.md` is a milestone snapshot, read on demand) | §2 of this file |
| Adding an instruction (data row) | `guide-add-instruction.md`, `design-insn-tables.md` §2 | `syntax-v0.1.md` §9 |
| New encoding kind | The above + the relevant module in `high-level-design.md` | The corresponding ADR, match/emit paths in `src/lang_asm.c` |
| Lexing / syntax / macros | The matching chapter in `syntax-v0.1.md` or `macro-system.md` | `high-level-design.md` §2–§3 |
| Disassembly | The matching chapter in `design-disassembler.md` | Data-row conventions in `design-insn-tables.md` |
| Object files | `design-object-files.md` | The corresponding ADR |
| Config / CLI | `keywords.md` §7, the Golden notes in `testing.md` | `src/opts.c` |
| Build / cross-platform | `operations.md` §2–§3 | `CMakeLists.txt` |
| Documentation batch | `index.md` §1.4, `testing.md` §1.1 | The relevant controlled documents |

## 1.1 Reading Paths by Role

Since the numbering was removed (ADR-0233), reading order is no longer implied by file-name prefixes;
this section states it:

| Role | Path |
| --- | --- |
| Contributor (implementation changes) | `AGENTS.md` → `.ai/STATUS.md` → the matching FR in `requirements.md` → `high-level-design.md` → the matching low-level design topic → the relevant ADR → `testing.md` |
| User (looking up syntax/CLI) | `guide-user-manual.md` → `syntax-v0.1.md` / `macro-system.md` → `keywords.md` → `operations.md` |
| Reviewer (decisions and coverage) | `index.md` §1.1 → the `adr/` index → `traceability.md` → `security-privacy.md` → archived reports in `comparison/` |

To look up by change type see §1; to locate by section see §2.

## 2. Document Section Index

### `docs/index.md` — 34 KB / 289 lines

| Section | Start line | Approx. KB |
| --- | --- | --- |
| `## 1. Document map` | 21 | 25.0 |
| `## 2. Reading order` | 225 | 2.7 |
| `## 3. Document status` | 241 | 1.1 |
| `## 4. Frontmatter conventions` | 254 | 1.2 |
| `## 5. Maintenance rules` | 279 | 1.3 |

### `docs/development-status.md` — 23 KB / 109 lines

| Section | Start line | Approx. KB |
| --- | --- | --- |
| `## Current Phase: P29 complete (M1–M3) + Wave 1 (`TC-433`–`TC-437`) + Wave 2 (`TC-438`–`TC-448`) + macOS platform verification (`TC-449`–`TC-453`) + dotted section names (`TC-454` / `ADR-0274`) + CMake 3.21 floor / presets schema 3 (`TC-305` second round / `ADR-0275`) + P30 Batch 1A (`TC-455`): ADR-0270 doc drift and GCC 15 / MSVC zero-warning cleanup + P30 Batch 1B (`TC-456`): T0 gate set 7 → 8 and sharded `unit_python` + P30 Batch 2A (`TC-457`): `ADR-0256` / `ADR-0261` promoted to `Accepted`, `ADR-0244` superseded, lang specification doc drift closed + P30 Batch 1C (`TC-459`): 3-OS CI matrix and sanitizer job repaired (Windows UTF-8 stdout, NASM 3.02 in CI, `TATUM_STATIC_LINK`), three memory-safety defects surfaced + P30 Batch 1C follow-up (`TC-460`): the three memory-safety defects the sanitizer job surfaced are fixed (`BUG-070`/`BUG-071`/`BUG-072`) + P30 Batch 2C (`TC-462`): `ADR-0278` delivered — native float constant expressions (`LVAL_FLOAT`, binary64, `dd`/`dq`/`dt`/`do`) and COFF COMDAT section declarations (`comdat=`/`leader=`/`assoc=`) + `TC-468`: deferred COFF COMDAT merge (`LARGEST` emits one copy; archive members remain a boundary) + Mach-O zerofill `__LINKEDIT` overlap fix (`TC-469` / matum TC-0187)` | 18 | 10.9 |
| `## Status Highlights (basis for planning)` | 43 | 1.7 |
| `## Next Steps (recommended order)` | 52 | 1.7 |
| `## Open Items and Known Issues (unclosed items only)` | 58 | 3.9 |
| `## Key Numbers (2026-12-27, measured by command)` | 74 | 2.1 |
| `## Build and Test Commands` | 91 | 0.8 |
| `## Document Map and Maintenance Rules` | 105 | 0.5 |

### `docs/high-level-design.md` — 75 KB / 342 lines

| Section | Start line | Approx. KB |
| --- | --- | --- |
| `## 1. Module layout` | 14 | 40.5 |
| `## 2. Token model (lexer)` | 90 | 3.9 |
| `## 3. Expansion engine (preproc)` | 124 | 17.2 |
| `## 4. Expression evaluation (expr)` | 230 | 0.8 |
| `## 5. Storage (macro)` | 241 | 1.1 |
| `## 6. Testing` | 251 | 2.0 |
| `## 7. Cross-platform conventions` | 256 | 2.3 |
| `## 8. Public API and diagnostics` | 275 | 2.0 |
| `## 9. Source Input Models: Whole-File Stream vs. Chunked Stream vs. Line-Oriented Reading` | 294 | 4.7 |

### `docs/design-insn-tables.md` — 319 KB / 2409 lines

| Section | Start line | Approx. KB |
| --- | --- | --- |
| `## 1. Background` | 21 | 0.6 |
| `## 2. Current Architecture and the "Three-Layer Boundary"` | 25 | 3.6 |
| `## 3. Comparison with NASM` | 41 | 6.1 |
| `### Strengths and Weaknesses` | 53 | 4.1 |
| `## 4. Improvement Plan and Status` | 76 | 8.3 |
| `### 4.1 C3 VSIB (gather/scatter) Design Notes` | 101 | 5.0 |
| `## 5. Implementation Record` | 163 | 211.4 |
| `### 2026-11-30: EVEX map 5/6 Foundation and AVX10 FP16/BF16 (TC-189 / ADR-0133)` | 165 | 3.1 |
| `### 2026-11-30: AVX512-FP16 Vector Conversions and FMA (TC-190/TC-191 / ADR-0134)` | 183 | 3.5 |
| `### 2026-11-30: AVX512-FP16 Scalar Conversions (TC-192 / ADR-0135)` | 205 | 2.1 |
| `### 2026-11-30: AVX10.1/10.2 FP16/FP8 Conversions (TC-193 / ADR-0136)` | 217 | 2.1 |
| `### 2026-11-30: AVX512-BF16 Conversions and AVX-NE-CONVERT (TC-194 / ADR-0137)` | 230 | 2.1 |
| `### 2026-11-30: AVX10.2 Floating-Point Non-Conversions (TC-195 / ADR-0138)` | 243 | 2.4 |
| `### 2026-11-30: AVX10.2 Integer VNNI and Media (TC-196 / ADR-0139)` | 254 | 2.2 |
| `### 2026-11-30: VEX Rounding and EVEX Unsigned Conversions (TC-188 / ADR-0132)` | 268 | 1.9 |
| `### 2026-11-30: AVX-512 Scalar Floating-Point Gap Filling (TC-187 / ADR-0131)` | 282 | 1.5 |
| `### 2026-11-30: AVX-512 Floating-Point Gap Filling (TC-186 / ADR-0130)` | 296 | 1.9 |
| `### 2026-11-30: AVX-512 Integer Gap Filling (TC-185 / ADR-0129)` | 310 | 2.1 |
| `### 2026-11-30: Three Instructions Where Operands Are Addresses (TC-174 / ADR-0126)` | 324 | 3.3 |
| `### 2026-11-30: Expanding the CpuFeat Capability Mask to 128 Bits (TC-173 / ADR-0125)` | 350 | 1.7 |
| `### 2026-11-20: The Message Family for Width Conflicts (TC-071)` | 360 | 2.4 |
| `### 2026-11-20: Explicit Annotations Allowed for Memory Operands with Unique Width (TC-069 / ADR-0054 D7)` | 375 | 2.9 |
| `### 2026-11-20: 32/64-bit Forms of Segment-Register Transfers (TC-067 / ADR-0018 D3/D4)` | 403 | 3.6 |
| `### 2026-11-20: `8C`'s Memory Form Pulled Back to `m16` (TC-068 / ADR-0018 follow-up)` | 428 | 2.6 |
| `### 2026-11-19: 3DNow!'s "Suffix imm8" Encoding Kind (TC-049 / ADR-0043)` | 447 | 3.2 |
| `### 2026-11-18: Symbolic Evaluation of Far Pointers (TC-028 / ADR-0027)` | 471 | 1.5 |
| `### 2026-11-18: Three Tails of the 80286 System-Instruction Family (TC-027 / ADR-0026)` | 484 | 2.9 |
| `### 2026-11-19: Encoding-Length Optimization (TC-033 / ADR-0032)` | 511 | 2.7 |
| `### 2026-11-19: Gap Filling for NASM Cross-Checking (TC-032 / ADR-0031)` | 525 | 3.5 |
| `### 2026-11-19: Cleaning Up Existing Small Issues (TC-031 / ADR-0030)` | 545 | 2.2 |
| `### 2026-11-18: Short Forms and Immediate-Width Optimization (TC-026 / ADR-0025)` | 559 | 2.6 |
| `### 2026-11-18: `bits 32` Mode Foundation (TC-024 / ADR-0024, S5a)` | 580 | 3.7 |
| `### 2026-11-18: Three Width-Follows-Mode Places in `bits 32` (TC-025 / ADR-0024 §8, S5b)` | 619 | 2.6 |
| `### 2026-11-18: Control/Debug/Test Registers (TC-022 / ADR-0022)` | 644 | 3.5 |
| `### 2026-11-18: 386-New Instructions (TC-021 / ADR-0021)` | 670 | 3.1 |
| `### 2026-11-18: 32-bit Operand Size (TC-020 / ADR-0020)` | 705 | 6.5 |
| `### 2026-11-18: `enter`'s Dual-Immediate Form (TC-019 / ADR-0019)` | 772 | 2.0 |
| `### 2026-11-18: Operand-Width Semantics of `8C`/`8E` (TC-018 / ADR-0018)` | 798 | 2.2 |
| `### 2026-11-18: `moffs` Accepts Symbolic Offsets (TC-016 / ADR-0016)` | 828 | 1.5 |
| `### 2026-11-18: `fs`/`gs` and Register-Level CPU Tiers (TC-017 / ADR-0017)` | 841 | 2.1 |
| `### 2026-11-18: `FIXED.n64` Non-64-bit Restriction (TC-014 / BUG-014)` | 859 | 2.3 |
| `### 2026-11-18: Upfront `0F` Gating and Long Conditional-Branch Expansion (TC-010 / ADR-0012 D2/D3)` | 879 | 3.4 |
| `### 2026-11-18: G3 8086 Short Encodings and Aliases (TC-009 / ADR-0012)` | 897 | 4.0 |
| `### 2026-11-18: Bare Memory for `push`/`pop` under `bits 16` (TC-007 / BUG-013)` | 919 | 1.9 |
| `### 2026-11-18: G2 Wrap-Up for 16-bit Near-Indirect `jmp`/`call` (TC-006)` | 938 | 2.2 |
| `### 2026-11-18: G2 Segment Overrides and Far Pointers (TC-002 / ADR-0009)` | 959 | 4.0 |
| `### 2026-11-18: G5 Filling in Missing 8086 Mnemonics and Aliases (TC-005)` | 985 | 2.0 |
| `### 2026-11-18: G5 `i80186` Capability Tier and 186-Only Form Gating (TC-003)` | 1000 | 2.3 |
| `### 2026-11-18: G5 Implicit-1 Forms (`n1` Suffix + `D0`/`D1`, TC-004)` | 1019 | 2.2 |
| `### 2026-11-18: G1 16-bit Mode (`bits 16`) and 8086 Base Instructions` | 1038 | 3.0 |
| `### 2026-11-18: E Hand-Written Encoder Migration Assessment (Conclusion: Defer All Three Classes)` | 1063 | 7.2 |
| `### 2026-11-17: D6 MMX (New Register Class `mm`, Implemented After Assessment)` | 1114 | 4.0 |
| `### 2026-11-17: D5 SSE4a (New `+ib2` Dual Immediate)` | 1132 | 3.2 |
| `### 2026-11-17: D4 BMI2 (New `NDS3` Role)` | 1150 | 3.0 |
| `### 2026-11-17: D3 AES-NI and VAES (Combined Capability Keys, DAG Closure)` | 1164 | 3.9 |
| `### 2026-11-17: D2 F16C Half-to-Single Precision Conversion (VEX + EVEX)` | 1183 | 4.3 |
| `### 2026-11-16: D1 FMA3 VEX and EVEX Forms (P8 follow-up, first D slice)` | 1199 | 4.6 |
| `### 2026-11-16: B5 EVEX Forms of Scalar Conversions (P8 follow-up, sixth slice)` | 1219 | 3.1 |
| `### 2026-11-15: B5 EVEX Forms of Scalar Compares `vcomis*`/`vucomis*` (P8 follow-up)` | 1235 | 2.4 |
| `### 2026-11-16: B5 k-Destination Compare Forms (P8 follow-up, seventh slice)` | 1248 | 3.3 |
| `### 2026-11-15: B5 `vpmovsx/zx` Half-Width Source Extending Moves (P8 follow-up)` | 1263 | 2.9 |
| `### 2026-11-15: B5 Shuffle/Unpack EVEX Forms and dword Variable Shifts (P8 follow-up)` | 1277 | 2.9 |
| `### 2026-11-15: B5 Packed-Integer EVEX Forms (P8 follow-up)` | 1293 | 2.4 |
| `### 2026-11-15: B5 EVEX Forms of Data Movement and Broadcast (P8 follow-up)` | 1307 | 2.5 |
| `### 2026-11-15: B4 Embedded Rounding/SAE, ER Family, PF Family, Scalar Range (P8)` | 1322 | 3.6 |
| `### 2026-11-15: C3 Gather/Scatter (VSIB, P8)` | 1337 | 2.8 |
| `### 2026-11-15: B2.5 Lower-Half DQ Family and vfpclass Broadcast (P8)` | 1352 | 1.9 |
| `### 2026-11-15: B2.5 Half-Width Narrowing Conversions + Broadcast Count in Matching (P8)` | 1365 | 2.8 |
| `### 2026-11-15: B3 AVX-512VL Gating (P8)` | 1376 | 2.0 |
| `### 2026-11-11: B2.1–B2.4 AVX-512BW/DQ Data Batches (P8)` | 1388 | 2.7 |
| `### 2026-11-11: B1.7 Mask↔Vector Moves (P8)` | 1399 | 1.8 |
| `### 2026-11-11: C1 Mask Register Instructions (P8)` | 1409 | 1.9 |
| `### 2026-11-11: C2 Tuple/Memory-Destination Type Words + B1.1/B1.4 (P8)` | 1418 | 2.6 |
| `### 2026-11-10: B1.5/B1.6 AVX-512 Arithmetic Extensions and CD Count/Conflict Detection (P8)` | 1428 | 1.4 |
| `### 2026-11-10: B1.3 AVX-512 Ternary Logic and Shuffles (P8)` | 1434 | 1.6 |
| `### 2026-11-10: B1.2 AVX-512 Shifts and Rotates (P8)` | 1441 | 1.0 |
| `### 2026-11-10: D9 `insns.dat` Header Guide to "Scope of Changes for New Instructions"` | 1447 | 0.8 |
| `### 2026-11-10: C8 Fourth Batch (Scalar EVEX and Embedded Rounding/SAE)` | 1453 | 1.2 |
| `### 2026-11-10: C8 Third Batch (Broadcast `{1toN}`, W1 Fix)` | 1460 | 1.3 |
| `### 2026-11-10: C8 Second Batch (Mask Destinations, Conversions, TFV Tuple)` | 1467 | 1.8 |
| `### 2026-11-10: C8 First Batch of EVEX/AVX-512` | 1476 | 2.5 |
| `### 2026-11-10: C7 Short-Immediate Forms + Range Fallback + `strict`` | 1491 | 1.7 |
| `### 2026-11-10: B5 Type-Word Semantics Table-Driven + B6 Group-Macro Expansion` | 1501 | 2.3 |
| `### 2026-11-10: Review-Found Fixes + Regression Test Reinforcement` | 1508 | 1.9 |
| `### 2026-11-10: A1–A4` | 1521 | 2.1 |
| `### 2026-11-30: AVX-512 FP16 Leftover Non-Conversions (TC-197 / ADR-0140)` | 1531 | 1.5 |
| `### 2026-11-30: HINT_NOP Reserved NOP Family (TC-198 / ADR-0141)` | 1540 | 1.2 |
| `### 2026-11-30: XSAVE64 and MOVRS/PREFETCH Memory-Access Mini-Family (TC-199 / ADR-0142)` | 1546 | 1.6 |
| `### 2026-12-01: NASM `{vex}` Statement Prefix (TC-200 / ADR-0143)` | 1555 | 1.4 |
| `## 2026-12-01: AVX-VNNI VEX Family (TC-201 / ADR-0144)` | 1562 | 1.4 |
| `## 2026-12-01: Zero-Extending Partial Vector Copies (TC-202 / ADR-0145)` | 1569 | 1.5 |
| `## 2026-12-01: AVX-512 FP16 Leftover Non-Conversions, Second Batch (TC-203 / ADR-0146)` | 1576 | 2.1 |
| `## 2026-12-01: HINT_NOP First Half (TC-206 / ADR-0149)` | 1585 | 1.3 |
| `## 2026-12-01: Masked VMOVW Load (TC-207 / ADR-0150)` | 1591 | 0.9 |
| `## 2026-12-01: x87 Zero-Operand Implicit Forms (TC-208 / ADR-0151)` | 1598 | 1.4 |
| `## 2026-12-01: XOP Encoding Kind Foundation and TBM/LWP (TC-210 / ADR-0153)` | 1606 | 2.6 |
| `## 2026-12-01: XOP Compare Family (TC-213 / ADR-0155)` | 1615 | 1.8 |
| `## 2026-12-01: XOP /is4 Four-Operand Family (TC-214 / ADR-0156)` | 1624 | 2.6 |
| `## 2026-12-01: XOP Vector Family (TC-212 / ADR-0154)` | 1633 | 2.2 |
| `## 2026-12-01: HINT_NOP Wrap-Up (TC-209 / ADR-0152)` | 1643 | 1.2 |
| `## 2026-12-01: TBM `bextr` Immediate Form (TC-215 / ADR-0157)` | 1650 | 2.4 |
| `## 2026-12-01: Intel Key Locker (TC-216 / ADR-0158)` | 1659 | 2.5 |
| `## 2026-12-01: Intel AMX (TC-217 / ADR-0159)` | 1669 | 2.4 |
| `## 2026-12-01: Intel AMX-COMPLEX and AMX-TF32 (TC-218 / ADR-0160)` | 1679 | 1.5 |
| `## 2026-12-01: Intel AMX-AVX512 (TC-219 / ADR-0161)` | 1686 | 1.6 |
| `## 2026-12-01: SHA512 / SM3 / SM4 (TC-225 / ADR-0165)` | 1695 | 1.9 |
| `## 2026-12-01: Intel RAO-INT (TC-226 / ADR-0166)` | 1704 | 1.5 |
| `## 2026-12-01: NASM Aliases and `movsxd r32` (TC-227 / ADR-0167)` | 1712 | 1.7 |
| `## 2026-12-01: Three Future ISA Items: MSR Access and Bit Reverse (TC-229 / ADR-0169)` | 1719 | 1.7 |
| `## 2026-12-02: Four APX EVEX map4 Forms (TC-230 / ADR-0170)` | 1727 | 1.6 |
| `## 2026-12-02: Two APX REX2 Forms (TC-231 / ADR-0171)` | 1734 | 1.8 |
| `## 2026-12-02: APX EGPR R16–R31 (TC-232 / ADR-0172)` | 1741 | 2.5 |
| `## 2026-12-02: r16 Destination Forms of `movsx` / `movzx` (TC-233 / ADR-0173)` | 1750 | 2.8 |
| `## 2026-12-02: EVEX Forms of APX Integer `add` and `{evex}`/`{nf}` (TC-235 / ADR-0174)` | 1791 | 3.4 |
| `## 2026-12-02: APX Three-Operand ND and `NOOPT` (TC-236 / ADR-0175)` | 1839 | 2.6 |
| `## 2026-12-02: Automatic REX2 and EGPR Selection (TC-239 / ADR-0177)` | 1876 | 2.8 |
| `## 2026-12-02: EVEX and REX2 Expansion for the Remaining APX arith Members (TC-240 / ADR-0178)` | 1916 | 1.5 |
| `## 2026-12-02: APX Unary and Shift EVEX Forms (TC-241 / ADR-0179)` | 1932 | 1.6 |
| `## 2026-12-02: REX2 Expansion for APX `mov`/`jmp`/`call` (TC-242 / ADR-0180)` | 1949 | 1.6 |
| `## 2026-12-02: REX2 Expansion for Legacy `push`/`pop` (TC-243 / ADR-0181)` | 1970 | 1.1 |
| `## 2026-12-02: REX2 M0=1 0F Map and Same-Family Expansion (TC-244 / ADR-0182)` | 1986 | 1.5 |
| `## 2026-12-02: REX2 Expansion for Legacy Unary and Shift Forms (TC-245 / ADR-0183)` | 2006 | 1.4 |
| `## 2026-12-02: EGPR Memory Bases/Indices and Push Immediates (TC-246 / ADR-0184)` | 2024 | 2.1 |
| `## 2026-12-02: REX2 Expansion for `lea` and the `shld`/`shrd`/`bt` Families (TC-247 / ADR-0185)` | 2045 | 1.4 |
| `## 2026-12-02: REX2 for Segment-Register Push/Pop (TC-248 / ADR-0186)` | 2063 | 17.3 |
| `### TC-249 / ADR-0187: 32-bit EGPR Addresses (`r16d`–`r31d` and `0x67`)` | 2083 | 1.6 |
| `### TC-250 / ADR-0188: 8/16-bit EGPR Names (`r16w`–`r31w`, `r16b`–`r31b`)` | 2106 | 1.6 |
| `### TC-251 / ADR-0189: The `bt` Family Has No EVEX/NF Form (Leftover Closed)` | 2131 | 1.2 |
| `### TC-253 / ADR-0190: Closing the Conflict Diagnostic for `{rex2}` with `{vex}`/`{evex}`/`{nf}`` | 2150 | 1.7 |
| `### TC-254 / ADR-0191: k-Destination Forms of `vcmpeq_oq*` (Acceptance Gap Closed)` | 2174 | 1.5 |
| `### TC-255 / ADR-0192: Scalar `vgetexpss`/`vgetexpsd` Changed to Three-Operand NDS` | 2197 | 1.5 |
| `### TC-256 / ADR-0193: Scalar `vreduce*`/`vrndscale*` Changed to Three-Operand NDS` | 2221 | 1.4 |
| `### TC-257 / ADR-0194: EVEX 128/256-bit Forms of VPCLMULQDQ` | 2243 | 1.4 |
| `### TC-259 / ADR-0196: map4 SCC for the APX Conditional Family `ccmp`/`ctest`` | 2265 | 1.9 |
| `### TC-280 / ADR-0197: AMD FMA4 Unsuffixed Names (VEX `/is4` Four-Operand)` | 2295 | 2.0 |
| `## 2026-12-03: APX REX2 Immediate and FP16/4FMAPS/AMX Coverage (TC-276 / ADR-0201)` | 2325 | 2.1 |
| `## 2026-12-03: Scope Decision for System/Virtualization/Vendor Extensions (TC-277 / ADR-0202)` | 2356 | 1.7 |
| `## 2026-12-10: Explicit Operand Size for `push imm` (TC-302 / ADR-0214)` | 2383 | 1.7 |

### `docs/design-disassembler.md` — 56 KB / 561 lines

| Section | Start line | Approx. KB |
| --- | --- | --- |
| `## 1. Goals and non-goals` | 18 | 0.8 |
| `## 2. Single data source and indexing` | 33 | 1.8 |
| `## 3. Decode steps` | 55 | 1.2 |
| `## 4. Candidate adjudication: what "self-consistent" means` | 78 | 3.9 |
| `## 5. Operand rendering` | 99 | 2.4 |
| `## 6. Branches: absolute addresses` | 128 | 0.7 |
| `## 7. Scope and batches` | 140 | 10.9 |
| `## 8. Unknown and truncated` | 246 | 31.7 |
| `## 9. Exits` | 545 | 0.7 |
| `## 10. Acceptance` | 554 | 1.4 |

### `docs/design-object-files.md` — 47 KB / 434 lines

| Section | Start line | Approx. KB |
| --- | --- | --- |
| `## 1. Scope and acceptance baseline` | 19 | 0.7 |
| `## 2. Finalized design decisions (user-confirmed)` | 28 | 2.6 |
| `## 3. Language syntax and semantics design (finalized)` | 43 | 6.9 |
| `## 4. Output generation architecture (option D6 expanded)` | 114 | 1.4 |
| `## 5. ELF64 writer details` | 128 | 2.1 |
| `## 6. Test plan and CLI` | 139 | 2.6 |
| `## 7. COFF (win64) writer details` | 165 | 4.6 |
| `## 8. Mach-O (macho64) writer details` | 225 | 5.8 |
| `## 9. 32-bit object files (elf32 / win32 / macho32)` | 294 | 6.0 |
| `## 10. OMF (16/32-bit, omf, ADR-0223 / ADR-0224)` | 381 | 7.5 |
| `## 11. Open items` | 398 | 0.1 |
| `## 12. Reflect metadata sections (`.tatum.symtab` / `.tatum.strtab`, ADR-0251 / TC-402)` | 402 | 3.0 |
| `## 13. Symbol inspection (`tatum-nm`, ADR-0262 / TC-416)` | 412 | 2.9 |

### `docs/design-frontends.md` — 49 KB / 318 lines

| Section | Start line | Approx. KB |
| --- | --- | --- |
| `## 1. Dialect Architecture` | 18 | 3.9 |
| `## 2. Output and CLI` | 52 | 42.3 |
| `## 3. tatum-nm symbol inspector CLI (ADR-0262 / TC-416)` | 291 | 2.2 |
| `## 4. Static KEX linker target` | 311 | 0.4 |

### `docs/syntax-v0.1.md` — 242 KB / 1388 lines

| Section | Start line | Approx. KB |
| --- | --- | --- |
| `## 1. Design Goals` | 22 | 0.4 |
| `## 2. Lexing` | 29 | 22.3 |
| `## 3. Statements and Blocks` | 277 | 1.5 |
| `## 4. Definitions` | 286 | 40.5 |
| `## 5. Control Flow` | 956 | 2.2 |
| `## 6. Name Resolution and Hygiene` | 1014 | 1.2 |
| `## 7. Recursion and Limits` | 1031 | 0.6 |
| `## 8. Execution and Output` | 1045 | 5.6 |
| `## 9. Assembly Statements and Symbol Resolution` | 1082 | 164.2 |
| `## 10. Differences from the Current Implementation` | 1369 | 1.2 |
| `## 11. Open Questions` | 1385 | 0.9 |

### `docs/macro-system.md` — 87 KB / 1361 lines

| Section | Start line | Approx. KB |
| --- | --- | --- |
| `## 1. Scope` | 14 | 5.4 |
| `## 2. Data Structures` | 105 | 4.4 |
| `## 3. Single-Line Macros` | 146 | 34.4 |
| `## 4. Multi-Line Macros` | 567 | 7.1 |
| `## 5. `%rep`` | 644 | 1.1 |
| `## 6. Conditions and Contexts` | 653 | 0.4 |
| `## 7. Diagnostics and Error Handling` | 659 | 0.5 |
| `## 8. Constants and Limits` | 666 | 0.6 |
| `## 9. Known Limitations` | 677 | 0.6 |
| `## 10. New-Language (`lang`) Design Record` | 684 | 20.1 |
| `## 11. MASM Text Preprocessor (`--syntax=masm` / `--syntax=asm86`)` | 1151 | 6.6 |
| `## 12. Native `tatum` `#` Macro System (`--syntax=tatum`)` | 1300 | 5.9 |

### `docs/keywords.md` — 72 KB / 888 lines

| Section | Start line | Approx. KB |
| --- | --- | --- |
| `## 1. Lexical Rules` | 16 | 5.6 |
| `## 2. Expressions` | 87 | 3.2 |
| `## 3. Single-Line Macro Directives` | 119 | 16.3 |
| `## 4. Multi-Line Macros and Loops` | 421 | 10.4 |
| `## 5. File Inclusion` | 585 | 2.0 |
| `## 6. Conditional Directives` | 627 | 5.3 |
| `## 7. Command Line` | 686 | 24.0 |
| `## 8. Output Rules` | 861 | 2.4 |
| `## 9. Recursion Protection` | 871 | 0.6 |
| `## 10. Current Limitations (M6)` | 877 | 1.2 |

### `docs/testing.md` — 53 KB / 630 lines

| Section | Start line | Approx. KB |
| --- | --- | --- |
| `## 1. Goals and scope` | 16 | 1.1 |
| `## 1.1 Change classification and verification matrix` | 30 | 4.3 |
| `## 2. Test directory organization` | 50 | 5.7 |
| `## 3. Unit tests` | 148 | 17.2 |
| `## 4. Golden tests` | 192 | 18.3 |
| `## 5. Reports` | 498 | 1.6 |
| `## 6. Execution` | 533 | 2.3 |
| `## 7. Requirements for new tests` | 593 | 1.1 |
| `## 8. Cross-platform notes` | 616 | 0.8 |

### `docs/guide-add-instruction.md` — 36 KB / 649 lines

| Section | Start line | Approx. KB |
| --- | --- | --- |
| `## Readers and reading paths` | 20 | 0.7 |
| `## 1. Purpose and scope` | 31 | 0.5 |
| `## 2. General strategy` | 37 | 0.8 |
| `## 3. Prerequisites and baseline` | 45 | 0.5 |
| `## 4. Operating steps` | 52 | 6.0 |
| `## 5. Encoding fact quick reference` | 212 | 2.0 |
| `## 6. Common traps (measured in B2)` | 260 | 22.9 |
| `## 7. Manual development checklist [Human]` | 595 | 0.9 |
| `## 8. AI collaboration [Agent]` | 624 | 0.7 |
| `## 9. References` | 640 | 0.4 |

### `docs/language-specification.md` — 8 KB / 70 lines

| Section | Start line | Approx. KB |
| --- | --- | --- |
| `## 1. Document positioning and implementation status` | 14 | 1.4 |
| `## 2. Translation unit` | 30 | 0.6 |
| `## 3. Output contract` | 37 | 3.8 |
| `## 4. Diagnostics and exit codes` | 52 | 1.3 |
| `## 5. Boundary with the downstream assembler` | 61 | 0.6 |

### `docs/plan/roadmap.md` — 112 KB / 426 lines

| Section | Start line | Approx. KB |
| --- | --- | --- |
| `## 1. Phase Overview` | 19 | 3.3 |
| `## 2. Completed Phase (P8)` | 41 | 9.2 |
| `## 3. Task Group A: Documentation and Data Consistency Close-out (Complete)` | 78 | 0.7 |
| `## 4. Task Group B: AVX-512 Pure-Data Batches` | 87 | 9.5 |
| `## 5. Task Group C: New Encoding Capabilities (Layer ②/③ changes)` | 142 | 3.9 |
| `## 6. Task Group D: VEX-Era Gaps (D1–D6 all complete)` | 176 | 9.8 |
| `## 7. Task Group E: Hand-Written Encoder Migration Assessment (Complete, 2026-11-18)` | 238 | 1.9 |
| `## 8. Task Group G: 16-Bit Mode and 8086 Support (G1, G2, G3, G5, G6 complete)` | 252 | 3.0 |
| `## 9. Task Group H: Development Tool Output (H1 complete)` | 269 | 1.6 |
| `## 10. Task Group F: Performance Improvements (Complete)` | 281 | 0.8 |
| `## 11. Common Execution Rules per Batch` | 288 | 1.2 |
| `## 12. Outlook for Later Phases and Phases in Progress` | 299 | 50.7 |
| `## 13. Phase P23: `matum` Full-Chain Self-Hosting Support (M1–M4)` | 351 | 1.7 |
| `## 14. Phase P24: `matum` Advanced Self-Hosting & Multi-Module Support (M5–M8)` | 362 | 2.0 |
| `## 15. Phase P25: `matum` Self-Hosting Hardening & MASM/Win64 Gap Closure (M1–M3)` | 373 | 1.9 |
| `## 16. Phase P26: Bare-Metal ELF Kernel Linking (M1–M2)` | 383 | 1.2 |
| `## 17. Phase P27: Modern `lang` Frontend Completion (M1a–M5)` | 392 | 4.1 |
| `## 18. Phase P28: OS Kernel & User-Mode Shell Toolchain Enablement (M1–M5)` | 405 | 2.8 |
| `## 19. Phase P29: OS Kernel & Ring-3 Shell Joint Delivery — Tatum-Side Support & Coordination (M1–M3)` | 417 | 2.1 |

### `docs/plan/risks.md` — 7 KB / 51 lines

| Section | Start line | Approx. KB |
| --- | --- | --- |
| `## 1. Risk List` | 17 | 4.4 |
| `## 2. Technical Requirements (Expanding the Mitigations)` | 32 | 1.1 |
| `## 3. Review Rules` | 41 | 0.6 |
| `## 4. Closed` | 48 | 0.4 |

### `docs/requirements.md` — 56 KB / 205 lines

| Section | Start line | Approx. KB |
| --- | --- | --- |
| `## 1. Numbering and granularity` | 16 | 1.0 |
| `## 2. Status definitions` | 26 | 0.5 |
| `## 3. Roles and scenarios` | 37 | 0.4 |
| `## 4. Functional requirements` | 45 | 50.7 |
| `## 5. Non-functional requirements` | 185 | 1.8 |
| `## 6. Maintenance rules` | 198 | 0.6 |

### `docs/traceability.md` — 54 KB / 164 lines

| Section | Start line | Approx. KB |
| --- | --- | --- |
| `## 1. Functional requirements matrix` | 36 | 36.8 |
| `## 2. Non-functional requirements matrix` | 135 | 1.4 |
| `## 3. Coverage gaps` | 148 | 0.4 |
| `## 4. Maintenance rules` | 156 | 0.7 |

### `docs/security-privacy.md` — 20 KB / 173 lines

| Section | Start line | Approx. KB |
| --- | --- | --- |
| `## 1. Security goals and trust boundaries` | 16 | 1.4 |
| `## 2. Threat model` | 36 | 10.2 |
| `## 3. Resource constraints and denial of service` | 83 | 0.8 |
| `## 4. Filesystem boundary` | 95 | 1.4 |
| `## 5. Diagnostic output and terminal injection` | 117 | 0.7 |
| `## 6. Data and privacy` | 123 | 0.4 |
| `## 7. Dependency supply chain` | 130 | 0.7 |
| `## 8. Security test checklist` | 139 | 2.2 |
| `## 9. Review triggers` | 154 | 1.7 |
| `## 10. Related` | 166 | 0.4 |

### `docs/operations.md` — 51 KB / 478 lines

| Section | Start line | Approx. KB |
| --- | --- | --- |
| `## 1. Environment requirements and per-platform configuration` | 16 | 10.6 |
| `## 2. Build` | 130 | 17.9 |
| `## 3. Local environment limits (measured)` | 306 | 12.0 |
| `## 4. Running` | 335 | 2.3 |
| `## 5. Release` | 380 | 3.1 |
| `## 6. Rollback` | 453 | 0.3 |
| `## 7. Monitoring and diagnostics` | 459 | 3.7 |
| `## 8. Backup and disaster recovery` | 473 | 0.6 |

## 3. Frequently Used Locator Commands

```sh
grep -nE '^## |^### ' docs/design-insn-tables.md
grep -nE '^## ' tracking/development-log.md | tail -20
grep -n '^### ' .ai/sessions/INDEX.md
grep -n 'avx512' tools/insns.dat | head
```

## 4. Maintenance

Re-run `python tools/gen_context_map.py` to refresh line numbers and sizes; `--check` only compares
content and writes nothing.
Section headings are the only anchors that get referenced, so changing a heading changes the
navigation contract and requires regenerating this file in the same batch.
The size gate lives in `tools/check_context_budget.py`.
