---
title: Mach-O 64 executable linking (static and libSystem dynamic)
adr_id: ADR-0221
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-27
source_of_truth: true
---

# ADR-0221 Mach-O 64 executable linking (static and libSystem dynamic)

- **Status**: Accepted (2026-12-10, the user fixed the scope: static plus libSystem dynamic, immediate binding and ad-hoc signing)
- **Date**: 2026-12-10
- **Impact**: the `tatum-link` Mach-O 64 output contract and CLI semantics, the new `src/link/` modules, the `LK` diagnostic range, and the design / test / status docs
- **Related**: [ADR-0219](0219-linker-introduction.md) D5 stage 3; [ADR-0047](0047-macho64-output.md) (Mach-O 64 object files); [`design-object-files.md`](../design-object-files.md) §8; [`design-linker.md`](../design-linker.md)

## 1. Background

ADR-0219 authorised `tatum-link` to land in five stages: stage 1 (TC-308) completed COFF AMD64 → PE32+ and stage 2 (TC-309) completed ELF64 → ET_EXEC. Stage 3 requires linking the Mach-O 64 `MH_OBJECT` that `tatum -f macho64` produces into macOS x86-64 executables, and wiring in system libraries and dynamic linking per D4.

Questions this stage must answer:

1. Whether the output is a fixed-base `MH_EXECUTE` or PIE; whether the entry uses `LC_MAIN` or `LC_UNIXTHREAD`.
2. How the libSystem dependency is expressed: which file is read, how `__stubs`/ `__got` and the dyld binding info are generated, and whether binding is lazy or immediate.
3. macOS's code-signing policy: whether an ad-hoc signature is written, and how the signature's coverage is kept correct.
4. The `-l` search rules in the Mach-O context; whether the CLI gains options.
5. Which diagnostic codes are added; how `LK013` (mixed formats) and `LK017` (function imports only) are reused.

## 2. Decision

### D1 Input

- Accepts little-endian Mach-O 64 `MH_OBJECT` (`magic 0xfeedfacf`, `cputype CPU_TYPE_X86_64`, `cpusubtype 3`), including this repo's `tatum -f macho64` output and ABI-compatible objects of the same kind.
- Sections merge by `(segname, sectname)` and section attributes: `__TEXT,__text` → `.text`; `__TEXT,__const` → `.rodata`; `__DATA,__data` → `.data`; `__DATA,__bss` (`S_ZEROFILL`) → `.bss`; other `S_REGULAR` sections fall into the four classes by `segname` and instruction attributes, and `__DWARF` and debug sections are dropped.
- Relocations read the 8-byte entries of `LC_SEGMENT_64` sections: `X86_64_RELOC_UNSIGNED` (`S + A`, 8 bytes), `SIGNED` (`S + A - (P + 4)`), `BRANCH` (same as `SIGNED`, for an external `call`/`jmp` target). With `r_extern = 0` the low 24 bits are a 1-based section number, converted as "target output section base + input section base + field value".
- Types this repo's writer does not produce, such as `GOT_LOAD`/`GOT`/`SUBTRACTOR`/`TLVP`, report `LK021` and wait for a later batch.
- Symbols are read from `LC_SYMTAB`'s `nlist_64`: `N_UNDF|N_EXT` is undefined, `N_SECT` is defined in a section, `N_ABS` is absolute; local symbols are made unique per object, and weak definitions/references follow `n_desc`'s `N_WEAK_DEF`/`N_WEAK_REF`.

### D2 Static output

- Outputs `MH_EXECUTE` with a default fixed base of `0x100000000` and page size `0x1000`; `--image-base` may override it and must be 4 KiB aligned (`LK009` otherwise).
- Segment order: `__PAGEZERO` (vmaddr 0, vmsize `0x100000000`, taking no file space) → `__TEXT` (the Mach-O header and load commands, `__text`, `__const`) → `__DATA` (`__data`, `__bss`) → `__LINKEDIT` (dyld info and the signature).
- Even without linking libSystem it emits `LC_LOAD_DYLINKER` (`/usr/lib/dyld`) and `LC_MAIN` (the entry is `entryoff` within `__TEXT`), avoiding the stack and thread-state hardcoding of `LC_UNIXTHREAD`; a static program can exit directly through the BSD `syscall`.
- Emits `LC_BUILD_VERSION` (platform macOS, min OS configurable on demand, default `11.0`) and `MH_NOUNDEFS`; no `LC_SYMTAB` unless debugging is needed later.
- Static output generates no `__stubs`/`__got` and no bind opcodes. **Revised by [ADR-0272](0272-static-macho-dyld-info.md)**: static and dynamic images both emit an all-zero 48-byte `LC_DYLD_INFO_ONLY`, an all-zero 80-byte `LC_DYSYMTAB` and an all-zero 24-byte `LC_SYMTAB` (dynamic images gain the last two, static images all three, in `ncmds`/`sizeofcmds` and bytes); a static image additionally emits `LC_LOAD_DYLIB /usr/lib/libSystem.B.dylib` because macOS dyld refuses `LC_MAIN` without libdyld, while remaining statically linked (no bind opcodes, no stubs).

### D3 Dynamic linking (libSystem)

- `-l system`, `-l System` and `-l libSystem` are special-cased to `/usr/lib/libSystem.B.dylib`; other names are searched in `-L`, `/usr/lib`, `/usr/local/lib` and `/System/Library/Frameworks`, with the candidates being the name itself, `lib<name>.dylib`, `lib<name>.B.dylib` and `<name>.dylib`.
- **Revised by [ADR-0273](0273-macho-sdk-tbd-stub.md)**: on macOS 11+ `/usr/lib/libSystem.B.dylib` is not a file on disk. When that path is not a readable regular file, the `system`/`System`/`libSystem` lookup falls back to the TAPI text stub `libSystem.B.tbd` (probed at `$SDKROOT/usr/lib/`, the CommandLineTools and Xcode SDK paths, then each `-L` directory). A `.tbd` (`--- !tapi-tbd`) is read as a bounded text subset: `install-name:` becomes the recorded library name (so `LC_LOAD_DYLIB` stays `/usr/lib/libSystem.B.dylib`), `symbols:`/`weak-symbols:` are function exports, `data:`/`thread-local:` are data exports (preserving `LK017`), `$ld$...$` directives are skipped, and a stub with no parseable symbols reports `LK019`. Disk `.dylib` files remain the first choice.
- Opening a `.dylib` reads the export range from `LC_SYMTAB` + `LC_DYSYMTAB` (preferring `LC_DYSYMTAB`'s external-definition ranges as the `SHT` equivalent) and scans `nlist_64` linearly by name; only functions are imported, and data or TLS symbols report `LK017`.
- Each import gets a 6-byte `FF 25 disp32` stub in `__TEXT,__stubs` pointing at an 8-byte slot in `__DATA,__got`; binding is **immediate**, and dyld writes the real address into the `__got` slot at load time.
- Emits `LC_LOAD_DYLIB` (libSystem) and `LC_DYLD_INFO_ONLY` bind opcodes: `SET_DYLIB_ORDINAL_IMM`, `SET_SYMBOL_TRAILING_FLAGS_IMM`, `SET_TYPE_IMM(BIND_TYPE_POINTER)`, `SET_SEGMENT_AND_OFFSET_ULEB` (`__DATA,__got` slots), `DO_BIND`, `DONE`; lazy bind, weak bind and the export trie are not written.
- `__LINKEDIT` holds the bind opcodes and the code signature; section and segment file offsets are page-aligned, with address and file offset congruent.

### D4 ad-hoc code signing

- By default it writes `LC_CODE_SIGNATURE` with an ad-hoc signature (no certificate, no CMS): the SuperBlob holds a CodeDirectory and empty requirements/entitlements slots.
- The CodeDirectory uses SHA-256 (`hashType = 2`), page size `0x1000`, and `codeLimit` set to the offset where the signature data starts; 32-byte hashes per page, plus a special-slot hash. The identifier is fixed to `tatum-link`, `flags = CS_ADHOC(0x2)`, `platform = 0`.
- The signature data sits at the end of `__LINKEDIT` and excludes itself; if the signature cannot be built it reports `LK022`, never producing a file that looks fine but will not run.
- No external `codesign` tool is introduced; SHA-256 is implemented in C11 inside `src/link/`, satisfying INV-05.

### D5 CLI

- Reuses `-o`, `-e`, `-l`, `-L` and `--image-base`; `-l` semantics are dispatched by input format, with no format-specific options added.
- Under Mach-O, `--subsystem` and `--dynamic-linker` report `LK009` (consistent with the ELF/PE checks for format-specific options).
- Exit codes stay `0/1/2`; the diagnostic prefix is `LK`, and the `tatum`/`tatum-dbg` contracts are unchanged.

### D6 Diagnostics

- New: `LK018` (not a valid Mach-O 64 x86-64 `MH_OBJECT`), `LK019` (the `.dylib` cannot be opened or is not a valid Mach-O dynamic library), `LK020` (no exported symbol found in the dynamic library), `LK021` (an unsupported Mach-O relocation type), `LK022` (executable layout, dyld binding or signature construction failed).
- Reused: `LK004` (duplicate strong definition), `LK005` (undefined symbol), `LK008` (relocation out of range/overflow), `LK009` (option misuse), `LK010` (missing entry), `LK011` (output write failure), `LK013` (mixed input formats) and `LK017` (data/TLS symbol imports).

### D7 Verification

- Unit tests: hand-built `MH_OBJECT` and a minimal `.dylib`, verifying section merging, symbols, `UNSIGNED/SIGNED/BRANCH` relocations, bind opcodes and reproducibility.
- Structural end-to-end: Python stdlib parses the artifact header, `LC_SEGMENT_64`, the entry, the `__stubs`/`__got` bytes and the bind opcodes; it runs on every host.
- Run end-to-end: only a macOS host performs "assemble → link → run", asserting the exit code for both static and libSystem dynamic; other hosts return 77 SKIP, and a SKIP does not count as a pass.
- Full Debug/Release ctest and the doc gates, run per `AGENTS.md` §2.2.

## 3. Rejected options

| Option | Why |
| --- | --- |
| Static only, no libSystem | Fails ADR-0219 D4's "system libraries and dynamic linking", and cannot call libc on macOS |
| Set RIP/RSP directly with `LC_UNIXTHREAD` | Needs hardcoded thread state and an initial stack, and cannot reuse dyld's `LC_MAIN` convention |
| Lazy binding (`__stub_helper` + `__la_symbol_ptr`) | The first batch needs only immediate binding; lazy binding adds a layer of dyld state and costs more to verify |
| Call the system `codesign` to sign | Introduces an external tool dependency, violating INV-05, and cannot run on non-macOS hosts |
| No signature, rely on the user running `codesign -s -` | The artifact will not run directly on Apple Silicon or newer macOS, leaving the CLI contract incomplete |
| Read `__got`/`GOT_LOAD` relocations for data imports | This repo's macho64 writer emits no GOT relocations; data imports wait for a later batch |

## 4. Negative consequences

- Adds SHA-256 and CodeDirectory generation code, a larger implementation surface than the PE/ELF stages.
- An ad-hoc signature is sensitive to any byte change in the file, so every layout or bind-opcode change must recompute the hash; debugging needs structural parsing rather than byte-level guessing.
- Run verification is possible on macOS only; on Windows/Linux only a structural golden runs, leaving blind spots in real dyld behaviour.
- Immediate binding resolves every import at startup, slowing start-up when there are many; acceptable for the first batch.

## 5. Review triggers

- The macOS run end-to-end keeps failing while the structural golden is clean, meaning the dyld contract was judged wrong.
- Apple changes Mach-O signing or dyld binding requirements (for example mandating chained fixups).
- arm64, PIE, archive libraries or data symbol imports become necessary, calling for a re-evaluation of this ADR.
