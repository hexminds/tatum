---
title: OMF far-pointer relocations: LOC=11 / LOC=3 (L2)
adr_id: ADR-0229
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-11
source_of_truth: true
---

# ADR-0229 OMF far-pointer relocations: `LOC=11` / `LOC=3` (L2)

- **Status**: Accepted (2026-12-11, the user chose: follow the spec for `LOC=11` 48-bit
  far pointers; triggered by relocatable `jmp`/`call far`; write 0 for the PE32 16-bit selector;
  have `tatum-link` also accept NASM's split form; do `LOC=3` for 16-bit too; the same day
  the user confirmed this ADR and TC-324 to start).
- **Impact**: `tatum`'s `far` syntax surface and OMF writer; `tatum-link`'s
  OMF FIXUPP surface, MZ segment-base backfill and PE32 backfill; the `AS`/`LK` diagnostic wording;
  the OMF verification matrix and the docs. Other target formats, the existing 16/32-bit record shapes and bytes are unchanged.
- **Prerequisites**: ADR-0223 (16-bit OMF/MZ/COM), ADR-0224 (32-bit OMF writer),
  ADR-0225 (32-bit OMF reading → PE32), ADR-0009/ADR-0027 (far-pointer syntax and
  encoding), ADR-0048 (32-bit object files).

## 1. Background

ADR-0224 and ADR-0225 registered `LOC=11` (48-bit pointers: 4-byte offset + 2-byte
selector) and `LOC=3` (16:16 pointers: 2-byte offset + 2-byte selector) as not-done, because the
repository had no source-level construct able to produce a far-pointer relocation: `SEG sym`
only produces a 16-bit segment-base fixup, and `jmp/call far` accepts only a constant `seg:off`
(`AS067`). So the OMF FIXUPP subset covered only `LOC=1/2/9`, and OMF objects containing far pointers were
rejected as `LK025` in 32-bit modules.

Measuring NASM 3.02 `-f obj` on 2026-12-11 corrected a key fact: **NASM does not write
`LOC=3/11`**. For the same `call far sym`, NASM writes two fixups:

- 32-bit: `LOC=9` (the offset field, its value = symbol offset + addend) plus `LOC=2`
  (the selector field); the offset record of an external target uses an explicit `FRAME=segment`;
- 16-bit: `LOC=1` plus `LOC=2`, the same shape.

So "support `LOC=11`" and "read NASM's far-call objects" are two different things.
The user chose: the writer produces the spec's single `LOC=11`/`LOC=3` fixup, while `tatum-link`
accepts both the single form and NASM's split form; PE32 is a flat model, so the selector field is written as 0.

## 2. Decision

### D1 Scope

- `tatum -f omf`: `jmp far <sym>` / `call far <sym>` (a single relocatable
  symbol, no `seg:off`) writes `LOC=11` in a 32-bit section and `LOC=3` in a 16-bit section.
- `tatum-link`: in a 32-bit module it accepts the single `LOC=11` and NASM's `LOC=9 + LOC=2`
  split; in a 16-bit module it accepts the single `LOC=3` and the existing `LOC=1 + LOC=2` split.
- Not done: 4 GByte segments (SEGDEF's B bit), overlays, LE/LX/PharLap, `LOC=13`
  loader-resolved offsets, the flat mapping of `LOC=1/2` in 32-bit modules beyond the "selector half",
  `far` combined with `wrt`, and 64-bit-mode far pointers (the existing `AS065`).
- The other target formats (COFF/ELF/Mach-O/bin) gain no far-pointer relocation: `far` followed
  by a symbol keeps reporting through the existing path.

### D2 Syntax and accepted surface

- Only `-f omf` with `bits 16`/`bits 32` accepts `far <sym>`: no colon in the operand,
  a single expression containing a relocatable symbol; `sym` may be a local label, an `extern` or a
  `common` symbol.
- A group name (a symbol produced by a `group` declaration, `LANG_SEC_GROUP`) must not be a far-pointer target:
  it reports `AS020` (an OMF far-pointer target cannot be a group name).
- The existing constant `seg:off` form (`jmp far 0x1000:0x2000`) keeps its bytes and diagnostics;
  a width-prefixed symbol form such as `far dword <sym>` is not accepted (`AS058`).
- Non-OMF formats stay as they are: `far` + an identifier still reports `AS058` ("`far` requires a
  memory operand or a `<segment>:<offset>` pointer").

### D3 Writer encoding

- Machine code: `EA` (jmp)/`9A` (call) + the offset (2 bytes in a 16-bit section, 4 bytes in a 32-bit
  section) + the selector (2 bytes), the same shape as the existing `FAR.<opc>` forms.
- New internal relocations `LANG_R_FAR16` (1013) and `LANG_R_FAR32` (1014), accepted only by the
  OMF writer; other formats report `AS020` at `reloc_add`'s single choke point.
- Field contents match NASM's convention: the offset field holds "symbol offset + addend" and the selector field
  holds 0; `FIXUPP` has `P=1` (no target displacement), `M=1`, `FRAME=5` (target frame), with
  `FIXDAT=0x54` for an internal target and `0x56` for an external one.
- A 32-bit section writes `FIXUPP32(0x9D)` + `LOC=11`; a 16-bit section writes `FIXUPP(0x9C)` +
  `LOC=3`. The 16/32-bit record type still follows the section width, as in ADR-0224 D6.
- 1 KiB chunking treats the whole pointer as a locked field: 4 bytes in a 16-bit section and 6 bytes in a 32-bit
  section, never split across chunks; `LIDATA` repeat runs bypass it likewise.

### D4 Linker reading surface

- 32-bit module: accepts `LOC=9` (existing), `LOC=11` (new) and `LOC=2` (new,
  only as the selector half of NASM's split); other LOCs still report `LK025`.
- 16-bit module: accepts `LOC=1/2` (existing) and `LOC=3` (new); the rest still report
  `LK025`.
- `LOC=11` and `LOC=3` require `M=1` (a segment-relative pointer), or `LK026`.
  `LOC=3`'s frame follows the 16-bit `LOC=1` model (group/section/target frames
  all take part in the arithmetic); `LOC=11` requires `FRAME=TARGET` for an in-section target, while an external
  target may carry an explicit frame that is ignored (this is NASM's offset half of a far call, and in a flat
  PE32 the frame takes no part in the VA arithmetic).
- Field widths: `LOC=3` occupies 4 bytes (2 offset + 2 selector) and `LOC=11` occupies 6 bytes
  (4 offset + 2 selector). With `P=1` there is no target displacement; with `P=0` the target displacement's width
  still follows the record type (`0x9D` 4 bytes, `0x9C` 2 bytes) and enters the offset's
  addend.
- New internal `LINK_R_FAR16` / `LINK_R_FAR32` / `LINK_R_SEG32`:
  - `FAR32`: target address = `S + A`, written into the 4-byte offset field; the selector field is 0;
  - `FAR16`: offset = `target section rva + target offset - frame base`, selector =
    `frame base / 16`;
  - `SEG32`: the selector half in a 32-bit module, validating the target only and writing 0.

### D5 Backfill and output

- PE32 (32-bit OMF): a `LOC=11` offset is computed by `ADDR32`'s rule as
  `image_base + target section rva + target offset + addend`, with the selector written as 0; a `LOC=2`
  selector half is written as 0. Neither forms a usable run-time far transfer (flat Win32 has no
  selector semantics), and they only make the data bytes and the structural golden verifiable.
- MZ EXE (16-bit OMF): a `LOC=3` offset is written as the target's in-segment offset relative to the frame,
  with the selector as `frame base / 16`; out of range reports `LK027`.
- `.COM` rejects `LOC=3` (`LK028`): the load segment is decided by DOS, so the selector is
  unknowable at link time, the same reason as for `LINK_R_SEG16`.

### D6 Diagnostics

- No new codes: `AS020` (group target/format unsupported), `AS058` (a `far` identifier in a non-OMF
  format), `LK025` (unsupported LOC), `LK026` (M/frame shape),
  `LK027` (out of range) and `LK028` (a `.COM` constraint) reuse their existing semantics.
- `LK025`'s wording is generated from the actual width and LOC (32-bit suggests `LOC=9/11/2`, 16-bit
  suggests `LOC=1/2/3`), with no new codes.

### D7 Relationship with NASM

- For one source file: `tatum -f omf` writes the single `LOC=11`/`LOC=3`; NASM 3.02 writes
  `LOC=9`/`LOC=1` + `LOC=2` as two fixups. The two are semantically equivalent: the offset = symbol offset +
  addend, the frame = the target frame, the selector = 0.
- The comparison script normalises semantically: a single `LOC=11` equals "`LOC=9` (same position) +
  `LOC=2` (same position + 4)"; a single `LOC=3` equals "`LOC=1` +
  `LOC=2` (same position + 2)". After normalisation both sides must agree.
- Link-result comparison: the same fixture assembled by tatum and by NASM and then linked by `tatum-link`
  should yield byte-identical PE32/MZ output (apart from the existing registered differences).
- NASM cannot emit `LOC=11`, so there is no "NASM writes 11, tatum reads 11"
  comparison; that direction is covered by unit tests with hand-built record fixtures.

### D8 Verification

- Unit tests: `test_lang_omf` checks `LOC=3/11`'s `FIXDAT`,
  `M`, record type, field contents and the 1 KiB boundary record by record; `test_link_omf` covers the single
  `LOC=11/3`, the `LOC=2` selector half, M/frame negative cases, `.COM`'s `LK028`, and the
  MZ and PE32 backfill bytes; `test_lang_asm` covers `far sym`'s accepted surface and
  rejection in non-OMF formats.
- End-to-end: new 32-bit far-call fixtures (local label + external symbol), assembled on both the tatum and
  NASM sides and linked to PE32, compared semantically; 16-bit fixtures linked to MZ and
  compared byte for byte with the NASM-object link result; negative cases cover `LK025/026/028` and
  `AS020/AS058`.
- Full Debug/Release ctest and the five gates.

## 3. Rejected options

| Option | Why |
| --- | --- |
| Only `tatum-link` reading, writer emits nothing | Would not close the documented `LOC=11` gap; the user explicitly asked the writer to emit it |
| Have the writer also write NASM's `LOC=9+LOC=2` pair | Byte-identical to NASM, but abandons `LOC=11` output, against the user's choice |
| Writer emits the single form, linker accepts only it | The measured NASM far-call objects would still report `LK025`, leaving the interoperation gap documented |
| Add a 48-bit pointer data directive (such as `p48 sym`) | Widens the language surface; the user chose to trigger on relocatable far calls |
| Write the PE section or paragraph number as the selector | Flat PE32 has no selector semantics, and a placeholder would mislead later implementations |
| Also accept `LOC=13` | Computationally equivalent to `LOC=9`, but unrelated to this batch's far-pointer theme; left for its own batch |
| 32-bit only, 16-bit keeps the constant form | The user chose to include 16-bit `LOC=3`; the two paths are symmetric and MZ backfill can reuse the existing frame logic |

## 4. Consequences and review

- **Positive**: `tatum -f omf` can produce spec-compliant 48-bit pointer fixups for external
  OMF-386 toolchains; `tatum-link` consumes both its own objects and NASM's far-call objects;
  the 16-bit path gains `LOC=3`, so MZ far pointers resolve at link time; the existing 16/32-bit
  records and bytes are unchanged.
- **Negative**: a 48-bit pointer's selector is 0 in PE32, unusable as a run-time far transfer and fit only
  for data and structural verification; `LOC=11` and NASM's split form differ at the object level,
  relying on the comparison script's semantic normalisation; a group name cannot be a far-pointer target.
- **Review triggers**: needing `LOC=13`, real selector semantics in PE32, 4 GByte segments,
  loader-resolved 48-bit pointers, LE/LX/PharLap output, or NASM changing its split form.
