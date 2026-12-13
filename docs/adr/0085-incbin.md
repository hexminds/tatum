---
title: NASM `incbin` reads an external binary file
adr_id: ADR-0085
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0085 NASM `incbin` reads an external binary file

- **Status**: Accepted (2026-11-24; per ADR-0074 §4.2's remaining-gap priority, `incbin` follows the TC-120 close-out)
- **Date**: 2026-11-24 (TC-121)
- **Impact**: `src/lang_asm.c`, `src/lang_asm.h`, `src/lang_run.c`, `src/preproc.c` (`%ifdirective` name table), `src/diag_codes.def`, `tests/compare_nasm/nasm_syntax_matrix.py`, `tests/unit/test_lang_asm.c` and docs.
- **Related**: ADR-0074 (NASM dialect and byte criterion), ADR-0054 (evidence levels), ADR-0078 (`%ifdirective` answers this implementation's capability), ADR-0073 (`times` semantics)

## 1. Background

`nasm_syntax_matrix`'s `incbin` is still `gap:`:

```asm
bits 16
incbin "payload.bin"
```

NASM 3.02 writes the file bytes verbatim into the current section; Tatum reports `AS121` (unsupported instruction). This is an ADR-0074 §4.2 registered unsupported item, and on roadmap P16 the priority gap after `incbin` is only `global sym` and 8/16-bit floats. `incbin` is the only means to embed firmware, bitmaps or font data, with no equivalent preprocessor substitute.

## 2. Measured facts

### 2.1 Evidence criteria

- Reference implementation: NASM version 3.02 compiled on Jun 28 2026 (`nasm-3.02-50-gfbdc88565` source tree); `nasm -f bin` read back byte by byte.
- Source: the `I_INCBIN` branch of `asm/assemble.c`, the formal parameters and `critical` evaluation in `asm/parser.c`, and `%imacro incbin 1-2+.nolist 0` in `macros/standard.mac` (expands to `%? %depend(%pathsearch(%1)),%2`).
- Also a local set of 18 probes (not part of the gates) covering boundaries, with results consistent with the NASM source.

### 2.2 Byte-level samples (`-f bin`, `payload.bin` = `00 01 … 0f`)

| Source | NASM 3.02 output |
| --- | --- |
| `incbin "payload.bin"` | `00 01 02 … 0f` (whole file) |
| `incbin "payload.bin", 1` | `01 02 … 0f` (skip the first byte) |
| `incbin "payload.bin", 1, 2` | `01 02` |
| `incbin "payload.bin", 0, 0` | empty |
| `incbin "payload.bin", 99` | empty (skip past EOF is not an error) |
| `incbin "payload.bin", 14, 99` | `0e 0f` (count clamped to the remaining length) |
| `X equ 2` + `incbin "payload.bin", X, X+1` | `02 03 04` (expressions evaluate) |
| `times 2 incbin "payload.bin", 1, 3` | `01 02 03 01 02 03` |
| `-I sub` + `incbin "inc.bin"` (file under `sub/`) | found and read (`%pathsearch` in the standard macro) |
| `incbin "nope.bin"` | error `unable to get length of file` |
| `incbin "payload.bin", -1, 2` | error `unable to seek on file` |
| `incbin "payload.bin", 1, -2` | error `out of memory!` (NASM's critical error) |
| `incbin` / `incbin 123` | error (macro argument count / `%pathsearch` needs a filename) |
| `incbin "payload.bin", "x"` | error `second parameter is non-numeric` |
| `incbin "payload.bin", 1, 2, 3` | error `more than three parameters` |

NASM marks skip/count as `critical`, requiring evaluation in the first pass (undefined symbols error immediately), unlike `db`'s lenient evaluation.

## 3. Decision

- **D1 Scope**: accept `incbin` only under `--syntax=nasm`; the default Tatum dialect still reports `AS121`; ADR-0074 D3's "not one word changes in the default dialect" boundary stands.
- **D2 Syntax**: 1–3 operands. The first must be a **string constant** (decoded as the filename, quotes and escapes per `decode_quoted()`, i.e. ADR-0069's triple-quote criterion); the second and third are **layout-time-evaluable** numeric expressions for skip and count. Missing arguments, non-string, non-numeric and more than three arguments all report the new code `AS250`.
- **D3 Numeric criteria**: skip/count evaluate as `int64_t`; negatives are rejected with the new code `AS251` (NASM's own negative skip fails the seek and negative count goes straight to OOM—both implementation accidents, not usable semantics). skip ≥ file length writes 0 bytes; an omitted count takes the remaining length, and a count larger than the remaining length is clamped. All clipping happens at **layout time**: the first pass only accumulates length, and only the second pass reads the file and writes bytes.
- **D4 File lookup**: open by the literal path first (process CWD), then try `-I` directories in order. Path resolution needs the include directories passed from `TatumOptions` to `LangAsmOptions` and then to `Asm`; this is a new assembler-side option and does not change the CLI.
- **D5 Relationship with `times` / `struc` / nobits**: `incbin` is not in `times_body_forbidden()`, and is dispatched repeatedly by the existing `asm_times()` (re-reading the file each repetition, matching NASM); inside a `struc` definition it is rejected with `AS247` (it would produce bytes); inside a nobits section it is rejected with `AS126`.
- **D6 `%ifdirective`**: add `incbin` to `ASM_DIR_NAMES[]`, making `%ifdirective incbin` go from 0 to 1 (a capability change, the same-source constraint of ADR-0078 D2).
- **D7 Diagnostics**: add `AS250` (syntax), `AS251` (negative/not layout-time-evaluable), `AS252` (open or read failure); `AS121` / `AS126` / `AS247` are reused. New codes only add, never change; `gen_diag_codes.py` regenerates the table.
- **D8 Known deviations**: Tatum's `incbin` reads the file at the assembly layer, bypassing the preprocessor's `%pathsearch`/`%depend`, so `-M` dependency output does **not** include the embedded file; relative paths resolve against the process CWD, not the source file directory. Both are registered as deviations, not disguised as NASM behavior.

## 4. Alternatives

- **A Implement a standard macro in the preprocessor**: copy NASM's `%imacro incbin`, relying on `%pathsearch` + `%depend` for the path and dependency. Rejected: Tatum's `--frontend=lang` consumes already-expanded text, so a macro approach would make `incbin` unusable for input fed straight to lang; file size/clipping still has to happen at the assembly layer, i.e. two implementations.
- **B Open it in both dialects**: changes the Tatum default dialect's language-visible behavior and overturns ADR-0074 D3's boundary; rejected.
- **C Read the file into an in-memory cache in the first pass**: saves one I/O, but the file may change between passes, and it makes `Asm` hold a large byte buffer, raising relaxation-round copy cost; rejected; each pass reads once per D3.
- **D Report negative skip/count the way NASM does**: NASM's negative skip is a seek failure and negative count is an `out of memory!` critical error, neither usable semantics; explicit rejection per D3 is better.

## 5. Negative consequences

- `LangAsmOptions` / `Asm` each gain two fields, lengthening the parameter lists of `asm_init()` and `relax_step()`; new fields must be explicitly initialized in `asm_init()` (the on-stack `Asm` is not memset—`equs` and `struc` both tripped here before).
- The file is read once per pass, and `times N incbin` reads N times; very large files repeat I/O across relaxations.
- The `-M` dependency list lacks embedded files (D8), so changing an embedded file does not trigger a rebuild.

## 6. Review triggers

- A real build accident where `-M` dependencies miss an `incbin` file → reopen D8 and inject `%depend` at the preprocessor layer.
- A later NASM version adds arguments beyond skip/count or changes the negative-number criterion → reopen D2/D3.
- The macro-matrix case for `%ifdirective incbin` shows `diff` → check whether D6's name table has drifted from the `asm_body()` dispatch chain again.

## 7. Risks and verification

- Matrix: `incbin` turns from `gap:` to `same`; add positive cases for skip, skip+count, count 0, skip out of range, count out of range, expressions, `times`, and negative cases (`nasm_err`) for missing arguments, non-string, non-numeric, four arguments and missing files.
- Unit tests: assert the above samples byte by byte; dialect isolation asserts the Tatum dialect still gives `AS121`.
- Regression: Debug/Release CTest, `tests/unit_tests.py`, `nasm_corpus_syntax`, `nasm_macro_matrix` and the seven documentation gates all green; diagnostic codes 480 → 483, coverage in sync.
