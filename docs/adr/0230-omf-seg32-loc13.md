---
title: "OMF 32-bit segment base relocation: LOC=13 (L2)"
adr_id: ADR-0230
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-11
source_of_truth: true
---

# ADR-0230 OMF 32-bit segment base relocation: `LOC=13` (L2)

- **Status**: Accepted (user confirmed 2026-12-11: write `LOC=13` per the spec, and
  have the linker take both forms; TC-325 approved the same day).
- **Scope**: the 32-bit `SEG sym` acceptance surface and OMF writer of `tatum -f omf`;
  `tatum-link`'s FIXUPP acceptance and PE32 backfill for 32-bit modules; `LK025`/`LK026`
  wording; the OMF verification matrix and docs. Other formats, the 16-bit path and existing bytes unchanged.
- **Predecessors**: ADR-0223 (16-bit OMF/MZ/COM, `LOC=2`), ADR-0224 (the 32-bit
  OMF writer), ADR-0225 (32-bit OMF read → PE32), ADR-0229 (far pointers
  `LOC=11/3`; §4 left `LOC=13` as a separate batch).

## 1. Background

ADR-0224 D6 fixed the 32-bit section's `SEG sym` (taking the base) to `LOC=2`
(a 16-bit base) and allowed only 2-byte fields at emit time; so `LOC=13`
(32-bit base) entered §4 as out of scope. The result: `dd seg sym` in a
32-bit section reports `AS020` (`'SEG' requires a 16-bit field`); a 32-bit
OMF segment-base field has no 4-byte expression.

A 2026-12-11 measurement on NASM 3.02 corrected a key fact: **NASM does not write
`LOC=13`**. In `-f obj` `use32` sections `dd seg foo` is accepted, but NASM
prints `warning: 32-bit segment relocation zero-extended from 16 bits
[-w+zext-reloc]`, still writing `LOC=2` (`0x9D` records, 4-byte fields,
high 2 bytes zero); 16-bit sections are accepted and zero-extended identically. That is,
"supporting `LOC=13` per spec" and "reading NASM's zero-extended object" are two different jobs.

The user chose: `tatum -f omf` emits a spec-shaped single `LOC=13` fixup for 32-bit
sections; `tatum-link` accepts both `LOC=13` and NASM's existing `LOC=2` half-fixup
for 32-bit modules; a flat PE32 writes 0 in the base field.

## 2. Decision

### D1 Scope

- `tatum -f omf` 32-bit sections: the **4-byte field** of `SEG sym` (`dd seg sym`,
  `mov eax, seg sym`, etc.) writes `LOC=13` (`0x9D` record).
- 16-bit sections: the 2-byte field of `SEG sym` still writes `LOC=2`; a 4-byte field still reports
  `AS020` (not following NASM's zero extension).
- A 2-byte field in a 32-bit section (`dw seg sym`) still writes `LOC=2`.
- A group target (bare group name or `SEG group`) in 4-byte form still reports `AS020`: flat
  PE32 does not resolve group frames, and group-base `LOC=13` semantics wait for a case.
- Not done: 4 GByte segments (SEGDEF's B bit), loader resolution (`LOC=5/6`),
  group-base `LOC=13`, `LOC=13` with a P=0 target displacement, 16-bit zero extension.

### D2 Syntax and acceptance surface

- Only `--syntax nasm` + `-f omf` + `bits 32` accepts a 4-byte-field
  `SEG sym`; `sym` is a label in this file, a section name, an `extern` or `common` symbol.
- Non-OMF, 16-bit sections, group targets, 8-bit and 64-bit fields keep their existing diagnostics.
- The default and `masm` dialects keep their `SEG` behaviour (`SEG` parses only in
  the NASM dialect, see `syntax-v0.1.md` §9.7).

### D3 Writer encoding

- New internal relocation `LANG_R_SEG32 = 1015`, accepted only by the OMF writer;
  other formats report `AS020` through `reloc_type_supported()` at the unified
  `reloc_add` gate.
- `omf_reloc_width()`: `LANG_R_SEG32` is 4 bytes; `LANG_R_SEG16` stays 2.
- FIXUPP: `LOC=13`, `M=1`, `P=1` (no Target Displacement), field written as 0;
  segment target `FIXDAT=0x54`, external target `0x56`; group targets are already rejected at emit.
- Records: 32-bit sections write `FIXUPP32(0x9D)`; 1 KiB chunking pins the 4-byte
  field as a whole and bypasses `LIDATA` repeat strings.
- The assembler's width promotion sits in the existing `hint == LANG_R_SEG16` branch: width 2 keeps
  `SEG16`, width 4 in 32-bit mode switches to `SEG32`; other combinations report `AS020`.
  `eval_seg()` still returns `SEG16` as the "segment base" hint; group targets do not promote.

### D4 Linker read surface and backfill

- 32-bit modules accept `LOC=13`: 4-byte field; `M=1` (`M=0` reports `LK026`);
  `P=1` (`P=0` reports `LK026`).
- frame: a segment-local target accepts only `FRAME=TARGET` (an explicit group/section frame reports
  `LK026`); an external target may carry an explicit frame, which is ignored (matching `LOC=9`'s M=1
  rule); a group frame (`0x55`) reports `LK026`.
- New internal `LINK_R_BASE32` (32-bit base, 4 bytes), distinct from the existing
  `LINK_R_SEG32` (the selector half-fixup of `LOC=2`, 2 bytes).
- PE32 backfill: `LINK_R_BASE32` writes 4 zero bytes; `LINK_R_SEG32` still writes
  2 zero bytes. `link_relocs_apply()`'s width check follows.
- A 16-bit module's `LOC=13` still reports `LK025`; the `LK025` wording gains
  `LOC=13` in its 32-bit hint.

### D5 Relation to NASM

- Same source file: `tatum -f omf` writes a single `LOC=13` (4-byte field);
  NASM 3.02 writes `LOC=2` with a zero-extension warning, high 2 bytes 0. In
  flat PE32 the two are semantically equal: the base field is all 0.
- One further measured difference: for `dd seg extvar` (an external symbol), NASM's
  `LOC=2` target is written as the **current section** (`.text`), while `tatum`'s `LOC=13`
  target is the external symbol name. The comparison script compares only location and role
  for external targets, not the target name.
- `tatum-link` already accepts NASM's `LOC=2` half-fixup (ADR-0229 D4),
  so a NASM `dd seg foo` object links with no extra work.
- The comparison script normalises semantically: a single `LOC=13` (4 bytes of 0) equals
  `LOC=2` (2 bytes of 0) plus "the following 2 bytes are 0".
- NASM never writes `LOC=13`, so there is no "NASM writes 13, tatum reads 13" comparison;
  unit tests cover that direction with hand-built record fixtures.

### D6 Diagnostics

- No new diagnostic codes: `AS020` (format/width/group target unsupported), `LK025`
  (a 16-bit module received `LOC=13`), `LK026` (M/frame shape) reuse existing semantics;
  only the `LK025`/`LK026` wording is updated and `docs/diagnostics.md` regenerated.

### D7 Verification

- Unit tests: `test_lang_omf` checks `LOC=13`'s `FIXDAT`,
  `M`, field width and the 1 KiB boundary record by record; `test_link_omf` covers `LOC=13`
  acceptance, the M=0/P=0/group-frame negatives, a 16-bit module's `LK025` and PE32 backfill.
- End to end: `omf32_writer.py` gains a `dd seg sym` fixture with a structural Golden;
  `omf32_link.py` normalises tatum's `LOC=13` and NASM's `LOC=2` to one semantics
  and links to PE32, comparing artifacts; `test_lang_asm` covers rejection for non-OMF
  and 16-bit sections (if the fixture cost is too high, cover it with an e2e negative and note it on the card).
- Full Debug/Release ctest and the five gates.

## 3. Rejected options

| Option | Reason |
| --- | --- |
| Follow NASM: write a 4-byte field as zero-extended `LOC=2` | Byte-identical to NASM, but never emits the spec `LOC=13`; the user chose the spec single fixup |
| Accept it in the linker only, writer unchanged | The documented `LOC=13` gap stays open |
| Also write `LOC=13` for group targets | Flat PE32 does not resolve group frames; group-base semantics are undefined, widening the unverified surface |
| Also allow 4-byte fields in 16-bit sections | NASM allows it with a warning, but a 16-bit segment base needs only 16 bits; stay strict and log the deviation |
| Also accept `P=0` for `LOC=13` | No source construct produces a target displacement; accepting an unverified shape gains nothing |
| Widen `LINK_R_SEG32` to 4 bytes instead | It would break the 2-byte backfill of NASM far-call `LOC=2` half-fixups; a new type is clearer |

## 4. Consequences and review

- **Positive**: `tatum -f omf` 32-bit sections emit a spec 32-bit base fixup for
  external OMF-386 toolchains; `tatum-link` consumes both self-produced and NASM's
  zero-extended objects; the 16-bit path and existing bytes change not at all.
- **Negative**: `LOC=13` and NASM's zero-extended `LOC=2` differ at the object layer, relying on
  the comparison script's semantic normalisation; in flat PE32 the base field is always 0, so only
  structural and byte checks are possible; group-base 4-byte forms remain unsupported.
- **Review triggers**: a need for group-target `LOC=13`, `LOC=5/6` loader resolution,
  4 GByte segments, 16-bit zero extension, or an OMF-386 toolchain requiring a base
  shape other than `LOC=13`.
