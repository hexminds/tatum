---
title: Codebase Map
doc_id: ONBOARDING-TOUR
version: 0.6
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-23
source_of_truth: false
---

# Codebase Map

> Goal: know which directory, which pipeline stage and which kind of test a change belongs in; you are not expected to memorise every function. The authority on layering and module responsibility is [`../high-level-design.md`](../high-level-design.md); this page is the newcomer's index into it.

## 1. Repository Top Level

```text
src/            C sources: CLI, config, preprocessing, lexer, parser, execution, assembly, objects, disassembly, linker (link/), archiver (ar/)
tests/          C unit tests, Python black-box, Golden, NASM/iced differential, fuzz, corpus
tools/          data sources, generators, build entry point, benchmarks, diagnostics, docs tools, forensics
docs/            specifications, design, ADRs, plans, process, status (entry point: index.md)
website/        VitePress documentation centre
.ai/            task cards, handoff records, bug ledger
.githooks/      pre-commit documentation gates
include/        the single public header tatum/tatum.h
```

`include/tatum/tatum.h` is the single public header (the library entry points `tatum_run_file`/`tatum_run_stream`); everything else lives together in `src/`, and module boundaries are maintained by the contracts in `src/*.h` and the link relationships in `CMakeLists.txt`.

## 2. The Main Pipeline

```text
source file
  │
  ├─ dialect/mode dispatch (cli/main): --syntax tatum | nasm | masm | asm86
  │    × -E / --no-preprocess (ADR-0260; default: tatum, assemble)
  │
  ├─ preproc (preproc.c / macro.c / expr.c / lexer.c)
  │    text preprocessor for nasm/masm/asm86 (first pass of the
  │    in-memory pipeline, or -E output); tatum uses lang_exec instead
  │
  ├─ lang_lexer (lang_lexer.c)
  │    token stream of the new language (newline sensitive)
  │
  ├─ lang_parser / lang_ast (lang_parser.c / lang_ast.c)
  │    modules, statements, expressions
  │
  ├─ lang_exec (lang_exec.c / exec.c / lang_eval.c)
  │    offline execution engine (16/32/64 registers, 64 KiB flat memory)
  │
  ├─ lang_ir (lang_ir.c)
  │    statement IR: token sequence with source positions
  │
  └─ lang_asm (lang_asm.c + lang_insn_tables.h + lang_cpu_tables.h)
       two-pass assembly, form matching, encoding, relocation
          │
          └─ lang_obj (lang_obj.c / dwarf.c / codeview.c)
               flat binary / ELF32 / ELF64 / COFF / Mach-O

standalone tools (each links tatum_core + opts):
  tatum-dbg   dbg — interactive assembly front end (ADR-0052)
  tatum-link  link/ — link_coff|link_elf|link_macho|link_omf → link_merge → link_*_out
  tatum-ar    ar/ — ar_omf|ar_coff|ar_elf → ar_lib
```

Disassembly runs the other way but shares the same instruction data source with assembly: `lang_disasm.c` uses the `INSN_FORMS` / `INSN_DEFS` tables; the criterion is the **round trip** (disassembly text reassembles through `lang_asm` to the same bytes).

## 3. Tracing One `mov eax, 60`

Input (`hello.asm`):

```asm
bits 64
global _start
section .text
_start:
        mov eax, 60
        ret
```

Command:

```sh
build/bin/Debug/tatum -f elf64 -g -l hello.lst -o hello.o hello.asm
```

It goes through:

1. **dialect/mode dispatch**: with no `--syntax` the default `tatum` dialect is used and no text-preprocessor pass runs; `bits`/`global`/`section` are assembler directives handled later by `lang_asm`.
2. **lang_lexer**: turns `mov`, `eax`, `,` and `60` into tokens carrying source positions.
3. **lang_parser / lang_ast**: recognises one instruction statement whose operands are a register and an immediate.
4. **lang_exec / lang_ir**: executes the module (nothing to expand for this snippet) and renders the statement IR that `lang_asm` consumes.
5. **lang_asm**: two passes. The first fixes labels/symbols and instruction lengths; the second matches the `mov r32, imm32` form in `lang_insn_tables.h`, selects the `B8+rd id` encoding and writes `B8 3C 00 00 00`.
6. **lang_obj**: with `-f elf64` it writes the ELF64 ET_REL sections, symbols and relocations; `-l` also writes the listing.
7. The listing shows it:

```text
    4  00000000                           _start:
    5  00000000  B8 3C 00 00 00           mov eax, 60
    6  00000005  C3                       ret
```

Follow this chain when reading code: `lang_lexer.c` → `lang_parser.c` → `lang_exec.c` → `lang_ir.c` → `lang_asm.c` → `lang_obj.c` (the `preproc.c` path only applies under the `preproc`/`asm` front ends). Do not read from `main.c` straight through.

## 4. Find the Entry Point by Change Type

| What you change | Read first | Main files | Must run |
| --- | --- | --- | --- |
| Add/fix an instruction | `guide-add-instruction.md`, `design-insn-tables.md` | `tools/insns.dat`, `src/lang_asm.c` | regenerate, `check_insn_tables`, `nasm_diff`/`iced_check` |
| New-language lexer | `syntax-v0.1.md` §2–§4, `high-level-design` §2 | `src/lang_lexer.c`, `tools/lexer-dfa.json` | `check_lexer_dfa`, `lexer_dfa_diff` |
| Preprocessing/macros | `macro-system.md`, `high-level-design` §3 | `src/preproc.c`, `src/macro.c`, `src/expr.c` | Golden, macro cases, full CTest |
| Syntax/statements | `syntax-v0.1.md` §5–§9, `high-level-design` | `src/lang_parser.c`, `src/lang_ast.c` | Golden, negative cases, full CTest |
| Encoding/relocation | `design-insn-tables.md`, `design-object-files.md` | `src/lang_asm.c`, `src/lang_obj.c` | byte-for-byte differential, object-structure checks |
| Object-file formats | `design-object-files.md` | `src/lang_obj.c`, `src/dwarf.c`, `src/codeview.c` | object tests, external-tool cross-checks |
| Linker (`tatum-link`) | `design-linker.md` | `src/link/link_main.c`, `src/link/link_*.c` | linker Golden, full CTest |
| Archive writer (`tatum-ar`) | `design-linker.md` §18/§22 | `src/ar/ar_main.c`, `src/ar/ar_*.c` | archiver Golden, full CTest |
| Disassembly | `design-disassembler.md` | `src/lang_disasm.c` | round trip, `iced_check`, Golden |
| Execution engine | `design-execution-engine.md` | `src/exec.c`, `src/lang_exec.c`, `src/lang_eval.c` | unit tests, manual check with `tatum-dbg` |
| Diagnostics | `diagnostics.md`, `high-level-design` | `src/diag.c`, `src/diag_codes.def` | regenerate, Golden, stdout/stderr/rc |
| CLI/config | `operations.md`, `high-level-design` §1 | `src/cli.c`, `src/opts.c`, `src/config.c` | `--show-config` Golden, precedence tests |
| Documentation/indexes | `index.md`, `AGENTS.md` | `docs/`, `tests/check_docs.py` | the three documentation gates |
| Tests/tools | `testing.md`, `tools/README.md` | `tests/`, `tools/` | the corresponding CTest/manual script |

## 5. Where Tests and Tools Live

| What you want to verify | Directory | Entry point |
| --- | --- | --- |
| C unit behaviour | `tests/unit/` | `ctest -R test_` |
| End-to-end Golden | `tests/golden/` | `ctest -R golden` |
| Case-by-case differential against NASM/iced | `tests/compare_nasm/` | `ctest -R nasm_diff`, `iced_check` |
| C/JS lexer diff | `tests/lexer_diff/` | `ctest -R lexer_dfa_diff` |
| Fuzz/crashes | `tests/fuzz/` | `ctest -R fuzz_short`, `fuzz_smoke` |
| Real-world corpora | `tools/e2e/` + `tests/corpus/` | `nasm_syntax_corpus.py` (CTest) |
| Forensics/one-off analysis | `tools/probes/` | the directory README |
| Benchmarks | `tools/bench/` | manual |
| Documentation links/figures | `tools/docs/` | manual |

`tools/e2e/` holds scripts, `tests/corpus/` holds read-only input corpora; they are not the same thing.

## 6. Debugging Entry Points

```sh
# Options and diagnostic codes
build/bin/Debug/tatum --help
build/bin/Debug/tatum --show-config actual

# Macro expansion only
build/bin/Debug/tatum -E macro.asm

# Write a listing and check each instruction's offset and bytes
build/bin/Debug/tatum -f elf64 -g -l out.lst -o out.o in.asm

# Disassemble a flat binary
build/bin/Debug/tatum --disasm --disasm-bits 64 code.bin

# Interactive line-by-line assembly
build/bin/Debug/tatum-dbg

# Link OMF objects into an MZ EXE
build/bin/Debug/tatum-link -o app.exe app.obj

# Create a Microsoft Library and pull it back with -l
build/bin/Debug/tatum-ar r app.lib app.obj lib.obj
build/bin/Debug/tatum-link -e start -o app.exe -l app.lib app.obj
```

The command table, echo and rollback rules for `tatum-dbg` are in [`../reference/tatum-dbg.md`](../reference/tatum-dbg.md).

Locating a test:

```sh
ctest --test-dir build -C Debug -R <case name> --output-on-failure
python tests/unit_tests.py -k <substring>
```

## 7. Reading Order by Role

| Role | Read in week one | Read in week two |
| --- | --- | --- |
| Developer | `README` → `environment` → `high-level-design` §1 → `syntax-v0.1` §2–§9 | `lang_asm.c` → `design-insn-tables` → `design-object-files` |
| Tester | `testing` → `tests/AGENTS.md` → `codebase-tour` | `compare_nasm` → `golden` → `fuzz` |
| Architecture/review | `charter` → `high-level-design` → the `design-*` documents | `adr/README` → the relevant ADR → `traceability` |
| Docs/release | `index` → `glossary` → `document-versioning` | `operations` → `website/` |

## 8. Three Rules for Reading Code

1. **Follow the data flow, not a function inventory**: go from the input file to the output bytes along the pipeline in §2; do not read `main.c` line by line.
2. **Read the tests before the implementation**: a Golden or differential case usually states "what correct means" more clearly than the implementation does.
3. **Read the single source of truth first**: behaviour is defined in `syntax-v0.1`/`macro-system`/ `design-*`; where implementation and comment disagree, the document wins; when you find a conflict, stop and record it per `AGENTS.md` §10.

Next: [`tutorial-30-days.md`](./tutorial-30-days.md).
