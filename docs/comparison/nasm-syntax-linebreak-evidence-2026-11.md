---
title: Evidence Report on Line-Continuation Handling and Remaining NASM Compatibility Gaps (2026-11-29)
doc_id: COMPARE-LB-NASM
version: 0.6
status: Archived
owner: funnyddq
last_reviewed: 2026-12-21
source_of_truth: false
---

# Evidence Report on Line-Continuation Handling and Remaining NASM Compatibility Gaps

> **This document is an evidence snapshot, not an authoritative source for behavior.** Where it conflicts with [`../syntax-v0.1.md`](../syntax-v0.1.md), [`../guide-user-manual.md`](../guide-user-manual.md) or [`../adr/0074-nasm-syntax-mode.md`](../adr/0074-nasm-syntax-mode.md), those win; regression numbers (case counts, matrix statistics, diagnostic code counts) always have their single source in [`../development-status.md`](../development-status.md), and this document records only the raw results of this measurement plus scope explanations, establishing no numbers of its own.
>
> Evidence timestamp: **2026-11-29T13:22:20+08:00**. Binary under test: `build/bin/Debug/tatum.exe` (same source as the Release tree); probe inputs live in `temp/line-cont-probe/` and do not enter CTest. NASM's role in this project is "per-instruction byte cross-check baseline", not a design standard (see [`../reference/sources.md`](../reference/sources.md) §1, S-02).

## 0. How to Read This Report

| Section | Content | Reader |
| --- | --- | --- |
| §1 | Division of labor and rules for newline/continuation across the two layers | Users |
| §2 | Raw evidence from this measurement (commands, exit codes, bytes, diagnostics) | Reviewers |
| §3 | Remaining `--syntax=nasm` gap list (real gaps separated from deliberate deviations) | Porters, maintainers |
| §4 | The layering inconsistency found (a manual example fails on the default front end) and the pending scope | Maintainers |
| §5 | How to reproduce | Reviewers |

## 1. The Two-Layer Newline and Continuation Mechanism

The project splits newline handling across two layers that are independent of each other, and `--frontend` decides whether both are traversed:

| Layer | Code location | Rule |
| --- | --- | --- |
| Preprocessor read-in layer (file source) | `read_logical_line_line()` / `read_logical_line_stream()` in `src/preproc.c` | If a physical line ends with `\` (which must be the last character on the line), the `\` is removed and the next physical line is **concatenated directly**; whitespace after the `\` means no continuation; trailing `\r\n` is stripped; when a block comment is left open, `src_next()` keeps taking lines and joins them with `\n` |
| lang lexer layer | `src/lang_lexer.c` (covered by `test_lang_lexer.c:254`) | A newline inside `()` / `[]` does not end the statement (single depth counter d); a newline inside `{}` still ends it; the `\` continuation character is **not recognized** and a backslash reports `LX004` |

Corollary: with the default `--frontend=asm` the preprocessor layer runs first, and `\` is already merged before reaching lang, so `mov eax, \` + `1` on the next line works; `--frontend=lang`, consuming source directly, reports `LX004` for the same text. `--syntax` and `--frontend` are orthogonal: `--syntax=nasm` does not change the continuation mechanism, and under either dialect `\ ` continuations are handled by the preprocessor layer. The wording in [`../guide-user-manual.md`](../guide-user-manual.md) §3.3 and [`../syntax-v0.1.md`](../syntax-v0.1.md) §2.3 refers to the **lexical rules of the lang dialect itself**, not to the behavior of the default `asm` pipeline — both descriptions hold on their own terms, but readers easily misread them as "the default cannot use `\` either". [`../keywords.md`](../keywords.md) §1.6's "whitespace after `\` means no continuation" is likewise preprocessor-layer scope and agrees with this measurement.

## 2. Measured Evidence

Input file and results (the CRLF from `-E` is shown as `|` in the table): `bits 32` + ` mov eax, \` + `1`.

| Command (input and `-o` omitted) | rc | Output bytes / expanded text | Diagnostics |
| --- | --- | --- | --- |
| Default (no arguments) | 0 | `b8 01 00 00 00` | — |
| `--syntax nasm` | 0 | `b8 01 00 00 00` | — |
| `--read-buffer 8` (ring-stream path) | 0 | `b8 01 00 00 00` | — |
| `--frontend preproc -E` | 0 | `bits 32 |  mov eax, 1 |` | — |

The same example fed directly through `--frontend lang` gives rc=1 and reports `cont.tasm:2:11: error[LX004]: unexpected character '\'`. Adding one space after the backslash (`mov eax, \ `) likewise gives rc=1 / `LX004` on the default front end.

Concatenation is **direct, with no space inserted**: written as `mov eax,\` + `1`, `-E` outputs ` mov eax,1` and the encoding is still `b8 01 00 00 00`; any whitespace before the continuation character must be supplied by the author.

Bracket across lines for comparison (`bits 32` + ` mov eax, (1 +` + `    2)`):

| Command | rc | Output / expanded text | Diagnostics |
| --- | --- | --- | --- |
| Default `--frontend=asm` | 1 | no output; `-E` keeps both physical lines | `cont.tasm:3:1: error[PA002]: expected expression` |
| `--frontend=lang` fed directly | 0 | `b8 03 00 00 00` | — |
| `asm` + backslash continuation `(1 + \` + ` 2)` | 0 | `b8 03 00 00 00`; `-E` merges to ` mov eax, (1 +  2)` | — |

The existing Golden `golden_continuation` (input `tests/golden/cases/continuation.tasm`, expected `tests/golden/expected/continuation.asm`) covers a `%define` parameter list spanning lines and `db 1 + \` spanning lines, and passes under the default configuration, consistent with this measurement.

## 3. Remaining `--syntax=nasm` Gap List

P16 is closed out: the standing criteria are `nasm_syntax_matrix.py` (117 cases: 95 same / 0 diff / **2 gap**), `nasm_macro_matrix.py` (186 cases: 183 same / **0 gap** / 3 nasm_err, where `nasm_err` means both sides reject), and `nasm_syntax_corpus.py` (corpus 71/71). `diff` is at zero.

### 3.1 The Two Still Registered as gap

| Matrix label | NASM behavior | Tatum behavior | Criterion source |
| --- | --- | --- | --- |
| `struc-nested` | allows nested `struc` | rejects with `AS246`; measurement shows NASM's `endstruc` drags the current space from the absolute segment back into the named section, making `outer_size` vary with the number of bytes already in `.text` — judged a by-product of the macro implementation rather than usable semantics, so not replicated | ADR-0074 §4.4 D8 item 2 |
| `brackets-seg-64-es` | in 64-bit mode still emits prefixes such as `[es:rbx]` (which hardware ignores) | rejects with `AS056`; long mode accepts only `fs:` / `gs:` | ADR-0031 D5; ADR-0074 §4.2 |

### 3.2 Deliberate Deviations (not "unimplemented" but intentionally different from NASM)

Mostly because copying NASM would produce bad objects or freeze defects; the ADR-0074 §4.2 table is authoritative row by row:

- `-O0` / `-O1` report `CL022`; `level >= 2` (including `-Ox`) is accepted with unchanged output (ADR-0091).
- `wrt ..gotpc` in narrow fields (`db` / `dw` / `mov r64`) reports `AS256`; NASM would write a 32-bit relocation into a 1/2/8-byte field and produce a bad object (ADR-0090 D6).
- `global sym:type` with `-f bin` reports `AS253` already at the declaration; undefined typed globals are rejected early (ADR-0086 D3 / ADR-0089 D6).
- ELF32 `dd sym+4 wrt ..sym` keeps the constant 4 (NASM drops it); ELF32 `..plt` locals and `sym+4`, and ELF32 `dq` with this family's modifiers, are registered as gaps (ADR-0092).
- `%pragma macho no_dead_strip` (always an error in NASM 3.02) and empty `%pragma macho` (crashes 3.02) are not implemented; `subsections_via_symbols` has landed and disables short-form jump optimization (ADR-0094 D5).
- `struc NAME base` does not exist (`AS244`); `struc` member names do not enter the symbol table and are carried by equ constants (section bytes are unaffected; symbol-table comparison will differ — ADR-0074 §4.4 D8 items 1 and 3).
- `incbin` supports 1–3 arguments, but the `-M` dependency list does not include the embedded file (ADR-0085).
- Under COFF, symbol bind/visibility and cross-format words still report `AS255`; a symbol allows only one special word, and a differing word reports `AS257` (ADR-0093).

### 3.3 Architectural Capability the Dialect Switch Does Not Cover

`--syntax` switches only the lexer/dialect and does not add architectural capability: instruction coverage is the common x86 subset versus NASM's full set, optimization is only form-level short-encoding selection + branch relaxation, and output formats and ecosystem compatibility follow the Non-goal in [`../charter.md`](../charter.md). None of this is gained by a dialect argument; for the criteria, see [`nasm-comparison.md`](./nasm-comparison.md) §3, §5 (architecture comparison snapshot).

## 4. The Layering Inconsistency Found and the Pending Scope

The example in [`../guide-user-manual.md`](../guide-user-manual.md) §3.3, `dw (1 +` newline `    2)` (output `03 00`), **does not hold** under the default `--frontend=asm`: this measurement reports `PA002` (see §2). The reason: "a newline inside `()` does not end the statement" is a lang lexer-layer rule, whereas the default pipeline goes through the preprocessor layer's `read_logical_line()` first, which maintains no bracket depth and splits output by physical line, so the lang layer receives two independent logical lines. The example holds only when fed directly with `--frontend=lang`.

**No code, manual or task card was changed this time.** Per [`../../AGENTS.md`](../../AGENTS.md) §5 grading and §2.1: this is a language-visible problem at the behavior level, so if it is to be fixed, an ADR + task card must come first and implementation may begin only after the card reaches `status: Confirmed`; if it is not to be fixed, the §3.3 example should be rewritten to state `--frontend=lang` explicitly and the corresponding gates updated in sync. Neither direction was chosen during this evidence run.

## 5. How to Reproduce

From the repository root, with the Debug-tree binary; probe files are written to `temp/line-cont-probe/`:

```bash
# Continuation (default / nasm dialect / stream mode — same bytes on all three paths)
tatum.exe --no-config -o out.bin cont.tasm
tatum.exe --no-config --syntax nasm -o out2.bin cont.tasm
tatum.exe --no-config --read-buffer 8 -o out3.bin cont.tasm

# Inspect the merged logical line
tatum.exe --no-config --frontend preproc -E cont.tasm

# lang fed directly, versus brackets across lines
tatum.exe --no-config --frontend lang -o out4.bin cont.tasm
tatum.exe --no-config -o paren.bin paren-direct.tasm
tatum.exe --no-config --frontend lang -o paren2.bin paren-direct.tasm
```

Standing criterion scripts (not re-run by this report; numbers come from `development-status.md`): `tests/compare_nasm/nasm_syntax_matrix.py`, `tests/compare_nasm/nasm_macro_matrix.py`, `tests/compare_nasm/nasm_syntax_corpus.py`.
