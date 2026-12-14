---
title: Introduce the tatum-link linker (L3)
adr_id: ADR-0219
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0219 Introduce the `tatum-link` linker (L3)

- **Status**: Accepted (2026-12-10, the user fixed the delivery shape, the 16/32/64-bit output
  widths and the "system libraries plus dynamic linking" scope, with Windows PE64 first).
- **Impact**: charter §3 non-goals, build and artifacts, CLI contract (the new tool only),
  diagnostic codes, module layering, requirements and traceability, the verification matrix.
- **Prerequisites**: ADR-0045 (win64 COFF), ADR-0047 (macho64), ADR-0048 (32-bit object
  files), ADR-0056 (diagnostic codes).

## 1. Background

Charter §3 item 2 lists "no linker or loader" as a non-goal, and today only object files are
produced (ELF64/ELF32, COFF AMD64/i386, Mach-O 64/32), leaving executables to the system linker.
On 2026-12-10 the user asked explicitly for a linker of our own, covering Windows / Linux / macOS
and 16/32/64-bit, with system libraries and dynamic linking.

There is also a capability gap: the repository has no 16-bit relocatable object format, and 16-bit
work only produces `-f bin` artifacts (COM layout from the user's explicit `ORG`), so 16-bit linking must first add one.

## 2. Decision

### D1 Delivery shape

- a new standalone executable `tatum-link`, in the same CMake tree as `tatum` and `tatum-dbg`,
  linking `tatum_core` and depending only on the C11 standard library (INV-05).
- `tatum` and `tatum-dbg` keep identical CLI, artifacts and behaviour; `tatum-link` uses its own
  option table and reuses the GNU-style parser in `src/opts.c`.
- making the linker a `tatum` subcommand is not accepted: it would change the existing CLI
  contract and hurt staged verification.

### D2 Input

- accept the `win64`/`win32` COFF, `elf64`/`elf32` ET_REL and
  `macho64`/`macho32` objects this assembler produces, plus ABI-compatible objects of the same kind.
- each stage accepts only its own formats; mixing formats in one link is an error, with no guessed conversion.
- 16-bit input comes from a later ADR's 16-bit object format (OMF or 16-bit COFF), and 16-bit
  linking is unavailable until that format lands.

### D3 Output

- executables: PE32+ (Windows x86-64), ELF64 (Linux x86-64),
  Mach-O 64 (macOS x86-64); PE32, ELF32 and Mach-O 32 follow later;
  16-bit emits MZ EXE and `.COM` once the object format lands.
- no shared, import or static libraries; no debug info (DWARF / CodeView / PDB);
  no incremental linking, LTO or link-time optimisation.

### D4 Linking capability

- symbol resolution: global/local, weak symbols, duplicate-definition detection, undefined-symbol
  detection; semantics follow each format's binding and visibility.
- dynamic linking: resolve undefined symbols by name from the DLL / `.so` / `.dylib` export tables,
  generating IAT / PLT / stub and the matching relocations. The PE side follows export forwarding
  (`DLL.Function`, e.g. `kernel32` → `KernelBase`) with a recursion depth limit;
  delay loading and ordinal imports are evaluated later.
- library search: the command-line `-L` first, then the platform defaults (Windows
  `%SystemRoot%\System32`, the system library paths on Linux and macOS).
- static linking: same-format objects merge directly; archive libraries (`.a` / `.lib`) are
  resolved on demand and scheduled for a later batch.
- the entry point comes from `-e`; no CRT, no automatic init functions or global constructors.

### D5 Stages

1. **TC-308: Windows PE32+**. COFF AMD64 input, symbol merging, DLL export import,
   PE32+ output; fixed base, no CRT, no `.reloc`.
2. **ELF64 (Linux)**. Static linking and glibc dynamic linking (`PT_INTERP`,
   `.dynamic`, PLT/GOT).
3. **Mach-O 64 (macOS)**. dyld binding info, stub/GOT, ad-hoc signing policy.
4. **32-bit, three formats**. PE32, ELF32, Mach-O 32.
5. **16-bit**. Add the 16-bit object-format ADR first, then implement MZ EXE and `.COM`.

Each stage gets its own task card, and the next starts only after the previous stage's end-to-end verification passes.

### D6 CLI and diagnostic contract

- `tatum-link` exit codes: `0` success, `1` link error, `2` usage error.
- diagnostics go to stderr in the `file:line:col: error|warning|note:` format; stdout
  carries only explicitly requested information (e.g. `--version`), never diagnostics.
- a new `LK` diagnostic prefix starting at `LK001`, leaving the existing `AS/PA/CL/...` ranges
  alone; every code is registered in `diag_codes.def` and covered by the 100% gate; the first
  batch uses LK001–LK011.
- the public contract covers `tatum-link` only; `tatum` and `tatum-dbg` keep their INV-07
  contracts unchanged.

### D7 Charter amendment (L3)

- charter §3 item 2 changes from "no linker or loader" to "no loader; the linker is the
  `tatum-link` authorised by ADR-0219, scoped by that ADR".
- update §2's capability table, the new FRs in `requirements.md`, the module boundaries in
  `high-level-design.md`, the traceability rows in `traceability.md` and the artifact list in `operations.md`.
- neither the charter nor any implementation code may change before this ADR is `Accepted`.

### D8 Verification

- unit tests: object reading, symbol merging, relocation application, import table and executable header emission.
- end-to-end: "assemble → link → run" on the matching host, asserting exit codes and import behaviour.
- non-host platforms get structural goldens only (Python stdlib parsing headers and import tables); run tests
  skip with exit code 77, and a SKIP does not count as a pass.
- reproducible: timestamp fields are 0 and no absolute paths are written; re-linking the same input is byte-identical.
- each stage runs the full Debug/Release ctest per the "encoder/core code" row of `AGENTS.md` §2.2,
  and updates `test-cases.md` and the doc gates.

## 3. Rejected options

| Option | Why |
| --- | --- |
| Keep producing object files and calling the system linker | The user asked for a linker of our own, and the system linker's search paths and behaviour are not under our control |
| Make the linker a `tatum link` subcommand | Changes the existing CLI contract and single responsibility, and hurts staged testing and separate releases |
| Use libbfd / LLD / LLVM as the linking core | Violates INV-05 (C11 standard library and CMake only) |
| Do 16-bit first, 64-bit later | 16-bit lacks a relocatable object format, making the chain the longest; PE64 can be verified end to end on this machine |
| Do the three platforms' 64-bit targets in parallel at once | Dynamic-linking details differ widely, concentrating risk and making verification unmanageable |
| Ship debug info and shared libraries in v1 | Beyond the minimal "link and run" loop, and it significantly enlarges the scope |

## 4. Consequences and review

- **Positive**: the project gains a full source-to-executable loop; system libraries and dynamic
  linking become controllable and testable, and later 16/32/64-bit work shares one relocation core.
- **Negative**: large scope and a long staged schedule; v1 has no debug info and no shared libraries;
  Windows v1 uses a fixed base with no ASLR; macOS artifacts may need ad-hoc signing to run.
- **Review triggers**: when shared/import libraries, debug info, delay loading, archive libraries,
  ARM64 or another architecture is needed, or system-library dynamic linking has to change.
