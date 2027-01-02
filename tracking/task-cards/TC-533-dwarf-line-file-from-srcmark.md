---
card_id: TC-533
title: "Fix BUG-094: DWARF line-table file name follows the %line source marker"
level: L0
status: Done
owner: funnyddq
created: 2027-01-02
updated: 2027-01-02
related_fr: [FR-105]
related_inv: [INV-01, INV-08]
related_adr: [ADR-0099]
related_bugs: [BUG-094]
whitelist:
  - src/lang_ir.c
  - src/lang_ir.h
  - src/dwarf.c
  - src/dwarf.h
  - tests/unit_tests/__init__.py
  - docs/design-frontends.md
  - docs/guide-user-manual.md
  - docs/zh-Hans/guide-user-manual.md
  - CHANGELOG.md
  - tracking/bug-log.md
  - tracking/task-cards/TC-533-dwarf-line-file-from-srcmark.md
  - tracking/task-cards/INDEX.md
  - .ai/handoff-practices.md
  - .ai/sessions/SESSION-20270102-10.md
  - .ai/STATUS.md
  - .ai/sessions/INDEX.md
---

# TC-533 Fix BUG-094: DWARF Line-Table File Name Follows the `%line` Source Marker

## Goal

When a Tatum-dialect input carries `%line <line> "<file>"` source markers (as emitted by
`matum -g`), the ELF/Mach-O DWARF CU `DW_AT_name` and the line table's single
`file_names` entry use the marker's file name instead of the assembler input path, so
`readelf --debug-dump=decodedline` and `gdb -ex "break app.mtm:3"` resolve the original
source file. Inputs without `%line` markers keep the input path, and non-`-g` object
bytes are unchanged.

## Basis

- Specification clause: `docs/charter.md` §5 `INV-01`; `docs/syntax-v0.1.md` §8.1 (source
  positions for diagnostics, listings and debug line tables).
- Design section: `docs/design-frontends.md` §2 `-g, --debug-info`;
  `docs/guide-user-manual.md` §8.3.
- ADR: `ADR-0099` D3 ("each span's line is converted to a source line and source file via
  `lang_srcmap_find()`; when no marker is found, use the `-g` entry's file name") with D2
  (single `file_names` entry).
- Cross-repo handoff: `.ai/inbox/2027-01-02-matum-dwarf-line-file-from-srcmark.md`
  (matum `BUG-180` / `TC-0363`; matum `ADR-0071`), measured with `readelf 2.46` and
  `gdb 17.1` on Ubuntu.
- Bug: `BUG-094` in [`tracking/bug-log.md`](../../tracking/bug-log.md).

## Change Level and Rationale

L0: the behavior is already required by `ADR-0099` D3; the implementation only consulted
`LangSrcMap` for the source line and ignored the marker's file name. No new option,
diagnostic, format or contract; no ADR.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `src/lang_ir.h` / `src/lang_ir.c`: add `lang_ir_debug_file(ir, stmt_index)`, the file
     companion of `lang_ir_debug_line()` (same `lang_srcmap_find()` criterion, returns
     `NULL` when no marker with a non-empty file governs the statement).
   - `src/dwarf.c`: resolve the single debug file name once per emit — the file of the
     marker governing the first byte-producing `.text` span, else the input `name` — and
     pass it to both `emit_info()` (`DW_AT_name`) and `emit_line()` (`file_names` entry).
   - `src/dwarf.h`: comment the file-name resolution.
   - `tests/unit_tests/__init__.py`: add DWARF file-name tests for ELF64 (marker file,
     no-marker fallback, deterministic single-entry choice for multi-file markers) and
     Mach-O 64.
2. **Approach**: reuse `LangSrcMap` / `lang_srcmap_find()` (no second `%line` parser,
   ADR-0097 §3). Keep the single-entry `file_names` table of ADR-0099 D2; the entry is the
   source file of the first emitted line-table row, deterministic when markers name
   several files. CodeView is outside this card (the handoff scoped DWARF; matum is ELF).
3. **Compatibility and impact**: `-g` DWARF output changes only when a governing `%line`
   marker names a file other than the input path (intended; no Golden covers such input).
   Inputs without `%line` markers are byte-identical; non-`-g` output is untouched. No
   public API or CLI change.
4. **Rejected alternatives**:
   - *Multi-entry `file_names` table with `DW_LNS_set_file`*: extends ADR-0099 D2's
     single-entry contract (L2, new ADR) and is unnecessary for matum's per-module
     objects; left as a documented limitation.
   - *Read the first `%line` text by hand in `dwarf.c`*: duplicates the position
     criterion that ADR-0097 §3 forbids duplicating.
5. **Verification**: new tests fail against the current binary (file entry is the temp
   input path); green after the change. `python tests/unit_tests.py -k dwarf`; full
   Debug/Release CTest on Windows; on Ubuntu (`ubuntu` host, `readelf 2.46` / `gdb 17.1`)
   assemble a marked input with the rebuilt `tatum -g` and check
   `readelf --debug-dump=decodedline` lists the marker file and `break <file>:3` stops.

## Explicitly Forbidden

- Changing `%line` parsing, diagnostics, listing line numbers, or CodeView output.
- Changing non-`-g` object bytes or existing DWARF bytes for inputs without markers.
- Editing generated artifacts or Goldens to make tests pass.

## Test Plan (fill in before implementation)

- Tests added/modified: `tests/unit_tests/__init__.py` —
  `TestDwarfDebugInfo.test_elf64_dwarf_file_name_follows_line_marker`,
  `test_elf64_dwarf_file_name_defaults_to_input`,
  `test_elf64_dwarf_file_name_single_entry_first_row`,
  `TestMachoDebugInfo.test_macho64_dwarf_file_name_follows_line_marker`.
- Red-phase command and expected failure: `python tests/unit_tests.py --tatum
  build/debug/bin/tatum.exe -k dwarf` — file-name assertions fail (`t.asm` path instead
  of `app.mtm`).
- Failure paths: no-marker fallback keeps the input path; multi-file markers still emit
  one deterministic `file_names` entry.

## Acceptance

- [x] Red phase: tests written first and seen failing (record command + failure count)
- [x] Green phase: the relevant tests all green after implementation (record command + pass count)
- [x] Full verification run per the matching row of `AGENTS.md` §2.2 (core code row: failing test first, module tests, full Debug/Release ctest)
- [x] Generated artifacts regenerated and passing their check scripts (`.ai` indexes via `gen_ai_index.py`)
- [x] Controlled documents bumped and this card did only one `+0.1` round
- [x] Commit message contains a type prefix and a number anchor
- [x] No new compiler warnings
- [x] Ubuntu `readelf`/`gdb` evidence recorded

## Documents to Sync

- [x] `docs/design-frontends.md` (+0.1)
- [x] `docs/guide-user-manual.md` (+0.1, zh-Hans mirror aligned)
- [x] `CHANGELOG.md` Unreleased `Fixed` entry
- [x] `.ai/handoff-practices.md` §5 entry
- [x] `.ai/sessions/SESSION-20270102-10.md` handoff record
- [x] Receipt written to `matum/.ai/inbox/`; incoming note removed from `.ai/inbox/`

## Actual Changes / Deviations (fill in when done)

- `src/lang_ir.h` / `src/lang_ir.c`: added `lang_ir_debug_file(ir, stmt_index)`, the file
  companion of `lang_ir_debug_line()`; same `lang_srcmap_find()` criterion, returns the
  marker's non-empty file or `NULL`.
- `src/dwarf.c`: new `dwarf_source_file(ir, spans, text_sec, fallback)` picks the file of
  the marker governing the first byte-producing `.text` span, else `fallback`; the
  resolved name feeds both `emit_info()` (`DW_AT_name`) and `emit_line()` (the single
  `file_names` entry) in `dwarf_emit_elf()` and `dwarf_emit_macho()`. The line-table row
  lines themselves still come from `lang_ir_debug_line()`.
- `src/dwarf.h`: comment on the file-name resolution only.
- `tests/unit_tests/__init__.py`: shared `LINE_MARKED_SRC`; `_line_file_names()` and
  `_cu_name()` parsers for ELF, `_macho_line_file_names()` for Mach-O; four new tests
  (`test_elf64_dwarf_file_name_follows_line_marker`,
  `test_elf64_dwarf_file_name_defaults_to_input`,
  `test_elf64_dwarf_file_name_single_entry_first_row`,
  `test_macho64_dwarf_file_name_follows_line_marker`). `TestWinDebugInfo` inherits the
  ELF group, so `-k dwarf` runs them three times (ELF + inherited repeats); no CodeView
  behavior changed.
- Docs: `docs/design-frontends.md` 0.8 → 0.9; `docs/guide-user-manual.md` 0.63 → 0.64
  with `docs/zh-Hans/guide-user-manual.md` version-aligned; `CHANGELOG.md` Unreleased
  `Fixed`; `.ai/handoff-practices.md` §5; `tracking/bug-log.md` `BUG-094` (Fixed);
  `.ai` indexes regenerated with `tools/gen_ai_index.py`.
- Evidence:
  - Red (pre-change `build/debug/bin/tatum.exe`): `python tests/unit_tests.py --tatum
    build/debug/bin/tatum.exe --no-color -k
    "elf64_dwarf_file_name|macho64_dwarf_file_name"` → Ran 10 tests, 7 failed (the
    file-name assertions read the temp input path `…\t.asm` instead of `app.mtm` /
    `first.mtm`). `TEMP`/`TMP` pointed at `temp/pytest-tmp` because the host security
    layer blocks `tatum.exe` writing into the system Temp directory.
  - Green (after rebuild): same `-k` selection plus the neighbouring DWARF line/row and
    macro-line tests (18 tests) → OK.
  - Ubuntu (`ubuntu` 192.168.138.128, `readelf 2.46`, `gdb 17.1`): built `tatum` and
    `tatum-link` Release from the working tree in `/tmp/tatum-094`, assembled
    `app.asm` (three `%line 2/3/4 "app.mtm"` spans around `mov eax, 60`, `xor edi, edi`,
    `syscall`) with `--no-config --syntax=tatum -f elf64 -g -o app.o`, linked with
    `tatum-link -g -e _start -o app app.o`. `readelf --debug-dump=decodedline app.o` and
    `app` both list `CU: app.mtm:` with `app.mtm` rows 2/3/4 (addresses 0x4000b0 /
    0x4000b5 / 0x4000b7 in `app`); `gdb -q -batch -ex "set pagination off" -ex "break
    app.mtm:3" -ex "run" -ex "bt" -ex "info line *\$pc" -ex "list" ./app` stops at
    `Breakpoint 1, _start () at app.mtm:3`, `#0 _start () at app.mtm:3`, `Line 3 of
    "app.mtm" starts at address 0x4000b5 ... ends at 0x4000b7` and lists the `app.mtm`
    source text. GDB's `unsupported version 3, ignoring` note for `.debug_aranges` is
    pre-existing and unrelated.
  - Linker warning `link_script.c:736:32 -Wtautological-compare` on the Ubuntu Release
    build is pre-existing and outside this card.
  - macOS (`silverfox`, macOS 11.7.11): native `dwarfdump` on a marked Mach-O 64 object
    lists `DW_AT_name`/`file_names` as `app.mtm` with rows 2/3/4; new tests 10/10 OK;
    full Release CTest 351/351 passed (14 host-dependent SKIPs) using Python 3.10 via
    `-DPython3_EXECUTABLE=/usr/local/opt/python@3.10/bin/python3.10`. Only warning is
    pre-existing `src/link/link_pe.c:373` `-Wswitch`.
- Deviations: none on the implementation plan. CodeView (`src/dbg.c`) still uses the
  input path (outside the handoff scope). Multi-file `%line` inputs keep the single
  `file_names` entry (first emitted row wins), as planned and documented.
- Commit: `fix(obj): TC-533 BUG-094 DWARF line-table file name follows %line source marker`
  (SHA recorded in `.ai/sessions/SESSION-20270102-10.md` once committed).
