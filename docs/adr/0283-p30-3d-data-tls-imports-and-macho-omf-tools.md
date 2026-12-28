---
title: "P30 Batch 3D: data/TLS imports and Mach-O/OMF binary tool coverage (L2)"
adr_id: ADR-0283
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-29
source_of_truth: false
---

# ADR-0283 P30 Batch 3D: Data/TLS Imports and Mach-O/OMF Binary Tool Coverage (L2)

## 1. Context

`docs/plan/p30-toolchain-maturity-plan.md` §5 defines Batch 3D (`TC-466`, L2, new ADR) as three
items:

1. **`tatum-link`**: lift `LK017` for cross-module data imports (PE IAT / ELF GOT data slots) and
   add static/local-exec TLS support.
2. **`tatum-ar`**: add Mach-O static archive support (`FR-105`).
3. **`tatum-nm`**: add Mach-O `.o` and OMF `.obj` symbol inspection.

Baseline in the tree on 2026-12-29 (after `TC-465`, commit `bcdf85ff`):

- **PE imports are function-only in practice.** `link_imports_resolve`
  (`src/link/link_import.c:386`) turns every undefined symbol into a `LinkImport` with a 6-byte
  `FF 25` thunk appended to `.text` (`link_add_import`, `:348`) and points the symbol at the
  thunk. The PE export table has no data/function distinction (`link_dll_load_mem`, `:66`), so
  an undefined `__imp_<name>` symbol is currently given a code stub instead of the IAT slot.
- **ELF64 rejects data/TLS exports.** `link_elf_imports_resolve`
  (`src/link/link_elf_dyn.c:683`) records export types (`STT_OBJECT` = 1, `STT_TLS` = 3,
  `:110`/`:193`) and rejects both with `LK017` (`:705-709`). `.got` synthesis already exists
  (`elf_got_prepare`, `src/link/link_elf_out.c:201`) and `GOTPCREL` resolves to a slot
  (`:968-987`); `R_X86_64_GLOB_DAT` in `.rela.dyn` is emitted only for `-shared` exports
  (`:805-823`). ELF32 dynamic linking is function-only.
- **Mach-O rejects data/TLS exports.** `link_macho_imports_resolve`
  (`src/link/link_macho_dyn.c:579`) rejects export types 1 (OBJECT) and 3 (TLS) with `LK017`
  (`:602-606`); the TAPI reader already classifies `data:`/`thread-local:` as types 1/3
  (`:110`/`:193`).
- **No TLS exists in the assembler or ELF64 linker.** `.tdata`/`.tbss` are ordinary sections
  (no `SHF_TLS`), `LangSymType` has no TLS type, `src/lang_obj.h:42-73` has no TLS relocation,
  `wrt` specials are only `..gotpc`/`..gotoff`/`..got`/`..plt`/`..sym`
  (`src/lang_asm_eval.c:23-36`), the ELF reader folds sections by flags (`elf_canon`,
  `src/link/link_elf.c:83-95`), and the ELF writer emits no `PT_TLS`. A NASM 3.02 probe on
  2026-12-29 shows: `.tdata`/`.tbss` automatically get `SHF_TLS` (`0x403`,
  `SHT_PROGBITS`/`SHT_NOBITS`), symbols defined in them get `STT_TLS` (`st_info = 0x16` for a
  global symbol), `..gottpoff` emits `R_X86_64_GOTTPOFF` (22) with addend `-4`, and NASM 3.02
  has **no** local-exec `..tpoff` special.
- **`tatum-ar` has three flavors.** `ArKind` is `OMF`/`COFF`/`ELF` (`src/ar/ar_internal.h:30-35`);
  `ar_lib_build` picks Microsoft Library or GNU/SVR4 (`src/ar/ar_lib.c:394`); the parser
  (`:517`) understands `/`, `//` and `/<offset>` long names only. There is no Mach-O member
  scanner and no Darwin/BSD container support.
- **`tatum-nm` covers ELF and COFF only.** `nm_elf.c` and `nm_coff.c` exist; `nm_list_file`
  (`src/nm/nm_archive.c:11`) dispatches by magic (ELF, COFF, archive) and sends every archive
  member to `nm_elf_list_mem`. Mach-O and OMF inputs are outside scope today
  (`docs/reference/tatum-nm.md` §1/§7).
- **Diagnostics**: `LK017` text is "data/TLS symbol import (dynamic linking imports functions
  only)"; `AR002`/`AR008` list three flavors; `NM003` is "Invalid x86 ELF or COFF relocatable
  object"; `NM004` is "unsupported architecture".

This ADR decides the data-import mechanism per format, the ELF64 static local-exec TLS model
(assembler and linker), the Darwin archive container and symbol scan, the Mach-O/OMF symbol
listing rules, and the deferrals.

This ADR was drafted as `Proposed` (`version: 0.1`) with `TC-466` (`Draft`) on 2026-12-29
with no implementation code, then promoted `Proposed` -> `Accepted` (`version: 0.2`) and
`TC-466` confirmed (`Draft` -> `Confirmed`) by owner instruction on 2026-12-29, before any
implementation code.

## 2. Decision

All parts are L2 (public assembler `wrt` modifier and section semantics, new object-section and
program-header contracts, new archive-container contract, new `tatum-nm` input contract, widened
diagnostic strings). The batch is split into four independently implementable slices; a reviewer
may split them into separate cards after acceptance.

### D1 — Four slices under one ADR

- **Slice A — data imports**: PE `__imp_<name>` IAT slots; ELF64 GOT data slots + `GLOB_DAT`;
  Mach-O `__got` non-lazy pointer slots.
- **Slice B — ELF64 static local-exec TLS**: `.tdata`/`.tbss` marking, `STT_TLS`, `wrt ..tpoff`
  (`R_X86_64_TPOFF32`), linker `PT_TLS` and `TPOFF32` resolution.
- **Slice C — `tatum-ar` Mach-O**: Darwin/BSD archive container, `__.SYMDEF SORTED` index,
  Mach-O member validation and symbol scan.
- **Slice D — `tatum-nm` Mach-O and OMF**: standalone Mach-O/OMF symbol readers, archive member
  dispatch by content, `.tdata`/`.tbss` ELF letters.

Slices C and D are independent of A and B and of each other. Implementation order is A → B → C
→ D (each slice green before the next starts).

### D2 — PE data imports use the MSVC `__imp_` convention

- An undefined used symbol named `__imp_<name>` whose `<name>` is exported by a `-l` DLL
  resolves to the IAT slot VA: no `.text` thunk is emitted, the import is recorded under
  `<name>`, and the symbol's address is the `.idata` IAT slot (`s->sec = .idata`,
  `s->off = iat_off` after import layout). This applies to data and functions alike, matching
  MSVC import libraries.
- Plain undefined symbols keep the existing function-thunk path. The PE export table carries no
  data/function distinction, so the linker does not guess from symbol names or input sections.
- `LinkImport` gains a data/function kind; `link_import_fixup` keeps writing ILT/IAT hint/name
  RVAs and descriptors as today and only skips the `FF 25` thunk patch for data entries.
- `__imp_<name>` with no matching export stays `LK005`.

### D3 — ELF64 data imports use GOT slots plus `R_X86_64_GLOB_DAT`

- An undefined symbol resolving to a shared-library `STT_OBJECT` export is accepted when every
  reference is GOT-family (`LINK_R_GOTPCREL`). The linker reuses the existing `.got` slot and
  emits one `R_X86_64_GLOB_DAT` entry in `.rela.dyn` (`r_offset` = slot VA, `r_info` = imported
  dynsym index, `r_addend` = 0); the slot stays zero in the file and is filled by the dynamic
  loader.
- The `GOTPCREL` relocation still resolves to the slot address; the linker does not store a
  symbol value into the slot for an imported data symbol.
- Any non-GOT reference to an imported data symbol (`PC32`/`PLT32`/`64`/`32`/`32S`/`16`/`8`)
  is rejected with `LK017` (copy relocations are out of scope). `STT_TLS` imports stay `LK017`.
- `.rela.dyn` sizing and the `DT_RELA*` entries count the data-import `GLOB_DAT` entries in both
  `-l` executable and `-shared` output.
- ELF32 dynamic linking stays function-only; ELF32 data/TLS imports keep `LK017`.

### D4 — Mach-O data imports use `__DATA,__got` non-lazy pointers

- An undefined symbol resolving to a dylib/TAPI data export (OBJECT) gets an 8-byte (64-bit) or
  4-byte (32-bit) `__got` slot with an eager-bind entry of type `BIND_TYPE_POINTER`; no
  `__stubs` entry is created.
- The symbol's address is the slot VA, so existing `SIGNED`/`UNSIGNED` relocations resolve to
  the slot and `[rel sym]` loads the pointer value (the same final-image behavior as Mach-O
  `GOT_LOAD`, without changing the assembler's relocation contract).
- TLS exports (type 3, TLV) stay `LK017`; no `__tlv_bootstrap` support in this batch.

### D5 — ELF64 local-exec TLS: assembler side

- Sections named `.tdata` and `.tbss` are TLS sections in ELF64/ELF32 object output: they carry
  `SHF_TLS` (`0x400`) in addition to the flags implied by the `section` attributes
  (`progbits`/`nobits`, `write`, `alloc`). Other object formats keep them as ordinary sections.
  The name-based rule matches NASM 3.02 (`SHF_TLS | SHF_WRITE | SHF_ALLOC` = `0x403`).
- Symbols defined in a TLS section are written with `STT_TLS` (6) in `.symtab` (NASM probe:
  `st_info = 0x16` for a global TLS symbol); the internal symbol type gains `LANG_SYM_TLS = 6`.
- New `wrt` special `..tpoff` (a tatum extension; NASM 3.02 has no local-exec special): valid
  only in ELF64 and only on a 32-bit non-PC-relative field (`mov eax, [fs:sym wrt ..tpoff]`),
  emitting `R_X86_64_TPOFF32` (23). Invalid width/context reports `AS256`; non-ELF64 formats
  report `AS020`. The target may be local or external; the linker validates that it resolves
  into a TLS section.
- New internal relocation `LANG_R_X86_64_TPOFF32 = 23`; the ELF64 writer emits it verbatim;
  ELF32/COFF/Mach-O/OMF reject it at emission through the existing relocation-support gate.

### D6 — ELF64 local-exec TLS: linker side

- The ELF reader keeps `SHF_TLS` inputs as their own output sections instead of folding them:
  TLS `PROGBITS` → `.tdata`, TLS `NOBITS` → `.tbss` (an input named `.tdata`/`.tbss` keeps its
  name). `R_X86_64_TPOFF32` maps to a new `LINK_R_TPOFF32`.
- Layout: `.tdata` then `.tbss` are contiguous inside the RW `PT_LOAD`, immediately before
  `.bss` (`.tbss` contributes only to `p_memsz`). `PT_TLS` is emitted with `p_vaddr` = `.tdata`
  VMA, `p_filesz` = `.tdata` size, `p_memsz` = block end − block start (`.tbss` aligned to its
  own alignment after `.tdata`), `p_align` = max of the two section alignments.
- `TPOFF32` value per x86-64 TLS ABI variant II:
  `tpoff = (S + A) − align_up(p_memsz, p_align)`, where `S` is the symbol's offset in the TLS
  block (`symbol VMA − .tdata VMA`); signed 32-bit range is checked (`LK008` on overflow).
- `TPOFF32` against a symbol that does not resolve into a TLS section reports `LK008`;
  against an imported TLS symbol reports `LK017`; in `-shared` output it reports `LK035`
  (local-exec is invalid in shared objects). Static, dynamic and PIE ELF64 executables accept it.
- Outputs without TLS sections and without `TPOFF32` relocations stay byte-identical (no
  `PT_TLS`). ELF32 TLS is out of scope (`R_386_TLS_*` stays `LK016`; `..tpoff` is rejected at
  emission as ELF64-only).

### D7 — `tatum-ar`: Mach-O member flavor (`FR-105`)

- New `AR_KIND_MACHO` accepts thin little-endian Mach-O 64/32 `MH_OBJECT` x86 objects
  (`macho64`/`macho32`). The symbol scan collects defined external symbols (`N_EXT` with
  `N_SECT`/`N_ABS`, skipping `N_STAB`, including weak definitions); malformed input reports
  `AR002`.
- One archive holds one flavor; mixing Mach-O with OMF/COFF/ELF reports `AR008` (the message
  lists all four kinds). `r`/`q`/`s`/`d`/`t`/`x` work on Mach-O archives and the flavor is
  preserved, including an emptied archive.
- Canonical Darwin/BSD layout: global header `!<arch>\n`; 60-byte member headers with
  time/uid/gid/mode fixed at `0` for reproducibility; short names (≤ 16 bytes) in the name
  field, longer names as `#1/<len>` with the name bytes prepended to member data; member data
  aligned to 8 bytes; a `__.SYMDEF SORTED` index member (little-endian `(strx, offset)` ranlib
  entries sorted by name, string table length and NUL-terminated strings, member-header offset
  array terminated by `0`). The index member is hidden from `t` and never extracted.
- The archive reader also accepts Darwin/BSD archives written by other tools: `#1/<len>` names,
  `__.SYMDEF`/`__.SYMDEF SORTED` index members skipped, data pointer/size adjusted for the
  prepended name.
- `tatum-link` pulling Mach-O archive members is out of scope (the Mach-O link path is
  unchanged).

### D8 — `tatum-nm`: Mach-O and OMF objects, archive member dispatch

- **Mach-O** (`nm_macho.c`, new): thin little-endian `MH_OBJECT` 64/32 x86; parse
  `LC_SEGMENT`/`LC_SEGMENT_64` sections and `LC_SYMTAB`; skip `N_STAB`; type letters: text →
  `T`/`t`, `__DATA,__data` → `D`/`d`, `__DATA,__bss` (`S_ZEROFILL`) → `B`/`b`, `__TEXT,__const`
  and other read-only sections → `R`/`r`, `N_ABS` → `A`/`a`, `N_UNDF` with value 0 → `U`,
  `N_UNDF` with non-zero value → `C`, `N_SECT|N_EXT|N_WEAK_DEF` → `W`/`V`, otherwise `?`;
  address = `n_value`, width 16 (64-bit) / 8 (32-bit); `-S` prints `0` (nlist carries no size).
- **OMF** (`nm_omf.c`, new): 16/32-bit OMF `.obj`; parse `THEADR`/`LNAMES`/`SEGDEF`/`PUBDEF`/
  `EXTDEF`/`COMDEF`/`GRPDEF`/`MODEND`, skip data/fixup records. `PUBDEF` symbols are defined and
  global (OMF publishes no locals): `T`/`D`/`B`/`R` by segment class/name (`CODE` → `T`,
  `BSS` → `B`, `CONST`/read-only → `R`, otherwise `D`), address = segment-relative offset;
  `EXTDEF` → `U` with blank address; `COMDEF` → `C` with its declared value; width 4 hex digits
  for pure 16-bit modules and 8 when any 32-bit segment is present; `-S` prints `0`.
- **ELF letters extended**: `.tdata` → `D`/`d` and `.tbss` → `B`/`b`, so TLS symbols stay
  printable after D6 stops folding those sections into `.data`/`.bss`.
- **Archive member dispatch**: `nm_list_file` dispatches by content magic for standalone files
  and archive members — ELF (`7F ELF`), COFF (`0x14c`/`0x8664`), Mach-O (`FE ED FA CF` /
  `FE ED FA CE` little-endian), OMF (first byte `0x80`) — so GNU ELF, Microsoft Library
  (OMF/COFF) and Darwin/BSD (Mach-O) archives all list members with the existing `member:` /
  `path:member:` headers. `nm_coff.c` gains a memory entry point for archive members.
- Malformed inputs keep `NM003` (message widened to name ELF/COFF/Mach-O/OMF); non-x86 or
  non-relocatable Mach-O reports `NM004`. Exit codes and filters (`-S`/`-g`/`-u`/`-n`) are
  unchanged.

### D9 — Diagnostics and user-visible strings

- No new diagnostic codes. `LK017` is reused with an updated description and new messages
  (direct reference to an imported data symbol, TLS import, ELF32 data/TLS import); `LK008`
  covers `TPOFF32` overflow and a non-TLS target; `LK035` covers `TPOFF32` in `-shared` output.
- `AR002`/`AR008` messages and descriptions widen to four flavors (OMF/COFF/ELF/Mach-O).
- `NM003` message widens to "Invalid x86 ELF, COFF, Mach-O or OMF relocatable object"; `NM004`
  also covers non-x86 / non-`MH_OBJECT` Mach-O.
- `AS256`/`AS020` are reused for `..tpoff` errors.
- `docs/diagnostics.md` is regenerated (`gen_diag_codes.py`) because messages and call-site
  counts change.

### D10 — Compatibility

- Outputs without `__imp_` symbols, GOT-indirect data imports, TLS sections/`..tpoff`, or
  Mach-O/OMF tool inputs stay byte-identical.
- Existing function imports (PE thunk, ELF PLT, Mach-O stub) are unchanged. The one intended
  behavior change: an undefined `__imp_<name>` previously given a code thunk now resolves to
  the IAT slot.
- `tatum-ar` bytes for OMF/COFF/ELF archives are unchanged. `tatum-nm` output for ELF/COFF is
  unchanged except `.tdata`/`.tbss` symbols (previously folded or `?`).
- All struct changes (`LinkSym`/`LinkImport` kind, `ArKind`, `LangSymType`) are internal; no
  `include/tatum/tatum.h` change.

### D11 — Non-goals for this batch

ELF copy relocations (`R_X86_64_COPY`); ELF32 dynamic data/TLS imports; general-dynamic,
initial-exec and TLV TLS (`..gottpoff`, `..tlsie`, `R_X86_64_GOTTPOFF`, `DTPMOD`/`DTPOFF`,
Mach-O TLV, PE TLS directory); TLS in `-shared` output; Mach-O archive pulling in `tatum-link`;
fat/universal and big-endian Mach-O in `tatum-ar`/`tatum-nm`; PDB/DWARF symbolication.

## 3. Alternatives and reasons for rejection

- **ELF copy relocations for data imports**: needs executable-side symbol interposition and is
  incompatible with PIE; GOT-only is the smallest ABI that works for static, PIE and shared
  outputs, and the rejected case is a named review trigger.
- **PE data classification from COFF symbol type or section**: the PE export table has no type,
  and `extern data` and `extern func` both have COFF type `0` unless the producer sets
  `DT_FCN`; the MSVC `__imp_` convention is the only reliable discriminator and matches what
  `link.exe` import libraries export.
- **Teaching the Mach-O assembler `GOT_LOAD` relocations**: would change existing Mach-O
  object bytes for GOT-style accesses; resolving the symbol to the slot address gives the same
  final image without touching the object contract.
- **Implementing `..gottpoff` (initial-exec) instead of `..tpoff`**: requires GOTTPOFF plus
  dynamic-loader cooperation; static local-exec is fully resolved at link time, which is what
  the plan's "static/local-exec TLS" asks for.
- **Deriving TLS from section flags in every object format**: `SHF_TLS` is ELF-specific; the
  name rule keeps COFF/Mach-O/OMF objects unchanged and matches NASM 3.02.
- **One unified archive container for Mach-O**: rejected — each flavor keeps its native
  container so external tools (`ar`, `ld`, `lib.exe`) can consume tatum output.
- **Reusing the Mach-O linker reader for `nm`**: the linker reader canonicalises sections and
  merges symbols, dropping the raw `n_value`/section view `nm` must print; a small standalone
  reader like `nm_coff.c` is the established pattern.
- **New diagnostic codes for every rejection**: rejected — the existing codes name the same fix
  action; updating shared descriptions keeps the code table stable.

## 4. Consequences

- Data imports work for PE (`__imp_`), ELF64 (GOT/`GLOB_DAT`) and Mach-O (`__got` pointer);
  TLS imports and copy relocations remain errors.
- ELF64 gains a real TLS model (static local-exec), enough for static programs and kernels;
  dynamic TLS is not available.
- `tatum-ar` and `tatum-nm` cover the Mach-O/OMF matrix; Mach-O archive consumption by
  `tatum-link` remains future work.
- Three new binary-format paths (Darwin archive, Mach-O nlist view, OMF symbol records) have no
  in-repo reference implementation; expected bytes are derived from the Apple/Intel/OMF
  specifications and cross-checked against `ar`/`nm`/`llvm-nm` on macOS when available.
- The `__imp_` change can alter PE outputs that previously imported `__imp_*` symbols as
  function thunks; registered as intended.

## 5. Review triggers

- A consumer needs ELF copy relocations or ELF32 data/TLS imports.
- A consumer needs dynamic/initial-exec/TLV TLS (`..gottpoff`, `TLSGD`, Mach-O TLV, PE TLS).
- A consumer needs `tatum-link` to pull Mach-O `.a` members, or `tatum-ar` to handle
  fat/universal Mach-O.
- `tatum-nm` needs a different Mach-O/OMF type-letter mapping or `-S` sizes.
- Mach-O archives produced by `tatum-ar` prove incompatible with macOS `ar`/`ld`.

## 6. Basis

- `AGENTS.md` §3 INV-01/INV-02/INV-05/INV-07/INV-08; `docs/charter.md` CLI contract.
- `docs/plan/p30-toolchain-maturity-plan.md` §5 Batch 3D (`TC-466`, L2, new ADR).
- `docs/design-linker.md` §5 (PE imports), §11-§12 (ELF64 dynamic/relocations), §14 (Mach-O
  binding), §18 (archive tool), §22 (ELF archives); `docs/design-object-files.md` §8-§10
  (Mach-O and OMF writers), §13 (symbol inspection); `docs/reference/tatum-ar.md`,
  `docs/reference/tatum-nm.md`.
- ADRs: `ADR-0219`-`ADR-0223`, `ADR-0226`/`ADR-0227`, `ADR-0248`, `ADR-0254`, `ADR-0262`/
  `ADR-0263`/`ADR-0265`, `ADR-0270`, `ADR-0273`, `ADR-0280`.
- NASM 3.02 probe on 2026-12-29 (`.tdata`/`.tbss` flags `0x403`, `STT_TLS` symbols,
  `..gottpoff` → type 22, no `..tpoff`).
- Baseline commit `bcdf85ff` (`TC-474`).
