---
card_id: TC-521
title: "Extend tatum-link -g/--emit-symtab to static Mach-O images"
level: L2
status: Confirmed
owner: funnyddq
created: 2027-01-02
confirmed: 2027-01-02
related_adr: [ADR-0306]
related_task: [P30 / ADR-0247 §5 Mach-O review trigger]
related_inv: [INV-01, INV-05, INV-06, INV-07, INV-08]
---

# TC-521 Extend `tatum-link -g/--emit-symtab` to Static Mach-O Images

## Goal
`tatum-link -g` (alias `--emit-symtab`) on a static Mach-O `MH_EXECUTE` image writes a native
`LC_SYMTAB` (`nlist_64` / `nlist`) plus string table and populated `LC_DYSYMTAB` local/external
ranges, so `tatum --disasm --disasm-symbols` and `otool -tV` show the same function labels.
Without `-g`, every Mach-O byte (including the all-zero `LC_SYMTAB`/`LC_DYSYMTAB` from
`ADR-0272`) stays byte-for-byte identical.

## Basis
- Specification clause: `docs/charter.md` §2 (linker), INV-01 (spec/implementation/test
  agreement), INV-05 (C11 stdlib + CMake only), INV-07 (CLI contract), INV-08 (cross-OS
  identical bytes)
- ADR: [ADR-0306](../../docs/adr/0306-macho-emit-symtab.md) (`Accepted`, v0.2)
- Predecessors: `ADR-0247` D1/D2/D3/D8/D9 + §5 (Mach-O review trigger), `ADR-0272` items 2–3,
  `ADR-0305` / `TC-520` (`--disasm-symbols` reads native `LC_SYMTAB`)
- Technical selection sync: `docs/technology-selection.md` §7.5

## Change Level and Rationale
L2: widens the accepted format set of the public `-g` / `--emit-symtab` option and changes
opt-in Mach-O output bytes. Requires an `Accepted` ADR (ADR-0306). No default-path Golden,
diagnostic code, or disassembly behaviour changes.

## Design Proposal (mandatory before coding)
1. **Change points and files**:
   - `src/link/link_main.c`: relax the `LK009` gate at lines 858–862 to accept static Mach-O
     (`fmt == FMT_MACHO` with `img->n_imports == 0` and `o->libs.n == 0`) alongside static
     ELF/PE (`ADR-0247`, `ADR-0282`); update the `--emit-symtab` format-gate message to
     `"--emit-symtab is only valid for ELF, PE or static Mach-O output"` and the `-g` help text.
   - `tests/link/debug_passthrough_e2e.py`: sync `check_negatives()` (lines 343–346) with the
     `ADR-0306` contract — assert the new format-gate message and switch the Mach-O negative
     case from static `-g` to dynamic Mach-O `-g` (`-l system` → `LK009`), keeping all other
     negative paths intact.
   - `src/link/link_macho.c`: in both the 32-bit and 64-bit input readers, when
     `img->emit_debug` is set, call the existing `link_dbg_sym_add()` for resolved
     `MACHO_N_SECT` symbols with the **real** input string-table name (`sname`), output section
     and section offset (`at`), bind and type; skip STAB / `N_INDR` / empty or overlong names.
   - `src/link/link_macho_out.c`: extend `MachLayout` with symbol-table offsets/counts and
     `LC_DYSYMTAB` local/external ranges; compute the layout in `compute_layout()` and emit
     `nlist`/`nlist_64` + string table in `__LINKEDIT` before the ad-hoc signature in
     `link_macho_build()`; fill `LC_SYMTAB` / `LC_DYSYMTAB` fields under `-g` and keep the
     all-zero placeholders when `-g` is off.
   - `src/link/link_internal.h`: no new struct fields (reuse `LinkImage.emit_debug`,
     `LinkDbgSym`, `link_dbg_sym_add()` from `ADR-0247`).
   - `docs/technology-selection.md` §7.5, `docs/operations.md`, `docs/high-level-design.md`,
     `docs/design-object-files.md` (+ existing `docs/zh-Hans/` mirrors of edited docs),
     `docs/adr/0306-macho-emit-symtab.md`, `docs/adr/README.md`: document the widened `-g`
     scope and sync the ADR four elements + positive/negative examples.
   - `tests/link/macho_symtab_e2e.py` (new), `tests/CMakeLists.txt`, `tests/test-cases.cmake`,
     regenerated `docs/test-cases.md`: register `macho_symtab_e2e`.
2. **Approach**: reuse `ADR-0247`'s `LinkDbgSym` / `link_dbg_sym_add()` so no parallel symbol
   database is introduced. Map output sections to 1-based Mach-O section numbers in the same
   order the writer emits them (`__text`, `__const`, `__stubs`, `__data`, `__bss`, `__got`),
   skipping absent sections. Emit `n_type = N_SECT (0x0e) | (bind ? N_EXT (0x01) : 0)`,
   `n_desc = 0`, `n_value = image_base + sec->rva + off`, locals before external/weak; string
   table starts with `'\0'` and deduplicates names. `__LINKEDIT` order is bind data → nlist
   array → string table → 16-byte pad → `LC_CODE_SIGNATURE`, with `build_signature()` hashing
   the full updated buffer. `LC_DYSYMTAB` sets `ilocalsym`, `nlocalsym`, `iextdefsym`,
   `nextdefsym` and leaves all other fields zero. No new load commands, no external tools.
3. **Compatibility and impact**: without `-g`, Mach-O output and all existing Golden/test
   assertions (including `macho64_e2e.check_static` all-zero `LC_SYMTAB`/`LC_DYSYMTAB`) are
   unchanged. Static ELF64 `-g` behaviour (`ADR-0247`) is unchanged. Dynamic Mach-O, ELF32,
   OMF, `--oformat=binary` and `-l` still report `LK009` exit 2. No new `LK` diagnostic codes
   or call sites (`docs/diagnostics.md` unchanged). Mach-O DWARF debug-map passthrough is out
   of scope (review trigger in ADR-0306 §7).
4. **Rejected alternatives** (see ADR-0306 §3): emit `LC_SYMTAB` by default (breaks
   `ADR-0272` all-zero assertions and every Mach-O Golden), have `--disasm-symbols` read
   `.tatum.symtab` reflection metadata (not native Mach-O / `otool -tV` compatible), add
   Mach-O DWARF passthrough in the same slice (different subsystem, no debug-map writer),
   support dynamic Mach-O `-g` now (bind-opcode / `__LINKEDIT` interaction), shell out to
   `otool`/`ld` (INV-05/INV-08).
5. **Verification**:
   - `tests/link/macho_symtab_e2e.py` (`macho_symtab_e2e`) assembles `tatum -f macho64 -g`
     with `_start`, `helper`, `gval` and links with `tatum-link -g -e _start`. It parses
     `LC_SYMTAB`, `LC_DYSYMTAB`, the string table and every `nlist_64` entry, asserting real
     names, `N_SECT`, `n_sect`, `n_value` against `__TEXT,__text` / `__DATA,__data` virtual
     addresses, local/external grouping and `__LINKEDIT` bounds, plus ad-hoc
     `LC_CODE_SIGNATURE` structure. Expected values come from hand-derived Mach-O layout
     rules (`ADR-0272`, `ADR-0306` D3/D4) and `otool -l` / `otool -tV` on macOS.
   - Negative paths: dynamic Mach-O with `-g`, ELF32 with `-g`, `--oformat=binary` with `-g`
     → `LK009` exit 2; default (no `-g`) `LC_SYMTAB` remains all zero.
   - macOS host: run the `-g` executable (`exit 42` fixture), compare `otool -tV` labels with
     `tatum --disasm --disasm-symbols --color=never` output, and verify `otool -l` accepts
     `LC_DYSYMTAB`.
   - Full verification per `AGENTS.md` §2.2 ("编码器/词法/解析器/执行器核心代码" + "新增/修改
     CTest 用例" + "CLI 选项/诊断/退出码" rows): `python tools/format.py` on edited C/H files,
     `python tools/gen_test_docs.py` + `--check`, `python tools/verify.py --force` (9/9 gates,
     Debug + Release full CTest).

## Whitelisted Files
- `src/link/link_main.c`, `src/link/link_macho.c`, `src/link/link_macho_out.c`
- `docs/adr/0306-macho-emit-symtab.md`, `docs/adr/README.md`
- `docs/technology-selection.md`, `docs/operations.md`, `docs/high-level-design.md`,
  `docs/design-object-files.md` (+ `docs/zh-Hans/` mirrors of edited docs)
- `tests/link/macho_symtab_e2e.py`, `tests/link/debug_passthrough_e2e.py`,
  `tests/CMakeLists.txt`, `tests/test-cases.cmake`, `docs/test-cases.md` (generated)
- `.ai/handoff-practices.md`, `.ai/sessions/SESSION-20270101-10.md`,
  `tracking/task-cards/TC-521-macho-emit-symtab.md`

## Test Plan
- Red phase: add `tests/link/macho_symtab_e2e.py` and register `macho_symtab_e2e`; run
  `python tools/build.py -c debug --test -R "^macho_symtab_e2e$"` before implementation and
  record the failure (`LK009` on `-g` for Mach-O, all-zero `LC_SYMTAB`).
- Failure paths: `LK009` on dynamic Mach-O / ELF32 / binary with `-g`, malformed input symbol
  section, `__LINKEDIT` offset overflow, signature offset mismatch, `otool -l` rejection.

## Acceptance
- [x] ADR-0306 promoted to `Accepted` (v0.3) and synced to `docs/technology-selection.md` §7.5
      (v0.17) in the same batch.
- [x] Red phase: `macho_symtab_e2e` failed with `LK009` on static Mach-O `-g`.
- [x] Green phase: `macho_symtab_e2e` passes; macOS `otool -l`/`otool -tV` and runtime exit 42
      comparison recorded (`_start` at `0x100000310`, `helper` at `0x100000321`).
- [x] Full verification per `AGENTS.md` §2.2: `python tools/verify.py --force` (9/9 gates OK;
      Debug CTest 348: 344 passed, 4 expected SKIPs, 0 failed); Release
      `python tools/build.py -c release --test` (348: 344 passed, 4 expected SKIPs);
      `docs/test-cases.md` (349 cases) and `docs/diagnostics.md` (625 codes / 1900 call sites)
      regenerated and passing `--check`.
- [x] Controlled documents bumped once; no new compiler warnings. Commit message pending owner
      authorization.

## Documents to Sync
- [x] `docs/adr/README.md` (ADR-0306 Accepted, v1.290)
- [x] `docs/technology-selection.md` §7.5 (v0.17, + zh-Hans mirror version alignment)
- [x] `docs/operations.md` (Mach-O `-g` example, v0.74; + zh-Hans mirror)
- [x] `docs/high-level-design.md` (linker `-g` scope, v0.84; + zh-Hans mirror)
- [x] `docs/design-linker.md` §1/§21/§26.3/§28 (v0.37; + zh-Hans version alignment)
- [x] `docs/test-cases.md` (regenerated, 349 cases)
- [x] `docs/diagnostics.md` (regenerated, 625 codes / 1900 call sites)

## Actual Changes / Deviations (fill in when done)
- `src/link/link_main.c`: widened `LK009` format gate to `FMT_MACHO`, updated message to
  `"--emit-symtab is only valid for ELF, PE or static Mach-O output"` and `-g` help text.
- `src/link/link_macho.c`: 32/64 readers call `link_dbg_sym_add()` under `emit_debug` for
  resolved `N_SECT` and common symbols with real input names (`macho_dbg_name_ok()` filter).
- `src/link/link_macho_out.c`: `MachLayout` symbol fields, `build_macho_symtab()`, `__LINKEDIT`
  layout, `LC_SYMTAB`/`LC_DYSYMTAB` emission and ad-hoc signature recomputation; no `-g` path
  remains byte-identical.
- `tests/link/macho_symtab_e2e.py` (new `macho_symtab_e2e`), `tests/link/debug_passthrough_e2e.py`
  (synced negative assertions), `tests/CMakeLists.txt`, `tests/test-cases.cmake`.
- **Deviations from initial whitelist**: `docs/design-linker.md` was updated instead of
  `docs/design-object-files.md` because the linker `-g` contract belongs in the linker design;
  `docs/operations.md` gained a Mach-O `-g` example. Two reused `LK022` call sites (32-bit
  symbol value overflow, symbol-table offset mismatch) raised `docs/diagnostics.md` from 1898
  to 1900 call sites with no new diagnostic codes.
- Red phase: `macho_symtab_e2e` failed with `LK009` on static Mach-O `-g`. Green phase:
  `macho_symtab_e2e` plus `macho64_struct`, `macho64_e2e`, `debug_passthrough_e2e`, and
  `disasm_symbols_e2e` all passed; macOS `otool -l` / `otool -tV` / runtime exit 42 /
  `--disasm-symbols` comparison matched (`_start` at `0x100000310`, `helper` at `0x100000321`).
