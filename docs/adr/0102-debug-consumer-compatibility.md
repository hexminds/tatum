---
title: Debug artifact consumer compatibility fixes (ELF aranges / COFF symbol table / CodeView)
adr_id: ADR-0102
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0102 Debug artifact consumer compatibility fixes (ELF aranges / COFF symbol table / CodeView)

- **Status**: Accepted (2026-11-27; the user card approved TC-140 / TC-141 to start)
- **Date**: 2026-11-27
- **Scope**: `src/dwarf.c`, `src/codeview.c`, `src/lang_obj.{c,h}`, `tests/unit_tests.py`, `tests/golden/expected/`, `docs/syntax-v0.1.md` and controlled docs.
- **Related**: ADR-0099 (ELF DWARF), ADR-0101 (Mach-O DWARF / win CodeView; its §4.1 records the evidence source for this ADR), TC-136/138/139 (the existing `-g` implementation), NASM 3.02 and MSVC `link.exe` 14.52 / LLVM `llvm-symbolizer` 24.0.0git.

## 1. Background and evidence

ADR-0101 §4.1 already records the consumer-side revisit: Mach-O passes, ELF and win fail. This ADR raises "structurally valid" to "readable by a real consumer"; the evidence follows (all from the same source `temp/debug-consumer/t.asm`, with artifacts and temporarily patched objects kept in that directory):

1. **ELF**: `llvm-symbolizer --obj=t64.o` reports `premature terminator entry at offset 0x10`, giving only `_start` / `??:0:0`. Tatum's `.debug_aranges` `high_pc` byte is 0, with the addend 6 attached in `.rela.debug_aranges` at offset `0x18`; NASM writes the constant 6 directly at the same position and only `low_pc` goes through relocation. After temporarily changing high_pc to 6, the consumer correctly prints `t.asm:5` / `t.asm:6`.
2. **COFF symbol table**: MSVC `link.exe /DEBUG` reports `LNK1235` on both the Tatum `win64 -g` and the no-`-g` objects, `dumpbin.exe` aborts after the first symbol; the NASM object gets rc=0. `coff_write()`'s first symbol is an all-zero entry, while NASM's first is `.file`. After temporarily removing the all-zero symbol and decrementing relocation symbol indices, the non-debug object could be linked.
3. **CodeView**: the original `-g` object additionally reports `LNK4209`. Byte-level comparison found ① missing 4-byte alignment between the f3/f4/f2/f1 subsections (Tatum's next header is at `0x13`, NASM's at `0x4c`); ② `.debug$T`'s `LF_PROCEDURE` data is 8 bytes versus NASM's 12; ③ f2 misses the C13 line block header (NASM's 12 bytes `02 00 00 00 / 1c 00 00 00 / 00 00 00 00`); ④ `S_LABEL32`'s segment field is written as 4 bytes, NASM's is 2; ⑤ `.debug$S` relocation types do not match the fields: address fields should be `SECREL`(0x0b) and segment fields `SECTION`(0x0a), while Tatum writes `ADDR32`(0x02) for both; ⑥ COFF relocations have no addend field, but the addend from `lang_obj_add_reloc()` is dropped in the COFF writer, so debug address fields are all 0, whereas NASM writes the nonzero addend directly into the field.
4. **Temporary prototype boundary**: after progressively adding ①–⑥, absolute source paths and a `.file` symbol in `temp/debug-consumer/t64-cvfix*.obj`, `link.exe /DEBUG` returned rc=0, but `llvm-symbolizer` still gave only `_start` / `??:0:0`. So "can link" and "can read source lines" must be accepted in two tiers, and the latter still needs further evidence in TC-141.

## 2. Decisions

### D1 ELF: write `high_pc` as a constant, keep the relocation on `low_pc`

`emit_aranges()` keeps `put_patch_addr()` for `low_pc`; for `high_pc` it writes `text_size` directly with no relocation. The criterion matches NASM 3.02: in an unlinked object `(low_pc,high_pc)` must not both be 0, or LLVM treats the first table entry as a premature terminator. The address-field criteria for `.debug_info` / `.debug_line` are unchanged.

After the header, always pad to 16 bytes so the first entry lands on a multiple of the **entry size (8 bytes)**. The 32-bit header is also 12 bytes; previously only the 64-bit case was padded, so ELF32 entries started at offset 12 and LLVM reported `address range table at offset 0x0 has length
that is not a multiple of the tuple size` (it still falls back to `.debug_line`
for line numbers, so it was "usable with a warning"). NASM 3.02 pads 4 zeros here for both elf32/elf64.

### D2 COFF: no empty first symbol in the symbol table, add `.file` under `-g`

Remove the all-zero first symbol from `coff_write()`; section and user symbol indices shift down accordingly, and every relocation's `SymbolTableIndex` is recomputed. Every object format must be parseable by MSVC `dumpbin` / `link`. Only under `-g`, prepend a `.file` entry (StorageClass `DEBUG`=103) plus the aux file name to the symbol table, compared against NASM; for no-`-g` objects the symbol table gets only this one necessary change ("drop the empty first entry"), and the goldens are updated to the actual bytes.

### D3 CodeView: fix the structure to the C13 record layout and write the addend back into fields

- After every `.debug$S` subsection (including the last), pad 0–3 bytes so the next subsection header is 4-byte aligned; the `Size` field remains the payload length (NASM measurement criterion).
- `.debug$T`'s `LF_PROCEDURE` data follows NASM's 12 bytes; the arglist index uses the type-index base `0x1000` instead of treating the 2-byte 0 as an arglist.
- f2 writes the C13 line block header; address fields use `SECREL`, segment fields use `SECTION`, and the line/address change sequence stays semantically consistent with NASM.
- `S_LABEL32`'s segment field becomes 2 bytes, and its address field uses `SECREL`.
- The addend of COFF relocation fields must be written back when the section data is written (following the idea of `elf32_patch_addend()` in the ELF32 writer), not left only in the internal `LangObjReloc`.

**Scope boundary**: stable parsing of source lines by `llvm-symbolizer` is this card's final acceptance; if the prototype still fails, TC-141 must keep investigating, and "link rc=0" is not an acceptable substitute.

### D4 Two cards; ELF and win are not merged

- **TC-140**: D1, the ELF `.debug_aranges` field fix.
- **TC-141**: D2+D3, the COFF symbol table and the CodeView structure/line-number fixes.

The reasoning is the same as ADR-0101 D1: writer, record format and consumer criteria all differ; merging would make the regression surface and failure localization unmanageable. The two cards may be approved and committed separately.

### D5 Verification criteria in two tiers; external tools are not hard CI dependencies

- **Gate tier** (always run): `unit_tests.py` gains field-level assertions checking that `high_pc` has no relocation, `nsym` has no empty first entry, subsections are aligned, record lengths/field widths are right, and addends are written back; Debug/Release CTest, the three criteria and the seven gates all green, ELF bytes without `-g` unchanged, and win goldens updated per D2's necessary changes.
- **Evidence tier** (executed and recorded locally): `llvm-symbolizer` can resolve source lines for ELF and win linked artifacts, and MSVC `link.exe /DEBUG` returns rc=0. The tools come from the local VS 18 Enterprise; they are not added as CTest hard dependencies, and a missing PATH is not treated as a pass; results go into the task card and the log.

## 3. Rejected paths

- **Continuing to accept "structurally valid" from the self-written parser**: ADR-0101 §4.1 already showed it passed three artifacts that real consumers reject; it cannot remain the only criterion.
- **Only removing the COFF empty first symbol without touching CodeView**: the prototype showed that at best this makes linking succeed while source lines remain unreadable; that is "silently unusable" and is rejected.
- **Leaving the addend only in `LangObjReloc`**: COFF relocations have no addend field, so not writing it back shows consumers all-zero addresses; rejected.
- **Introducing a third-party debug-info library**: it would change the project's zero-runtime-dependency constraint; this fix only needs to fill in fields per the existing NASM-measured layout.
- **Making `llvm-symbolizer` / MSVC `link.exe` mandatory CI tools**: the local tool paths are not portable; use evidence-tier verification and record versions and commands in the task card instead.
- **Replicating NASM's absolute paths and producer string**: byte-for-byte identity is not the goal (ADR-0099 D6 / ADR-0101 D5); align only the structure and semantics consumers need.

## 4. Risks and revisit triggers

- win32 has not been consumer-tested yet; after TC-141 finishes win64 it must add `dumpbin` / link checks for win32, otherwise it may not claim both formats are fixed.
- The `.file` aux file name is only 18 bytes, so long paths are truncated; f3 keeps the full path, and if consumers prefer aux this needs a separate assessment, not a guess.
- If an MSVC release after 14.52 changes CodeView tolerance, re-measure §1; likewise for a NASM baseline upgrade.
- If TC-141 still cannot make `llvm-symbolizer` read source lines after completing D3, pause the commit, write the PDB-side differences as new evidence and revisit the ADR, without lowering the acceptance criterion.

## 5. Acceptance

1. The `-f elf64 -g` object makes `llvm-symbolizer` print `t.asm:5` / `t.asm:6` with no `aranges` premature-terminator warning; check ELF32 under the same criterion.
2. The `-f win64 -g` object links with MSVC `link.exe /DEBUG` rc=0, and `llvm-symbolizer` prints source lines for the linked artifact; win32 passes at least the `dumpbin` structural check.
3. ELF object bytes without `-g` are unchanged; win objects update goldens only for D2's necessary symbol-table changes, with all other bytes unchanged.
4. Debug/Release CTest, `unit_tests.py`, the three criteria, and the seven gates all green.
5. `docs/syntax-v0.1.md`, the task cards, status, log and ADR index synced.

## 6. Implementation conclusion (2026-11-27)

The source and field-level assertions landed in TC-140 / TC-141, and every evidence-tier rerun passed. Tools: MSVC 14.52.37029 `link.exe` / `dumpbin.exe` / `llvm-symbolizer.exe` (`VC/Tools/MSVC/14.52.37025/bin/Hostx64/x64/`), compared against NASM 3.02. Source files `temp/debug-consumer/t.asm` (64-bit) and `t32.asm` (32-bit), with the `mov` on line 5 and the `ret` on line 6.

1. **ELF64**: `tatum -f elf64 -g` → `llvm-symbolizer --obj=… 0x0 0x1 0x2 0x5 0x6` prints `t.asm:5:0` ×3, `t.asm:6:0`, `??:0:0`, with no premature-terminator warning.
2. **ELF32**: the same criterion prints `t32.asm:5:0` / `t32.asm:6:0` with no `not a multiple of the tuple size` warning (see the alignment fix added to D1).
3. **win64**: `link.exe -DEBUG -ENTRY:_start -SUBSYSTEM:CONSOLE` rc=0 (no `LNK1235` / `LNK4209`); `llvm-symbolizer --obj=t64.exe
   0x140001000…0x140001006` prints `t.asm:5:0` / `t.asm:6:0`.
4. **win32**: `dumpbin -SYMBOLS` parses structurally (`.file` first, correct section symbols and aux lengths); `link.exe -MACHINE:X86 -ENTRY:start` rc=0, and `llvm-symbolizer --obj=t32.exe 0x401000 0x401005` prints `t32.asm:5:0` / `t32.asm:6:0`. This goes beyond D5's "at least dumpbin".
5. **Gates**: Debug / Release CTest each 280/280; `unit_tests.py` 397 cases (384 before, plus 13 new consumer field assertions); `test_lang_obj` 702 items (720 before, minus the 18 byte assertions for the empty first symbol); diagnostic call sites 803→805; ELF/Mach-O bytes without `-g` unchanged (all goldens green).

**Deviations and notes**:

- **Narrowed addend write-back scope**: only CodeView's `SECTION`/`SECREL` fields get the addend backfilled when section bytes are written. For ordinary `REL32`/`ADDR32`, the addend is implicit in COFF relocation semantics (the linker computes "current field value + symbol value"), and backfilling would change existing ordinary object bytes and diverge from NASM; TC-141's original "write back all relocations" is narrowed accordingly.
- **Feeding the unlinked win object to `llvm-symbolizer` alone still gives `??:0:0`**: in an unrelocated object the line-table addresses are 0 and the consumer has no section base to add. Acceptance uses the linked artifact, which is why D5 says "the linked artifact through `llvm-symbolizer`".
- **The 18-byte `.file` aux truncation** (§4 risk) is not changed this time: f3 keeps the full path, and consumer measurements read f3 and `.debug$S`'s `NameIndex`, with no observed dependence on aux.
- **CodeView has no counterpart to `aranges`**: the win side has no range table, so addresses beyond `??:0:0` can only come from the line table; this is a property of the format, not a gap.
