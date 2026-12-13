---
title: "Assembler frontend -g DWARF debug info (stage one: ELF32/ELF64)"
adr_id: ADR-0099
version: 1.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0099 Assembler frontend -g DWARF debug info (stage one: ELF32/ELF64)

- **Status**: Accepted (TC-136 has approved a minimal ELF32/ELF64 subset)
- **Date**: 2026-11-26
- **Impact**: `include/tatum/tatum.h`, `src/cli.{c,h}`, `src/config.{c,h}`, `src/lang_run.{c,h}`, `src/lang_obj.{c,h}`, the new module `src/dwarf.{c,h}`, `tests/`, `syntax-v0.1.md` and controlled docs.
- **Related**: T8 (`docs/comparison/nasm-gap-analysis-2026-11.md` §1/§4), ADR-0052 D5 (`LangAsmSpans`), ADR-0063/0095 (`LangSrcMap` source coordinates), NASM 3.02 measurements, `pyelftools 0.33` (used only for verification, not a runtime dependency).

## 1. Background and evidence

NASM 3.02 `-h -F` measurements: ELF32/ELF64 default to DWARF, Mach-O defaults to DWARF, win32/win64 default to CodeView 8, and `-f bin` has no debug format. For the same source file containing `section .data` / `section .text` / `global _start`, the sections `-g` adds (`probe_dwarf.py` parses the ELF/COFF/Mach-O section tables directly in Python):

| Format | Sections added by `-g` |
| --- | --- |
| elf32 | `.debug_aranges`, `.rel.debug_aranges`, `.debug_pubnames` (empty), `.debug_info`, `.rel.debug_info`, `.debug_abbrev`, `.debug_line`, `.rel.debug_line`, `.debug_frame` (empty), `.debug_loc` (empty) |
| elf64 | same as above, with `rel` replaced by `rela` |
| win32/win64 | `.debug$S`, `.debug$T` (CodeView, not DWARF) |
| macho32/64 | `__debug_abbrev`, `__debug_info`, `__debug_line`, `__debug_str` |
| bin | `-g` is meaningless |

`pyelftools 0.33` parsing the DWARF semantics of a NASM elf64 artifact (`probe_dwarf_pyelftools.py`):

```text
CU version=3
  DW_TAG_compile_unit: low_pc=0, high_pc=11, stmt_list=0,
    name=<source file>, comp_dir=<source file directory>, producer='NASM 3.02',
    language=32769 (DW_LANG_Mips_Assembler)
  DW_TAG_subprogram: low_pc=0, frame_base=[]
line program:
  addr=0x0 line=7 file=1;  addr=0x5 line=8;
  addr=0xa line=9;         addr=0xb end_sequence
```

That is, three exception rules: ① DWARF **version 3**; ② both the CU and function DIEs carry `low_pc`, and `high_pc` is a CU-exclusive constant; ③ the line table records only **statements that produce bytes**, addresses come from section offsets, and `bits`/labels that produce no bytes do not enter the table.

Tatum today: no debug info output at all. But the two pieces of necessary data are already at hand:

- `LangAsmSpan` (ADR-0052 D5) records `line` (source line), `sec`, `addr`, `len` and `bytes` per statement, sharing its source with the `-l` listing; `collect_spans()` has already filled them in from `ir->v[i].line` and the section layout.
- `LangSrcMap` (ADR-0063/0095) maps the intermediate stream's `%line` to source files and source lines; `lang_srcmap_find()` is the sole criterion, and ADR-0097 has confirmed no second copy may be established.

So this card does not need to reinvent the position criterion; it only lacks the step of "encoding the spans into DWARF sections".

## 2. Decision

### D1 Stage one covers only ELF32/ELF64 DWARF 3

`-g` takes effect for `-f elf32`/`-f elf64`; the combinations `-f bin`/win32/win64/macho32/macho64 report a usage error (reusing `CL006`, no new diagnostic code). Reasons:

- ELF is the default path of NASM `-g` and the path with the most complete DWARF semantics;
- win goes through CodeView 8 and Mach-O through a different section layout; these are independent subsystems and should not be crammed into one card;
- covering all formats at once would let the verification matrix and regression risk spiral out of control.

Later formats get their own cards and are outside this card's scope.

### D2 Minimal usable DIEs and line table, no chasing empty sections

Generate 4 sections: `.debug_info`, `.debug_abbrev`, `.debug_line`, `.debug_aranges`. Address fields within each section go through `LangObjReloc`, letting the writer's existing `.rela.*` mechanism produce the relocation sections automatically.

The DIE set takes only: one `DW_TAG_compile_unit` (attributes `producer`/`name`/`comp_dir`/`language`/`low_pc`/`high_pc`/`stmt_list`) and one `DW_TAG_subprogram` per global `function` symbol (`low_pc`/`high_pc`/ `external`). Do not generate `.debug_frame`, `.debug_loc` or `.debug_pubnames` (NASM leaves these three empty anyway); do not generate local-variable or type DIEs.

The line table uses the DWARF 3 line program: `DW_LNE_set_address` + `DW_LNS_advance_line` + `DW_LNS_copy`, ending with `DW_LNE_end_sequence`; the file table has only the source file entry (0-based).

### D3 Coordinates come from span + srcmap, no new position criterion

Each span's `line` is first converted to a source line and source file via `lang_srcmap_find()`; when no marker is found, use the `-g` entry's file name and the raw `line`. It is allowed for multiple statements in a macro body to land on the same source line (NASM does the same). Do not parse source text, and do not write another `%line` recognizer — ADR-0097 §3 has rejected that path.

### D4 Debug sections are added as ordinary `LangObjSection`s

`lang_obj_add_section()` already supports arbitrary section names, `PROGBITS`, `align` and relocations; the ELF writer iterates all sections to lay out data automatically, generate `.rela.<name>` and fill shstrtab. So the writer's section model is not extended; debug sections are simply appended after successful assembly. Requirement: **object bytes show zero change without `-g`** (all existing goldens and the byte-for-byte criterion are the guard).

### D5 CLI/API and configuration

Add `-g` / `--debug-info` (boolean, off by default) and `TatumOptions.debug_info`. The config-file key is `debug-info`, following the command line > config > default precedence, and `--show-config` outputs this key. Mutually exclusive with `-E`/`--dump-tokens`/`--disasm` (`CL006`).

### D6 The verification criterion is semantic comparison, not byte-for-byte

NASM and this project differ in producer, source-file absolute paths and section order, so a byte-for-byte comparison of DWARF is meaningless. The criterion has three layers:

1. **Structural validity**: `pyelftools` can parse the CU and line table without exceptions;
2. **Semantic consistency**: for the same source file, Tatum and NASM produce the same line-table `(address → source line)` sequence, and `DW_AT_low_pc`/`high_pc` match the section layout;
3. **Zero regression**: without `-g`, all goldens, the three criteria and the seven gates show zero change.

This machine has no gdb/readelf/objdump, so end-to-end debugger verification is beyond this card's capability; `pyelftools` is installed only on the development machine and is not a runtime dependency or part of the build gate.

## 3. Rejected paths

- **Cover all formats at once**: win's CodeView and Mach-O's section layout are independent subsystems, and merging them would pollute the verification matrix (the same type of mistake as ADR-0097 §3).
- **Byte-for-byte comparison against NASM's DWARF sections**: producer/paths differ, and NASM itself writes absolute paths into `.debug_*` — comparing would only force this project to copy meaningless details.
- **Introduce a runtime DWARF library**: the project has no third-party runtime dependencies; hand-encoding ULEB128 and a fixed DIE layout is enough to cover this card's scope.
- **Re-recognize `%line` from source text**: the position criterion must be single-copy in `lang_srcmark_parse()` (ADR-0097 §3).

## 4. Risks and re-review triggers

- DWARF 3 consumer compatibility cannot be verified on a local gdb; if a Linux /macOS environment becomes available later, add one gdb `info line` / `list` measurement and record the result back in this section.
- The source-line mapping for macro expansion and `%include` may differ in detail from NASM; the first version's tests cover only single files and hand-written `%line` markers, with `%include` scenarios listed as a known boundary.
- If the first version's artifact is judged corrupt by `pyelftools`, or the line-table semantic comparison exceeds 1 difference, pause and come back to this section for review, rather than letting it through by relaxing the criterion.

## 5. Follow-ups (not in this card)

- CodeView 8 (`.debug$S`/`.debug$T`) for `-f win32/win64`;
- `__debug_*` for `-f macho32/macho64`;
- Local-variable/type DIEs, `.debug_frame`, compressed line tables;
- `-w`/`-Werror` warning grading (the other half of T8, a separate card).
