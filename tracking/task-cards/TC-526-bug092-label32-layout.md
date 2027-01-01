---
card_id: TC-526
title: "Fix BUG-092: emit S_LABEL32 in the canonical CodeView field order (writer + decoder)"
level: L0
status: Done
owner: funnyddq
created: 2027-01-02
updated: 2027-01-02
related_fr: [FR-020]
related_inv: [INV-01, INV-05, INV-08]
related_adr: [ADR-0102, ADR-0309]
related_bugs: [BUG-092]
whitelist:
  - src/codeview.c
  - src/disasm_symbols.c
  - tests/unit_tests/__init__.py
  - tests/link/debug_passthrough_e2e.py
  - tests/disasm/symbol_labels.py
  - docs/adr/0309-pe-codeview-symbol-labels.md
  - docs/technology-selection.md
  - docs/zh-Hans/technology-selection.md
  - tracking/bug-log.md
  - tracking/task-cards/INDEX.md
  - .ai/handoff-practices.md
  - .ai/sessions/SESSION-20270102-05.md
  - .ai/STATUS.md
  - .ai/sessions/INDEX.md
---

# TC-526 Fix BUG-092: Emit `S_LABEL32` in the Canonical CodeView Field Order (Writer + Decoder)

## Goal

Tatum's CodeView `S_LABEL32` records match the canonical layout used by NASM 3.02 and
LLVM: `offset(u32, SECREL) @4`, `segment(u16, SECTION) @8`, `flags(u8) @10`, NUL-terminated
name at record offset 11 (payload after the 4-byte record header: offset @0, segment @4,
flags @6, name @7). The assembler writer and the `--disasm` decoder change in the same
commit, so tatum-produced `-g` images keep working end to end and NASM-produced `.debug$S`
records become decodable. Label-row output for tatum-produced images is unchanged; no CLI,
diagnostic or default-output change.

## Basis

- Specification clause: `docs/charter.md` §2, `INV-01`; CodeView 8 `S_LABEL32` layout per
  NASM 3.02 `output/codeview.c` and LLVM `SymbolRecordMapping.cpp` (evidence recorded in
  `BUG-092`).
- Related ADRs: [ADR-0102](../../docs/adr/0102-debug-consumer-compatibility.md) D3 (fixed
  segment width 4→2 and SECREL/SECTION relocation types but kept the flags-first u32 —
  root cause), [ADR-0309](../../docs/adr/0309-pe-codeview-symbol-labels.md) (decoder;
  §5/§6/§7 record `BUG-092` as an open limitation and review trigger).
- Bug: `BUG-092` (`Open`) in [`tracking/bug-log.md`](../../tracking/bug-log.md).

## Change Level and Rationale

L0: fixes a real defect that violates an existing definition (the CodeView 8 `S_LABEL32`
record layout). No new option, diagnostic, format or contract. Task card only; no new ADR
(per [`docs/process/change-control.md`](../../docs/process/change-control.md) §1).

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `src/codeview.c`: in the `f1` SYMBOLS `S_LABEL32` loop, drop the leading
     `put_u32(&s, 0)` flags field and emit `put_addr_field(SECREL)` →
     `put_u16_field(SECTION)` → `put_u8(0)` flags → name; update the comment.
   - `src/disasm_symbols.c`: in `collect_cv_symbols()`, decode the canonical layout —
     `offset = rd32(rec + 4)`, `segment = rd16(rec + 8)`, name at `rec + 11`, minimum
     total record size `12`; update the field comment.
   - `tests/unit_tests/__init__.py`: replace `test_win64_label32_segment_is_u16` with
     `test_win64_label32_canonical_layout` asserting the full payload layout
     (offset @0, segment @4, flags byte @6, NUL-terminated name @7). Red first.
   - `tests/link/debug_passthrough_e2e.py`: `cv_labels()` unpacks `<IH` (offset @0,
     segment @4) plus flags byte @6 and reads the name from offset 7.
   - `tests/disasm/symbol_labels.py`: docstring layout wording only; end-to-end
     assertions unchanged (they go through `--disasm` output, not raw bytes).
   - Docs: `docs/adr/0309-*.md` v0.5 (§5 decoder description, §6 TC-526 results, §7 drop
     the BUG-092 trigger), `docs/technology-selection.md` §7.8 + zh-Hans mirror (layout
     wording and close-out), `tracking/bug-log.md` (`BUG-092` → `Fixed`), handoff files.
2. **Approach**: writer and decoder change together in one commit; no dual-format
   sniffing, no compatibility mode. `put_addr_field`/`put_u16_field` record relocations
   from the current buffer position, so relocations follow the reorder automatically.
3. **Compatibility and impact**: win64/win32 `-g` COFF objects and PE images change
   `.debug$S` bytes (each `S_LABEL32` shrinks 3 bytes; later subsection offsets shift).
   No Golden captures these bytes (unit/e2e tests parse live output). Label rows for
   tatum-produced images unchanged; NASM 3.02-produced records become decodable.
4. **Rejected alternatives**:
   - *Dual-format sniffing in the decoder*: the spec layout is unambiguous and the old
     layout is defective bytes; dual parsing would forever accept non-conforming records
     and misread ambiguous ones (violates INV-01).
   - *Decoder-only fix*: the writer would keep emitting bytes MSVC/LLVM consumers cannot
     read; the artifact stays non-conforming.
   - *Version/feature flag*: no consumer needs the old bytes; adds a permanent compat
     surface for a defect.
5. **Verification**: red phase `test_win64_label32_canonical_layout` fails against the
   current writer; green phase manual probe hexdumps the record
   (`offset@4 / segment@8 / flags@10 / name@11`), a NASM 3.02 `-g` win64 object linked
   with `tatum-link -g` yields label rows through `--disasm-symbols`, and
   `debug_passthrough_e2e` + `disasm_symbols_e2e` pass; then
   `python tools/verify.py --force` (NASM 3.02 first on `PATH`) and Release
   `python tools/build.py -c release --test`.

## Explicitly Forbidden

- Changing any CodeView record or subsection other than `S_LABEL32`'s field order.
- Adding a CLI option, diagnostic code/message, or changing `--disasm-symbols` output.
- Touching files outside the whitelist.
- Common prohibitions of `AGENTS.md` §8.

## Test Plan

- Red phase: `test_win64_label32_canonical_layout` fails (old layout writes flags u32
  first, name at payload offset 10).
- Green phase: the same test passes; `debug_passthrough_e2e` and `disasm_symbols_e2e`
  pass unchanged in their end-to-end assertions.
- Failure paths: corrupt `.debug$S` signature / truncated record stay fail-soft with no
  labels (existing probes unchanged).

## Acceptance

- [x] Red phase reproduced and recorded (old writer: name at payload offset 10, test failed
      `b'' != b'_start'` at the name @7 discriminator; an intermediate `0 != 1` failure was a
      test-expectation bug — SECREL/SECTION fields hold 0 in the object and are relocation-
      filled at link time, per ADR-0101's measured nreloc=4).
- [x] Green phase tests pass; object probe shows the canonical record
      `10 00 05 11 | 00000000 | 0000 | 00 | "_start\0"` and the NASM 3.02 mixed-link probe
      prints `nhelper` at `0x14000100b` (previously fail-soft with no labels).
- [x] Full verification (`verify.py --force` 9/9 gates with NASM 3.02 first on `PATH`,
      Debug + Release CTest, `gen_diag_codes.py --check`, `format.py --check`).

## Documents to Sync

- [x] `docs/adr/0309-pe-codeview-symbol-labels.md` v0.5 (§1/§5/§6/§7)
- [x] `docs/technology-selection.md` v0.22 §7.8 + zh-Hans mirror (version-aligned; content
      still the initial framework translation, §7.8 not yet translated)
- [x] `tracking/bug-log.md` (BUG-092 → `Fixed`)
- [x] `docs/test-cases.md` (unchanged: no PURPOSE/RESULTS wording change needed)

## Actual Changes / Deviations (fill in when done)

- `src/codeview.c`: `S_LABEL32` writer emits `put_addr_field(SECREL)` →
  `put_u16_field(SECTION)` → `put_u8(0)` flags → name; comment updated to the canonical
  layout with the BUG-092 reference.
- `src/disasm_symbols.c`: `collect_cv_symbols()` reads `offset = rd32(rec+4)`,
  `segment = rd16(rec+8)`, name at `rec+11`, minimum record total 12; comment updated.
- `tests/unit_tests/__init__.py`: `test_win64_label32_segment_is_u16` replaced by
  `test_win64_label32_canonical_layout` (offset @0 / segment @4 / flags u8 @6 / name @7,
  with the relocation-filled-fields caveat documented).
- `tests/link/debug_passthrough_e2e.py`: `cv_labels()` unpacks `<IH` + flags byte and
  reads the name from payload offset 7 (same `(flags, secrel, seg)` tuple order for
  existing assertions).
- `tests/disasm/symbol_labels.py`: unchanged — end-to-end assertions go through
  `--disasm` output, no layout wording to update.
- Docs: ADR-0309 v0.5, technology-selection v0.22 (+zh version-aligned), bug-log BUG-092
  `Fixed`.
- **Deviations from initial proposal**: (1) the first red run failed `0 != 1` at the
  segment assert — that expectation was wrong because both address fields are
  relocation-patched in the object (0 at emit time); the corrected test discriminates on
  the name position, and red was re-verified against the stashed old writer; (2)
  `tests/disasm/symbol_labels.py` needed no change (docstring makes no layout claim);
  (3) `docs/test-cases.md` needed no regeneration.
