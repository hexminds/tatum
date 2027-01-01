---
card_id: TC-522
title: "Extend tatum-link -g/--emit-symtab to dynamic Mach-O images"
level: L2
status: Done
owner: funnyddq
created: 2027-01-02
related_adr: [ADR-0307]
related_task: [ADR-0306 §7 dynamic Mach-O review trigger]
related_inv: [INV-01, INV-05, INV-06, INV-07, INV-08]
---

# TC-522 Extend `tatum-link -g/--emit-symtab` to Dynamic Mach-O Images

## Goal
`tatum-link -g` on a dynamic Mach-O `MH_EXECUTE` (`-l <dylib>`, e.g. `-l system`) accepts the
flag and writes a native `LC_SYMTAB` (`nlist_64`/`nlist` + string table) whose trailing
undefined entries carry `N_UNDF|N_EXT` and the library ordinal, plus `LC_DYSYMTAB` local /
external / undefined ranges, with the ad-hoc code signature recomputed over the new bytes.
Without `-g`, every dynamic Mach-O byte (including all-zero `LC_SYMTAB`/`LC_DYSYMTAB`) stays
byte-for-byte identical.

## Basis
- Specification clause: `docs/charter.md` §2 (linker), INV-01/INV-05/INV-07/INV-08
- ADR: [ADR-0307](../../docs/adr/0307-macho-dyn-emit-symtab.md) (`Accepted`, v0.2)
- Predecessors: `ADR-0306` D1/D3/§7 (static Mach-O `-g`, dynamic deferred), `ADR-0272`
  (all-zero `LC_SYMTAB`/`LC_DYSYMTAB`, `LC_DYLD_INFO_ONLY`), `ADR-0221` D3 (eager bind opcodes),
  `ADR-0247` D1/D2/D3, `TC-521`
- Technical selection sync: `docs/technology-selection.md` §7.6

## Change Level and Rationale
L2: widens the accepted `-g`/`--emit-symtab` option set to dynamic Mach-O links and changes
opt-in dynamic Mach-O output bytes. Requires an `Accepted` ADR (ADR-0307). No default-path
Golden, diagnostic code, or static Mach-O / ELF / PE `-g` output changes.

## Design Proposal (mandatory before coding)
1. **Change points and files**:
   - `src/link/link_main.c`: narrow the `o->emit_debug && o->libs.n > 0` gate (line 862) to
     `fmt != FMT_MACHO`; change its message to
     `"--emit-symtab is only valid for static ELF or PE output"`; change the format-gate message
     to `"--emit-symtab is only valid for ELF, PE or Mach-O output"` (Mach-O is no longer
     static-only); update the `-g` help line (463–464) to mention native `LC_SYMTAB` for Mach-O.
   - `src/link/link_macho_out.c`: add `iundefsym`, `nundefsym` to `MachLayout`; in
     `build_macho_symtab()` append `N_UNDF|N_EXT` entries for `img->imports` (name filter,
     dedup, `n_sect = 0`, `n_desc = (ordinal & 0xFF) << 8` via `needed_ordinal()`,
     `n_value = 0`, same string table); fill `LC_DYSYMTAB` fields 5–6 under `-g`.
   - `tests/link/macho_symtab_e2e.py`: add the dynamic fixture/case (structure on all hosts,
     runtime + `otool -l` / `otool -tV` / `--disasm-symbols` comparison on macOS).
   - `tests/link/debug_passthrough_e2e.py`: remove the dynamic-Mach-O `LK009` negative; keep
     ELF dynamic / OMF / binary / kex negatives and the format-gate message assertion.
   - `tests/test-cases.cmake`: update the `PURPOSE`/`CONDITIONS`/`RESULTS` texts of
     `macho_symtab_e2e` and `debug_passthrough_e2e` (also fixes the stale format-gate wording
     there). Regenerate `docs/test-cases.md`.
   - Docs: `docs/design-linker.md` (§21 gating, §28 static Mach-O `-g`, new §29 slice),
     `docs/operations.md` (dynamic `-g` example), `docs/high-level-design.md` (linker summary),
     `docs/technology-selection.md` §7.5 (superseded dynamic clause) + §7.6 (ADR-0307 record),
     `docs/guide-user-manual.md` (`-g` option row: fix stale "rejected for Mach-O" wording and
     cover dynamic Mach-O), `docs/adr/README.md` index row, plus `docs/zh-Hans/` mirrors of the
     edited docs (version-aligned copies).
   - `docs/adr/0307-macho-dyn-emit-symtab.md`: promote to `Accepted` and backfill actual
     results at close-out.
2. **Approach**: reuse `ADR-0306`'s `build_macho_symtab()` and `needed_ordinal()` (already
   used by `make_bind()`), keeping the nlist array in the order locals → external defined →
   undefined external so `LC_DYSYMTAB` ranges stay contiguous (`ilocalsym`, `nlocalsym`,
   `iextdefsym`, `nextdefsym`, `iundefsym`, `nundefsym`; remaining 12 fields zero, and
   `iundefsym` stays 0 when `nundefsym == 0` so static `-g` bytes do not change). One shared
   name filter (non-empty, ≤ 255 bytes, printable ASCII) for defined and undefined entries.
   An import without a dylib ordinal is skipped without a new diagnostic call site
   (`make_bind()` already raises `LK022`). `__LINKEDIT` order and signature handling are
   unchanged (`compute_layout()` already offsets `symoff` by `bind_size`;
   `build_signature()` hashes everything up to `sig_off`).
3. **Compatibility and impact**: without `-g`, no byte changes; static Mach-O `-g`, ELF64/
   ELF32/PE `-g` unchanged; dynamic ELF/PE `-g` still `LK009` (new message text). Existing
   `macho64_e2e` / `macho32_e2e` / `macho64_struct` assertions unchanged. No new CTest names
   (CTest count 348 stays); `docs/test-cases.md` regenerated; `docs/diagnostics.md` expected
   unchanged (no new codes or call sites).
4. **Rejected alternatives** (see ADR-0307 §3): defined-only nlist without `N_UNDF` entries
   (incomplete dynamic symbol table, disagrees with `ld64`, misses `nm -u`); widening to
   dynamic ELF/PE `-g` in the same slice (different symbol models, untestable runtime on this
   host); synthesizing an indirect symbol table for `__stubs`/`__got` (no consumer with eager
   binds); gating on `img->n_imports` after input load (violates pre-I/O option validation).
5. **Verification**: `macho_symtab_e2e` dynamic case — `_start`/`helper` (`N_SECT|N_EXT` in
   `__TEXT,__text`), `gval` (`__DATA,__data`), `_exit` (`N_UNDF|N_EXT`, `n_sect 0`,
   `n_desc 0x0100`, `n_value 0`), `LC_DYSYMTAB` ranges, `__LINKEDIT` bounds, CodeDirectory page
   hashes, all-zero default `LC_SYMTAB`/`LC_DYSYMTAB` without `-g`; expected values derived
   from Mach-O `nlist` layout (`ADR-0272`, `ADR-0306`, `ld64` conventions) and verified on
   macOS with `otool -l`, `otool -tV`, `tatum --disasm --disasm-symbols` and runtime exit 42.

## Whitelisted Files
- `src/link/link_main.c`, `src/link/link_macho_out.c`
- `tests/link/macho_symtab_e2e.py`, `tests/link/debug_passthrough_e2e.py`,
  `tests/test-cases.cmake`, `docs/test-cases.md` (generated)
- `docs/adr/0307-macho-dyn-emit-symtab.md`, `docs/adr/README.md`
- `docs/design-linker.md`, `docs/operations.md`, `docs/high-level-design.md`,
  `docs/technology-selection.md`, `docs/guide-user-manual.md`
  (+ `docs/zh-Hans/` mirrors of edited docs)
- `docs/diagnostics.md` (only if the generator check reports drift)
- `.ai/handoff-practices.md`, `.ai/sessions/SESSION-20270102-01.md`,
  `tracking/task-cards/TC-522-macho-dyn-emit-symtab.md`

## Explicitly Forbidden
- No hand edits to generated artifacts (`docs/test-cases.md`, `docs/diagnostics.md`,
  `tests/test-cases.cmake` descriptions are the source for `--check`).
- No changes to static ELF/PE/Mach-O `-g` behaviour, default Mach-O bytes, load-command set,
  or existing diagnostic codes/messages outside the `-l` + `-g` gate message.
- Common prohibitions of `AGENTS.md` §8.

## Test Plan
- Tests modified: `tests/link/macho_symtab_e2e.py` (dynamic case), 
  `tests/link/debug_passthrough_e2e.py` (drop dynamic-Mach-O negative).
- Red-phase command and expected failure:
  `python tools/build.py -c debug --test -R "^macho_symtab_e2e$"` → dynamic case fails with
  `LK009` on `tatum-link -g -l system`.
- Failure paths: dynamic ELF `-g -l c` → `LK009` exit 2; OMF / `--oformat=binary` /
  `--target=kex` `-g` → `LK009`; malformed symbol names skipped; default dynamic image zero
  `LC_SYMTAB`/`LC_DYSYMTAB`.

## Acceptance
- [x] ADR-0307 promoted to `Accepted` (v0.2, close-out backfill v0.3) and synced to
      `docs/technology-selection.md` §7.6 in the same batch.
- [x] Red phase: `macho_symtab_e2e` failed with `LK009` on dynamic Mach-O `-g`
      (`dynamic link -g failed: tatum-link: error[LK009]: --emit-symtab is only valid for
      static ELF output`).
- [x] Green phase: `macho_symtab_e2e`, `debug_passthrough_e2e`, `macho64_e2e`, `macho32_e2e`
      and `elf64_e2e` pass; macOS 11.7.11 x86_64 runtime exit 42, `otool -l` (`symoff 8208`,
      `nsyms 4`, `stroff 8272`, `strsize 26`, `nextdefsym 3`, `iundefsym 3`, `nundefsym 1`),
      `otool -tV` vs `--disasm-symbols` (`_start` `0x1000003b0`, `helper` `0x1000003bf`) and
      `nm -u` (`U _exit`) recorded.
- [x] Full verification per `AGENTS.md` §2.2: `python tools/format.py` on edited C files,
      `python tools/gen_test_docs.py --check` (349 cases), `python tools/verify.py --force`
      (9/9 gates OK, Debug CTest 348: 343 passed, 5 expected SKIPs, 0 failed) and Release
      `python tools/build.py -c release --test` (348: 343 passed, 5 expected SKIPs);
      `tests/gen_diag_codes.py --check` unchanged (625 codes / 1900 call sites).
- [x] Controlled documents bumped once; `docs/test-cases.md` regenerated; no new compiler
      warnings. Commit message pending owner authorization.

## Documents to Sync
- [x] `docs/adr/README.md` (ADR-0307 row, v1.291)
- [x] `docs/technology-selection.md` §7.5/§7.6 (v0.18; + zh-Hans version alignment)
- [x] `docs/design-linker.md` §21/§28/§29 (v0.38; + zh-Hans version alignment)
- [x] `docs/operations.md` (v0.75; + zh-Hans example sync)
- [x] `docs/high-level-design.md` (v0.85; + zh-Hans version alignment)
- [x] `docs/guide-user-manual.md` (`-g` row, v0.63; + zh-Hans row)
- [x] `docs/test-cases.md` (regenerated, 349 cases)
- [x] `docs/diagnostics.md` (unchanged; `tests/gen_diag_codes.py --check` OK)

## Actual Changes / Deviations (fill in when done)
- `src/link/link_main.c`: `-g` + `-l` gate narrowed to `fmt != FMT_MACHO`; messages are now
  `"--emit-symtab is only valid for static ELF or PE output"` (`-l` with ELF/PE) and
  `"--emit-symtab is only valid for ELF, PE or Mach-O output"` (format gate); `-g` help text
  mentions native `LC_SYMTAB` for Mach-O.
- `src/link/link_macho_out.c`: `MachLayout.iundefsym`/`nundefsym`; shared
  `symtab_name_ok()`/`strtab_add()`; `build_macho_symtab()` appends `N_UNDF|N_EXT` import
  entries (`n_sect 0`, `n_desc = ordinal << 8` in the little-endian high byte, `n_value 0`)
  after external defined symbols; `LC_DYSYMTAB` writes fields 5–6 under `-g`, with
  `iundefsym = 0` when `nundefsym == 0`.
- `tests/link/macho_symtab_e2e.py` (dynamic `-l system` case: bind opcodes, nlist, ranges,
  `__LINKEDIT` bounds, page hashes, all-zero default, macOS runtime/otool/nm),
  `tests/link/debug_passthrough_e2e.py` (dynamic Mach-O negative removed, ELF dynamic message
  asserted, unused `MACHO_SRC` fixture removed), `tests/test-cases.cmake` purposes updated,
  `docs/test-cases.md` regenerated.
- **Deviations from initial proposal**: (1) `iundefsym` stays 0 when `nundefsym == 0` so static
  `-g` bytes remain identical to ADR-0306 (proposal amended before close-out); (2) both gate
  messages were updated (format message no longer says "static Mach-O") to stay accurate;
  (3) the stale `docs/guide-user-manual.md` `-g` row (claimed Mach-O rejected) and the stale
  `debug_passthrough_e2e` PURPOSE wording were fixed in the same batch; (4) the dynamic checks
  extend the existing `macho_symtab_e2e` instead of adding a new CTest name (CTest count stays
  348); (5) generated `.ai` indexes regenerated (`gen_ai_index.py`), plus housekeeping that
  marked the already-committed TC-514 / TC-521 cards `Done`.
