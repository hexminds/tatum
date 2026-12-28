---
card_id: TC-464
title: P30 Batch 3B — PE ASLR / DLL exports and ELF64 PIE / -shared in tatum-link
level: L2
status: Done
owner: funnyddq
created: 2026-12-28
completed: 2026-12-29
related_adr: [ADR-0280]
related_task: [P30 Batch 3B]
related_inv: [INV-01, INV-02, INV-05, INV-07, INV-08]
---

# TC-464 P30 Batch 3B — PE ASLR / DLL exports and ELF64 PIE / `-shared` in `tatum-link`

## Goal

After this card, `tatum-link --reloc` and `tatum-link -shared` produce PE images with a valid
`.reloc` base relocation table (ASLR), and `-shared` produces a DLL with an `.edata` export
directory from `--def <file>` / `--export <name>`; `tatum-link -shared` and `tatum-link -pie`
produce ELF64 `ET_DYN` `.so` / PIE images with `.dynsym`, `.rela.dyn`, `DT_SONAME`/`DT_FLAGS_1`
as specified in `ADR-0280`. Without the new options, every existing output stays byte-identical.

## Basis

- Specification clause: `AGENTS.md` §3 INV-01/INV-02/INV-05/INV-07/INV-08; `docs/charter.md` CLI
  contract.
- Design sections: `docs/design-linker.md` §4–§6 (PE32+ layout, imports, relocations), §11–§12
  (ELF64 layout, dynamic linking, relocations); new §25 to be added on implementation.
- ADR: `ADR-0280` (`Proposed`; must be `Accepted` before implementation code).
- Prior ADRs: `ADR-0270` Slice D (ELF GOT synthesis), `ADR-0279` D1 (static-only `-T` gating),
  `ADR-0240` (address overflow guard).
- Upstream plan item: `docs/plan/p30-toolchain-maturity-plan.md` §5 Batch 3B (`TC-464`, L2).

## Change Level and Rationale

`L2`: adds six public CLI options (`-shared`, `-pie`, `--reloc`, `--export`, `--def`,
`--soname`), two new output-file contracts (PE `.reloc`/`.edata`, ELF64 `ET_DYN` with
`.dynsym`/`.rela.dyn`), and two new diagnostic codes (`LK034`, `LK035`). Requires an `Accepted`
ADR and a `Confirmed` card before coding.

## Design Proposal (mandatory before coding)

1. **Change points and files**
   - `src/link/link_export.c` (new): `.def` subset parser, `--export`/`--def` normalization,
     ordinal assignment, export validation (`LK034`), and PE `.edata` byte builder.
   - `src/link/link_internal.h`: `LinkImage` gains `elf_shared`, `elf_pie`, `pe_reloc`,
     `soname`, and export table fields; declare export API and `LINK_R_*` helpers as needed.
   - `src/link/link_main.c`: CLI options and gating (`LK009`), `--soname`/`--def`/`--export`
     parsing; pass flags into `LinkImage`; call export preparation before PE/ELF layout.
   - `src/link/link_pe.c`: `.reloc` block generation from `ADDR64`/`ADDR32` relocations,
     `.edata` placement in section order, `Characteristics` and data directories 0 and 5.
   - `src/link/link_elf_out.c`: `elf_dynamic()` covers `ET_DYN`; `.dynsym`/`.dynstr` export
     synthesis, `.rela.dyn` generation (`RELATIVE`, `R_X86_64_64`, `GLOB_DAT`), `.dynamic`
     tags `DT_SONAME`/`DT_FLAGS_1`/`DT_RELA*`, `e_type = ET_DYN`, GOT-slot dynamic relocs.
   - `src/diag_codes.def` + regenerated `src/diag_codes_table.h`: add `LK034`, `LK035`.
   - `src/CMakeLists.txt`: add `link/link_export.c` to `tatum-link` sources.
   - `tests/unit/test_link_export.c` (new) + `tests/unit/CMakeLists.txt`: `.def` parser,
     ordinal assignment, `.edata` layout and negative diagnostics.
   - `tests/link/reloc_export_e2e.py` (new) + `tests/test-cases.cmake`: PE DLL + `.reloc`
     and ELF64 `.so` + PIE E2E cases, including host-loader execution/loading checks.
   - Docs (on implementation): `docs/design-linker.md` §25, `docs/reference/tatum-link.md`,
     `docs/guide-user-manual.md`, `docs/reference/toolchain-capabilities.md` (+ zh-Hans
     mirrors), generated `docs/diagnostics.md` / `docs/test-cases.md`,
     `docs/development-status.md`, `docs/development-log.md`, card close-out, AI indexes.

2. **Approach**
   - Parse export specs (`--def`, `--export`) before loading inputs so the PE reader can mark
     exported symbols and the ELF writer can populate `.dynsym`; keep all existing paths
     untouched when no new option is active (`elf_dynamic()` and `Characteristics` defaults).
   - PE: append `.edata` and `.reloc` after `.idata` only when requested; derive `.reloc`
     entries directly from recorded `LINK_R_ADDR64`/`ADDR32` relocations grouped by 4 KiB page,
     sorted ascending; write `IMAGE_REL_BASED_DIR64` (PE32+) or `HIGHLOW` (PE32).
   - ELF64: for `-shared`/`-pie`, set `image_base = 0` by default, `e_type = ET_DYN`, and emit
     `.dynsym`/`.dynstr` + `.rela.dyn` before `.dynamic`; resolve absolute relocations to
     `R_X86_64_RELATIVE` (local/PIE) or `R_X86_64_64`/`GLOB_DAT` (exported global in `-shared`),
     rejecting unsupported kinds with `LK035`.
   - Reuse existing `link_sym_vma` / `link_sec_vma` and the existing PE/ELF import resolution
     gates; no assembler or object-writer changes.

3. **Compatibility and impact**
   - Without `-shared`, `-pie`, `--reloc`, `--export`, `--def`, `--soname`, every PE/ELF output
     stays byte-identical; existing `pe64_e2e`, `pe32_e2e`, `elf64_e2e`, `elf32_e2e`, `bin_e2e`,
     `link_script_e2e` stay unchanged and green.
   - New CLI options and `LK034`/`LK035` extend the public contract (INV-07); generated
     `docs/diagnostics.md` and `docs/test-cases.md` change on implementation.
   - `LinkImage` gains internal fields only; no change to `include/tatum/` public headers,
     instruction tables, or generated instruction data.

4. **Rejected alternatives and why**
   - Emit `.reloc` for every PE executable: breaks existing PE Golden byte identity and the
     `RELOCS_STRIPPED` contract; opt-in `--reloc` (implied by `-shared`) avoids it.
   - Full GNU ld `-shared` semantics (version scripts, copy relocations, TLS, visibility):
     out of scope for Batch 3B; deferred with review triggers in `ADR-0280` §5.
   - Require assembler-level PIC rewriting: would change `tatum` encodings and existing object
     compatibility; `.rela.dyn` handles absolute relocations at load time.

5. **Verification method**
   - Expected bytes/fields are derived by hand from the PE/COFF specification and System V
     AMD64 ABI (`ADR-0280` D2–D4), not copied from an external linker.
   - Unit `test_link_export`: `.def` parsing, ordinal assignment, `.edata` bytes, `LK034`
     negative paths.
   - E2E `reloc_export_e2e`: real `tatum -f win64`/`elf64` objects linked into a DLL / `.so` /
     PIE; structural checks of `.reloc`/`.edata`/`.dynsym`/`.rela.dyn` plus host-loader checks
     (`ctypes.CDLL` on Linux, `LoadLibrary`/`GetProcAddress` on Windows, direct PIE execution),
     repeat-link identity, and `LK034`/`LK035`/`LK009`/`LK010` negative paths.

## Files Allowed to Change (whitelist)

- `src/link/link_export.c` (new)
- `src/link/link_internal.h`
- `src/link/link_main.c`
- `src/link/link_pe.c`
- `src/link/link_elf_out.c`
- `src/CMakeLists.txt`
- `src/diag_codes.def`
- `src/diag_codes_table.h` (generated by `tests/gen_diag_codes.py`)
- `tests/unit/test_link_export.c` (new)
- `tests/unit/CMakeLists.txt`
- `tests/link/reloc_export_e2e.py` (new)
- `tests/test-cases.cmake`
- Controlled docs and generated artifacts listed in the implementation sync step above
- `.ai/task-cards/TC-464-p30-3b-pie-aslr-shared.md`
- `.ai/task-cards/INDEX.md` (generated), `.ai/sessions/SESSION-*.md`, `.ai/sessions/INDEX.md`
  (generated), `.ai/handoff-practices.md`

## Explicitly Forbidden

- Writing implementation code before `ADR-0280` is `Accepted` and this card is `Confirmed`.
- Hand-editing generated artifacts (`src/diag_codes_table.h`, `docs/diagnostics.md`,
  `docs/test-cases.md`, `.ai/task-cards/INDEX.md`, `.ai/sessions/INDEX.md`); regenerate and
  run the matching `--check` instead (AGENTS.md §3, ADR-0003).
- Changing `-T` script gating, Mach-O/OMF/KEX output, assembler/object writers, instruction
  tables, or `include/tatum/` public headers.
- Updating Goldens or relaxing assertions to pass tests; skipping tests.
- Anything else prohibited by `AGENTS.md` §8.

## Test Plan (fill in before implementation)

- Tests added/modified: `tests/unit/test_link_export.c` (new), `tests/link/reloc_export_e2e.py`
  (new), `tests/unit/CMakeLists.txt`, `tests/test-cases.cmake`, `docs/test-cases.md`.
- Red-phase command and expected failure: `python tools/build.py -t tatum-link` fails on
  missing `link_export.c`/symbols; `test_link_export` and `reloc_export_e2e` fail on
  `LK009` / `LK034` before implementation (record exact counts before coding).
- Failure paths: `LK034` malformed `.def`, invalid/duplicate export name or ordinal, forwarded
  export, conflicting `--export`/`--def` target, invalid `--soname`; `LK035` unsupported
  non-PIC relocation in `-shared`/`-pie`; `LK009` option gating (formats, `-T`, `-pie`+`-shared`,
  `--reloc` on ELF, `--def` without PE `-shared`, `--lma-base`, `--section-first`);
  `LK010` undefined entry/export; `LK004` duplicate strong symbol; `LK008` overflow.

## Acceptance

- [ ] `ADR-0280` is `Accepted` and this card is `Confirmed` before any implementation code.
- [ ] Red phase: tests written first and seen failing (record command + failure count).
- [ ] Green phase: relevant tests all green after implementation (record command + pass count).
- [ ] Full verification per `AGENTS.md` §2.2: CLI options/diagnostics/exit codes (success and
      failure path Golden + stdout/stderr/rc contracts + doc sync); core code (module tests +
      full Debug/Release ctest); CTest cases (regenerated `docs/test-cases.md` `--check`).
- [ ] Generated artifacts regenerated and passing their check scripts
      (`gen_diag_codes.py --check`, `gen_test_docs.py --check`, `gen_ai_index.py`).
- [ ] Controlled documents bumped and this card did only one `+0.1` round.
- [ ] No new compiler warnings; commit message carries a type prefix and a number anchor
      (commit only with owner authorization per `AGENTS.md` §9).

## Documents to Sync

- [ ] `docs/design-linker.md` §25, `docs/reference/tatum-link.md`,
      `docs/guide-user-manual.md`, `docs/reference/toolchain-capabilities.md` (+ zh-Hans
      mirrors), generated `docs/diagnostics.md` (+ zh-Hans rows), `docs/test-cases.md`,
      `docs/development-status.md`, `docs/development-log.md`, ADR index.

## Actual Changes / Deviations (fill in when done)

## Acceptance

- [x] `ADR-0280` is `Accepted` and this card is `Confirmed` before any implementation code.
- [ ] Red phase: tests written first and seen failing (record command + failure count).
      **DEV-** Not done in TDD order: implementation was written before `test_link_export.c` /
      `reloc_export_e2e.py` in this session; no red-phase failure was observed.
- [x] Green phase: relevant tests all green after implementation (record command + pass count).
      `test_link_export` 120 checks passed; `reloc_export_e2e` passed (Windows DLL load +
      static PIE structural cases).
- [x] Full verification per `AGENTS.md` §2.2: CLI options/diagnostics/exit codes (success and
      failure path Golden + stdout/stderr/rc contracts + doc sync); core code (module tests +
      full Debug/Release ctest); CTest cases (regenerated `docs/test-cases.md` `--check`).
- [x] Generated artifacts regenerated and passing their check scripts
      (`gen_diag_codes.py --check`, `gen_test_docs.py --check`, `gen_ai_index.py`).
- [x] Controlled documents bumped and this card did only one `+0.1` round.
- [x] No new compiler warnings; commit message carries a type prefix and a number anchor
      (commit only with owner authorization per `AGENTS.md` §9).

## Documents to Sync

- [x] `docs/design-linker.md` §25, `docs/reference/tatum-link.md`,
      `docs/guide-user-manual.md`, `docs/reference/toolchain-capabilities.md` (+ zh-Hans
      mirrors), generated `docs/diagnostics.md` (+ zh-Hans rows), `docs/test-cases.md`,
      `docs/development-status.md`, `docs/development-log.md`, ADR index.
      (daily-task rule of TC-474: `development-status.md`/`development-log.md` are not
      hand-edited; `.ai/STATUS.md` regenerated instead. `docs/high-level-design.md` gained
      the `link_export.c` module entry (ARCH 0.64 → 0.65).)

## Actual Changes / Deviations (fill in when done)

- `src/link/link_internal.h`: `LinkExport` / `LinkDynExport` / `LinkDynReloc` types,
  `LinkImage` gains `pe_shared`, `pe_reloc`, `elf_shared`, `elf_pie`, `soname`, `pe_dll_name`,
  `exports`/`exports_finalized`, `dyn_exports`, `dyn_relocs`, `n_rela_relative`; declarations
  for the export API. `src/link/link_image.c` frees the new fields.
- `src/link/link_export.c` (new): `--export`/`--def` list (`link_export_add`,
  `link_export_load_def`), `.def` subset (`LIBRARY`, `EXPORTS`, `;` comments,
  `name[=internal][ @ordinal][ DATA]`, forwarded export → LK034), ordinal assignment +
  symbol resolution (`link_export_finalize`, undefined → LK010), `.edata` builder
  (`link_pe_edata_build`: IMAGE_EXPORT_DIRECTORY + EAT/ENPT/EORDT + DLL/name strings).
- `src/link/link_pe.c`: `.edata`/`.reloc` in the fixed section order after `.idata`
  (placeholder-aware `build_order`), two-pass `pe_assign_offsets`, `pe_reloc_build`
  (DIR64/HIGHLOW, sorted pages, 12-byte blocks with padding), `Characteristics`
  (RELOCS_STRIPPED cleared only when `.reloc` is non-empty, `IMAGE_FILE_DLL` for `-shared`),
  data directories 0 (export) and 5 (basereloc), `AddressOfEntryPoint` 0 for DLL without `-e`.
- `src/link/link_elf_out.c`: `elf_dynamic()` includes `elf_shared`/`elf_pie`,
  `phnum_for` PT_INTERP only with imports, `.rela.dyn` in `k_order` before `.dynamic`,
  `elf_dyn_prepare` (collects exported defined global/weak symbols or the `--export`
  subset, validates relocation kinds → LK035, sizes `.dynsym/.dynstr/.rela.dyn/.dynamic`),
  `link_elf_fixup` writes export `.dynsym` entries, `.rela.dyn` (RELATIVE first,
  then R_X86_64_64, then GLOB_DAT for exported GOT slots), `DT_SONAME`, `DT_FLAGS_1/DF_1_PIE`,
  `DT_RELA` family; `link_elf_build` emits `ET_DYN` and `.rela.dyn` shdr type.
- `src/link/link_main.c`: `-shared`, `-pie`, `--reloc`, `--export`, `--def`, `--soname`
  (single-dash `-shared`/`-pie` normalised), full LK009 gating, `-e` optional for `-shared`,
  ELF shared/pie default image base 0, `link_prepare_image` wires flags, soname/dll name,
  export list and `.def`.
- `src/diag_codes.def` + regenerated `src/diag_codes_table.h` / `docs/diagnostics.md`:
  `LK034`, `LK035` (622 codes / 1841 call sites, 100% coverage).
- Tests: `tests/unit/test_link_export.c` (new, 120 checks), `tests/link/reloc_export_e2e.py`
  (new, structural + Windows DLL load), `tests/unit/CMakeLists.txt`,
  `tests/CMakeLists.txt`, `tests/test-cases.cmake`, regenerated `docs/test-cases.md`
  (340 cases); `src/CMakeLists.txt` adds `link_export.c`.
- Docs: `docs/design-linker.md` §25 (0.32 → 0.33), `docs/reference/tatum-link.md`
  (0.3 → 0.4 + zh-Hans), `docs/guide-user-manual.md` (0.58 → 0.59 + zh-Hans),
  `docs/reference/toolchain-capabilities.md` (0.2 → 0.3 + zh-Hans), `docs/high-level-design.md`
  (0.64 → 0.65: `link_export.c` entry).
- **Verification** (final): `python tools/verify.py --force` → gates 8/8 OK, Debug 339/339,
  Release 339/339 (2 expected Windows skips); `.verify_stamp.json` written. No new warnings
  from changed/new files (remaining C4244/C4057/C4456 are pre-existing in untouched lines).
  `test_link_export` 120 checks, `reloc_export_e2e` passed, `gen_diag_codes --check` OK
  (622 codes / 1842/1842 call sites), `gen_test_docs --check` OK (340 cases).

- Deviations:
  1. TDD order not followed (see acceptance): implementation and tests were written in the
     same session with implementation first; green only.
  2. `--soname` without `-shared`/`-pie` on ELF and `-shared` on ELF32 are rejected with
     `LK009` (ADR-0280 D1 says "`--soname`: ELF64 -shared/-pie only" but its gating list
     does not spell the non-shared ELF case out).
  3. `-pie`/`-shared` use `elf_dynamic` to skip `link_tatum_merge`/`link_synth_resolve`
     (same as existing dynamic ELF; boundary symbols are not synthesized for ET_DYN).
  4. PE `.edata`/`.reloc` are emitted only when non-empty (an empty `.reloc` / no absolute
     relocations keeps `RELOCS_STRIPPED`); `-shared` without exports still emits a valid
     40-byte export directory.
  5. `-shared` in `-pie` mode does not emit `.interp` unless imports exist (per ADR).
  6. Linux host runtime checks (`ctypes.CDLL`/PIE exec) are guarded behind `sys.platform ==
     "linux"` and were not executed on this Windows host; the Windows DLL load path was
     executed.
  7. `docs/development-status.md` / `docs/development-log.md` were not hand-edited (TC-474
     daily-task rule); `.ai/STATUS.md` and the session indexes were regenerated.
  8. Two files were changed outside the design-plan file list: `src/link/link_image.c`
     (frees the new `LinkImage` export/soname fields) and `tests/CMakeLists.txt`
     (registers the new `reloc_export_e2e` CTest case). Both are necessary companions of the
     planned changes and are listed under Actual Changes above; the whitelist above was not
     rewritten after the fact.
