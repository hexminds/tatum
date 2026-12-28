---
card_id: TC-466
title: P30 Batch 3D — data/TLS imports and Mach-O/OMF binary tool coverage
level: L2
status: Done
owner: funnyddq
created: 2026-12-29
confirmed: 2026-12-29
related_adr: [ADR-0283]
related_task: [P30 Batch 3D]
related_inv: [INV-01, INV-02, INV-05, INV-07, INV-08]
---

# TC-466 P30 Batch 3D — data/TLS imports and Mach-O/OMF binary tool coverage

## Goal

After this card:

1. **Data imports** resolve across dynamic boundaries: PE `__imp_<name>` symbols resolve to the
   `.idata` IAT slot (no code thunk); ELF64 `STT_OBJECT` imports resolve through `.got` slots
   with `R_X86_64_GLOB_DAT`; Mach-O data exports resolve to `__DATA,__got` pointer slots.
   TLS imports and ELF copy relocations remain errors (`LK017`).
2. **ELF64 static local-exec TLS**: `tatum -f elf64` marks `.tdata`/`.tbss` with `SHF_TLS`,
   symbols with `STT_TLS`, and accepts `wrt ..tpoff` (`R_X86_64_TPOFF32`); `tatum-link` keeps
   the TLS sections, emits `PT_TLS`, and resolves `TPOFF32`.
3. **`tatum-ar`** supports Mach-O 64/32 `MH_OBJECT` members in the Darwin/BSD archive container
   (`#1/<len>` names, `__.SYMDEF SORTED` index, 8-byte alignment), closing `FR-105`.
4. **`tatum-nm`** lists Mach-O `.o` and OMF `.obj` symbols, extends ELF letters to
   `.tdata`/`.tbss`, and dispatches archive members by content (GNU ELF, Microsoft Library,
   Darwin/BSD).

Outputs without these inputs stay byte-identical.

## Basis

- Specification: `AGENTS.md` §3 INV-01/INV-02/INV-05/INV-07/INV-08; `docs/charter.md` CLI
  contract.
- Design: `docs/design-linker.md` §5, §11-§12, §14, §18, §22; `docs/design-object-files.md`
  §8-§10, §13; `docs/reference/tatum-ar.md`; `docs/reference/tatum-nm.md`.
- ADR: `ADR-0283` (`Proposed`; must be `Accepted` before implementation code).
- Prior ADRs: `ADR-0219`-`ADR-0223`, `ADR-0226`/`ADR-0227`, `ADR-0248`, `ADR-0254`,
  `ADR-0262`/`ADR-0263`/`ADR-0265`, `ADR-0270`, `ADR-0273`, `ADR-0280`.
- Upstream plan: `docs/plan/p30-toolchain-maturity-plan.md` §5 Batch 3D (`TC-466`, L2).
- NASM 3.02 probe (2026-12-29): `.tdata`/`.tbss` flags `0x403`, `STT_TLS` (`0x16`),
  `..gottpoff` → type 22, no `..tpoff`.

## Change Level and Rationale

`L2`: new public assembler `wrt ..tpoff` modifier and TLS section semantics; new object-section
and `PT_TLS` contracts; new archive container contract; new `tatum-nm` input contract; widened
user-visible diagnostic strings (`LK017`, `AR002`, `AR008`, `NM003`, `NM004`). Requires an
`Accepted` ADR and a `Confirmed` card before coding.

## Design Proposal (mandatory before coding)

Normative decisions are `ADR-0283` D1-D11.

1. **Change points and files**

   Slice A — data imports:
   - `src/link/link_internal.h`: `LinkImport` kind flag (data vs function); any shared helper
     prototypes.
   - `src/link/link_import.c`: `__imp_<name>` resolution to the `.idata` IAT slot (no `.text`
     thunk; import recorded as `<name>`), symbol address set after `import_layout`, thunk patch
     skipped for data entries in `link_import_fixup`.
   - `src/link/link_elf_dyn.c`: ELF64 `STT_OBJECT` export accepted only when every reference is
     `LINK_R_GOTPCREL`; data import kind recorded; `STT_TLS` and ELF32 stay `LK017`.
   - `src/link/link_elf_out.c`: `.rela.dyn` sizing and `R_X86_64_GLOB_DAT` emission for imported
     data `.got` slots; `GOTPCREL` leaves the slot zero for imported data symbols.
   - `src/link/link_macho_dyn.c`: `OBJECT` export gets a `__got` slot only (no `__stubs`
     entry), symbol address = slot VA; TLS stays `LK017`.
   - `src/link/link_macho_out.c`: bind stream and fixup skip stub handling for data imports.
   - `src/link/link_image.c`: release/zero any new `LinkImport`/`LinkSym` fields.

   Slice B — ELF64 local-exec TLS:
   - `src/lang_obj.h`: `LANG_SYM_TLS = 6`, `LANG_R_X86_64_TPOFF32 = 23`.
   - `src/lang_asm_directive.c`: `.tdata`/`.tbss` marked TLS when creating sections.
   - `src/lang_asm_symbol.c`: symbols defined in a TLS section get `LANG_SYM_TLS`.
   - `src/lang_asm_eval.c`: `..tpoff` special in `wrt_special_kind` and `wrt_field` (32-bit,
     non-PC, ELF64-only; `AS256`/`AS020`).
   - `src/lang_obj_elf.c`: write `SHF_TLS`, `STT_TLS`, `TPOFF32`; `src/lang_asm_output.c` /
     `src/lang_obj.c` relocation-support gate rejects `TPOFF32` in ELF32/COFF/Mach-O/OMF.
   - `src/link/link_internal.h`: `LINK_R_TPOFF32`.
   - `src/link/link_elf.c`: keep TLS inputs as `.tdata`/`.tbss`; read `R_X86_64_TPOFF32` (23).
   - `src/link/link_elf_out.c`: `.tdata`/`.tbss` order before `.bss`, `PT_TLS` program header,
     `TPOFF32` application, `LK008`/`LK017`/`LK035` gates.

   Slice C — `tatum-ar` Mach-O:
   - `src/ar/ar_internal.h`: `AR_KIND_MACHO`, `ar_macho_scan`, BSD flavor on `ArArchive`.
   - `src/ar/ar_macho.c` (new): Mach-O member validation and defined-external symbol scan.
   - `src/ar/ar_coff.c`: `ar_member_scan` detects Mach-O magic; `AR008` message lists four
     flavors.
   - `src/ar/ar_lib.c`: Darwin/BSD build (`#1/<len>`, 8-byte alignment, `__.SYMDEF SORTED`) and
     parse (skip index members, strip `#1/` name prefix); flavor dispatch.
   - `src/ar/ar_main.c`: preserve BSD flavor when loading an existing archive.
   - `src/CMakeLists.txt`: add `ar/ar_macho.c` to `tatum-ar`.

   Slice D — `tatum-nm` Mach-O/OMF:
   - `src/nm/nm_internal.h`: `nm_macho_list(_mem)`, `nm_omf_list(_mem)`, `nm_coff_list_mem`.
   - `src/nm/nm_macho.c` (new), `src/nm/nm_omf.c` (new).
   - `src/nm/nm_coff.c`: split out the memory entry point.
   - `src/nm/nm_elf.c`: `.tdata` → `D`/`d`, `.tbss` → `B`/`b`.
   - `src/nm/nm_archive.c`: content-magic dispatch for files and archive members.
   - `src/CMakeLists.txt`: add the new `nm` sources.
   - `src/diag_codes.def`: description/message updates only (`LK017`, `AR002`, `AR008`,
     `NM003`, `NM004`); `docs/diagnostics.md` regenerated.

   Tests and generated docs:
   - `tests/link/data_import_e2e.py` (new), `tests/link/tls_local_exec_e2e.py` (new);
     `tests/link/ar_e2e.py`, `tests/nm/nm_e2e.py` extended.
   - `tests/unit/test_ar_lib.c`, `tests/unit/test_link_pe.c`, `tests/unit/test_link_elf.c`,
     `tests/unit/test_link_elf_dyn.c`, `tests/unit/test_link_macho_dyn.c`,
     `tests/unit/test_lang_obj.c`, `tests/unit/test_lang_asm_reloc.c` extended.
   - `tests/unit/CMakeLists.txt`: `ar_macho.c` added to `TATUM_AR_TEST_SOURCES`.
   - `tests/CMakeLists.txt`, `tests/test-cases.cmake`, `docs/test-cases.md` (regenerated).

2. **Approach**
   - Reuse existing per-format import pipelines; add a data/function kind to the shared
     `LinkImport` record rather than parallel tables. PE: symbol address = `.idata` slot;
     ELF64: `.got` slot + `GLOB_DAT` in `.rela.dyn` (the existing `GOTPCREL` path already owns
     the slot); Mach-O: `__got` pointer slot (no stub).
   - TLS is ELF-only and name-driven: section marking in the assembler, `SHF_TLS` preservation
     in the ELF reader, layout + `PT_TLS` + `TPOFF32` in the ELF64 writer; `..tpoff` is a thin
     `wrt_field` branch emitting the new internal relocation type.
   - `tatum-ar` adds a fourth flavor following the existing `ar_*_scan` pattern and a third
     container builder/parser branch alongside the Microsoft and GNU ones; the symbol index is
     `__.SYMDEF SORTED` with zeroed time/uid/gid/mode for reproducibility.
   - `tatum-nm` adds standalone readers mirroring `nm_coff.c` (bounds-checked, raw `n_value`
     and section view preserved), and `nm_list_file` dispatches by content magic instead of
     assuming every archive member is ELF.

3. **Compatibility and impact**
   - Byte-identical outputs when no `__imp_` symbol, no GOT-indirect data import, no TLS
     section/`..tpoff`, and no Mach-O/OMF tool input is present.
   - Intended behavior change: an undefined `__imp_<name>` that matches a DLL export resolves to
     the IAT slot instead of a code thunk.
   - `tatum-nm` ELF output changes only for symbols in `.tdata`/`.tbss`.
   - No `include/tatum/tatum.h` change; `tatum`/`tatum-dbg` CLI unchanged; no new CLI options.
   - Generated files touched: `docs/diagnostics.md`, `docs/test-cases.md`, `.ai` indexes
     (regenerated, never hand-edited).
   - Controlled docs bumped once per doc per commit round (see Documents to Sync); zh-Hans
     mirrors synced or registered in `tests/zh_hans_mirror_baseline.txt` per `AGENTS.md` §1.

4. **Rejected alternatives and why**
   - ELF copy relocations: incompatible with PIE and needs interposition rules; GOT-only covers
     static, PIE and shared outputs (D3).
   - PE data classification from COFF type/section: the export table has no type and COFF type
     is `0` for both data and functions; `__imp_` is the MSVC convention (D2).
   - Mach-O `GOT_LOAD` relocations in the assembler: changes existing object bytes; resolving
     the symbol to the slot address gives the same final image (D4).
   - `..gottpoff`/initial-exec instead of `..tpoff`: needs GOTTPOFF plus loader cooperation;
     static local-exec resolves at link time (D5/D6).
   - Auto-TLS from flags in every format: `SHF_TLS` is ELF-specific; name rule matches NASM.
   - Reusing the Mach-O linker reader for `nm`: it canonicalises sections and merges symbols,
     losing the raw view (D8).
   - New diagnostic codes: existing codes cover the same fix actions; only strings/descriptions
     change (D9).

5. **Verification method**
   - **Slice A**: PE fixture DLL built by `tatum-link -shared` exporting data and a function;
     object using `__imp_<data>`/`__imp_<func>`: assert no new `.text` stub, relocation target
     is inside `.idata` IAT, loader fills the slot (Windows run when available, structural
     parse otherwise). ELF64 fixture `.so` exporting an OBJECT: object with
     `mov rax, [rel sym wrt ..got]` → `.got` slot zero in file, `.rela.dyn` has `GLOB_DAT` with
     `r_offset` = slot VA and the import's dynsym index; direct `PC32`/`64` reference → `LK017`;
     ELF32 data import → `LK017`; TLS import → `LK017`. Mach-O fixture dylib/TAPI with
     `data:` export → `__got` slot bound `POINTER`, no `__stubs` entry, relocation resolves to
     the slot; TLS → `LK017`.
   - **Slice B**: source with `.tdata` (8 bytes, align 8) and `.tbss` (16 bytes, align 8):
     object has `SHF_TLS` on both, `STT_TLS` symbols, `R_X86_64_TPOFF32` relocation; linked
     ELF64 has `PT_TLS` with `p_filesz = 8`, `p_memsz = 24`, `p_align = 8` and `TPOFF32` bytes
     `tpoff(tls_a) = -24`, `tpoff(tls_b) = -16` (formula `(S + A) − align_up(p_memsz, p_align)`);
     cross-check against GNU `ld` on Linux when available (skip 77 when absent); `..tpoff` on a
     64-bit field → `AS256`; in ELF32/COFF/Mach-O/OMF → `AS020`; non-TLS target → `LK008`;
     `-shared` → `LK035`; Linux runtime read of `fs:`-relative TLS value when runnable.
   - **Slice C**: Mach-O 64/32 archives with short and > 16-byte names; Python structural parse
     of `#1/<len>`, 8-byte alignment, `__.SYMDEF SORTED` ranlib entries/strings/offsets;
     `r`/`q`/`s`/`d`/`t`/`x` round-trips and byte-identical rebuilds; flavor mix → `AR008`;
     malformed Mach-O member → `AR002`; macOS `ar t`/`ld -r` cross-check when available.
   - **Slice D**: Mach-O 64/32 objects assembled by `tatum` covering text/data/bss/rodata/abs/
     common/weak/undefined symbols → expected letters, addresses, widths; OMF 16/32 objects
     with PUBDEF/EXTDEF/COMDEF and CODE/DATA/BSS segments → expected letters, widths 4/8,
     blank addresses for `U`; archive dispatch on GNU ELF, Microsoft Library and BSD archives
     with existing headers; malformed → `NM003`; non-x86 Mach-O → `NM004`.
   - **Commands**: targeted `python tools/verify.py --only "<new/extended tests>"`; full T3
     `python tools/verify.py` (Debug + Release ctest, matrix row "编码器/词法/解析器/执行器核心代码"
     plus "CLI 选项/诊断/退出码" for changed messages); `python tools/gen_test_docs.py --check`;
     `python tests/gen_diag_codes.py --check`; `python tools/check_arch_docs.py`;
     `python tools/format.py --check`; `python tools/verify.py --gates-only` after doc closeout.

## Files Allowed to Change (whitelist)

- Slice A: `src/link/link_internal.h`, `src/link/link_import.c`, `src/link/link_elf_dyn.c`,
  `src/link/link_elf_out.c`, `src/link/link_macho_dyn.c`, `src/link/link_macho_out.c`,
  `src/link/link_image.c`
- Slice B: `src/lang_obj.h`, `src/lang_asm_directive.c`, `src/lang_asm_symbol.c`,
  `src/lang_asm_eval.c`, `src/lang_obj_elf.c`, `src/lang_asm_output.c`, `src/lang_obj.c`,
  `src/link/link_elf.c`, `src/link/link_internal.h`, `src/link/link_elf_out.c`
- Slice C: `src/ar/ar_internal.h`, `src/ar/ar_macho.c` (new), `src/ar/ar_coff.c`,
  `src/ar/ar_lib.c`, `src/ar/ar_main.c`, `src/CMakeLists.txt`
- Slice D: `src/nm/nm_internal.h`, `src/nm/nm_macho.c` (new), `src/nm/nm_omf.c` (new),
  `src/nm/nm_coff.c`, `src/nm/nm_elf.c`, `src/nm/nm_archive.c`, `src/CMakeLists.txt`
- Diagnostics: `src/diag_codes.def`, `docs/diagnostics.md` (via `gen_diag_codes.py` only)
- Tests: `tests/link/data_import_e2e.py` (new), `tests/link/tls_local_exec_e2e.py` (new),
  `tests/link/ar_e2e.py`, `tests/nm/nm_e2e.py`, `tests/unit/test_ar_lib.c`,
  `tests/unit/test_link_pe.c`, `tests/unit/test_link_elf.c`, `tests/unit/test_link_elf_dyn.c`,
  `tests/unit/test_link_macho_dyn.c`, `tests/unit/test_lang_obj.c`,
  `tests/unit/test_lang_asm_reloc.c`, `tests/unit/CMakeLists.txt`, `tests/CMakeLists.txt`,
  `tests/test-cases.cmake`, `docs/test-cases.md` (via `gen_test_docs.py` only)
- Docs: `docs/design-linker.md`, `docs/design-object-files.md`, `docs/high-level-design.md`,
  `docs/syntax-v0.1.md`, `docs/guide-user-manual.md`, `docs/reference/tatum-link.md`,
  `docs/reference/tatum-ar.md`, `docs/reference/tatum-nm.md` (and their `docs/zh-Hans/`
  mirrors or `tests/zh_hans_mirror_baseline.txt`), `docs/adr/0283-*.md` (status promotion
  only), `docs/adr/README.md` (ADR-0283 status cell only)
- AI records: `.ai/task-cards/TC-466-*.md`, `.ai/sessions/` (new file only), `.ai/STATUS.md` /
  `.ai/task-cards/INDEX.md` / `.ai/sessions/INDEX.md` (via `tools/gen_ai_index.py`),
  `.ai/handoff-practices.md` (append-only)

## Explicitly Forbidden

- Implementation code before `ADR-0283` is `Accepted` and this card is `Confirmed`;
  self-promoting ADR/card status; committing/pushing without owner authorization
  (`AGENTS.md` §8-§9).
- ELF copy relocations, ELF32 data/TLS imports, dynamic/TLV TLS, Mach-O archive pulling in
  `tatum-link`, fat/universal Mach-O, `include/tatum/tatum.h` changes, new CLI options, new
  diagnostic codes.
- Hand-editing `docs/test-cases.md`, `docs/diagnostics.md` or `.ai` indexes; hand-editing
  `docs/development-status.md` / `docs/development-log.md` on this daily task (TC-474).

## Test Plan (fill in before implementation)

- TDD red first per slice: write the failing unit/e2e cases (Slice A data imports per format,
  Slice B TLS object/link bytes, Slice C Darwin archive bytes and scans, Slice D Mach-O/OMF
  symbol listings), run `python tools/verify.py --only "<case names>"`, record the failed check
  counts in this card and the session, then implement green.
- Cases: PE `__imp_` data/function imports and `LK005` negative; ELF64 GOT data import and
  `LK017` negatives (direct reference, TLS, ELF32); Mach-O `__got` data import and `LK017`
  TLS negative; TLS section flags/`STT_TLS`/`..tpoff` emission, `PT_TLS`/`TPOFF32` values,
  `AS256`/`AS020`/`LK008`/`LK035` negatives; Mach-O archive canonical bytes, `#1/` names,
  `__.SYMDEF SORTED`, `r`/`q`/`s`/`d`/`t`/`x`, `AR002`/`AR008`; `nm` Mach-O 64/32 and OMF
  16/32 letters/widths, ELF `.tdata`/`.tbss` letters, archive dispatch, `NM003`/`NM004`.
- Failure paths: malformed Mach-O/OMF/BSD-archive inputs, truncated tables, bad bounds.

## Acceptance

- [x] `ADR-0283` `Accepted` and this card `Confirmed` before any implementation edit
- [x] Red phase recorded per slice, then green: targeted tests + full Debug/Release ctest
- [x] `python tools/verify.py --force`: gates, Debug and Release ctest green, no new warnings
- [x] `tests/test-cases.cmake` + regenerated `docs/test-cases.md` pass `--check`;
      `gen_diag_codes.py --check` and `check_arch_docs.py` pass; `.ai` indexes regenerated
- [x] Byte-identical outputs for existing non-TLS/non-`__imp_`/non-Mach-O-OMF paths verified
- [x] Controlled docs bumped once each; zh-Hans mirrors synced or baseline-registered
- [x] Card `Done`, session cites `TC-466`, `handoff-practices.md` updated or explicitly "none"
- [ ] Commit(s) only with owner authorization (`AGENTS.md` §9) — implementation done, commit
      pending owner authorization

## Documents to Sync

- [x] `docs/design-linker.md` (`+0.1`): §1 scope, §5 PE imports, §11-§12 ELF data import/TLS,
      §14 Mach-O data import, §18/§22 archives, new §27 Batch 3D summary
- [x] `docs/design-object-files.md` (`+0.1`): TLS object contract, OMF/Mach-O symbol views,
      `tatum-nm` extension in §13
- [x] `docs/high-level-design.md` (`+0.1`): `src/ar/ar_macho.c`, `src/nm/nm_macho.c`,
      `src/nm/nm_omf.c`
- [x] `docs/syntax-v0.1.md` (`+0.1` + zh-Hans): `.tdata`/`.tbss` TLS marking, `wrt ..tpoff`
- [x] `docs/reference/tatum-link.md`, `docs/reference/tatum-ar.md`,
      `docs/reference/tatum-nm.md` (`+0.1` + zh-Hans each)
- [x] `docs/guide-user-manual.md` (`+0.1` + zh-Hans)
- [x] `docs/diagnostics.md`, `docs/test-cases.md` (regenerated only)
- [x] `docs/adr/0283-*.md` + `docs/adr/README.md` (promotion commit only — already `Accepted`
      from the confirmation round; no status edit needed in this round)

## Actual Changes / Deviations (fill in when done)

- 2026-12-29 draft round: `ADR-0283` (`Proposed`, 0.1) and this `Draft` card created from
  `docs/plan/p30-toolchain-maturity-plan.md` §5 Batch 3D; no implementation code.
- 2026-12-29 confirmation round: owner accepted `ADR-0283` (`Proposed` -> `Accepted`, 0.1 ->
  0.2) and confirmed this card (`Draft` -> `Confirmed`); implementation may start.
- 2026-12-29 implementation round (Slices A-D, TDD red-before-green per slice):
  - Slice A (data imports): `src/link/link_internal.h` (`LinkImport.data`/`sym_idx`,
    `LINK_R_TPOFF32`), `link_import.c` (`link_add_import_data`, `__imp_` resolution, no thunk),
    `link_elf_dyn.c` (GOT-only `OBJECT` import rule, `n_func` sizing, data-only `.dynamic`
    sizing), `link_elf_out.c` (`GLOB_DAT` in `.rela.dyn`, dynsym type 0x11, imported-data slot
    skip), `link_macho_dyn.c` (`OBJECT`→`__got`, TAPI `thread-local:` type 3, TLS section
    classifier), `link_macho_out.c` (data-only fixup without stubs).
  - Slice B (ELF64 local-exec TLS): `src/lang_obj.h` (`LANG_SYM_TLS=6`,
    `LANG_R_X86_64_TPOFF32=23`, `ELF64_SHF_TLS=0x400`), `lang_asm_symbol.c` (`.tdata`/`.tbss`
    attributes), `lang_asm_output.c` (`STT_TLS`), `lang_asm_eval.c` (`wrt ..tpoff`, AS256/AS020),
    `link_elf.c` (TLS section/symbol/reloc mapping), `link_elf_out.c` (`PT_TLS`, `.tdata`/`.tbss`
    ordering before `.bss`, `TPOFF32` formula, LK035/LK017/LK008).
  - Slice C (Darwin archives): `src/ar/ar_macho.c` (new), `ar_internal.h`, `ar_coff.c`
    (magic dispatch, widened AR002/AR008), `ar_lib.c` (BSD writer/parser, `__.SYMDEF SORTED`,
    `#1/<len>` names, 8-byte alignment, flavor preservation), `ar_main.c` (empty Darwin flavor),
    `src/CMakeLists.txt`, `tests/unit/CMakeLists.txt`.
  - Slice D (`tatum-nm`): `src/nm/nm_macho.c` (new), `nm_omf.c` (new), `nm_internal.h`,
    `nm_coff.c` (header parameter, widened NM003), `nm_elf.c` (`.tdata`→D, `.tbss`→B, widened
    NM003), `nm_archive.c` (content-magic dispatch for standalone files and members), `src/CMakeLists.txt`.
  - Diagnostics: `src/diag_codes.def` (LK017/LK035/AR002/AR008/NM003/NM004 descriptions/messages
    widened), regenerated `src/diag_codes_table.h` and `docs/diagnostics.md`.
  - Tests: new `tests/link/data_import_e2e.py`, `tests/link/tls_local_exec_e2e.py`; extended
    `tests/link/ar_e2e.py`, `tests/nm/nm_e2e.py`, `tests/unit/test_link_pe.c`,
    `test_link_elf_dyn.c`, `test_link_macho_dyn.c`; `tests/CMakeLists.txt`,
    `tests/test-cases.cmake`, regenerated `docs/test-cases.md` (345 cases).
  - Docs: `docs/design-linker.md` 0.34→0.35, `docs/design-object-files.md` 0.36→0.37,
    `docs/high-level-design.md` 0.66→0.67, `docs/syntax-v0.1.md` 1.132→1.133,
    `docs/reference/tatum-link.md` 0.5→0.6, `docs/reference/tatum-ar.md` 0.1→0.2,
    `docs/reference/tatum-nm.md` 0.3→0.4, `docs/guide-user-manual.md` 0.60→0.61, all with
    `docs/zh-Hans/` mirrors synced; removed three now-aligned entries from
    `tests/zh_hans_mirror_baseline.txt`.
  - Deviations:
    1. `docs/design-frontends.md` (not in the whitelist) still lists the `wrt` specials
       without `..tpoff`; left untouched per the whitelist and recorded for a follow-up doc sync.
    2. BSD `__.SYMDEF SORTED` layout follows the standard FreeBSD/LLVM layout
       (`u32 ranlib_bytes`, `(strx u32, member_header_off u32)` entries sorted by name,
       `u32 strtab_bytes`, NUL-terminated strings); the ADR phrase "member-header offset array
       terminated by 0" is interpreted as the ranlib entries carrying member-header offsets
       (no trailing zero offset array).
    3. `src/diag_codes_table.h` is a generated companion of `src/diag_codes.def` and was
       regenerated by `tests/gen_diag_codes.py`.
    4. Linux/macOS runtime assertions in the new e2e scripts are structural on this Windows
       host (Linux runtime branch skipped unless the host can execute ELF).
    5. `docs/syntax-v0.1.md` §9.3 must not backtick non-CPU identifiers (the `doc_cpu_names`
       gate treats every backticked token there as a CPU/ISA name); the new TLS bullet writes
       SHF_TLS/STT_TLS/R_X86_64_TPOFF32/AS256/AS020/0x403 without backticks.
  - Verification: red per slice (A compile failure for missing `LinkImport` fields; B
    `tls_local_exec_e2e` failed on pre-change build with AS020; C `ar_e2e` Mach-O block failed
    pre-change; D `nm_e2e` failed pre-change with ELF TLS letters `?`), then green; targeted
    `verify.py --only` passes; full `python tools/verify.py` Debug 344/344 and Release 344/344
    passed (2 host-conditional skips), all docs gates OK.
