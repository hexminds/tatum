---
title: "Resolve macOS system libraries from SDK .tbd text stubs when the dylib is not on disk"
adr_id: ADR-0273
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-27
category: decision
source_of_truth: false
---

# ADR-0273 Resolve macOS system libraries from SDK `.tbd` text stubs when the dylib is not on disk

## Context

ADR-0221 D3 special-cases `-l system` / `-l System` / `-l libSystem` to `/usr/lib/libSystem.B.dylib` and reads its exports from the Mach-O symbol table. Since macOS 11 (Big Sur), system libraries live only inside the dyld shared cache; `/usr/lib/libSystem.B.dylib` no longer exists as a file on disk. On macOS 11.7.11, `tatum-link -o dynamic -e _start -l system macho64_system_exit.o` fails with:

```
/usr/lib/libSystem.B.dylib: error[LK019]: cannot open dynamic library
```

This blocks the dynamic half of `macho64_e2e` on every current macOS host even after ADR-0272 fixed the static image. The Command Line Tools and Xcode SDKs ship TAPI text stubs (`usr/lib/libSystem.B.tbd`, format `!tapi-tbd-v3` / `!tapi-tbd-v4`) listing the installed library name and exported symbol names; they are the same source `ld64` uses to link against system libraries on modern macOS.

## Decision

1. In `resolve_macho_lib()`, keep `/usr/lib/libSystem.B.dylib` as the first choice for `system` / `System` / `libSystem`. If that path is not a readable regular file, probe TAPI stubs in this order and use the first existing one:
   - `$SDKROOT/usr/lib/libSystem.B.tbd`
   - `/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk/usr/lib/libSystem.B.tbd`
   - `/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk/usr/lib/libSystem.B.tbd`
   - `<each -L directory>/libSystem.B.tbd`
2. Teach `link_macho_lib_load_mem()` to recognize a TAPI text stub: when the buffer begins with `--- !tapi-tbd`, parse a strictly bounded subset of the YAML text into the existing `LinkMachLib` export table instead of reading a Mach-O binary:
   - `install-name:` sets the recorded library name (so `LC_LOAD_DYLIB` and bind ordinals still use `/usr/lib/libSystem.B.dylib`);
   - symbol strings inside `symbols:` / `weak-symbols:` arrays are function exports (kind 2);
   - symbol strings inside `data:` / `thread-local:` arrays are data exports (kind 1), preserving `LK017` for data/TLS imports;
   - a stub that contains TAPI markers but yields zero parseable symbol entries reports `LK019`; `$ld$...$` linker directives are skipped.
3. Only the lookup fallback and text-stub reader are added. Explicit `.dylib` files, `-L` search order for non-system libraries, bind opcodes, the ad-hoc signature, all diagnostics for existing paths and the CLI contract are unchanged.

## Alternatives considered

- **Treat `-l system` as an abstract runtime-only library and skip export validation**: would accept any undefined name as a libSystem import, losing `LK020` (missing export) and `LK017` (data/TLS import) checks; rejected.
- **Require the user to extract dylibs from the shared cache with an external tool**: introduces an external runtime dependency, violating INV-05, and makes `-l system` unusable out of the box; rejected.
- **Keep failing on macOS 11+**: leaves the ADR-0221 D3 contract broken on all current macOS hosts and keeps the dynamic half of `macho64_e2e` red; rejected.

## Compatibility and impact

- macOS 11+: `-l system` works again without external tools; `LC_LOAD_DYLIB` still records `/usr/lib/libSystem.B.dylib` (from `install-name`), so existing structural checks and runtime binding are unchanged.
- Older macOS and all non-macOS hosts: the disk `.dylib` path is found first, so behavior is byte-for-byte unchanged.
- Unit tests add synthetic v3/v4 stub inputs in `test_link_macho_dyn.c`; `macho64_e2e` dynamic structure and runtime assertions (`exit 42`) must pass on macOS; full Debug/Release ctest and the doc gates must stay green.

## Verification

- `test_link_macho_dyn` covers v3 and v4 stub parsing (`install-name`, function symbols, data symbols, `$ld$` skip, malformed stub `LK019`).
- macOS real host: `ctest -R macho64_e2e` passes both static and dynamic runs (`exit 42`), with `otool -l` showing `/usr/lib/libSystem.B.dylib` in `LC_LOAD_DYLIB`.
- Full Debug/Release clean builds with zero warnings, full `ctest` with pinned NASM 3.02, and `python tools/verify.py --docs-only`.
