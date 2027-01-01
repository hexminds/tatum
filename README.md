<!-- markdownlint-disable MD033 -->
<div align="right">

**English** · [简体中文](README.zh-Hans.md)

</div>

# Tatum

[![License](https://img.shields.io/badge/license-Proprietary-red.svg)](LICENSE) [![Version](https://img.shields.io/badge/version-0.1.0-blue.svg)](docs/development-status.md)

[![Build Status](https://img.shields.io/github/actions/workflow/status/hexminds/tatum/ci.yml?label=build)](https://github.com/hexminds/tatum/actions/workflows/ci.yml) [![Tests](https://img.shields.io/github/actions/workflow/status/hexminds/tatum/ci.yml?label=tests)](https://github.com/hexminds/tatum/actions/workflows/ci.yml)

![Language: C](https://img.shields.io/badge/language-C-orange.svg) ![C Standard](https://img.shields.io/badge/C-C11-orange.svg) ![Language: Python](https://img.shields.io/badge/language-Python-blue.svg) ![CMake](https://img.shields.io/badge/CMake-%E2%89%A53.21-blue.svg) ![Platforms](https://img.shields.io/badge/platform-Windows%20%7C%20Linux%20%7C%20macOS-lightgrey.svg)

Tatum is an x86 assembler toolchain implemented in C11: `tatum` performs macro preprocessing, assembly, object-file generation and disassembly, `tatum-dbg` provides an interactive front end, `tatum-link` handles linking, and `tatum-ar` packs OMF object files into Microsoft Libraries. It has no third-party runtime dependencies and builds on Windows, Linux and macOS. The design goal is that the same source produces byte-identical output on every platform.

> Design stance: **clear syntax, explainable behavior, easy to extend**. We do not aim for compatibility with existing assembler syntax, but offer an optional NASM dialect (`--syntax nasm`) judged by byte-for-byte comparison.

- Version: `0.1.0` (pre-1.0; command-line and object-file details may still change)
- Status snapshot: 2026-12-23 — 1873 mnemonics / 4243 encoding forms, 8 output formats, 602 coded diagnostics, 324 CTest cases. See [`docs/development-status.md`](docs/development-status.md) for current progress.
- Documentation site: <https://tatum.hexminds.com>
- Community: see [`COMMUNITY.md`](COMMUNITY.md). Initially only GitHub Discussions/ Issues are operated; external code contributions are not yet accepted, and security issues go through private reporting.
- Contributing: start with [`CONTRIBUTING.md`](CONTRIBUTING.md), [`docs/onboarding/README.md`](docs/onboarding/README.md) and [`docs/roles.md`](docs/roles.md). External developers should first confirm the license and the boundaries of written authorization.

## Capabilities

| Area | Description |
| --- | --- |
| Execution modes | default (preprocess + assemble), `-E`/`--preprocess` (expand and write text only), `--no-preprocess` (assemble already-expanded input, `nasm`/`masm`/`asm86` only), `--emit-asm` (dump normalized statement IR) |
| Macro system | `%define`, `%macro`, `%assign`, `%rep`, `%include`, conditional assembly, context stack, string directives, preprocessor functions and predicates |
| Instruction encoding | 16 / 32 / 64-bit modes; legacy map + VEX + EVEX; main AVX-512F body with BW/DQ/CD/VL extensions, mask registers, tuple types, gather/scatter; x87, SSE, 3DNow!, `0F` multi-byte maps |
| CPU gating | capability tiers such as `cpu 8086` / `286` / `386`; out-of-range instructions rejected by tier |
| Output formats | `bin`, `elf32`, `elf64`, `win32`, `win64`, `macho32`, `macho64`, `omf`; sections, symbols, relocations, `global`/`extern` and symbol types |
| Debug info | `-g`: DWARF 3 for ELF / Mach-O, CodeView 8 for COFF; consumable directly by `llvm-symbolizer` and `link.exe /DEBUG` |
| Diagnostics | 602 coded diagnostics (14 stage prefixes: `AR`/`AS`/`CL`/`DB`/`DC`/`DS`/`EX`/`IO`/`LK`/`LX`/`OB`/`PA`/`PP`/`SY`); warnings/notes suppressible by code or prefix, errors not suppressible |
| Auxiliary output | `-l` listing (addresses, bytes, symbol table, cross-references), `-M` Make dependencies, `--emit-asm`, `--dump-tokens`, `--show-config` |
| Configuration | `tatum.jsonc` (read by default, disable with `--no-config`) plus same-named CLI option overrides |
| Linking | `tatum-link`: COFF/ELF/Mach-O and 16/32-bit OMF inputs, outputs PE32/PE32+, ELF32/ELF64, Mach-O 32/64, MZ EXE and `.COM`; PE DLL import stubs (including direct `-L`/`System32` `-l <name>[.dll]`), PE32+ SEH Exception Directory (`.pdata`/`.xdata`), and OMF `-l` on-demand pulls (ADR-0219–ADR-0225) |
| Archiving | `tatum-ar`: `r` create/merge (in-place replacement of same-named members), `d` delete, `t` list, `x` extract; packs OMF, COFF and ELF64 members into `!<arch>` archives, consumed directly by `tatum-link -l` (ADR-0226/0227) |
| Disassembly | `--disasm` handles flat binaries (16/32/64-bit); `tatum-dbg` is a DOS DEBUG-style interactive front end |
| Terminal colors | diagnostics and `--disasm` colorizable by 17 roles; `./tatum-theme.jsonc` (JSONC) overrides any role's SGR; default `auto`, auto-disabled under pipes/redirection/`NO_COLOR` with byte-identical output (ADR-0103) |
| Interactive line editing | `tatum-dbg` does its own line editing and **live highlighting**: arrow keys/Home/End/Ctrl-A-E-K-U-W, `↑` history, UTF-8 wide-character wrapping, bracketed paste; falls back to whole-line `fgets` when not a TTY (ADR-0104) |
| NASM dialect | `--syntax nasm`: aligns with NASM 3.02 lexing and directives (`equ`, `section align=`, `[es:di]`, `default rel`, `wrt ..gotpc`, `struc`, `incbin`, etc.); deliberate deviations recorded in ADRs |
| MASM dialect | `--syntax masm`: ASM86 core + case-insensitive symbols, `MACRO`/`LOCAL`/`FOR`/`FORC`/`REPEAT`/`IF`/`IFDEF`, `STRUCT`/`UNION`/`RECORD`/`TYPEDEF`, `PROC`/`LOCAL`/`USES`/`PROTO`/`INVOKE`/`ADDR`, `.MODEL`/simplified segments/`GROUP`, HLL (`.IF`/`.WHILE`/`.REPEAT`), `OPTION`, `PROC FRAME`/SEH (`.pdata`/`.xdata`), and `-f omf`/`win32`/`win64` object output (`ADR-0217`, `ADR-0231`, `ADR-0236`, `ADR-0237`) |

## Quick start

Requirements: a C compiler (MSVC 2019+ / GCC 9+ / Clang 10+), CMake ≥ 3.21, Python 3.10+ (generators and check scripts only, standard library only).

```sh
# Unified entry point: fixed parallelism, cleaned proxy and PYTHONPATH (recommended)
python tools/build.py            # Debug, full build (Ninja preset `debug`)
python tools/build.py -c release # Release, full build (Ninja preset `release`)

# Equivalent CMake preset commands (also auto-configures local git core.hooksPath=.githooks)
cmake --preset debug             # configure build/debug (Ninja, single-config)
cmake --build --preset debug     # build

# Doc-only contributors (without running CMake) can enable hooks directly:
#   git clone -c core.hooksPath=.githooks <repo-url>   # or: python tools/setup_hooks.py
```

Binaries: `tatum`, `tatum-dbg`, `tatum-link` and `tatum-ar` under
`build/debug/bin/` (or `build/release/bin/`; with `.exe` on Windows); all single-file,
statically linked, depending only on the C runtime.

### Your first program

```asm
// hi.asm
// In the default dialect ; is an inline statement separator; line comments use // or /* */;
// only with --syntax nasm does ; act as a NASM-style line comment.
bits 16
db "Hi"
```

```sh
tatum hi.asm                 # with no -o, derives the name from input: hi.bin
od -An -tx1 hi.bin           # 48 69
```

### Producing a 64-bit ELF object

```asm
// hello.asm
bits 64
global _start
section .text
_start:
        mov eax, 60
        ret
```

```sh
tatum -f elf64 -g -o hello.o hello.asm
tatum -f elf64 -g -l hello.lst hello.asm   # also write listing hello.lst
```

Listing excerpt:

```text
    4  00000000                           _start:
    5  00000000  B8 3C 00 00 00           mov eax, 60
    6  00000005  C3                       ret
```

### Macro expansion and disassembly

```asm
// macro.asm
%define GREETING "Hi"

db GREETING
```

```sh
tatum -E macro.asm                        # macro expansion only: db GREETING → db "Hi"
tatum --disasm --disasm-bits 64 code.bin  # disassemble a 64-bit flat binary
tatum-dbg                                 # interactive line-by-line assembly (DEBUG style)
```

## Common options

| Option | Effect |
| --- | --- |
| `-f, --format <fmt>` | `bin` (default) / `elf32` / `elf64` / `win32` / `win64` / `macho32` / `macho64` / `omf` |
| `-E, --preprocess` / `--no-preprocess` | stop after macro expansion and write text / assemble already-expanded input (`nasm`/`masm`/`asm86` only) |
| `--syntax <tatum\|nasm\|asm86\|masm>` | default `tatum`; `nasm` switches to the NASM 3.02-aligned dialect, `asm86` to the ASM86/PCBIOS subset, `masm` to the MASM-compatible dialect |
| `--compat <none\|asm86\|asm86-v2>` | encoding compatibility orthogonal to `--syntax` (`asm86`/`asm86-v2` reproduce ASM86 form choices) |
| `--rom-size` / `--rom-fill` / `--rom-checksum` | `asm86`/`masm` + `-f bin` ROM image controls (size window, fill byte, trailing checksum) |
| `--emit-doc <html\|markdown\|json>` | `--syntax=tatum`: scan documentation comments and emit an API reference instead of assembling |
| `-g, --debug-info` | emit DWARF (ELF/Mach-O) or CodeView (COFF) debug info |
| `-l, --list <file>` | write listing; `-` means stdout |
| `-I` / `-D` / `-p` | include directory / predefined macro / meta-statement prefix |
| `--suppress <spec>`, `-Wno-<spec>`, `-Werror=<spec>` | suppress, downgrade, upgrade diagnostics by code or prefix |
| `--max-depth` / `--max-include` / `--max-rep` / `--max-errors` | recursion, inclusion, repetition and error-count limits |
| `--show-config <default\|actual>` | print built-in default or effective config (JSON) |
| `--branch-relax <auto\|none>` | whether branches auto-relax to the shortest encoding |
| `-O <n>` | optimization level: `0`, `1` or `2` and above (default `-O2` tier; `-O0`/`-O1` reproduce NASM's stricter form choices) |

For the full option set see `tatum --help`; semantics and examples are in chapter 2 of
[`docs/guide-user-manual.md`](docs/guide-user-manual.md).

## Repository layout

```text
src/            C sources: preproc, lexer, parser, IR, executor, encoder, object formats,
                DWARF / CodeView, disassembler, diagnostics, config, tatum-dbg, linker and archiver
include/tatum/  public API headers (reserved for libraryization)
tools/          insns.dat / regs.dat / cpus.dat tables and generators, build.py,
                benchmarks, corpora and probes
tests/          C unit tests, Python black-box tests (unit_tests.py etc.), golden files,
                NASM comparison matrix, fuzz
docs/           specs, designs, ADRs, plans, process and development status (entry index.md)
website/        VitePress documentation site
.ai/            task cards, session handoffs, bug ledger (version controlled)
```

## Build and test

```sh
python tools/build.py -c both --test   # Debug + Release builds, each running full CTest
ctest --test-dir build/debug --output-on-failure
python tests/unit_tests.py             # black-box tests, auto-locates the latest tatum build
python tests/unit_tests.py -k aranges  # filter by name
python tools/build.py --asan --test    # ASan tree (build-asan) + fuzz_smoke
```

Commit gates (all must be green before committing). `python tools/verify.py --docs-only`
runs the authoritative T0 set of 8 gates and is what the pre-commit hook executes; the
individual scripts behind it are:

```sh
python tools/check_docs.py               # doc structure, frontmatter, ID references
python tools/doc_version.py --check      # version increment rules
python tests/gen_diag_codes.py --check   # diagnostic code table and call-site coverage
python tools/gen_test_docs.py --check    # test case index is up to date
python tests/check_doc_cpu_names.py      # CPU names in docs are valid
python tests/check_insn_tables.py        # instruction tables match generated artifacts
python tests/check_lexer_dfa.py          # lexer DFA docs match implementation
python tools/check_arch_docs.py          # src/ translation units and executables match the design doc
```

NASM compatibility, three criteria (requires `nasm` installed locally):

```sh
python tests/compare_nasm/nasm_syntax_matrix.py
python tests/compare_nasm/nasm_macro_matrix.py
python tools/e2e/nasm_syntax_corpus.py
```

CI runs Debug/Release dual-configuration builds and full CTest on Ubuntu; docs are
validated by `docs-ci`, and the documentation site is published uniformly to
<https://tatum.hexminds.com> (hexminds.com server, see
[`docs/operations.md`](docs/operations.md) §5.1), not via GitHub Actions.

## Documentation

| Document | Content |
| --- | --- |
| [`docs/index.md`](docs/index.md) | documentation map and reading order |
| [`docs/charter.md`](docs/charter.md) | vision, scope, non-goals, invariants |
| [`docs/guide-user-manual.md`](docs/guide-user-manual.md) | user manual: CLI, macros, directives, addressing, examples |
| [`docs/syntax-v0.1.md`](docs/syntax-v0.1.md) | syntax and semantics specification (authoritative) |
| [`docs/macro-system.md`](docs/macro-system.md) | macro system semantics and expansion algorithm |
| [`docs/design-object-files.md`](docs/design-object-files.md) | object file and debug info layout |
| [`docs/design-disassembler.md`](docs/design-disassembler.md) | disassembler design |
| [`docs/diagnostics.md`](docs/diagnostics.md) | diagnostic code table (generated) |
| [`docs/adr/`](docs/adr/) | architecture decision records (currently 261) |
| [`docs/development-status.md`](docs/development-status.md) | current phase, next steps and key figures |

## Contributing

This repository is organized around "decisions before implementation":

1. First read [`AGENTS.md`](AGENTS.md) (collaboration contract, priority, change
   classification) and `docs/development-status.md`, then the latest handoff in `.ai/sessions/`.
2. Yellow-zone and above changes require an `Accepted` ADR and a
   `status: Confirmed` task card (`tracking/task-cards/TC-<three-digits>-<slug>.md`);
   the card must state the change points, stance, impact, rejected alternatives
   and verification approach.
3. Correctness-related changes write failing tests first; run build, tests and all
   commit gates before committing.
4. Commit message format: `<type>(<scope>): <anchor> <description>`, where type is
   `feat`/`fix`/`perf`/`refactor`/`test`/`docs`/`build`/`ci`/`chore`, etc.,
   and the anchor (TC / ADR) must be retained.

Machine-local pitfalls (proxy variables, `PYTHONPATH`, CMake paths, parallel builds)
are in [`docs/operations.md`](docs/operations.md) §3.

## Known limitations

- The linker covers PE32/PE32+, ELF32/ELF64, Mach-O 32/64, MZ EXE and `.COM`;
  it does not do `.reloc`/ASLR, incremental linking, exception/unwind tables or
  debug info generation. The archiver `tatum-ar` packs OMF, COFF and ELF64
  members; `u`/`q`/`s` members and Mach-O archives are not supported.
- `-O <n>` accepts `0`, `1` or `2` and above (default `-O2` tier); `-O0`/`-O1`
  reproduce NASM's stricter form choices.
- In the default dialect `;` is an inline statement separator, not a comment; line
  comments use `//` or `/* */`; for NASM habits use `tatum --syntax nasm`
  (`tatum-dbg` does not have this option yet).
- `--syntax nasm` is a byte-aligned dialect, not a full compatibility layer;
  deliberate deviations are in [`docs/syntax-v0.1.md`](docs/syntax-v0.1.md) and related ADRs.
- Disassembly accepts flat binaries only, defaults to 16-bit, and needs explicit
  `--disasm-bits 32|64`.
- An unlinked COFF object handed alone to `llvm-symbolizer` yields only `??:0:0`
  (missing section bases); after linking with `link.exe /DEBUG` source lines resolve.
- Debug info status: the `.file` aux filename is only 18 bytes, so long paths are
  truncated (the full path remains in f3, see
  [`ADR-0102`](docs/adr/0102-debug-consumer-compatibility.md) §6); on the PDB side
  only `link.exe /DEBUG` + `llvm-symbolizer` verification reaches "linked output
  reads source lines", with no deep check via `llvm-pdbutil` or debugger stepping.

## License

Tatum is **proprietary software**, all rights reserved. The [`LICENSE`](LICENSE) in
the repository root is the sole basis of authorization: except for a separate
written agreement signed by the copyright holder, no right is granted to use,
copy, modify, distribute, sublicense or sell this software and its derivatives.
For licensing inquiries, contact Hexminds Corporation (Beijing Haikehuizhi
Technology Co., Ltd.).

The repository contains two third-party components, licensed under their own
terms, which for those two components **take precedence over** `LICENSE`:

- `src/nasm_use_pkgs.h` — NASM standard macro packages, BSD-2-Clause (Copyright 1996-2025
  The NASM Authors); the license and copyright notices in the file header must not
  be removed or modified.
- `tests/corpus/libjpeg-turbo-simd/` — test corpus, zlib License; component-level
  details in `LICENSE.md` under that directory.
