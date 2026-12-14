---
title: 32-bit OMF object file writing (L2)
adr_id: ADR-0224
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-11
source_of_truth: true
---

# ADR-0224 32-bit OMF object file writing (L2)

- **Status**: Accepted (2026-12-11, the user chose "32-bit OMF" and confirmed this batch
  is writer only, approving this ADR and TC-319 to start the same day).
- **Impact**: `tatum -f omf`'s accepted widths and record shapes, `src/lang_*`'s
  section-width model, the `AS283`/`AS020` diagnostic wording and the verification matrix; `tatum-link`'s
  reading side is unchanged in this batch (still 16-bit OMF only). Reading 32-bit OMF and emitting PE32
  landed the same day under ADR-0225, leaving this ADR's writer part unchanged.
- **Prerequisites**: ADR-0223 (16-bit OMF reading and writing, MZ/COM linking), ADR-0048
  (32-bit object files), ADR-0222 (32-bit linking).

## 1. Background

ADR-0223 D1/D2 restricted `-f omf` to `bits 16`, because the only consumer then was the
MZ/COM linker. OMF-386 (the Use32 extension of OMF 1.1) still has real uses in DOS extenders and
the Watcom 32-bit toolchain: if `tatum -f omf` could write `bits 32`
sources as OMF-386, external linkers could consume them directly. On 2026-12-11 the user
chose to complete the writer first and give linker reading its own batch, avoiding a card that changes
the object format and the executable output contract at once.

## 2. Decision

### D1 Scope

- This batch changes `tatum` only: `-f omf` accepts `bits 16` and `bits 32`, writing per section
  the matching 16/32-bit OMF records.
- `tatum-link` **still reads 16-bit OMF only** in this batch: 32-bit OMF input keeps being rejected as
  `LK025` (unsupported record/attribute); reading and output-format selection wait for the next batch
  and its own ADR.
- No 4 GByte segments (SEGDEF's B-bit special case), no `LOC=11` 48-bit pointers, no
  overlays, no 32-bit `LIDATA` nested writing and no DOS-extender output.

### D2 Section width model

- `Section` and `LangObjSection` gain a section-level `bits` (16/32); the `bits`
  directive applies to the current section and a new section inherits the current `bits`; several `bits`
  in one section take the last one (OMF's segment attributes have only one P bit). One module may mix
  16- and 32-bit sections, which OMF expresses per section through SEGDEF's P bit.
- `-f omf` still defaults to 16-bit width; `bits 64` still reports `AS283`, with the wording changed to
  "accepts bits 16 or bits 32 only".
- Non-OMF formats do not read this field, so their behaviour is unchanged.

### D3 SEGDEF

- ACBP keeps `A=3` (paragraph alignment) and `C=2` (public), with the P bit taken from the section width
  (0 for 16-bit, 1 for 32-bit): 16-bit writes `0x68` and 32-bit writes `0x69`.
- When the segment length is ≤ `0xFFFF` it writes `SEGDEF(0x98)` + a 2-byte length; beyond that it writes
  `SEGDEF32(0x99)` + a 4-byte length. The B bit is always 0.
- Segment name, class name, overlay index and the 16-bit path are the same.

### D4 Data records

- With a chunk offset ≤ `0xFFFF` it uses the 2-byte offset of `LEDATA(0xA0)`/`LIDATA(0xA2)`;
  beyond that it uses the 4-byte offset of `LEDATA32(0xA1)`/`LIDATA32(0xA3)`.
- `LIDATA32`'s Repeat Count is 4 bytes; Block Count is still 2 bytes and
  only flat literal blocks are written (same as 16-bit D13).
- The 1 KiB chunking and the "relocation fields do not straddle chunks" rule are unchanged.

### D5 PUBDEF

- When every public symbol in a section has an offset ≤ `0xFFFF` it writes `PUBDEF(0x90)` + a 2-byte
  offset; when any symbol exceeds that, the whole record becomes `PUBDEF32(0x91)` + 4-byte offsets.
- The group/segment index and the type index 0 are written as before.

### D6 FIXUPP

- A 16-bit section keeps `FIXUPP(0x9C)` and a 2-byte target displacement; a 32-bit section writes
  `FIXUPP32(0x9D)` and a 4-byte target displacement.
- Relocations in a 32-bit section:
  - 32-bit absolute offset: `LOC=9`, `M=1`;
  - 32-bit self-relative (near call/jmp): `LOC=9`, `M=0`;
  - 16-bit offset (`dw sym`): `LOC=1`, `M=1`;
  - segment base (`SEG sym`/group name): `LOC=2`, `M=1`.
- An internal absolute target still writes "symbol offset + addend" into the field; an external symbol
  writes only the addend; a self-relative target's Target Displacement is 4 bytes, with the field zeroed per existing rules.
- 8-bit and 64-bit relocations are still rejected with `AS020`.

### D7 MODEND and common symbols

- When any section of the module is 32-bit it writes `MODEND32(0x8B)`, otherwise `MODEND(0x8A)`;
  neither carries a start address (the body is `0x00`).
- `COMDEF` still uses `0xB0`; when the module has a 32-bit section, `size/align` may exceed
  `0xFFFF` and is written with the existing `0x81/0x84/0x88` variable-length encoding; a pure 16-bit module
  stays limited to 64 KiB. `align` must still be a power of two dividing `size`.

### D8 Diagnostics

- The `AS283` wording becomes "`-f omf` accepts bits 16 or bits 32 only".
- `AS020` accepts 32-bit absolute/self-relative relocations in a 32-bit section; other widths are still
  rejected, with the wording generated from the actual width.
- No new diagnostic codes.

### D9 Verification

- Unit tests check the bytes and checksums record by record: 32-bit SEGDEF (`0x98`/`0x99`),
  `0x90`/`0x91`, `0xA0`/`0xA1`, `0xA2`/`0xA3`, `0x9D`'s LOC/M/
  target-displacement width, `0x8B`, `COMDEF`'s large-size encoding, and mixed 16/32-bit sections.
- e2e: one `bits 32` source is assembled with `tatum -f omf` and with
  `nasm -f obj`; Python parses both record streams and compares them semantically (section name/class/
  use32/length, public symbol name/section/offset, external symbols, communal values, per-section data bytes,
  normalised FIXUPP: section, offset, LOC, M, target kind and displacement). After ignoring the
  registered deviations below, they must be identical: the ACBP alignment bits (tatum uses paragraph),
  the THEADR module name, COMENT records, data-record chunking, LIDATA compression, and
  NASM's OMF dropping the leading dot of section names (`.text` → `text`).
- Full Debug/Release ctest and the five gates.

## 3. Rejected options

| Option | Why |
| --- | --- |
| Module-level width only, reject mixed 16/32 sections | Smaller code, but sections already emitted before a `bits` switch would be silently encoded at the final width; section-level width costs one more field |
| Always use `0x99/0x91/0xA1/0xA3/0x9D` in 32-bit sections | Uniform shape, but every small segment would differ from NASM's by-value choice, weakening the oracle; choosing by value also matches the spec's "16-bit fields are zero-extended" clause |
| Never write LIDATA in 32-bit sections | Simplifies the writer but abandons the compression semantics D13 established and diverges from 16-bit behaviour |
| Also implement `tatum-link` reading and PE32 output in this batch | Would need output-format selection, `-l` and DLL import semantics in one card — too large; deferred to the next batch |
| Use `bits 32` to force a format gate beyond the 64-bit disable | Would spread OMF's width rules into other 32-bit formats; keep the existing per-format gates |

## 4. Consequences and review

- **Positive**: `tatum -f omf` can produce OMF-386 for external Watcom/DOS
  extender toolchains; the 16-bit path is byte-identical; section-level width gives the next batch's linker reading
  a direct basis.
- **Negative**: the registered alignment/module-name/chunking differences from NASM remain;
  32-bit OMF has no consumer in this repository yet; `COMDEF`'s large sizes are opened only when a 32-bit section
  is present, and a pure 16-bit module is still capped at 64 KiB.
- **Review triggers**: needing `tatum-link` to read 32-bit OMF, PE32 output, DLL
  imports, 4 GByte segments, 48-bit pointers, overlays or 32-bit `LIDATA` nesting.
