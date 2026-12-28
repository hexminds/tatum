---
card_id: TC-453
title: Resolve macOS system libraries from SDK .tbd text stubs
level: L2
status: Done
owner: funnyddq
created: 2026-12-27
completed: 2026-12-27
related_fr: []
related_adr: [ADR-0273]
related_task: []
---

# TC-453 Resolve macOS system libraries from SDK `.tbd` text stubs

## Goal
`tatum-link -l system` works on macOS 11+ where `/usr/lib/libSystem.B.dylib` exists only in the dyld shared cache, so the dynamic half of `macho64_e2e` links, validates its structure and runs on macOS with exit code 42.

## Basis
- Specification clause: INV-01, INV-08; `docs/operations.md` §1.3 (macOS).
- Design section: `docs/design-linker.md` §Mach-O dynamic linking; ADR-0221 D3.
- ADR: ADR-0273 (must be Accepted before coding); revises ADR-0221 D3 lookup.
- Upstream plan item: macOS platform verification (NFR-01 OS dimension).

## Change Level and Rationale
L2: changes how `-l system` resolves its export source on macOS 11+ (disk dylib → SDK TAPI text stub), requiring an Accepted ADR (ADR-0273).

## Design Proposal (mandatory before coding)
1. **Change points and files**:
   - `src/link/link_macho_dyn.c`: add `macho_tbd_load()` for the bounded TAPI text subset (`install-name:`, `symbols:`/`weak-symbols:` → kind 2, `data:`/`thread-local:` → kind 1, skip `$ld$...$` directives, `LK019` when markers present but no symbols); dispatch it from `link_macho_lib_load_mem()` when the input starts with `--- !tapi-tbd`.
   - `src/link/link_main.c`: extend `resolve_macho_lib()` for `system`/`System`/`libSystem` to fall back to SDK `.tbd` probes (`$SDKROOT`, CommandLineTools SDK, Xcode SDK, each `-L` directory) when `/usr/lib/libSystem.B.dylib` is not a regular file.
   - `tests/unit/test_link_macho_dyn.c`: synthetic v3 and v4 stub cases (install-name, function symbols, data symbol → kind 1, `$ld$` skipped, malformed stub → false with `LK019`).
   - Controlled docs: `docs/adr/0221-macho64-linking.md` D3 amendment note, `docs/design-linker.md` Mach-O search note, `docs/guide-user-manual.md` Mach-O `-l system` note, `docs/adr/README.md` ADR-0273 entry.
2. **Approach**: text-stub reader populates the same `LinkMachLib` export table as binary dylib loading; no Mach-O image is synthesized, and `install-name:` keeps `LC_LOAD_DYLIB` at `/usr/lib/libSystem.B.dylib`.
3. **Compatibility and impact**: non-macOS hosts and older macOS with on-disk dylibs are byte-for-byte unchanged; macOS 11+ dynamic images gain the same `LC_LOAD_DYLIB`/bind opcodes/signature shape as before the shared-cache change. Existing unit tests and Goldens unchanged.
4. **Rejected alternatives and why**: abstract runtime-only `-l system` loses `LK017`/`LK020` validation; invoking external cache-extraction tools violates INV-05; leaving LK019 unresolved keeps the documented `-l system` path broken on current macOS.
5. **Verification method**: TDD red/green in `test_link_macho_dyn.c`; macOS `ctest -R macho64_e2e` (dynamic structure + `exit 42`), `otool -l` `LC_LOAD_DYLIB`; full Debug/Release ctest and `python tools/verify.py --docs-only`.

## Acceptance
- `test_link_macho_dyn` covers v3/v4 stub parsing with red/green evidence.
- On macOS 11.7.11 `macho64_e2e` passes both static and dynamic runtime assertions (`exit 42`).
- Disk `.dylib` resolution remains the first choice and is unchanged; full Debug/Release ctest (documented SKIPs only) and all seven doc gates green.

## TDD Evidence
- Red phase: macOS Debug `ctest -R macho64_e2e` → `error[LK019]: cannot open dynamic library` for `/usr/lib/libSystem.B.dylib`; new stub unit tests fail before implementation.
- Green phase: `test_link_macho_dyn` reports **62 checks passed** (from 18 of 62 failed before implementation); on macOS 11.7.11 `macho64_e2e` passes — static and dynamic structure checks ok, both runs exit 42; `macho32_e2e` and `macho64_struct` stay green.

## Files Allowed to Change
`src/link/link_macho_dyn.c`, `src/link/link_main.c`, `tests/unit/test_link_macho_dyn.c`, and the controlled docs listed above plus `.ai/bug-log.md`, session handoff, status/log snapshot.

## Actual Changes / Deviations
- `src/link/link_macho_dyn.c`: added bounded TAPI parsing (`tbd_is_marker`, `tbd_array_key`, `tbd_add_token`, `macho_tbd_load`) dispatched from `link_macho_lib_load_mem()` when the buffer starts with `--- !tapi-tbd`; `install-name:` sets `out->name`, `symbols:`/`weak-symbols:` → kind 2, `data:`/`thread-local:` → kind 1, `$ld$...$` tokens skipped, marker-without-symbols → `LK019`.
- `src/link/link_main.c`: `find_system_tbd()` probes `$SDKROOT/usr/lib/libSystem.B.tbd`, the CommandLineTools and Xcode SDK paths, then each `-L` directory; `resolve_macho_lib()` keeps `/usr/lib/libSystem.B.dylib` first and falls back only when it is not a regular file.
- `tests/unit/test_link_macho_dyn.c`: `test_tbd_v3_stub`, `test_tbd_v4_and_data`, `test_tbd_malformed`.
- `docs/diagnostics.md` regenerated: diagnostic call sites 1704 → **1705** (the new `LK019` site in `macho_tbd_load`).
- Docs: ADR-0273 (Accepted) + zh-Hans mirror, ADR-0221 D3 revision note, `docs/design-linker.md`, `docs/guide-user-manual.md` (+ zh-Hans mirror sync), `docs/adr/README.md`.
