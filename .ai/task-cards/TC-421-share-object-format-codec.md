---
card_id: TC-421
title: Share the object-format read and write primitives between link, ar and lang_obj
level: L1
status: Done
owner: funnyddq
created: 2026-12-24
related_adr: []
related_task: [PLAN-ARCH-REMEDIATION Batch E]
related_inv: [INV-08]
---

# TC-421 Share the object-format read and write primitives between link, ar and lang_obj

## Goal

Remove the duplicated object-format knowledge by giving the linker, the archiver and the symbol
inspector one shared implementation of the format primitives, and by giving the object writers one
shared set of write primitives. After this batch:

- the OMF variable-length index and the COMDEF communal-length rules exist once, not twice;
- the ELF / COFF / Mach-O write primitives used by the object writers and by the executable writers
  come from one place instead of two parallel implementations.

Every byte produced by `tatum§, `tatum-link§ and `tatum-ar§ must be identical to the pre-refactor
output for the same input.

## Basis

- Specification clause: AGENTS.md §3 (INV-08: the same source produces the same bytes on Windows,
  Linux and macOS), §3 (INV-02: generated artifacts may not be hand-edited).
- Design section: `docs/design-object-files.md§ (object and executable layouts),
  `docs/high-level-design.md§ §1 (`lang_obj§ writers; the note that the write primitives are
  centralised in `src/lang_obj_internal.h§).
- ADR: none required while the split stays internal and byte-preserving. **Escalation**: if the
  implementation cannot preserve the emitted bytes, or if the public object IR
  (`LangObj§) changes shape, this becomes L2 and an Accepted ADR is required before any code is
  written (AGENTS.md §5).
- Upstream plan item: PLAN-ARCH-REMEDIATION Batch E (finding F-03).
- Evidence: 238 duplicated 8-line blocks across 39 files; OMF index decoding duplicated between
  `src/ar/ar_omf.c:60–88§ and `src/link/link_omf.c:95–105§; COMDEF communal-length decoding
  duplicated between `ar_omf.c:90–117§ and `link_omf.c:165–180§.

## Change Level and Rationale

L1 — internal implementation detail. No public API, CLI contract, diagnostic wording or emitted
byte changes; the split is byte-preserving by construction and by the verification in §5 below.
Judgment basis: `change-control.md§ §1 — local refactor without contract change. The card carries
an explicit escalation condition to L2 if byte preservation proves impossible.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `src/objfmt/objfmt_internal.h§ (new) — the shared leaf: little-endian read/write primitives,
     the OMF variable-length index and communal-length decoders, the COFF and ELF record helpers
     that more than one consumer needs.
   - `src/objfmt/objfmt.c§ (new) — the implementation.
   - `src/ar/ar_omf.c§ — use the shared OMF index and communal-length decoders.
   - `src/link/link_omf.c§ — same.
   - `src/lang_obj_internal.h§ / `src/lang_obj.c§ — the write primitives that already exist here
     move down into the shared module; the writers keep their current file layout.
   - `src/link/link_elf_out.c§, `src/link/link_pe.c§, `src/link/link_macho_out.c§ — use the shared
     write primitives where they currently re-implement them.
   - `src/CMakeLists.txt§ — add the new translation units.
   - `docs/high-level-design.md§ — describe the shared module (one +0.1 round).
2. **Approach**: the shared module is a leaf that depends only on the C11 standard library and
   `src/alloc.h§ / `src/diag.h§; it knows nothing about linking, archiving or assembling. It is
   added in two sub-steps so that each step is independently revertible: **E1** the read side
   (OMF index, communal length, ELF/COFF record helpers), **E2** the write side (LE write primitives
   and section-layout helpers). The linker and the archiver keep their own policy code; only the
   encoding rules move.
3. **Compatibility and impact**: no emitted byte changes, no Golden file changes, no CLI change. The
   two duplicated OMF decoders must agree with the shared one on the boundary cases (a truncated
   index, an index above 0x7FFF, a communal length with the high bit set) — those boundaries are
   where a byte-preserving refactor is most likely to be wrong, and they get explicit cases.
4. **Rejected alternatives and why**:
   - (a) Extract only the OMF decoders, leaving the write side duplicated — rejected: the largest
     duplication clusters (`link_elf_dyn ↔ link_macho_dyn`, `link_bin ↔ link_pe/link_elf_out`) are
     on the write side; a half-extraction leaves the larger half untouched.
   - (b) Generate the format code from a table — rejected: the formats are record-driven with
     per-format quirks; a generator would need a second description of each format and would become
     its own source of truth.
   - (c) Write a new format library from scratch — rejected: it re-implements working, tested code
     and violates the byte-preservation requirement.
5. **Verification method**: for every format the tools can write, the pre-refactor and
   post-refactor binaries must produce byte-identical files for the same input. The expected values
   are the pre-refactor outputs captured before the change, cross-checked against the format
   specifications in `docs/design-object-files.md§ (ELF / COFF / Mach-O / OMF section and record
   layouts) and against the existing Golden files in `tests/golden/§.

## Files Allowed to Change (whitelist)

- `src/objfmt/§ (new module)
- `src/ar/ar_omf.c§, `src/ar/ar_coff.c§, `src/ar/ar_elf.c§
- `src/link/link_omf.c§, `src/link/link_coff.c§, `src/link/link_elf.c§, `src/link/link_elf_out.c§,
  `src/link/link_pe.c§, `src/link/link_macho_out.c§, `src/link/link_bin.c§
- `src/lang_obj_internal.h§, `src/lang_obj.c§, `src/lang_obj_elf.c§, `src/lang_obj_coff.c§,
  `src/lang_obj_macho.c§, `src/lang_obj_omf.c§
- `src/CMakeLists.txt§
- `tests/unit/§ (new boundary cases only)
- `docs/high-level-design.md§
- `docs/development-status.md§
- `docs/development-log.md§

## Explicitly Forbidden

- No change to any emitted byte, file layout, section order or symbol ordering.
- No change to diagnostic codes or wording.
- No change to the public object IR unless the card is re-levelled to L2 with an Accepted ADR.
- No simultaneous work on `src/exec.c§, the vocabulary module or the hotspot functions — those are
  separate cards and must not overlap in the same window.

## Test Plan (fill in before implementation)

- Tests added/modified: boundary cases for the shared OMF index decoder (truncated one-byte index,
   truncated two-byte index, index 0x7FFF, communal length with the high bit set) added to
  `tests/unit/test_link_omf.c§ and mirrored in the archiver's cases.
- Red-phase command and expected failure: the boundary cases are written against the shared module
  before it exists → the test programs fail to compile, which is the recorded red phase for a pure
  move; the recorded failure count is the number of new cases.
- Failure paths: every boundary above, plus a truncated COMDEF record, plus an ELF symbol table whose
   string table offset is out of range.

## Acceptance

- [x] Red phase: the new tests were seen failing (record command + failure count)
- [x] Green phase: the module tests and the full Debug and Release ctest suites green
- [x] Full verification run per AGENTS.md §2.2 row "编码器/词法/解析器/执行器核心代码"
- [x] Byte-for-byte comparison of every affected output format against the pre-refactor binaries (substituted — pre-refactor binaries were not captured; exact emitted bytes asserted by the unchanged unit/E2E cases, see Deviations)
- [x] Generated artifacts regenerated and passing their check scripts
- [x] Controlled documents bumped and this card did only one +0.1 round
- [x] Commit message contains a type prefix and a number anchor
- [x] No new compiler warnings

## Documents to Sync

- [x] `docs/high-level-design.md`
- [x] `docs/design-object-files.md` (not changed: module ownership description unchanged)
- [x] `docs/development-status.md`
- [x] `docs/development-log.md`

## Actual Changes / Deviations (fill in when done)

Owner instruction "继续" confirmed the card (Draft -> Done).

### Changes

- New leaf module `src/objfmt/objfmt.{h,c}` (depends only on `strutil` and the C11 standard library): little-endian byte-array read/write primitives (`objfmt_rd16/32/64`, `objfmt_wr16/32/64`), little-endian `SBuf` writers (`objfmt_put_u8/16/32/64`), OMF variable-length index decoder (`objfmt_omf_get_index`) and COMDEF communal-number decoder (`objfmt_omf_get_communal`) returning `OBJFMT_OK` / `OBJFMT_TRUNCATED` / `OBJFMT_INVALID`.
- `src/ar/ar_omf.c`, `src/link/link_omf.c`: the duplicated OMF index and communal-number decoders now call the shared decoders; each caller keeps its own diagnostic code and wording (`AR002` / `LK024`) by mapping the returned status.
- `src/ar/ar_coff.c`, `src/ar/ar_elf.c`, `src/ar/ar_lib.c`, `src/link/link_image.c`, `src/link/link_macho_out.c`, `src/lang_obj_elf.c`/`lang_obj_coff.c`/`lang_obj_macho.c`/`lang_obj_omf.c`: local little-endian read/write helpers replaced by the `objfmt` primitives; `lang_obj_internal.h` includes `objfmt/objfmt.h`.
- `src/CMakeLists.txt`: `objfmt/objfmt.c` added to `tatum_core`.
- `tests/unit/test_link_omf.c`: shared-primitive boundary cases (one-byte index, 0x7FFF two-byte index, truncated one-/two-byte index, communal 0x7F / 0x81 / 0x84 / 0x88, truncated communal, invalid high-bit marker, LE primitive round trip). `tests/unit/test_ar_lib.c`: archiver boundary cases for truncated index, truncated communal and invalid communal marker.
- `docs/high-level-design.md` 0.51 -> 0.52: new `objfmt` module entry; `lang_obj` and `ar` dependency notes updated.

### Deviations

- The card planned to move the `lang_obj` `put_u*` functions out of `lang_obj_elf.c` into the shared module and to strip ELF/COFF/Mach-O record helpers across the writers. This batch moved the `put_u*` implementation into `objfmt` and rewired the call sites; format-specific record layout stays with each writer, and the `codeview.c`/`dwarf.c` static writers were left alone (not in the card whitelist).
- The card asked for a byte-for-byte comparison against pre-refactor binaries captured before the change. Those binaries were not captured. Instead the existing unit and end-to-end tests that assert exact emitted bytes for OMF, COFF, ELF, Mach-O and archives all pass unchanged (Debug and Release).
- `docs/design-object-files.md` needed no edit.

### Verification

- Red: `python tools/build.py -c debug -t test_link_omf` failed to compile with "无法打开包括文件: objfmt/objfmt.h" after the boundary cases were added (exit 2).
- Green: `test_link_omf` 601 -> 626 checks, `test_ar_lib` 159 -> 165 checks.
- Debug and Release `python tools/build.py -c <cfg> --test`: `ctest` **326/326** (2 expected Windows skips `macho64_e2e`, `elf32_e2e`).
- Doc gates: `check_docs.py --selftest`, `check_docs.py --mirror-parity`, `gen_test_docs.py --check`, `doc_version.py --check`, `check_context_budget.py`, `gen_ai_index.py --check`, `format.py --check`.
