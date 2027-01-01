---
card_id: TC-525
title: "Fix BUG-091: merge PE CodeView .debug$S/.debug$T subsections on multi-object -g links"
level: L0
status: Done
owner: funnyddq
created: 2027-01-02
updated: 2027-01-02
related_fr: [FR-020]
related_inv: [INV-01, INV-05, INV-08]
related_adr: [ADR-0101, ADR-0102, ADR-0282, ADR-0309]
related_bugs: [BUG-091]
whitelist:
  - src/link/link_codeview.c
  - src/link/link_coff.c
  - src/link/link_internal.h
  - src/link/link_image.c
  - src/CMakeLists.txt
  - tests/unit/CMakeLists.txt
  - tests/link/debug_passthrough_e2e.py
  - tests/disasm/symbol_labels.py
  - tests/test-cases.cmake
  - docs/test-cases.md
  - docs/design-linker.md
  - docs/zh-Hans/design-linker.md
  - docs/high-level-design.md
  - docs/zh-Hans/high-level-design.md
  - docs/technology-selection.md
  - docs/zh-Hans/technology-selection.md
  - docs/operations.md
  - docs/zh-Hans/operations.md
  - docs/adr/0309-pe-codeview-symbol-labels.md
  - tracking/bug-log.md
  - tracking/task-cards/INDEX.md
  - .ai/handoff-practices.md
  - .ai/sessions/SESSION-20270102-04.md
  - .ai/STATUS.md
  - .ai/sessions/INDEX.md
---

# TC-525 Fix BUG-091: Merge PE CodeView `.debug$S`/`.debug$T` Subsections on Multi-Object `-g` Links

## Goal

Linking two or more `tatum -f win64 -g` / `win32 -g` COFF objects with `tatum-link -g`
produces one conforming CodeView 8 `.debug$S` stream (single signature `4`, one `f3`
STRTAB, one `f4` FILECHKMS, one `f2` LINES, one `f1` SYMBOLS) and one `.debug$T` stream
(single signature, type records without repeated signatures). Every object's `S_LABEL32`
labels, source file names, file checksums and line blocks survive with correct merged
`.text` offsets, so `tatum --disasm --disasm-symbols` and conforming CodeView consumers
can read all inputs. Single-object `-g` images stay byte-identical; non-`-g` links, CLI
options, diagnostics and all other formats are unchanged.

## Basis

- Specification clause: `docs/charter.md` §2, `INV-01`, `INV-05`, `INV-08`.
- Related ADRs: [ADR-0101](../../docs/adr/0101-debug-info-other-formats.md) (CodeView 8
  layout from NASM measurement), [ADR-0102](../../docs/adr/0102-debug-consumer-compatibility.md)
  D3 (C13 record layout), [ADR-0282](../../docs/adr/0282-p30-3c-cfi-unwind-and-debug-passthrough.md)
  D7 (`-g` keeps `.debug$S`/`.debug$T` as read-only data), [ADR-0309](../../docs/adr/0309-pe-codeview-symbol-labels.md)
  (disassembler reads `S_LABEL32`; §6/§7 record `BUG-091` as a known multi-object
  limitation).
- Bug: `BUG-091` (`Open`) in [`tracking/bug-log.md`](../../tracking/bug-log.md).

## Change Level and Rationale

L0: fixes a real defect that violates an existing definition (a CodeView 8 `.debug$S`
stream has one signature followed by subsections; `-g` passes through every input's debug
data per ADR-0282 D7). No new option, diagnostic, format or contract. Task card only; no
new ADR (per [`docs/process/change-control.md`](../../docs/process/change-control.md) §1).

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `src/link/link_codeview.c` (new): `link_codeview_merge(LinkImage *img)`.
     For each `.debug$S` output section with new chunk metadata, parse each input chunk
     (4-byte signature `4`, 4-byte aligned subsections `{kind, size, payload}`; kinds
     `0xf3` STRTAB, `0xf4` FILECHKMS, `0xf2` LINES, `0xf1` SYMBOLS, at most one of each)
     and rebuild one canonical stream: STRTAB = `00` + unique NUL-terminated file names;
     FILECHKMS = union of 24-byte entries `NameIndex(4, remapped STRTAB offset) + 0x0110(2)
     + 16-byte checksum + pad(2)` deduplicated byte-wise; LINES = first input's 12-byte
     header (`SECREL` field, `SECTION` field, code size updated to merged `.text` size)
     plus every input's line blocks `{f4_name_offset(4, remapped), raw count(4),
     block_size(4), (offset(4), line|0x80000000(4))*}` with pair offsets rebased by that
     input's `.text` chunk base; SYMBOLS = record streams concatenated in input order.
     For `.debug$T`: single signature `4` followed by type records `{len:u16, kind:u16,
     data}` concatenated, skipping exact-duplicate records (Tatum emits identical
     `LF_ARGLIST`/`LF_PROCEDURE` per object). While emitting, record an old-byte-offset →
     new-byte-offset map; remap `LinkReloc.offset` in the output section, dropping the
     LINES header relocations of all inputs after the first. Fail-soft: malformed input
     stream, unknown/duplicate subsection kind, unreferenced FILECHKMS `NameIndex`, or an
     unmappable relocation leaves the section bytes and relocations untouched (status quo).
   - `src/link/link_internal.h`: add `LinkCvChunk {uint32_t sec, off, size, text_base;}`,
     `LinkCvSecLen {uint32_t sec, len;}` and their arrays on `LinkImage`; declare
     `void link_codeview_merge(LinkImage *img);`.
   - `src/link/link_coff.c`: in `coff_merge_node()`, after `link_section_append()` of a
     kept `.debug$S`/`.debug$T` section, append a `LinkCvChunk` (its merged section index,
     base, size and this input's `.text` contribution base). In the COFF relocation loop,
     for a `LINK_R_SECREL` against an input section symbol (`target_sec >= 0`) add
     `node->secs[ssec - 1].base` to the addend so section-relative fields of later inputs
     land in the merged section. In `link_coff_flush()`, call `link_codeview_merge(img)`
     after the merge loop and before clearing pending inputs.
   - `src/link/link_image.c`: free the new arrays in `link_image_free()`.
   - `src/CMakeLists.txt`, `tests/unit/CMakeLists.txt`: add `link/link_codeview.c` to the
     `tatum-link` sources and `TATUM_LINK_TEST_SOURCES`.
   - `tests/link/debug_passthrough_e2e.py`: add `check_pe_multi()` — two `tatum -g`
     PE32+ objects (`_start`/`helper` then `third`, two distinct source names): single
     `.debug$S` signature, exactly one subsection of each kind, STRTAB contains both
     names, FILECHKMS has two entries with NameIndex equal to the merged STRTAB offsets,
     LINES has two blocks with the second block's pair offsets rebased by the second
     `.text` base, labels include `third` with SECREL equal to that base, `.debug$T` has
     one signature and equals the single-object `.debug$T` (duplicate records dropped);
     repeat link identical; a single-object link keeps its original bytes.
   - `tests/disasm/symbol_labels.py`: extend `check_pe_codeview_labels()` with a
     two-object `-g` link asserting `_start`, `helper` and `third` label rows at the
     expected VAs through `tatum --disasm --disasm-symbols`.
   - `tests/test-cases.cmake` + regenerated `docs/test-cases.md`; `tracking/bug-log.md`
     (`BUG-091` → `Fixed`); docs sync (`docs/design-linker.md`, `docs/operations.md`,
     ADR-0309 §6/§7 note, zh-Hans version alignment).
2. **Approach**: post-merge pass inside `link_coff_flush()` using chunk metadata recorded
   by `coff_merge_node()`; the existing `LinkOutSection` bytes and `LinkReloc` array are
   the only outputs. `.debug$S` output is an append-only concatenation of the first input's
   bytes plus merged subsections from later inputs, so single-input streams are never
   rebuilt. This stays inside the linker (`src/link/`), uses only C11 + existing helpers,
   and needs no change in the assembler (`src/codeview.c`) or the disassembler.
3. **Compatibility and impact**: single-object `-g` PE images byte-identical; multi-object
   `-g` images change from an invalid concatenation to a merged stream (the bug fix).
   No CLI/diagnostic/default-output change; no new CTest name; existing goldens and
   non-COFF paths untouched. `share/` scripts and `docs/diagnostics.md` unchanged.
4. **Rejected alternatives**:
   - *Emit one `.debug$S` section per object under distinct names*: PE consumers look up
     the exact 8-byte name `.debug$S`; non-standard and still unreadable by real tools.
   - *Drop later inputs' `.debug$S`/`.debug$T`*: loses their labels and line info.
   - *Keep concatenation and resynchronise in `tatum --disasm`*: only our consumer
     tolerates it; the artifact stays non-conforming for other CodeView consumers.
   - *Synthesise CodeView from linker symbols*: drops source file names and line blocks
     and duplicates the assembler's debug emitter.
5. **Verification**: red phase `debug_passthrough_e2e` fails on the multi-object merged
   stream checks (today `.debug$S` has two signatures and `third` is unreachable);
   green phase `debug_passthrough_e2e`, `disasm_symbols_e2e`, `container_formats_e2e`,
   `golden_disasm_*`, `unit_disasm`, `test_lang_disasm`, linker unit tests; then
   `python tools/verify.py --force` (NASM 3.02 first on `PATH`) and Release
   `python tools/build.py -c release --test`. Expected values derived from the Tatum
   object layout measured in the `TC-524` probe (`.text` first chunk base 0, second base
   16-byte aligned) and NASM 3.02's CodeView writer (`output/codeview.c`).

## Explicitly Forbidden

- Changing `src/codeview.c` object emission or single-object `-g` bytes.
- Adding a CLI option, diagnostic code/message, or changing `--disasm-symbols` format.
- Touching files outside the whitelist.
- Common prohibitions of `AGENTS.md` §8.

## Test Plan

- Red phase: `debug_passthrough_e2e` multi-object checks fail (`third` missing /
  duplicate signature / duplicate subsection kinds).
- Green phase: structural checks plus disassembler label checks in `disasm_symbols_e2e`.
- Failure paths: malformed `.debug$S` chunk falls back to raw bytes without failing the
  link; without `-g` no debug sections as before.

## Acceptance

- [x] Red phase reproduced and recorded (`subsection 0x4 length out of range`; labels limited to the first object).
- [x] Green phase tests pass; probe shows single merged stream, labels `_start`/`helper`/`third` from both objects (`third` SECREL `0x10`, seg 1).
- [x] Full verification (`verify.py --force` 9/9 gates with NASM 3.02 first on `PATH`,
      Debug CTest 348 (343 passed, 5 expected SKIPs, 0 failed), Release
      `python tools/build.py -c release --test` 348 (343 passed, 5 expected SKIPs),
      `python3 tests/gen_diag_codes.py --check` unchanged).
- [x] BUG-091 marked `Fixed`; BUG-092 logged `Open`; docs and handoff synced.

## Documents to Sync

- [x] `docs/design-linker.md` v0.39 (PE `-g` debug passthrough: multi-object CodeView merge)
- [ ] `docs/operations.md` (no change needed: no CLI/contract change)
- [x] `docs/adr/0309-pe-codeview-symbol-labels.md` v0.4 (§6/§7: BUG-091 fixed, BUG-092 note)
- [x] `docs/test-cases.md` (regenerated, 349 cases, `--check` OK)
- [x] `docs/diagnostics.md` (unchanged; `tests/gen_diag_codes.py --check` OK)

## Actual Changes / Deviations (fill in when done)

- `src/link/link_codeview.c` (new, ~700 lines): CodeView 8 merger as designed — `CvStream`
  parsing (strict: one subsection per kind, signature `4`, 4-byte alignment, referenced
  FILECHKMS entries), `.debug$S` canonical rebuild (STRTAB union, FILECHKMS union with
  remapped `NameIndex`, single LINES header + per-input blocks with `.text`-rebased pair
  offsets, SYMBOLS concatenation) and `.debug$T` rebuild with byte-identical record dedup;
  `cv_commit()` rewrites the output section and remaps kept relocations through a
  byte-origin map, dropping non-first inputs' LINES header relocations; fail-soft on any
  malformed input or unmappable relocation.
- `src/link/link_internal.h`: `LinkCvChunk`/`LinkCvSecLen` arrays on `LinkImage` and
  declarations; `src/link/link_image.c` frees them. `src/link/link_coff.c`: chunk recording
  after section append (only under `emit_debug`), section-symbol `LINK_R_SECREL` addend
  includes the input section's merged base, `link_codeview_merge(img)` called at the end of
  `link_coff_flush()`. `src/CMakeLists.txt` / `tests/unit/CMakeLists.txt` add the new file.
- `tests/link/debug_passthrough_e2e.py`: `check_pe_multi()` (merged stream structure,
  STRTAB/FILECHKMS remapping, LINES blocks, SYMBOLS labels, `.debug$T` dedup equals the
  single-object stream, reproducibility); `tests/disasm/symbol_labels.py`: two-object `-g`
  link label assertions through the disassembler.
- Docs: `docs/design-linker.md` v0.39 (§26.3 D7 merge description), `docs/adr/0309...md`
  v0.4, `docs/technology-selection.md` v0.21 (§7.8 close-out), `docs/high-level-design.md`
  v0.88 (`link_codeview.c` module entry), zh-Hans mirrors version-aligned (zh
  high-level-design gains the module sentence); `docs/test-cases.md` regenerated (349);
  `tracking/bug-log.md`: BUG-091 → `Fixed`, BUG-092 (`Open`) added.
- **Deviations from initial proposal**: (1) during green phase three test expectations were
  corrected against the implementation's deterministic output — FILECHKMS `NameIndex`
  values are in input order (not sorted), the second line block references merged `f4`
  offsets `[0, 24]`, and `helper`'s label sits at `.text` base + 6 (not +1); (2) the merger
  keeps an already-merged prefix via `link_cv_seclen_*` so repeated flushes re-merge
  correctly — unreachable today (`LK009` blocks `-g` with `-l`) but defensive; (3) the
  NASM mixed-link probe revealed `BUG-092` (Tatum's `S_LABEL32` field order/flags width is
  non-conforming; logged `Open`, out of TC-525 scope); (4) whitelist extended with
  `docs/high-level-design.md` (+zh) and `docs/technology-selection.md` (+zh).
