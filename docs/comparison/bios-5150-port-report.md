---
title: "IBM 5150 BIOS Port Report: Semantic Equivalence Verification of the 8KB ROM"
doc_id: REPORT-BIOS-5150
version: 0.11
status: Archived
owner: funnyddq
last_reviewed: 2027-01-01
source_of_truth: false
---

# IBM 5150 BIOS Port Report

> This file is a **verification report**, not an authoritative source of any behavioral fact. Encoding rules are governed by [`../syntax-v0.1.md`](../syntax-v0.1.md) and [`../design-insn-tables.md`](../design-insn-tables.md); runtime numbers take [`../development-status.md`](../development-status.md) as the single source. The numbers here are **a one-off measurement of this material** (the scripts and input material are not checked in); reproduction steps are in §9, and they are not the same convention as status's regression numbers — do not let one overwrite the other.
>
> The three defects involved are recorded in [`../../tracking/bug-log.md`](../../tracking/bug-log.md) (BUG-016 fixed, BUG-017 fixed, BUG-018 fixed). The operating manual is in [`../../tools/bios-port/README.md`](../../tools/bios-port/README.md).

## 1. Conclusion

Recompiling the MASM source of the IBM 5150 BIOS (ROM date `04/24/81`) with Tatum's `lang` frontend yields an 8KB image that is **semantically equivalent** to the original ROM:

| Criterion | Result |
| --- | --- |
| Output length | 8192 bytes (same as the original) |
| Byte sum mod 256 | **0** (POST check passes; before the fix it was 117, which refuses to boot) |
| Reset vector and ROM date | 15 bytes from `FFF0` are **byte-identical** to the original |
| `FFDA`–`FFEF` | All `FF` (as required by `PCBIOS.TXT`) |
| Aligned instruction groups | 3858 groups → **0 semantic differences** |
| Different encoding choices | 530 groups (all attributable, see §5) |
| Structural differences | 6 segments = **all** `nop`s inserted by the 1981 assembler |
| Code segment length difference | 33 bytes (Tatum is shorter; `-27 - 6` accounts for it exactly) |

"0 semantic differences" is a 0 under **strict criteria**: not one was passed through by content fingerprint or drift bracket (`by_fingerprint` / `by_bracket` counts are both 0); every one was decided by operands being equal one by one.

The significance of this conclusion is not "the ROM runs" but rather: **when Tatum assembles a real program, the only thing wrong is the encoding choice — no missing instructions, no misjudged widths, no miscalculated addresses**. The 6 silent table-address deviations exposed earlier (BUG-016) were caught by exactly this set of criteria.

## 2. Inputs, Flow, and Criteria

### 2.1 Input Material (external files, not checked in)

| File | Content |
| --- | --- |
| `PCBIOS.ASM` | 5941 lines of MASM source, 7 segments, 87 `PROC`s (12 of them `FAR`) |
| `BIOS_IBM5150_24APR81_5700051_U33.BIN` | Original 8KB ROM image, the cross-check baseline |
| `PCBIOS.TXT` | Difference notes shipped with the original listing; the first basis for deciding "who should change" |

### 2.2 Address Model

Of the original source's 7 segments, only `CODE` (AT `0F000H`) and `VECTOR` (AT `0FFFFH`) produce ROM bytes; the rest are RAM / video memory and only contribute field offsets. The translation side takes `org 0xE000`, so a symbol's value happens to equal the in-segment offset of `F000:xxxx`, and the bin output is the 8KB physical range `FE000`–`FFFFF`. Segment fields outside the code segment are all folded to absolute offsets (`[0x42]` inside the `DS` segment, `es:[0x8]` in the `ES=0` segment).

### 2.3 Two-Level Cross-Check

| Script | Question answered | Criterion |
| --- | --- | --- |
| `cmp_rom.py` | Where the bytes differ | Sequence-align the two decoded streams, emit "same length, different spelling / length differs" hunks with source lines |
| `verify_rom.py` | **Where the semantics differ** | Align by mnemonic, then compare operand by operand; in-ROM addresses compensated by a drift **bracket** |

The criterion is set at the semantic level, not "bytes identical". See §6 for why — the original ROM and the output of any modern assembler can never be byte-identical, but the semantics must be.

## 3. Translator Rewrite Rules and Actual Hit Counts

The syntax differences between MASM and Tatum are handled by `masm2tatum.py`, with 13 rules (plus one far-jump rewrite for `JMP <symbol>(VECTOR)`, which this material does not trigger because it uses a different spelling). The table below gives the actual hit counts on this material, which shows which rule is the "main battlefield":

| # | Rewrite | Hits |
| --- | --- | --- |
| 1 | `OFFSET X` → `X` (a bare symbol is an address) | 79 |
| 2 | `X[REG]` → `[X+REG]` | 20 |
| 3 | `SHORT` removed (branches relax automatically) | 27 |
| 4 | `PTR` removed, replaced by the width prefix `byte`/`word` | 13 |
| 5 | `DUP(n)` → `resb/resw/resd` | 8 |
| 6 | `DUP` with initial values → expanded repeated operands | 0 (not used in this material) |
| 7 | Numeric `EQU` → inlined literal | 62 |
| 8 | `EQU $-X` → `name_END - X` (inserting anchor labels) | 0 (not used in this material) |
| 9 | Field name → `word [0x42]` (a bare symbol is an immediate, not memory) | 203 (count of pure absolute-offset references in the output, including spellings already in the source) |
| 10 | `ES:field` → `word es:[0x8]` (the segment override goes outside the brackets) | 31 |
| 11 | `'text'` → `"text"` (Tatum's single quotes accept only a single character) | 1 (the copyright string `DB '5700051 COPR. IBM 1981'`) |
| 12 | `XLAT CS:table` → `cs xlatb` (segment prefix word, see §5.6) | 2 |
| 13 | Bare `RET` inside `PROC FAR` → `retf` | 3 |

Rules 12 and 13 are the product of two real defects dug out by this port; see §5.6.

## 4. ROM Hard Constraint Acceptance

The 5150's POST imposes three hard requirements on the ROM (length, checksum, reset entry); failing any one manifests as "the machine does not boot", with identical symptoms that are extremely hard to distinguish. There are also two content conventions matching the original ROM. Checked one by one:

| Constraint | Requirement | Original ROM | Tatum output |
| --- | --- | --- | --- |
| Length | 8KB (`E000`–`FFFF`) | 8192 | 8192 |
| Checksum | Sum of all image bytes mod 256 = 0 | 0 | **0** |
| Reset entry | `FFF0` = `EA 5B E0 00 F0` (`jmp far F000:E05B`) | Matches | Matches |
| ROM date | `"04/24/81"` from `FFF5` | Matches | Matches |
| Unused area | `FFDA`–`FFEF` all `FF` | Yes | Yes |

The actual tail bytes of the output:

```
FFF0: EA 5B E0 00 F0 30 34 2F 32 34 2F 38 31 FF FF 6A
      └─ jmp far ─┘ └─ "04/24/81" ─┘ └FF┘ └checksum byte┘
```

The last byte is the checksum byte (currently `0x6A`, changing with the code; the original ROM has `0xEB`). It is not hand-written — the translator first assembles a pass with a placeholder to get the code length, then computes `(-sum) & 0xFF` from the finished product, backfills it, and reassembles; two passes converge.

**The pitfall encountered**: the unused area was initially filled with `resb`, and Tatum's bin output emits `0x00` for `resb`, whereas the original ROM has `0xFF`; that item does not affect the checksum (zero-filling is self-consistent too), but it makes the unused area's content disagree with the original, and `PCBIOS.TXT` explicitly requires `FF`. Switching to an explicit `db 0xff` made it byte-aligned.

## 5. Full Picture of the Differences and Attribution

### 5.1 Totals

```
original 3901 instructions / tatum 3912 (the excess is 0xFF padding decoded as pseudo-instructions)
aligned into 3858 groups: 530 groups with different encodings, 0 groups with semantic differences, 806 groups skipped as data
6 structural differences (another 16 fall in data areas)
13 data areas, 1663 bytes total
code segment length differs by 33 bytes (tatum shorter); same byte at the same position in 747 / 8192
```

The 9-instruction difference is not "extra instructions assembled": the 1024-byte character bitmap table at `FA4F`–`FE4E` decodes into different numbers of "pseudo-instructions" on the two sides, and all such differences are filtered out by the data-area pass.

### 5.2 Class A: Encoding Choice Differences (530 groups, semantically equivalent)

Grouped by cause into four buckets, summing to exactly 530:

| Bucket | Groups | Note |
| --- | --- | --- |
| A1 Direction-bit choice | 329 | Both the `r/m,r` and `r,r/m` encodings of `MOV/SUB/XOR/OR/ADD/AND/CMP` express the same semantics; the 1981 assembler and Tatum each pick one side |
| A2 Immediates/displacements shift with the drift | 44 | `mov reg,imm16` (treating an in-segment offset as an immediate), `XCHG`, `SUB/CMP/TEST imm16`, segment-override instructions — the instruction form is the same, the field value changes because the layout moved forward |
| A3 Relative branch displacements | 136 | `CALL rel16` 53, `JMP rel16` 48, `JMP rel8` 14, `Jcc rel8` 21 — target addresses verified one by one |
| A4 Different lengths | 21 | See below |

A1's breakdown (the largest categories): `MOV 8A→88` 117, `MOV 8B→89` 48, `SUB 2B→29` 40, `XOR 32→30` 21, `OR 0A→08` 21, `ADD 03→01` 21, `SUB 2A→28` 17, `XOR 33→31` 15, `OR 0B→09` 9, `AND 22→20` 7, `CMP 3A→38` 4……

**This is not a Tatum deviation**: NASM 3.02 picks the same end on these forms (sampling 8 register-register forms of `mov/sub/xor/or/add/and/cmp`, both sides byte-identical, all in the `89/29/30/08/01` direction); it was MASM 1.x in 1981 that picked the other end. The criterion can only be set at the semantic level, or it amounts to demanding that Tatum replicate a forty-year-old assembler's byte preferences.

A4's 21 groups (net 27 bytes shorter):

| Cause | Groups | Difference per group |
| --- | --- | --- |
| `MOV 8B/89/C7`: disp16 narrows to disp8 after the address moves forward | 13 | −1 (9 groups) / −2 (4 groups) |
| `JMP E9→EB`: branch relaxation | 4 | −1 |
| `AND/CMP 81→83`: sign-extended 8-bit immediate | 4 | −1 |

### 5.3 Class B: `nop`s Inserted by the 1981 Assembler (6 places)

The original ROM has one `0x90` at each of the following addresses and the Tatum output does not — because they are not in the source at all; the assembler of that era inserted them as alignment padding when emitting short jumps:

| Original address | Byte | Context |
| --- | --- | --- |
| `E34B` | `90` | `nop` |
| `E9EF` | `90` | `nop` |
| `EB60` | `90` | `nop` |
| `EB7B` | `90` | `nop` |
| `EDAB` | `90` | `nop` |
| `F65F` | `90` | `nop` |

`PCBIOS.TXT` already explains this class of discrepancy (the original listing uses `E9` for `JMP` while the ROM has `EB xx 90`). They contribute **−6 bytes** of the length difference (the output lacks these 6 bytes) and **change no semantics** — the only semantics of `nop` is to occupy space.

### 5.4 Class C: Layout Drift of 33 Bytes

The length difference can be accounted for item by item, which is the hardest evidence that "the differences are attributed" (increments are recorded as "output − original"; negatives mean the output is shorter):

```
A4 tighter encoding (21 groups)            -27
B  output lacks 6 assembler-inserted nops   -6
                                           ────
total                                      -33   (tatum's code segment is 33 bytes shorter than the original)
```

The 33-byte difference matches exactly on both sides, showing that **there are no unattributed bytes** — this is not "roughly about right", it is a balanced account.

The drift accumulates monotonically with address; samples (drift = original offset − output offset):

| Original address | `E000` | `E400` | `E800` | `EC00` | `EF00` | `F000` | `F400` | `F800` | `FE00` | `FF00` |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Drift | 0 | 3 | 15 | 23 | 24 | 25 | 32 | 33 | 33 | 33 |

**These 33 bytes are the "king of differences"**: they shift all subsequent data forward as a whole, so (1) every table address in `mov reg,imm16` and every relative branch displacement changes with them (A2/A3, 180 groups in total); (2) byte-level comparison is void (the 747/8192 matches are all coincidence). But the drift itself is not a defect — Tatum choosing shorter encodings is a design decision (ADR-0012 D1/D5); as long as the semantics are right, shorter beats longer.

### 5.5 Class D: Equivalent Rewrites on the Porting Side (0 places, previously 2)

`XLAT CS:table` occurs twice (at labels `K56`/`K64`, with tables `K11`/`K9` — the scan-code-to-ASCII translation tables). Before Tatum supported segment prefix words, the porting script could only rewrite it as `mov al, cs:[bx]` (`2E 8A 07`, 3 bytes), whereas the original ROM has `2E D7` (`xlat`, 2 bytes) — semantically equivalent, +1 byte each.

After ADR-0013 / TC-012 landed, `cs xlatb` is legal (`2E D7`), and TC-013 changed the translator to a direct translation, **bringing this class of differences to zero**: both places in the output are byte-identical to the original ROM (`EBC3`/`EC15` against `EBDA`/`EC2C`, a 23-byte difference that was the drift at the time). The cost is that the output is 2 bytes shorter, raising the length difference from 31 to 33.

The other occurrence, a bare `XLATB`, is left as is (still `xlatb` in the output), because it carries no segment override.

### 5.6 Class E: Three Real Defects

What this port exposed is not "the translator was written badly" but **a seam between Tatum's and MASM's semantic models**:

**BUG-016: disp16 validated as a signed number (Tatum defect, fixed)**

Tatum rejected 16-bit displacements in `0x8000`–`0xFFFF` (`displacement 59510 out of range
for disp16`), whereas the SDM's ModRM table defines disp16 as an **unsigned** 16-bit field —
`0xE876` and `-0x178A` are the same byte string `76 E8`.

The harm went far beyond "an error": it forced workarounds like `table-0xE000`, which caused **6 table addresses to silently lose `0xE000`** (`INT 10h`'s mode tables `M5`/`M6`/`M7`, vector walks `M1`/`K7X`, `V1`). Byte-level comparison shows nothing unusual (they are all legal ModRM displacements); only semantic-level cross-checking catches it. The fix is in TC-011 (`98d7ebb`), plus 3 NASM cross-check cases to prevent regression.

**BUG-017: a bare `RET n` inside `PROC FAR` (porting-side defect, fixed)**

The source has 3 occurrences of `RET 2`, all inside `PROC FAR`. MASM decides near/far by **the procedure's attribute** (`CA`/`C3`), which is completely invisible in the source text; a line-by-line direct translation would assemble `C2 02 00` (near return), popping one less CS from the stack, and the interrupt return crashes immediately. After the fix, the 3 places correspond one-to-one with the original ROM's 3 `CA`s. The criterion: **on encountering `RET`, one must check whether the enclosing procedure is NEAR or FAR**, not just look at the mnemonic.

**BUG-018: the three players write segment overrides differently, and Tatum once silently swallowed the illegal one (problem (a) fixed by TC-015, the capability part filled in by TC-012)**

This one requires separating the three players' spellings first; lumping them together leads to wrong conclusions:

| Spelling | NASM 3.02 | MASM (1981) | Tatum |
| --- | --- | --- | --- |
| `xlatb` | `D7` | `XLAT` → `D7` | `D7` |
| `cs xlatb` | `2E D7` | Unsupported | `2E D7` (after TC-012; previously reported `unsupported instruction 'cs'`) |
| `cs: xlatb` | **Error** (`expected ':'`) | Not applicable | **Error** `label name 'cs' is a register` (after TC-015; previously assembled `D7` silently) |
| `XLAT CS:table` | Different syntax | `2E D7` | Error (`xlat` expects 0 operands) |

NASM has **two** legal spellings for segment overrides: the prefix word `cs xlatb` and the bracketed `mov al, [cs:bx]` (measured: the former is `2E D7`, the latter `2E 8A 07`). Tatum supports both, with a clear division of labor: with explicit operands write `cs:[bx]` (`[cs:bx]` reports `segment override must be written outside the
brackets`), and for instructions with implicit memory access use a **segment prefix word** (ADR-0013, TC-012).
NASM's prefix words may also occupy a line by themselves (`cs` on one line, `xlatb` on the next, bytes exactly the same as `cs xlatb`); Tatum deliberately does not — a prefix must be in the same statement as the instruction, otherwise an isolated prefix sticks to whatever bytes follow (`rep` on one line and `db 0x90` on the next is `F3 90` in NASM).

`cs: xlatb` is not legal in any of them — NASM rejects it outright. Tatum accepted it because the rule "`<identifier>:` = label definition" does not look at the name: NASM rejects `ax:`/`bx:`/`cs:`/`ds:` entirely, while Tatum accepts all of them, reports nothing, produces no bytes, and the `cs` label so defined **can never be referenced** (a `cs` in operand position still resolves to the segment register).

So two problems are layered here:

1. **Defect (can open a card directly)**: label definitions do not validate register names or keywords, so illegal input is silently accepted. The fix is light — error out when the name in a label definition is a register name or a keyword.
2. **Capability gap (since filled)**: instructions with implicit addressing such as `xlat`/string instructions originally had no segment override spelling in Tatum (NASM uses a prefix word, MASM uses a documented operand `XLAT CS:table`, whose table name does not participate in encoding and only contributes the segment prefix). **ADR-0013 / TC-012 landed the segment prefix word**, narrowing the convention to "no explicit operands + segment can be overridden" (`xlat`/`lods*`/`movs*`/`cmps*`), with `stos*`/`scas*` erroring because the ES segment cannot be overridden. The porting side switched to a direct `cs xlatb` with TC-013, and those two places in the output are byte-identical to the original ROM.

**Only (a) remains unfixed**: illegal label definitions such as `cs:` still pass silently, and `cs: xlatb` still assembles to `D7` (dropping the prefix). The fix is light (validate the name at label definition), but it needs its own card, because it is statement recognition rather than an encoder change.

## 6. Why Byte-Level Comparison Cannot Serve as the Criterion

| Phenomenon | Cause |
| --- | --- |
| Only 747 / 8192 bytes identical | The 33-byte drift misaligns everything after it |
| Same instruction, different bytes, same semantics | Direction bit (329 groups), immediates and displacements (44 groups), relative branches (136 groups) |
| The longer original ROM has "extra" bytes | 6 assembler-inserted `nop`s |
| Both sides "decode something" in data areas | `db`/`dw` decoded as instructions; pure noise |

So the flow is **compare semantics first, then look at bytes**, not the reverse. `cmp_rom.py` is retained, and its value is "when a semantic difference appears, tell you where the byte difference is and which source line it is on" — a locating tool, not a criterion.

## 7. Three Key Designs of the Semantic-Level Verification

This set of criteria was reworked three times during implementation, and all three corrections are generally applicable:

1. **Use a bracket for drift, not an extrapolated value.** Drift is monotonically non-decreasing with address (Tatum is only ever shorter), so an address falling between two alignment points (a data table, a table base) must have its true drift between those two points. Extrapolating from "the drift of the nearest preceding instruction" initially misreported a 1-byte difference (the vector-table `mov si,0FEF4h` was reported wrong and was actually correct). Adding `--tolerance` was masking the problem, and has been removed.
2. **Data areas must be removed from the drift table.** Decoding data tables as instructions on each side "happens to align" into absurd drifts like 7 or 22, which skews the bracket criterion. After using the `-l` listing's `db`/`dw`/`resb` lines to mark out 13 areas / 1663 bytes and exclude them, the false differences vanished.
3. **Structural difference counting must also convert coordinates.** Once the original side's data tables shift forward as a whole, their addresses never hit their own bracket; the drift must be converted back to output coordinates before judging. This turned "26 structural differences" back into the true 6.

Two more equivalence rules: immediates are compared by value only (OpKind width agreement is not required; `83`/`81` both count as correct); `ADD/ADC/AND/OR/XOR/TEST/XCHG` are compared as a **set** when both sides are registers (`test cx,ax` and `test ax,cx` produce identical results and flags).

## 8. Leftovers and Follow-Ups

| Item | Nature | Status |
| --- | --- | --- |
| BUG-018 label definitions do not validate register names | Diagnostic defect | **Fixed**: TC-015 / ADR-0015 validates register names and width words at label definition (`AS001`); `cs xlatb` is still `2E D7` |
| Segment override for implicit-addressing instructions (`xlat`/string instructions) | Capability gap, needs an ADR | **Resolved**: ADR-0013 / TC-012 landed the segment prefix word, and the porting side switched to a direct `cs xlatb` (TC-013), with those two places in the output byte-identical to the original ROM |
| The 32-bit part of BUG-016 | `bits 32` not yet implemented (G4) | Deferred, no sample to verify against |
| 26 `len` differences | Known items in `nasm_diff_8086` | TC-010 (`0F` gating + long conditional branches) |
| 530 encoding differences | Criterion is at the semantic level | **Not pursued**; composition in §5.2 |

The 13 data areas (for later rerun verification):

```
E000-E015   22   copyright string "5700051 COPR. IBM 1981"
E4AD-E4B2    6
E720-E72F   16
E86E-E87D   16
E886-E972  237
EA75-EA98   36
EFB1-EFBB   11
F02D-F04C   32
F08B-F0E2   88
F782-F789    8
FA4F-FE4E 1024   CRT_CHAR_GEN bitmap (128 chars × 8 bytes)
FED4-FF33   96   VECTOR_TABLE
FFBB-FFFF   69   tail (unused area + reset vector + date + checksum byte)
```

## 9. Reproduction

```bash
# 1. Translate (two passes: placeholder first, then backfill the checksum byte from the finished product)
python tools/bios-port/masm2tatum.py --tatum temp/build-v2/bin/Debug/tatum.exe

# 2. Assemble (be sure to pass --frontend lang, otherwise it takes the preprocessor frontend and copies the source verbatim)
temp/build-v2/bin/Debug/tatum.exe --no-config --frontend lang -f bin \
    -o temp/bios/tatum/pcbios.bin temp/bios/tatum/pcbios.tasm

# 3. Semantic-level verification (--lst is mandatory; it is used to identify data areas)
python tools/bios-port/verify_rom.py \
    temp/bios/BIOS_IBM5150_24APR81_5700051_U33.BIN temp/bios/tatum/pcbios.bin \
    --lst temp/bios/tatum/pcbios.lst
```

Environment requirements: Python 3 and the `iced-x86` package (the verification script depends on it for disassembly); the input material goes in `temp/bios/` (`TATUM_BIOS_DIR` can point elsewhere) and is not checked in.

Expected output: `0 groups with semantic differences`, `6 structural differences`, `13 data areas, 1663 bytes total`.

## 10. Native Compilation (2026-12-01)

Under `--syntax asm86 --compat asm86`, Tatum can compile `PCBIOS.ASM` directly, without going through
`masm2tatum.py`:

```bash
tatum --no-config --syntax asm86 --compat asm86 \
      --rom-size 8192 --rom-fill 0xff --rom-checksum \
      -f bin temp/BIOS/PCBIOS.ASM -o temp/BIOS/pcbios.bin
```

Result: the output is 8192 bytes, **byte-identical** to `BIOS_IBM5150_24APR81_5700051_U33.BIN`
(0 differences), with the same SHA-256:
`A259306C47B43E14EF6378D7BDEFF67331A2519D363BC36B3F354BC91A6874C8`.

The original assembler's encoding preferences land in `--compat asm86` per ADR-0162 D3, implemented in TC-222:

- `op reg,reg` direction bit: the destination/first operand goes into `ModRM.reg` (`MOV BX,CX` → `8B D9`,
  `TEST AX,CX` → `85 C1`);
- The logic group `AND/OR/XOR` does not use the sign-extending `83`, always `81`; the arithmetic/comparison
  group uses `83` when the numeric immediate fits; AX prefers the accumulator short form (`CMP AX,20H` → `3D 20 00`);
- A forward ordinary `JMP` occupies 3 bytes: `EB rel8 90` within the same PROC segment, `E9 rel16` across
  segments; an explicit `JMP SHORT` is still 2 bytes;
- A forward `Jcc` immediately followed by a `MOV reg,OFFSET` referencing the same target gets 1 extra `nop`
  (the original ROM's `0xDAB`);
- A bare data symbol and its `symbol+constant` as a memory operand (`MOV AL,NEC_STATUS+3` → `A0 03 E0`).

`tools/bios-port/verify_native.py` can re-check the length, SHA-256, and the first differing offset.

### Run Record (2026-12-01, Windows / Debug build)

```text
$ build\bin\Debug\tatum.exe --no-config --syntax asm86 --compat asm86 ^
      --rom-size 8192 --rom-fill 0xff --rom-checksum ^
      -f bin temp\BIOS\PCBIOS.ASM -o temp\BIOS\pcbios.bin
(no diagnostic output, exit code 0)

$ python -c "...compare pcbios.bin with BIOS_IBM5150_24APR81_5700051_U33.BIN..."
length=8192 diff=0 sha256=a259306c47b43e14ef6378d7bdeff67331a2519d363bc36b3f354bc91a6874c8
```

Criteria met: length 8192, difference **0**, SHA-256 identical to the input ROM. Same-round regression: `test_lang_asm` 12554 entries, full CTest **284/284** in both Debug and Release.

### 1981 Version (10/19, ASM86 V1.0 compatibility level)

The 1981-10-19 `PCBIOSV2.ASM` is version 2 of the same BIOS (its bundled `PCBIOS.TXT` notes that it was assembled by ASM86 V1.0), and it still uses the V1.0 compatibility level:

```bash
tatum --no-config --syntax asm86 --compat asm86 \
      --rom-size 8192 --rom-fill 0xff --rom-checksum \
      -f bin temp/BIOS/1981-10-19/PCBIOSV2.ASM -o temp/BIOS/1981-10-19/pcbiosv2.bin
```

Result: the output is 8192 bytes, **byte-identical** to `BIOS_IBM5150_19OCT81_5700671_U33.BIN` (0 differences), SHA-256 `0932D30F91DF12761E05BB0229508B4255329990E76264FDC8F1CDC3BF07C0E4`.

Run record (2026-12-01, Windows / Release build):

```text
$ build\bin\Release\tatum.exe --no-config --syntax asm86 --compat asm86 ^
      --rom-size 8192 --rom-fill 0xff --rom-checksum ^
      -f bin temp\BIOS\1981-10-19\PCBIOSV2.ASM -o temp\BIOS\1981-10-19\pcbiosv2.bin
(no diagnostic output, exit code 0)
len 8192  diff 0  sha256=0932d30f91df12761e05bb0229508b4255329990e76264fdc8f1cdc3bf07c0e4
```

All three 5150 BIOSes are now byte-identical: 04/24/81 and 10/19/81 use `--compat asm86`, 10/27/82 uses `--compat asm86-v2`; in the same review pass all three outputs had 0 differences.

### 1982 Version (ASM86 V2.0 compatibility level)

The 1982-10-27 `PCBIOSV3.ASM` was assembled by ASM86 **V2.0**, whose encoding preferences differ from V1.0. Per ADR-0163, compile it directly with `--compat asm86-v2`:

```bash
tatum --no-config --syntax asm86 --compat asm86-v2 \
      --rom-size 8192 --rom-fill 0xff --rom-checksum \
      -f bin temp/BIOS/1982-10-27/PCBIOSV3.ASM -o temp/BIOS/1982-10-27/pcbiosv3.bin
```

Result: the output is 8192 bytes, **byte-identical** to `BIOS_IBM5150_27OCT82_1501476_U33.BIN` (0 differences), SHA-256 `3700C345F3DCB76039986429ADE9FF0CFFBC2F0CAE535B987B95A5DE8AA0094F`.

V2.0's differences from V1.0 land in `--compat asm86-v2` (ADR-0163 / TC-223):

- Under 16-bit addressing, displacements of known symbols such as `symbol[SI]` are compressed to disp8 (`MOV PRINTER_BASE[SI],DX` → `89 54 08`);
- `CALL/JMP DWORD PTR` assembles to a far call/far jump (`26 FF 1E`);
- A direct branch to a `LABEL FAR` emits `EA/9A` (`JMP RESET` → `EA 5B E0 00 F0`);
- Holes from a forward `ORG` jump are filled per `--rom-fill`; a forward non-AX `OFFSET` gets a `nop`;
- ASM86 omits an explicit `DS:` override that matches the default segment.

Run record (2026-12-01, Windows / Release build):

```text
$ build\bin\Release\tatum.exe --no-config --syntax asm86 --compat asm86-v2 ^
      --rom-size 8192 --rom-fill 0xff --rom-checksum ^
      -f bin temp\BIOS\1982-10-27\PCBIOSV3.ASM -o temp\BIOS\1982-10-27\pcbiosv3.bin
(no diagnostic output, exit code 0)
len 8192  diff 0  sha256=3700c345f3dcb76039986429ade9ff0cffbc2f0cae535b987b95a5de8aa0094f
```

Same-round regression: the 1981 version (`--compat asm86`) is still 8192 bytes, 0 differences, SHA-256 `A259306C…`; `test_lang_asm` 12566 entries; full CTest **284/284** in both Debug and Release.

