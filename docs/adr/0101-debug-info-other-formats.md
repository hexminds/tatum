---
title: Other object formats for assembler frontend `-g` debug info (Mach-O DWARF / win CodeView 8)
adr_id: ADR-0101
version: 1.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0101 Other object formats for assembler frontend `-g` debug info (Mach-O DWARF / win CodeView 8)

- **Status**: Accepted (2026-11-27; the user card approved TC-138 / TC-139 to start on the split-card plan)
- **Date**: 2026-11-27
- **Scope**: `src/dwarf.{c,h}`, the new module `src/codeview.{c,h}`, `src/lang_obj.{c,h}`, `src/lang_run.{c,h}`, `src/cli.c`, `tests/`, `syntax-v0.1.md` and controlled docs.
- **Related**: ADR-0099 (stage one of ELF DWARF; this ADR expands its §5 "Follow-up"), ADR-0052 D5 (`LangAsmSpans`), ADR-0095/0097 (`LangSrcMap` source coordinates), NASM 3.02 measurements, LLVM PDB documentation (CodeView symbol/type record specifications).

## 1. Background and evidence (2026-11-27)

### 1.1 NASM 3.02 `-g` non-ELF paths measured

Source `a64.asm` = `bits 64 / section .text / global _start / _start: mov eax,1; ret /
section .data / dq 0x1234`, with a 32-bit counterpart `bits 32` + `dd`.
`nasm -f <fmt> -g` compared with no `-g` (COFF/Mach-O section tables read directly in Python):

| Format | No `-g` | Added by `-g` | Note |
| --- | --- | --- | --- |
| win32 | 276 B | `.debug$S` (292 B, 4 reloc), `.debug$T` (28 B) | section flags `0x42100040` = DISCARDABLE\|ALIGN_1\|INIT\|R, Machine=0x014c |
| win64 | 262 B | `.debug$S` (292 B, 4 reloc), `.debug$T` (28 B) | Same as above, Machine=0x8664 |
| macho32 | 276 B | `__DWARF,__debug_abbrev/info/line/str` | segment name `__DWARF`, flags `0x02000000` |
| macho64 | 328 B | `__DWARF,__debug_abbrev/info/line/str` | Same as above |
| elf64 | 688 B | 2032 B | Already covered by TC-136 |

**Key facts**:

1. **Mach-O is DWARF too**, but the flavor differs from the ELF version: the version fields of the `__debug_info` / `__debug_line` headers are **2** (ELF has 3); the fourth section is `__debug_str` (string table, referenced by `DW_FORM_strp`), and there is **no** `.debug_aranges`; address width follows 32/64-bit as 4/8 bytes. NASM puts the four sections in a separate segment `__DWARF` with section flags `0x02000000`, equivalent to `S_ATTR_DEBUG`.
2. **win is CodeView 8**, not DWARF: `.debug$S` (signature=4 = `CV_SIGNATURE_C13`) and `.debug$T` (type records, sig=4). **Revised by a second byte-level parse on 2026-11-27**: `.debug$S` is a **sequence of subsections**, each = 4-byte subsec_kind + 4-byte size + payload; NASM emits four subsections `f3`(STRTAB), `f4`(FILECHKSMS), `f2`(LINES), `f1`(SYMBOLS). Inside SYMBOLS are symbol records with 2-byte len + 2-byte kind, and the measurement shows only `S_OBJNAME`(0x1101), `S_COMPILE2`(0x1116), `S_LABEL32`(0x1105)—**no S_GPROC32/S_END** (NASM registers labels as labels, not procedures). `.debug$T` is `LF_ARGLIST`(0x1201) + `LF_PROCEDURE`(0x1008). The four relocations in `.debug$S` point at `.text` (address fields of the label and LINES). Specifications are LLVM `CodeViewSymbols.html` / `CodeViewTypes.html`. The first draft's "S_GPROC32/S_COMPILE3" was a guess from a generic C++ toolchain and was overturned by measurement.
3. Both add sections **only under `-g`**; existing bytes without `-g` must be byte-for-byte unchanged (the zero-regression guard of ADR-0099 D4 remains in force).

### 1.2 Current state in Tatum

- ELF path: `dwarf_emit_elf()` in `src/dwarf.c` produces DWARF 3's four sections (`.debug_abbrev/info/line/aranges`), with coordinates from `LangAsmSpans` + `LangSrcMap`; `lang_run.c:226-228` sets `want_debug` true only for ELF32/ELF64, and `lang_run.c:279-282` calls emit.
- `src/cli.c:1264-1268` reports `CL006` for non-ELF formats: `--debug-info requires -f elf32 or -f elf64`.
- The Mach-O writer's `macho_section_names()` (`src/lang_obj.c:1191-1249`) auto-maps unknown sections `.debug_*` to `__DATA,__debug_*`, which does not match NASM's `__DWARF` segment; the COFF writer's `coff_section_flags()` (`src/lang_obj.c:868-883`) gives debug sections ordinary `INIT|R` attributes without debug-semantic bits such as `LNK_INFO|LNK_REMOVE`.
- No `CodeView`/`__DWARF`/`S_COMPILE`/`__debug` reservations exist anywhere in the repository.

## 2. Decisions

### D1 Two cards; Mach-O and win are not merged

- **TC-138**: `__debug_*` for `-f macho32/macho64` (DWARF 2, reusing and parameterizing the `dwarf.c` encoder).
- **TC-139**: CodeView 8 for `-f win32/win64` (new module `src/codeview.{c,h}`).

The reasoning follows ADR-0099 D1/D3: the two formats are **independent subsystems**—one changes encoder parameters and section mapping, the other writes an entirely new record stream; merging would make the verification matrix and regression risk unmanageable (the same-class error as ADR-0097 §3). This ADR coordinates the shared decisions of the two cards; the cards may be approved and committed separately.

### D2 Mach-O: DWARF 2 + `__DWARF` segment, reusing the existing encoding primitives

The ULEB/SLEB/DIE/line-table encoding primitives in `dwarf.c` are format-neutral; `dwarf_emit()` gains a set of parameters (or a thin new wrapper `dwarf_emit_macho()`) controlling:

- version field 2, section names `__debug_abbrev` / `__debug_info` / `__debug_line` / `__debug_str`, address width by is64;
- CU DIE string attributes use `DW_FORM_strp` (pointing at `__debug_str`) instead of the ELF version's `DW_FORM_STRING`; `__debug_str` carries producer/name/comp_dir;
- no `__debug_aranges` (NASM has none); the CU low/high_pc and line-table addresses **carry no relocations** (second measurement on 2026-11-27: NASM's four `__debug_*` sections all have `nreloc` 0 and write in-section `.text` offsets directly in the address fields), carried by the Mach-O writer's segment base address. This is the evidence-based correction to the first draft's "still goes through relocations"; attaching relocations would conflict with NASM's section flags `0x02000000` (no `LOC_RELOC`/`EXT_RELOC` bits).
- `macho_section_names()` special-cases `__debug_*`: segment `__DWARF`, flags `0x02000000`, not the generic "strip dot, prepend `__` → `__DATA`" rule.

Coordinates still come from `LangAsmSpans` + `lang_srcmap_find()`; **no new position criterion** is introduced (ADR-0097 §3). The line table records only statements that produce bytes (`sp->len > 0`), the same criterion as the ELF version.

### D3 win: minimal CodeView 8 subset in a new, independent module

Add `src/codeview.{c,h}` with entry point `codeview_emit_win(obj, spans, srcmap, name, is64)`, emitting two sections:

- `.debug$S`: `CV_SIGNATURE_C13` + 4 subsections, per the NASM measurement: `f3` STRTAB (empty string table), `f4` FILECHKSMS (source file checksums), `f2` LINES (the span's `(in-section offset, source line)`), `f1` SYMBOLS (`S_OBJNAME`, `S_COMPILE2`, one `S_LABEL32` per `.text` label). Address fields go through 4 relocations (measured NASM `.debug$S` nreloc=4).
- `.debug$T`: `LF_ARGLIST`(0) + `LF_PROCEDURE` (parameterless `void()`).

Section names/flags follow the NASM measurement (`.debug$S`/`.debug$T`, `char=0x42100040`: `ALIGN_16BYTES|LNK_INFO|INIT|R`); relocation types are handled by the COFF writer's existing mapping. No `.debug$F`, global hash, local types, etc. Specifications follow LLVM docs; bytes are compared against NASM 3.02 measurements.

### D4 CLI/config/API: `-g` opens up formats, bin still rejected; combination errors reuse `CL006`

No change to option names, the config key `debug-info`, or the public `TatumOptions.debug_info`. Only the format check at `src/cli.c:1264-1268` changes to "the six non-bin object formats are allowed", with the message becoming `--debug-info requires an object format (not bin)`; non-assembly frontends still report the original `CL006`. `lang_run.c`'s `want_debug` extends to the six object formats, and emit dispatches on `aopt.format` (ELF → `dwarf_emit_elf`, Mach-O → D2, win → D3). **No new diagnostic code.**

### D5 Verification criteria are semantic comparison + structural validity, not byte-for-byte

Same criterion as ADR-0099 D6: producer, absolute paths and section order necessarily differ; the criteria are ① structural validity (a self-written parser reads the section table and records), ② semantic agreement (the `(address→source line)` sequence for the same source matches NASM; the CodeView procedure addresses/line records agree with the section layout), ③ zero regression (goldens without `-g`, the three criteria, and the seven gates byte-for-byte unchanged). This machine has no macOS debugger and no end-to-end validation through an MSVC PDB consumer; structural validity is established by LLVM documentation plus NASM measurements instead.

## 3. Rejected paths

- **Covering win + Mach-O in one card**: ADR-0099 §3/ADR-0097 §3 already rejected same-class merges; two record formats, two writer mappings, two consumers, and different verification matrices.
- **Byte-for-byte comparison against NASM's debug sections**: NASM writes absolute paths and a fixed producer; byte-for-byte would only force this project to copy meaningless details (ADR-0099 D6).
- **Introducing a third-party library for CodeView**: the project has no third-party runtime dependency; a minimal record set is encodable by hand (same class as ADR-0099 §3).
- **Re-identifying `%line` from source text**: the position criterion must have exactly one source, `lang_srcmark_parse()` (ADR-0097 §3).
- **Letting `-g` take silent effect for bin**: bin has no object format to carry debug sections, and silence would be deceptive; report `CL006` explicitly.

## 4. Risks and revisit triggers

- CodeView 8's `S_COMPILE3`/line-number subsections are read by consumers only after linking into a PDB; with no `llvm-pdbutil` / `link` end-to-end validation on this machine, the criterion degrades to "structurally valid + semantically consistent with NASM's record sequence"; if a Windows debugging environment becomes available later, one measurement must be added.
- Whether ld64 merges the `__DWARF` segment correctly has not been verified on this machine; the `DW_FORM_strp` offset base of `__debug_str` must agree with the DWARF 2 specification, verified by the self-written parser + NASM comparison.
- If implementation finds that NASM's CodeView line records cannot map one-to-one onto `LangAsmSpans` granularity (macro expansion / `%line` scenarios), pause and revisit per ADR-0099 §4, without loosening the criteria to let it through.
- A NASM upgrade (current baseline 3.02) changes any format's default debug format → re-measure §1.

### 4.1 Consumer-side revisit (2026-11-27T08:32:13+08:00)

After locating `llvm-symbolizer.exe` / `link.exe` / `dumpbin.exe` in the local MSVC 14.52 toolchain, real-consumer verification was added. The criterion was upgraded from "structurally valid per the self-written parser" to "the consumer can read source lines / can link"; the current conclusion is that **the three artifacts are not equivalent**:

- **Mach-O passes**: `llvm-symbolizer` on the `-f macho64 -g` object prints `t.asm:5:0` / `t.asm:6:0`, rc=0. D2's "no relocations, write in-section offsets" is confirmed by a real consumer.
- **ELF fails**: `llvm-symbolizer` reports `address range table at offset 0x0 has a premature terminator entry at offset 0x10`, giving only `_start` and `??:0:0`. Byte-level comparison with NASM: in `.debug_aranges`, Tatum writes `high_pc` as placeholder 0 + relocation addend 6 (`.rela.debug_aranges` offset `0x18`); in an unlinked object without relocation, `(low_pc,high_pc)=(0,0)` is treated by LLVM as a premature terminator entry; NASM writes `high_pc` as the constant 6 directly, with only `low_pc` going through relocation. `emit_aranges()` in `src/dwarf.c` should write a constant for `high_pc`; the fix needs approval of a new card.
- **win fails**: MSVC `link.exe /DEBUG` reports `LNK1235` + `LNK4209` on the Tatum `win64 -g` object, while the NASM object from the same source gets rc=0; a Tatum object without `-g` also reports `LNK1235`, showing that the COFF symbol table has a more fundamental compatibility defect—`coff_write()` writes an all-zero first symbol, and after temporarily removing it, no debug object could be linked. The `-g` object has additional CodeView structural deviations: the f3/f4/f2/f1 subsections are not 4-byte aligned (Tatum's next subsection starts at `0x13`, NASM's at `0x4c`); `.debug$T`'s `LF_PROCEDURE` data is 8 bytes versus NASM's 12. Even after temporarily fixing the symbol table and relocation types, `LNK4209` persists and `llvm-symbolizer` gives no source lines.

This section records facts and the criterion upgrade only; no code is changed here. The three fixes should each get their own ADR/task card, implemented after approval and followed by re-running the consumer verification.

## 5. Acceptance

1. `-f macho32/macho64 -g` artifacts contain the 4 sections of the `__DWARF` segment, DWARF 2 headers, and an `(address→source line)` mapping consistent with NASM; bytes without `-g` are unchanged.
2. `-f win32/win64 -g` artifacts contain `.debug$S`/`.debug$T`, the record structure parses per the LLVM specification, and procedure addresses/line numbers agree with the source; bytes without `-g` are unchanged.
3. `-f bin -g` and non-assembly frontends with `-g` keep reporting `CL006`; `--show-config` output is unchanged.
4. Debug/Release CTest, `unit_tests.py`, the three criteria, and the seven gates all green.
5. `syntax-v0.1.md`, `nasm-gap-analysis-2026-11.md`, `development-status.md`, `development-log.md` and the ADR index synced.
