---
card_id: TC-452
title: Emit empty LC_DYLD_INFO_ONLY in static MH_EXECUTE images for macOS dyld
level: L2
status: Done
owner: funnyddq
created: 2026-12-27
completed: 2026-12-27
related_fr: []
related_adr: [ADR-0272]
related_task: []
---

# TC-452 Emit empty `LC_DYLD_INFO_ONLY` in static MH_EXECUTE images for macOS dyld

## Goal
`tatum-link`'s static `MH_EXECUTE` Mach-O image runs on macOS with exit code 42 instead of being rejected by dyld, making `macho64_e2e` pass on macOS.

## Basis
- Specification clause: INV-01, INV-08; `docs/operations.md` §1.3 (macOS host).
- Design section: `src/link/link_macho_out.c`, TC-310 (`tatum-link` Mach-O 64).
- ADR: ADR-0272 (must be Accepted before coding).
- Upstream plan item: macOS platform verification (NFR-01 OS dimension).

## Change Level and Rationale
L2: changes the emitted `MH_EXECUTE` load-command contract (`ncmds`, `sizeofcmds`, an additional `LC_DYLD_INFO_ONLY` for static images), requiring an Accepted ADR (ADR-0272).

## Design Proposal (mandatory before coding)
1. **Change points and files**:
   - `src/link/link_macho_out.c`: in the layout pass add `ncmds += 1` and `sizeofcmds += 48` unconditionally; in the emit pass write `LC_DYLD_INFO_ONLY` (cmdsize 48, ten zero `uint32_t` fields) unconditionally instead of only when `img->n_imports > 0`.
   - `tests/link/macho64_e2e.py`: change `check_static()` from `need(m.dyld_info is None, ...)` to asserting a present all-zero `LC_DYLD_INFO_ONLY`; keep dynamic checks and ad-hoc signature checks intact.
   - Controlled docs per ADR-0272: `docs/adr/README.md` ADR-0272 entry.
2. **Approach**: reuse the existing `LC_DYLD_INFO_ONLY` emission path; the zero-field form satisfies macOS dyld's requirement for at least one of `LC_SYMTAB`/`LC_DYLD_INFO`/`LC_DYLD_CHAINED_FIXUPS` without introducing a new command type.
3. **Compatibility and impact**: dynamic images are byte-for-byte unchanged; static images gain one 48-byte load command plus updated header counts and a recomputed ad-hoc `LC_CODE_SIGNATURE`. No CLI, diagnostic or C source assembly behavior changes.
4. **Rejected alternatives and why**: emitting an empty `LC_SYMTAB` introduces an unrelated symbol-table semantics (ADR-0272); relaxing or skipping `macho64_e2e`'s runtime check violates AGENTS.md §8.
5. **Verification method**: macOS `ctest -R macho64_e2e` red (`static exited -6, want 42`) → green (static and dynamic both exit 42); `otool -l` shows the empty `LC_DYLD_INFO_ONLY`; full Debug/Release ctest and `python tools/verify.py --docs-only`.

## Acceptance
- `macho64_e2e` passes on macOS with both static and dynamic runtime assertions returning 42 and all structural/signature checks green.
- `macho64_struct` and all other CTest cases remain green on Debug and Release; all seven doc gates green.

## TDD Evidence
- Red phase: macOS Debug `ctest -R macho64_e2e` → `FAIL: static exited -6, want 42` (dyld: missing LC_SYMTAB, LC_DYLD_INFO, or LC_DYLD_CHAINED_FIXUPS).
- Green phase: after emitting the empty `LC_DYLD_INFO_ONLY`, `LC_DYSYMTAB`, `LC_SYMTAB` and the static `LC_LOAD_DYLIB /usr/lib/libSystem.B.dylib`, `macho64_e2e` static structure check passes and the static run exits 42; `macho64_struct` stays green. Further iterations were required by real dyld/otool messages (`missing LC_DYSYMTAB`, `missing LC_SYMTAB`, `libdyld.dylib support not present for LC_MAIN`), all folded into ADR-0272's decision items.

## Files Allowed to Change
`src/link/link_macho_out.c`, `tests/link/macho64_e2e.py`, `docs/adr/README.md`, `.ai/bug-log.md`, session handoff, status/log snapshot.

## Actual Changes / Deviations
- `src/link/link_macho_out.c`: `MACHO_LC_SYMTAB`/`MACHO_LC_DYSYMTAB` constants; `compute_layout()` unconditionally counts `LC_DYLD_INFO_ONLY` (+48), `LC_DYSYMTAB` (+80), `LC_SYMTAB` (+24), plus for `n_imports == 0` `LC_LOAD_DYLIB /usr/lib/libSystem.B.dylib`; `link_macho_build()` writes the all-zero commands, sets `bind_off = n_imports > 0 ? L.bind_off : 0`, and emits the static dylib command.
- `tests/link/macho64_e2e.py`: `MachO` parses `symtab`/`dysymtab`; `check_static()` asserts `dylibs == ["/usr/lib/libSystem.B.dylib"]` and the three all-zero commands (replacing the old `not m.dylibs` assertion).
- ADR-0272 records all four emitted pieces; ADR-0221 D2 carries the revision note. The dynamic half of `macho64_e2e` remained red after this card until TC-453 (ADR-0273) addressed the missing on-disk dylib.
