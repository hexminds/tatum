---
title: "Emit an empty LC_DYLD_INFO_ONLY in static MH_EXECUTE images"
adr_id: ADR-0272
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-27
category: decision
source_of_truth: false
---

# ADR-0272 Emit an empty `LC_DYLD_INFO_ONLY` in static MH_EXECUTE images

## Context

`tatum-link` writes `MH_EXECUTE` Mach-O images for macOS (`src/link/link_macho_out.c`, TC-310). The `LC_DYLD_INFO_ONLY` load command (48 bytes) is emitted only when `img->n_imports > 0`. For a static image with no imports, the output therefore has `__PAGEZERO`, `__TEXT`, `__LINKEDIT`, `LC_LOAD_DYLINKER`, `LC_MAIN`, `LC_BUILD_VERSION` and `LC_CODE_SIGNATURE`, but no symbol/bind/fixup load command.

On macOS 11.7.11 (x86_64), `dyld` rejects that static image with:

```
dyld: malformed mach-o image: missing LC_SYMTAB, LC_DYLD_INFO, or LC_DYLD_CHAINED_FIXUPS
```

The process aborts (exit -6 / SIGABRT), so `macho64_e2e`'s static runtime assertion (`exit 42`) fails on macOS while the structural checks pass.

## Decision

1. Emit a 48-byte `LC_DYLD_INFO_ONLY` unconditionally for both static and dynamic `MH_EXECUTE` images.
2. Emit an 80-byte all-zero `LC_DYSYMTAB` and a 24-byte all-zero `LC_SYMTAB` unconditionally as well: with `LC_DYLD_INFO_ONLY` present, macOS dyld next reports `dyld: malformed mach-o image: missing LC_DYSYMTAB`, and `otool` rejects `LC_DYSYMTAB` without `LC_SYMTAB`.
3. When `img->n_imports == 0`, write all ten `LC_DYLD_INFO_ONLY` offset/size fields, all twenty `LC_DYSYMTAB` fields and the four `LC_SYMTAB` fields as 0 (no rebase, bind, weak bind, lazy bind, export or symbol-table entries).
4. For a static image (`img->n_imports == 0`), also emit `LC_LOAD_DYLIB "/usr/lib/libSystem.B.dylib"`: macOS dyld otherwise refuses `LC_MAIN` with `dyld: libdyld.dylib support not present for LC_MAIN`. This declares the system runtime dependency without adding any bind opcodes; the image remains statically linked with respect to user libraries and direct syscalls.
6. Update `ncmds` and `sizeofcmds` in the layout pass for all four commands so the header matches the emitted commands.
7. Keep the existing dynamic-image `LC_DYLD_INFO_ONLY` fields, the ad-hoc `LC_CODE_SIGNATURE`, and all section layouts unchanged.

## Alternatives considered

- **Emit an empty `LC_SYMTAB` instead of `LC_DYSYMTAB`**: `LC_SYMTAB` alone does not satisfy dyld once `LC_DYLD_INFO_ONLY` is present; dyld specifically reports `missing LC_DYSYMTAB`, and `otool` then requires `LC_SYMTAB` alongside `LC_DYSYMTAB`. All three are needed. Rejected.
- **Declare `/usr/lib/libdyld.dylib` for the `LC_MAIN` support error**: dyld reports `Library not loaded: /usr/lib/libdyld.dylib` because that path is not present in macOS 11's dyld shared cache; the valid runtime path is `/usr/lib/libSystem.B.dylib`. Rejected.
- **Skip the runtime assertion on macOS / accept the abort**: violates AGENTS.md §8 (never delete cases, loosen criteria or skip tests to make a red result pass) and leaves a real macOS runtime defect unfixed. Rejected.

## Compatibility and impact

- Dynamic images gain the all-zero `LC_SYMTAB` and `LC_DYSYMTAB`; static images gain all three empty load commands plus the `LC_LOAD_DYLIB /usr/lib/libSystem.B.dylib` and recomputed ad-hoc `LC_CODE_SIGNATURE`. No CLI, diagnostic or C source assembly behavior changes.
- `macho64_struct` and `macho64_e2e` load-command parsers tolerate the extra commands; `macho64_e2e.check_static` must be updated to assert the single `libSystem.B.dylib` dependency and the three all-zero commands.
- `macho32` static image output: the same `link_macho_out.c` path applies; no structural test for i386 static execution exists.

## Verification

- macOS real host: `macho64_e2e` static image structure check and runtime assertion both pass (`exit 42`), dynamic image still passes (`exit 42`), and `otool -l` shows the empty `LC_DYLD_INFO_ONLY`.
- Full Debug and Release Ninja builds with zero warnings, complete `ctest` (with pinned NASM 3.02 for differential cases), and `python tools/verify.py --docs-only` all green.
