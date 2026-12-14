---
title: 16-bit OMF object files and DOS MZ/COM linking (L2)
adr_id: ADR-0223
version: 0.12
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-11
source_of_truth: true
---

# ADR-0223 16-bit OMF object files and DOS MZ/COM linking (L2)

- **Status**: Accepted (2026-12-11, the user picked OMF and asked for development to continue).
- **Impact**: `tatum` gains `-f omf` output; `tatum-link` gains OMF input and
  MZ EXE / `.COM` output; the `LK` diagnostic codes; the linker and object-file verification matrix; the docs.
- **Prerequisites**: ADR-0219 D2/D3/D5 (16-bit stage and format choice), ADR-0048
  (32-bit object files), ADR-0222 (the width model).

## 1. Background

ADR-0219 D5 stage 5 requires emitting MZ EXE and `.COM` once the 16-bit object format
lands. Until now the repository had only `-f bin` artifacts and no relocatable 16-bit
object format. The user chose OMF over 16-bit COFF, to get object-file semantics
consistent with the DOS toolchain.

## 2. Decision

### D1 Format subset

- Uses the little-endian 16-bit subset of Intel OMF (the OMF-51 record format); this ADR's
  `tatum-link` handles `bits 16` sources only, and 32-bit OMF and 32-bit segment attributes
  are errors. `tatum -f omf`'s 32-bit writer is extended by ADR-0224, while linker reading
  is still bound by this ADR. Reading 32-bit OMF and emitting PE32 are extended separately by
  ADR-0225, leaving the 16-bit path unchanged.
- Records: `THEADR(0x80)`, `LNAMES(0x96)`, `SEGDEF(0x98)`,
  `GRPDEF(0x9A)`, `EXTDEF(0x8C)`, `PUBDEF(0x90)`, `LEDATA(0xA0)`,
  `LIDATA(0xA2)`, `FIXUPP(0x9C)`, `MODEND(0x8A)`; non-semantic records such as `COMENT(0x88)`
  are ignored.
- `GRPDEF` is unsupported before batch 2 and supported in batch 3 (D9); batch 5 adds `COMDEF`
  (D11); batch 6 merges common symbols into the group when there is exactly one (D12); batch 7 adds
  16-bit `LIDATA` reading and writing (D13); batch 8 reads Microsoft Library archives
  (D14). The 32-bit `LIDATA` form `A3`, `LINNUM`, overlays and 32-bit segments remain
  unsupported, and meeting them reports `LK025` (unsupported) or `LK024` (corrupt record).
- Segments align to a fixed paragraph (16); the `CODE`/`DATA`/`BSS` class is decided by section
  attributes, and unnamed sections get a name generated from their ordinal.

### D2 `tatum -f omf`

- One `SEGDEF` per allocatable section, numbered in order of appearance (1-based).
- A `group` declaration (only `--syntax nasm` + `-f omf`) emits `GRPDEF`: the group name's
  `LNAMES` index plus `0xFF + SEGDEF index` per member; the group name also enters `LNAMES`.
- Globally defined symbols emit `PUBDEF` (the group field carries the owning group index, 0 without a group);
  undefined external symbols emit `EXTDEF`;
  local symbols are not published to `PUBDEF`: a reference has `FIXUPP` point straight at their
  `SEGDEF`, with the symbol offset left in the fixed-up field (measured to match NASM `-f obj`,
  avoiding cross-module local-name clashes).
- Section data is emitted as `LEDATA` in 1 KiB chunks, where a sufficiently long repeat run is rewritten as
  `LIDATA` (D13); BSS emits no data.
- Relocations emit `FIXUPP`: 16-bit in-segment offsets and self-relative (PC-relative) fixups below;
  paragraph (segment base) fixups in D7.
- `MODEND` closes the module; no entry address is written yet (the linker's `-e` supplies it).
- In-segment addends go straight into the fixed-up field; `FIXUPP` expresses only target and location.

### D3 `tatum-link` input and symbols

- OMF is recognised from the first record: the first byte's top bit is 1, the length and checksum are
  valid, and `THEADR` appears within the first few records; mutually exclusive with COFF/ELF/Mach-O (`LK013`).
- Parses `LNAMES`/`SEGDEF`/`GRPDEF`/`EXTDEF`/`PUBDEF`/`LEDATA`/`FIXUPP`/
  `MODEND`; sections merge into `LinkImage` at paragraph alignment, sharing the global/weak/undefined symbol model.
- The width is fixed at 16: `LinkImage.bits = 16`; linking with 32/64-bit OMF or another format
  reports `LK023`.
- Fixups: 16-bit offsets (frame = target section or group), PC-relative and segment base (D8); group
  frames come from D9; external/absolute frames and threads stay unsupported (`LK026`).

### D4 Output

- `-o *.com` → `.COM`: only a single section and no segment-base fixups are allowed; the file is the
  section data (DOS loads it at `PSP:0x100`, with no prefix in the file), and the entry IP is
  `0x100 + entry offset`; no MZ header is written.
- Any other output name → MZ EXE: sections load in paragraph order and the image starts at
  `header_paragraphs * 16`; the entry is `CS:IP`; after the image the linker
  synthesises a 4 KiB stack (`SS = last image paragraph + 1`, `SP = 0x1000`, `minalloc = 0x100`,
  `maxalloc = 0xFFFF`).
- MZ header fields: `MZ`, bytes on the last page, page count, relocation count, header length (at least
  0x20 paragraphs), `minalloc`/`maxalloc`, `SS:SP`, checksum 0, `IP`, `CS`, the relocation
  table offset (`0x1C`) and overlay number 0; the `SEG` fixup table is in D8.
- `.COM` allows a single section and no segment-base fixups (`LK028`).
- No DOS header extension, no compression and no overlays are written; no `.LIB` is produced.

### D5 Diagnostics

- New `LK024` (corrupt OMF record: length/checksum/index out of range), `LK025`
  (unsupported OMF record or attribute), `LK026` (unsupported FIXUPP shape:
  external/absolute frame, thread, segment fixup with a target displacement, and so on), `LK027`
  (MZ/COM layout failure: section/entry/stack out of range or an invalid group structure), `LK028`
  (a `.COM` constraint fails: more than one section, or a segment fixup present).
- `AS283`: `-f omf` requires `bits 16`; `AS284`: an invalid `group` declaration
  (not nasm+omf, unknown/duplicate member, duplicate group name); `OB004`: an OMF section/symbol or group name
  exceeds 16 bits/255 bytes. Duplicate/missing symbols and a missing entry keep `LK004`/`LK005`/
  `LK010`, and an unsupported 32-bit relocation keeps `AS020`.

### D6 Verification

- Unit tests: OMF record reading and writing, `LNAMES`/`SEGDEF`/`GRPDEF` indices,
  `PUBDEF`/`EXTDEF`, `LEDATA` chunking, `LIDATA` expansion (flat/nested/multiple top-level
  blocks/an immediately following `FIXUPP`), `FIXUPP` offset/PC-relative/segment base/group frame, checksums and
  corrupt-record error codes;
  MZ header fields, section layout, stack, entry and relocation table; COM prefix and constraints.
- End-to-end: `tatum -f omf` + `tatum-link` produce MZ/COM, and Python parses the
  header and image, checking the entry and the bytes; with no DOS runtime, every host does the structural
  golden only, never substituting a run assertion for it.
- Optional cross-check: if the host has NASM, produce OMF with `nasm -f obj` and have
  `tatum-link` read it for a structural comparison; when missing, SKIP 77.
- Full Debug/Release ctest and the doc gates.

### D7 Batch 2: `SEG` segment-base fixups (added 2026-12-11)

- `tatum -f omf --syntax nasm` accepts the `SEG ident` unary operator: an absolute segment
  (`SEGMENT AT`) still yields a paragraph constant; a relocatable segment or an undefined external symbol yields
  a segment-base relocation (internal `LANG_R_SEG16`), with 0 written into the fixed-up field.
- The field width must be 16 bits; other widths report `AS020`. Non-OMF formats keep the old behaviour:
  `SEG` evaluates absolute segments only, and `AS282` otherwise.
- The OMF writer emits `FIXUPP` with M=1, LOC=2, FRAME=5 (target) and no Target
  Displacement; a symbol defined in this file points at its `SEGDEF` (`FixDat=0x54`), and an
  external symbol gets `FixDat=0x56`.
- Matches the measured NASM `-f obj` shape; no dialect outside `--syntax nasm` changes.

### D8 Batch 2: MZ relocation table (added 2026-12-11)

- The linker accepts `FIXUPP` LOC=2 (target a `SEGDEF` or an external symbol) and converts it to the internal
  `LINK_R_SEG16`; group frames, threads and segment fixups carrying a target displacement report `LK026`.
- Backfilled after layout: the field value is the target output section's paragraph number relative to the
  load-module start (`rva / 16`). The MZ header's `e_crlc` is the entry count and `e_lfarlc = 0x1C`, each entry
  `{offset, paragraph}`; when the table outgrows the 0x200-byte header it extends by paragraphs (minimum
  `0x20`), and the image shifts back with the header.
- `.COM` rejects `LINK_R_SEG16` (`LK028`): a COM's segment value is decided by the load segment and
  is unknowable at link time.

### D9 Batch 3: groups (`group` / `GRPDEF` / DGROUP) (added 2026-12-11)

- **Syntax and scope**: only `--syntax nasm` + `-f omf` accept
  `group <name> <sec> [<sec>...]`; members must be sections seen earlier, and a section name may carry a
  leading dot (NASM 3.02's `group` rejects `.data`, an external tool limitation, so the oracle
  uses undotted section names). A section belongs to one group only; a group name must not clash with a symbol or group.
- **Group symbol**: the group name is a relocatable segment-value symbol; `mov ax, dgroup` / `dw dgroup`
  emit a 16-bit segment-base fixup with 0 in the field, and `FIXUPP` uses `FixDat=0x55` (M=1,
  LOC=2, FRAME=5, TARGET=group), with the target index being the `GRPDEF` ordinal.
- **Symbols in a group**: a 16-bit offset fixup (`mov r16, sym`, `dw sym`) writes the owning group as the
  frame (`FRAME=1`, frame datum = group index), the target stays the section or external symbol,
  and the field keeps the symbol offset; if `sym` is in a group, `SEG sym` retargets to the group
  (`FixDat=0x55`) with 0 in the field. Measured to match NASM `-f obj`.
- **PUBDEF**: a global symbol inside a group writes the group index in the group field, 0 without a group.
- **Linker**: reads `GRPDEF` (group name + a `0xFF <SEGDEF index>` list) and merges by group
  name; members map to output sections. Group members must be contiguous in the final section order, or `LK027`.
  Frame resolution: `FRAME=5` takes the target's frame (the group base when the target is in a group,
  its section base otherwise); `FRAME=1` takes the group base; `FRAME=0` takes the named section base;
  `FRAME=2/3` and threads report `LK026`. `FRAME=4` serves PC-relative only.
- **Values**: a 16-bit offset = `target_rva + addend - frame_base`; a segment base =
  `frame_base / 16 + addend`. `.COM` still rejects segment-base fixups (`LK028`);
  a single-section group's offset in `.COM` is based on 0.
- **MZ relocation table**: entries still come only from segment-base fixups, recording the fixed-up field's
  position (`{in-section offset, paragraph of the field's section}`); group frames do not move the entry.
- **Limitations**: batch 3 does no automatic section reordering (non-contiguous members are an error) and batch 4
  changes that to automatic reordering via D10; no libraries, `COMDEF`, `LIDATA` or 32-bit OMF; the MASM dialect's
  `GROUP` stays unsupported (`AS282`).

### D10 Batch 4: automatic group reordering (added 2026-12-11)

- **Trigger**: D9's `LK027` (non-contiguous group members) asks the user to guarantee the section order by hand;
  ordinary `section .text` / `.data` / `.bss` source should not depend on that.
- **Algorithm**: before layout the output sections are reordered into "blocks": each group is a block, its members
  ascending by original section index; a section outside any group is a single-section block. Blocks ascend by the
  smallest original index inside them. Every group's members are then contiguous in the final section order;
  non-group sections keep their relative order but may move as a whole before or after some group block.
- **Index mapping**: after reordering, `LinkImage.secs` is rebuilt and each symbol's `sec`, each relocation's
  `target_sec`/`frame_sec` and each group's member indices are remapped. The entry is resolved only after
  reordering, needing no extra mapping. The MZ image, segment bases and relocation table are generated in the
  new order and RVAs.
- **Concurrent groups**: a section belongs to one group only (D9) and blocks do not overlap, so reordering
  always satisfies every group; a dangling group reference (a broken internal invariant) still reports `LK027`.
- **Impact**: bytes are unchanged for input without groups; group-bearing input changes its section order, segment
  bases and MZ entry positions, which is expected. A single-section `.COM` is unaffected.

### D11 Batch 5: `COMDEF` common symbols (added 2026-12-11)

- **Syntax and scope**: only `--syntax nasm` + `-f omf` accept
  `common name size[:align]`; other dialects/formats report `AS285`. `size` is a
  constant expression in `1..65535`; `align` defaults to 1, must be a power of two and at most
  `size`, and `size % align == 0` must hold, or `AS285`. `common` implies global, so a clash with a
  same-named `global`/`extern` reports `AS285`, and a same-named label is a duplicate definition
  (`SY001`). NASM silently truncates a non-multiple and writes `0x62` (not near) for `:0`,
  which this repo does not replicate.
- **Encoding**: `COMDEF(0xB0)` is written with each symbol's `name` (pstring), type index
  `0`, data type `0x61` (near), communal length `size/align` and
  segment alignment `align`; both numbers use the `0x81 + 16-bit` variable-length encoding.
  The external index space is fixed as **all `EXTDEF` first, then all `COMDEF`**, regardless of declaration
  order; `FIXUPP` references a common symbol with the external target (`0x56` for a 16-bit offset, and
  `0x56` + `LOC=2` for `SEG`).
- **Linker**: after parsing `COMDEF` it registers the symbol as "undefined + common + size/align" and
  does not allocate at read time. Multiple common declarations of one name take the largest `size` and strictest
  `align`; a real definition (`PUBDEF`) wins and the common is ignored. After all input is read and before layout,
  symbols still common are allocated into a dedicated BSS output section `.common` (paragraph-aligned, appended after the
  input sections), each taking its place in align order; the in-section offset is the symbol value, and exceeding 64 KiB
  reports `LK027`. Unreferenced commons are allocated all the same.
- **Values and limits**: with no group or several groups, a common symbol's 16-bit offset is framed on the `.common`
  section, and `SEG` yields `.common`'s paragraph number; with exactly one group D12 merges it into that group.
  A cross-segment near reference still reports `LK026`. Because `.COM` gains an extra `.common` section it fails the
  single-section constraint and reports `LK028`. Far common (data type `0x62`, reporting `LK025`), libraries and
  32-bit OMF are out.
- **Verification**: writer unit tests check the `COMDEF` bytes and the external index order; linker unit tests
  cover merging, real definitions winning, unreferenced allocation and the `.COM` constraint; e2e covers common references
  and interoperation with `nasm -f obj` output.

### D12 Batch 6: common symbols merge into the group when there is exactly one (added 2026-12-11)

- **Trigger**: D11 puts common symbols in a separate `.common` section, and a DOS program must first `SEG`-load that segment, so it cannot use 16-bit offsets to reach common variables after `mov ax, dgroup`; this contradicts the usual small model, where `common` lives in DGROUP.
- **Decision**: when allocating common symbols before layout, if the image has **exactly one group** (typically `dgroup`), `.common` is appended as that group's last member; with no group or several groups, D11's standalone `.common` behaviour is kept.
- **Implementation choice**: after creating `.common`, `omf_alloc_commons` calls `link_group_add_sec` to add it to the only group; D10's block reordering then puts `.common` at the end of the group block. The FIXUPP record is unchanged: a common reference stays an external target + `FRAME=5` (target), and at backfill the target is inside the group, so D9's frame=target rule takes the group base automatically, the 16-bit offset = `.common.rva + in-section offset - group base`, and `SEG` = `group base / 16`.
- **Compatibility**: bytes are unchanged for input without `common`; group-less or multi-group input with `common` is also unchanged; only "single group + `common`" input changes its section order and backfilled values, as expected. `.COM` still runs its single-section check after allocation, so a single group + `common` still reports `LK028`.
- **Limits**: with several groups the target group cannot be decided, so the standalone `.common` stays; no hardcoded `dgroup` by name; no far common, libraries or 32-bit OMF.
- **Verification**: `test_link_omf` covers the single group (member count, group base, 16-bit offsets and `SEG` backfill, MZ table entries) and several groups (`.common` not merged in); the e2e fixture `omf16_group_common.asm` asserts that after `mov ax, dgroup`, `mov dx, buf` is a group-relative offset and `SEG buf` equals the group's paragraph value.

### D13 Batch 7: `LIDATA` reading and writing (added 2026-12-11)

- **Trigger**: `-f omf` writes repeated data such as `times N db x` to `LEDATA` byte by byte, so the object file grows linearly with the repeat count; at the same time OMF produced by DOS tools such as MASM uses `LIDATA(0xA2)`, which the linker previously reported as an unreadable `LK025`.
- **Scope**: the writer writes `LIDATA(0xA2)` for sufficiently long repeat runs; the linker reads `LIDATA(0xA2)` (nested blocks and multiple top-level blocks included) and has an immediately following `FIXUPP` locate by the expanded offset. The 32-bit form `A3` still reports `LK025`.
- **Writer choice**: the outer layer is still 1 KiB chunking: relocation field values are written into a temporary in-chunk byte buffer first, and repeat runs are then recognised in the region free of relocation fields (2 bytes). The period is the one of 1–4 bytes that expands longest; the expansion must be at least 8 bytes and a whole multiple of the period. One repeat run writes one `LIDATA`: `Repeat Count = expansion length / period`, `Block Count = 0` (a literal block), and a literal `count = period` followed by the period bytes. Positions holding relocation fields do not enter a repeat run; `FIXUPP` still follows the `LEDATA` containing the field. All other bytes and the record order stay `LEDATA`.
- **Linker choice**: a `LIDATA` body is a segment index + 16-bit offset + one or more iterated data blocks. Each block is `Repeat Count(2) + Block Count(2)`; with `Block Count == 0` it is followed by `count(1) + count` literal bytes, repeated as a whole `Repeat Count` times; with `Block Count != 0` it is followed by that many nested blocks, repeated as a whole `Repeat Count` times. The expansion is written at the segment offset; `Repeat Count == 0`, a literal `count == 0`, truncation, nesting beyond 32 levels, an expansion beyond the 16-bit segment length (`0xFFFF`) or a BSS target report `LK024`. `last` (the most recent data record) is registered with the expanded start and length, and `FIXUPP`'s `data_off` locates relative to the expanded data.
- **Compatibility**: bytes are unchanged for input without `LIDATA`; the writer changes a record type only when a repeat run meets the threshold, and the linked memory image is unchanged. NASM 3.02 `-f obj` still writes only `LEDATA` for `db N dup(x)`, so the writer's `LIDATA` follows the OMF specification rather than the NASM shape.
- **Limits**: nested blocks with `Block Count != 0` are read but not written; no 32-bit `A3`, no libraries (D14 supports them separately) and no 32-bit OMF.
- **Verification**: writer unit tests assert single-byte/two-period `LIDATA` bytes and the relocation bypass; linker unit tests cover flat, nested, multiple top-level blocks, an immediately following `FIXUPP` and the error codes; e2e uses a `times` fixture asserting `0xA2` and the linked image.

### D14 Batch 8: reading Microsoft Library archives (added 2026-12-11)

- **Trigger**: D1 explicitly produces no `.LIB` and the linker had no library-container reading, so a DOS program's common
  routines could only be put on the command line as every `.obj` one by one; a real toolchain uses `tlink main.obj,app.exe,,lib1.lib`
  to pull modules on demand. This batch adds "read a library and pull only the needed members", still producing no libraries.
- **Scope**: reads Microsoft Library (`!<arch>` archive) containers only; library members must be
  16-bit OMF. No `.LIB` writing, no COFF/ELF/Mach-O library reading, no whole-library forcing
  (`-u`/whole-archive) and no 32-bit OMF members.
- **Container parsing**: the header is `!<arch>\n`; each member is a 60-byte archive header (16-name,
  12-date, 6-uid, 6-gid, 8-mode, 10-decimal size, `` `\n`` terminator) plus data, the data padded to an
  even length. The member name `/` is the linker member: the first is big-endian (symbol count, member-header offset
  array, symbol names), the second little-endian (member count, member-header offset array, symbol count, 16-bit
  1-based member indices, symbol names); `//` is the long-name table, and `/<decimal offset>` points into it.
  A plain short name loses trailing spaces and tolerates one trailing `/` (GNU style). Member offsets point at the start of the
  member header (measured with llvm-lib).
- **Dictionary**: the second linker member is preferred, falling back to the first when missing; with neither,
  `LK029`. A member offset that points at no seen member header, a long-name offset out of range, member data running past the
  end of file, or an invalid header terminator or size field all report `LK029`. When a symbol repeats in the dictionary,
  the first occurrence wins.
- **On-demand pulling**: the command-line `.obj` files are read first, then the libraries' symbol tables are scanned
  repeatedly in `-l` order until a whole round pulls no new member: only a symbol already registered in the image as "undefined and not common"
  triggers a pull, and one member is pulled once only. If a member's first byte is not `THEADR(0x80)` it reports
  `LK030`; member parsing reuses `link_omf_load_mem`, and a duplicate definition keeps `LK004`.
  New undefined symbols introduced by a pulled member keep resolving in later libraries of the same round. Symbols still
  undefined after parsing are reported by relocation application/entry checking as `LK005`/`LK010`.
- **CLI**: the OMF branch previously reported `LK009` for `-l`, which this batch lifts; `-l <name>` opens by path
  when the argument contains a path separator or ends in `.lib`, and otherwise tries
  `<name>.lib` then `<name>` (the `-L` directories first, then the current directory). Not found or unreadable reports
  `LK029`. The `-l` semantics of the COFF/ELF/Mach-O branches are unchanged (DLLs/shared libraries).
- **Diagnostics**: new `LK029` (the static library cannot be opened or is not a valid Microsoft Library:
  a corrupt archive header, member header, dictionary or long-name table) and `LK030` (a library member is not 16-bit OMF);
  the `LK005` wording gains "static library".
- **Compatibility**: OMF links without `-l` produce byte-identical output; the new `-l` path is enabled only when
  a library is given explicitly on the command line; the `.COM`/MZ layout and backfill logic are unchanged.
- **Limits**: no `.LIB` produced; no COFF or 32-bit OMF members inside libraries; no `-u` forcing of
  unreferenced members; symbol matching stays exact (no case folding); no per-member
  selective COMDEF merging (once a member is pulled, whole-module semantics apply).
- **Verification**: unit tests hand-build libraries covering the first/second linker member, long-name members, iterative pulling,
  unreferenced members not being pulled, duplicate definitions and corrupt dictionary/non-OMF member error codes; e2e uses Python to
  pack `tatum -f omf` output into a `.lib`, asserting that the `-l`-linked MZ is byte-identical to passing several
  `.obj` files directly, and that unreferenced members never enter the image.

## 3. Rejected options

| Option | Why |
| --- | --- |
| 16-bit COFF | The user explicitly chose OMF; the DOS toolchain and OMF semantics fit better |
| Invent a T16 format | Loses compatibility with DOS object files, defeating the purpose of choosing OMF |
| Do `SEG` but no group frames | 16-bit offsets of non-first sections in a group would be wrong, and a DOS program that loads DS by DGROUP must get them wrong |
| Reorder sections automatically to make groups contiguous | The first batch rejects this explicitly with `LK027`, avoiding changes to section order and symbol indices; D10 delivers it as "block reordering + full index remapping" |
| Do GRPDEF/LIDATA/COMDEF/32-bit in the first batch | Too large a scope; close the single-segment offset/PC-relative loop first |
| Pass off `-f bin` as an object format | It has no relocations or symbols, so multi-module linking is impossible |
| Allocate the common area as soon as `COMDEF` is read | The largest size/alignment across declarations cannot be taken, and a later real definition cannot replace it, so D11 allocates before layout instead |
| Merge commons into the existing `.bss` | `.bss` may not exist, and the user's `.bss` is not necessarily in DGROUP; an implicit merge would change existing section semantics |
| Assert at run time with DOSBox | Introduces an external dependency CI cannot control; the structural golden already pins the bytes |
| Writer emits only `LEDATA`, linker alone reads `LIDATA` | The user chose "read and write"; `LIDATA` compresses repeated data and covers MASM output, and NASM not emitting `LIDATA` is no limit on writing |
| Writer encodes any repeat run as nested blocks | Nesting only adds decode complexity and error surface; flat literal blocks already express 1–4-byte periods, and nested reading suffices for interoperation |
| Preload every library member and merge | Would let unreferenced modules' symbols and data into the image, changing the link result and size; D14 pulls only for undefined symbols |
| Make `-u`/whole-library pulling the first-batch semantics | Adds CLI contract surface and is not the default DOS link behaviour; open a separate item when needed |
| Parse COFF members inside libraries | Meaningless for 16-bit OMF linking and would spread format detection into the library layer; D14 accepts OMF members only and reports `LK030` |

## 4. Consequences and review

- **Positive**: `tatum` gains 16-bit relocatable object output and `tatum-link` can produce
  MZ/COM; `SEG` fixups and the MZ relocation table let multi-segment programs load segment registers themselves;
  groups let DOS programs load DS/ES at once with `mov ax, dgroup`; the symbol and segment model is shared with
  32/64-bit.
- **Negative**: automatic group reordering changes the final section order of group-bearing input (D10); common symbols merge
  into the single group when there is exactly one (D12), and with no group or several groups they stay in a separate `.common` section
  that needs a `seg` to load itself, so `.COM` cannot contain commons; the writer's `LIDATA` differs from the NASM
  shape (D13); the linker can read only Microsoft Library members that are 16-bit OMF and
  cannot produce libraries (D14); there is no 32-bit OMF; COM supports a single section only and cannot carry segment-base fixups.
- **Review triggers**: far common, a common-ownership policy for several groups, producing `.LIB`,
  `-u`/whole-library pulling, the 32-bit form of `LIDATA` or nested writing, 32-bit OMF, overlays,
  or an automatic DOS runtime regression.
