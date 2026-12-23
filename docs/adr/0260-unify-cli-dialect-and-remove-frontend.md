---
title: "Unify CLI around --syntax dialects and remove --frontend and -a/--assemble (L2)"
adr_id: ADR-0260
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-23
category: decision
source_of_truth: false
---

# ADR-0260 Unify CLI around `--syntax` dialects and remove `--frontend` and `-a`/`--assemble` (L2)

- **Status**: Accepted (2026-12-23)
- **Date**: 2026-12-23
- **Scope**: CLI contract (INV-07), public C API (`include/tatum/tatum.h`), dialect/macro isolation, native `-D` and `-E` support, `asm86` preprocessor alignment, diagnostics, test harnesses, and frontend documentation (`docs/design-frontends.md`, `docs/keywords.md`, `docs/macro-system.md`).
- **Supersedes**: ADR-0006 (two frontends in one binary), ADR-0071 (`--frontend=asm` / `-a` pipeline flag), ADR-0072 (default frontend selection).
- **Related**: ADR-0074 (`--syntax=nasm`), ADR-0162 (`--syntax=asm86`), ADR-0217 (`--syntax=masm`), ADR-0231 (MASM preprocessor), ADR-0241 (`#include`/`#import`/`-M`), ADR-0243 (operand parameter categories), ADR-0244 (`#ident` deferred), ADR-0258 (`design-frontends.md`), ADR-0259 (`.asm`/`.ttm` extensions and `CL025`).

## 1. Background and problem

Tatum currently exposes two overlapping CLI axes:

- `--frontend <preproc|lang|asm>` (plus alias `-a`/`--assemble` and `-E`/`--preprocess`), defaulting to `lang`.
- `--syntax <tatum|nasm|asm86|masm>`, defaulting to `tatum`.

This 3 × 4 matrix grew organically from the repository's history (a `%` preprocessor first, then the native `#` language frontend, then an in-memory pipeline, then dialect switches), and now creates five user-facing problems:

1. **Broken defaults for compatibility dialects**: After the CLI default switched from `asm` to `lang` (2026-12-18), `tatum --syntax=nasm a.asm` no longer runs the `%` preprocessor (failing with `AS165` on `%define`/`%macro`), and `tatum --syntax=masm a.asm` no longer runs the MASM preprocessor (failing with `AS282` on `MACRO`/`REPT`/`IF`). Users must remember to pass `-a` alongside `--syntax=nasm|masm`.
2. **Macro-system confusion (`%macro` vs `#macro`)**: Tatum has two intentionally distinct macro architectures — text-level compatibility preprocessors (`%` for NASM 3.02; MASM `MACRO`/`IF`/`REPT`) and `#`-prefixed hygienic AST/statement metaprogramming (for native `tatum`). Because macro selection is not bound to `--syntax`, users encounter `%macro` in docs while the default mode rejects it, and `--frontend=asm` allows mixing `%macro` and `#macro` in the same source file.
3. **Opaque `lang` naming**: `--frontend=lang` vs `--frontend=asm` mixes two unrelated concepts (pipeline stop point vs which macro language runs). For users, `lang` is an unintuitive name that overlaps conceptually with `--syntax=tatum`.
4. **Gaps in native `tatum` usability**: Without `-a`, native `tatum` currently ignores CLI `-D NAME[=VAL]` defines (`src/lang_*.c` never reads `opt->defines`), and `-E` cannot dump `#`-expanded assembly text for native `tatum` sources.
5. **Documentation and default drift**: `TatumOptions.frontend` defaults to `TATUM_FRONTEND_PREPROC` (0) in the C API while the CLI defaults to `lang`. Meanwhile, `docs/design-frontends.md` §1/§2 still describes `lang` as sharing `%` macros and `--syntax=nasm` as including macro expansion, contradicting `docs/macro-system.md` §1 and the implementation.

Since tatum has not yet cut its first public release tag (`0.1.0`), this is the lowest-cost window to simplify the CLI and library contract before downstream scripts lock onto `--frontend`.

## 2. Decision

Retire `--frontend`, `-a`/`--assemble`, and the user-facing `lang` frontend concept. Keep `--syntax` as the single selector for both assembly dialect and macro/expansion pipeline, make all four dialects symmetric with respect to `-E` and `-M`, and wire `-D` into native `tatum`.

### D1 Remove `--frontend` and `-a`/`--assemble` outright

- Remove `--frontend`, `-a`, and `--assemble` from `src/cli_args.c` and `src/cli_run.c`.
- Passing any of them fails as an unrecognized option (`CL002`, exit code 2). No compatibility alias or deprecation shim is kept.
- Retire `preproc` / `lang` / `asm` as user-facing mode names in `--help`, diagnostics, and user documentation.

### D2 Bind macro system and pipeline symmetrically to `--syntax`

Each `--syntax` value uniquely determines both the assembly dialect and its macro/expansion stage:

| `--syntax` | Intended source | Active macro / expansion stage | Default pipeline | `-E` output | `-M` dependencies |
| --- | --- | --- | --- | --- | --- |
| `tatum` (default) | Native tatum (`.ttm`) | Hygienic `#` expansion (`#macro`, `#const`, `#var`, `#if`, `#for`, `#while`, `#include`, `#import`) | `#` expand → assemble | Expanded pure-assembly text | `#include` / `#import` |
| `nasm` | NASM 3.02 compatible (`.asm`) | NASM `%` text preprocessor (`%define`, `%macro`, `%rep`, `%include`, ...) | `%` preproc → assemble in memory | `%`-expanded text | `%include` |
| `masm` | MASM compatible (`.asm`) | MASM text preprocessor (`MACRO`, `REPT`, `IF`, `INCLUDE`, ...) | MASM preproc → assemble in memory | MASM-expanded text | `INCLUDE` |
| `asm86` | IBM PC 5150 BIOS / ASM86 (`.asm`) | MASM text preprocessor (`pp_set_masm` enabled for both `masm` and `asm86`) | MASM preproc → assemble in memory | MASM-expanded text | `INCLUDE` |

**Strict macro isolation**:

- Under `--syntax=tatum`, `%`-prefixed directives (`%define`, `%macro`, `%include`, etc., except `%line` position markers when applicable) are rejected with `AS165`, updated to guide the user toward native `#` directives or `--syntax=nasm`.
- Under `--syntax=nasm`, `--syntax=masm`, and `--syntax=asm86`, tatum-native `#` meta-directives (`#macro`, `#const`, `#var`, `#if`, `#for`, `#while`, `#include`, `#import`, etc.) are disabled in the lexer (`meta_enabled = 0` gates the `LANG_TOK_META` emission; `meta_prefix` remains the meta-statement character selector and is untouched; note `#` remains a valid identifier character in NASM per ADR-0074). Using a `#` directive under a non-`tatum` dialect must not silently execute native metaprogramming.
- Under `--syntax=asm86`, enabling the MASM text preprocessor (`src/preproc.c`: `syntax == TATUM_SYNTAX_MASM || syntax == TATUM_SYNTAX_ASM86`) **must preserve byte-for-byte identity** on the IBM PC 5150 BIOS ROM regression tests (`--compat=asm86`, `--compat=asm86-v2`, `--rom-*`). Existing `asm86` negative tests that asserted `MACRO`/`IF`/`INCLUDE` rejection are updated to reflect shared MASM preprocessing.
- The `.ttm` + `--syntax=nasm|masm` warning (`CL025`, ADR-0259) remains in effect.

### D3 Native `tatum` `-D` defines and `-E` hygienic expansion output

- **`-D NAME` / `-D NAME=VAL` under `--syntax=tatum`**:
  - Before executing the top-level module in `lang_exec`, inject each CLI/library define (`opt->defines[0..n_defines-1]`) into the top-level scope as a `#const` binding.
  - `-D NAME` (no `=`) binds `NAME = 1` (int64), matching standard C/NASM conventions and enabling `#if (defined(NAME))` and `#if (NAME)`.
  - `-D NAME=VAL` parses `VAL` as an integer constant using tatum integer literal syntax (decimal, `0x`/`0b`/`0o`, optional leading `-`/`+`). Invalid identifier names or non-integer values report a clear diagnostic (`CL001` / `EX` error, non-zero exit) rather than being silently ignored.
  - Repeated `-D` for the same name follows last-wins CLI semantics (consistent with `preproc`).
- **`-E` / `--preprocess` under `--syntax=tatum`**:
  - Runs the native hygienic `#` expansion stage (`lang_lex` → `lang_parse` → `lang_exec`) and renders the resulting `LangIr` statement list as expanded pure-assembly text (reusing the existing `LangIr` text renderer used by `--emit-asm`), writing to stdout unless `-o` is given.
  - Because `#macro`, `#for`, `#while`, `#if`, `#include`, and `#import` are all resolved before `LangIr` emission, the output is self-contained assembly text with no remaining `#` directives, giving native `tatum` the same inspection workflow as `nasm -E` / `gcc -E`.
  - `--emit-asm` remains supported as an explicit IR diagnostic dump so existing tooling/tests continue to work cleanly.

### D4 Stage and action flags (`-E`, `--no-preprocess`, `-M`, `--emit-doc`, `-l`)

- **Default (no stage flag)**: assemble to artifact (`.bin` / `.o` / `.obj`), preserving derived output naming (ADR-0072 D2) and `CL021` on stdin without `-o`.
- **`-E`, `--preprocess`**: stop after the dialect's macro/expansion stage and write expanded text (stdout unless `-o`).
  - Valid for **all four** `--syntax` dialects (`tatum`, `nasm`, `masm`, `asm86`).
  - Mutually exclusive (`CL006`) with `--no-preprocess`, `--emit-asm`, `--dump-tokens`, `--emit-doc`, `-g`, `-f <non-bin>`, and `-M`.
- **`--no-preprocess`**: skip the text preprocessing stage and assemble already-expanded input directly (for two-stage flows such as `tatum --syntax=nasm -E --line-markers a.asm -o a.pp && tatum --syntax=nasm --no-preprocess -l a.lst a.pp`).
  - Valid for text-preprocessed dialects (`nasm`, `masm`, `asm86`).
  - Rejected with `CL007` for `--syntax=tatum` (no separate text preprocessor stage to skip) and `CL006` when combined with `-E` or `-M`.
- **`-M`, `--dependencies`**: emit deduplicated Make dependency rules instead of assembling.
  - Valid for **all four** `--syntax` dialects (`tatum`: `#include`/`#import`; `nasm`: `%include`; `masm`/`asm86`: `INCLUDE`).
  - Mutually exclusive (`CL006`) with `-E`, `--no-preprocess`, `--emit-asm`, `--dump-tokens`, `--emit-doc`, `-l`, `-g`, and `-f <non-bin>`.
- **`--emit-doc <html|markdown|json>`**: valid only under `--syntax=tatum` (replaces the former `--frontend=lang` check; rejected with `CL007` under `nasm`/`masm`/`asm86`).
- **`-l`, `--list <file>`**: emits a preprocessor listing when `-E` is active on a text-preprocessed dialect (`nasm`/`masm`/`asm86`), and an assembly listing otherwise (with `-E` under `tatum`, `-l` is mutually exclusive `CL006` just like `--emit-asm`).

### D5 Public C API (`include/tatum/tatum.h`)

Replace `TatumOptions.frontend` and the `TATUM_FRONTEND_*` macros with an explicit execution-mode enum whose zero value is the default assembling mode:

```c
/* Execution mode (TatumOptions.mode, ADR-0260).
 * Expansion/preprocessing pipeline is selected by syntax:
 *   syntax = TATUM               -> hygienic '#' expansion then assemble
 *   syntax = NASM | MASM | ASM86 -> text preprocess then assemble in memory */
#define TATUM_MODE_ASSEMBLE 0            /* default: assemble to artifact */
#define TATUM_MODE_PREPROCESS 1          /* -E: stop after macro/expansion stage */
#define TATUM_MODE_ASSEMBLE_NO_PREPROC 2 /* --no-preprocess: assemble pre-expanded input (nasm/masm/asm86) */
```

- Remove `TATUM_FRONTEND_PREPROC`, `TATUM_FRONTEND_LANG`, `TATUM_FRONTEND_ASM`, and `TatumOptions.frontend`.
- Add `int mode;` to `TatumOptions`. A zero-initialized `TatumOptions` (`mode = 0`, `syntax = 0`) now means "assemble native tatum source", unifying the library default with the CLI default.
- Dispatch in `src/preproc.c` (`tatum_run_file` / `tatum_run_stream`):
  - `syntax == TATUM_SYNTAX_TATUM`:
    - `TATUM_MODE_PREPROCESS` → `lang_run_stream()` with expanded-text output (same IR rendering path as `emit_asm`)
    - `TATUM_MODE_ASSEMBLE` → `lang_run_stream()`
  - `syntax == TATUM_SYNTAX_NASM | TATUM_SYNTAX_MASM | TATUM_SYNTAX_ASM86`:
    - `TATUM_MODE_PREPROCESS` → `run_stream()` (with `pp_set_masm` enabled for `MASM` and `ASM86`)
    - `TATUM_MODE_ASSEMBLE` → `run_pipeline()` (in-memory `run_stream_into` → `lang_run_text`)
    - `TATUM_MODE_ASSEMBLE_NO_PREPROC` → `lang_run_stream()`
- **Internal naming boundary**: internal C source filenames (`src/lang_*.c`, `src/lang_*.h`) and internal functions (`lang_run_stream`, `lang_lex`, `lang_parse`, etc.) are **not** renamed by this ADR. Retiring `lang` applies to the CLI, public C API (`include/tatum/tatum.h`), diagnostic text, and user-facing documentation; internal module refactoring may happen separately as L1 work if ever desired.

### D6 Diagnostic updates

- Update `CL006` / `CL007` messages in `src/cli_run.c` that currently mention `--frontend=lang`, `--frontend=asm`, or `--assemble` to reference assembling mode, `--syntax=<...>`, `-E`, or `--no-preprocess`.
- Update `AS165` (when `%`-prefixed directives appear under `--syntax=tatum`) to suggest native `#` directives or `--syntax=nasm`.
- When `#` meta-directives are disabled under `nasm`/`masm`/`asm86`, ensure clean diagnostics (no crash, no silent execution of `#macro`).

### D7 Documentation sync & test suite migration

Once this ADR is `Accepted`, update the following in the same implementation batch:

- **Controlled docs** (plus `docs/zh-Hans/` mirrors where applicable):
  - `docs/design-frontends.md`: rewrite §1 around the dialect-driven pipeline (`--syntax` + `TatumOptions.mode`), removing the three-frontend table and fixing the stale `lang` / `%` prose.
  - `docs/keywords.md` §7: remove `--frontend`, `-a`/`--assemble`; document `--no-preprocess`, native `-D`/`-E`, and updated `-M`/`--emit-doc` rules.
  - `docs/macro-system.md` §1: clarify `%` macros (`--syntax=nasm`), MASM macros (`--syntax=masm|asm86`), and hygienic `#` expansion (`--syntax=tatum`).
  - `docs/high-level-design.md`, `docs/guide-user-manual.md`, `docs/requirements.md`, `docs/traceability.md`: replace `--frontend` / `-a` references and add a concise `#macro` vs `%macro` vs MASM `MACRO` comparison table in the user manual.
  - Mark `ADR-0006`, `ADR-0071`, and `ADR-0072` as `Superseded` by `ADR-0260`.
- **Tests**:
  - `tests/golden/run_case.cmake` and `tests/unit_tests.py`:
    - Replace injected `-E` for `%` preprocessor tests with `--syntax=nasm -E` (or `--syntax=masm -E` for MASM preprocessor cases).
    - Replace `--frontend=asm` / `-a` / `--assemble` with `--syntax=nasm` (or `--syntax=masm`).
    - Drop `--frontend=lang` from native `tatum` test invocations (now the default); for pre-expanded `.pp` assembly tests under `nasm`/`masm`/`asm86`, pass `--no-preprocess`.
  - Update `tests/test-cases.cmake` and regenerate `docs/test-cases.md` (`gen_test_docs.py --check`).
  - Add CLI & integration tests covering:
    1. `--frontend=...`, `-a`, and `--assemble` fail with `CL002` (exit code 2).
    2. `tatum --syntax=nasm` expands `%macro` / `%define` and assembles in one step without extra flags.
    3. `tatum --syntax=masm` and `tatum --syntax=asm86` run the MASM preprocessor and assemble in one step; IBM PC 5150 BIOS ROM output remains byte-identical.
    4. `tatum -DDEBUG=1 -DFLAG main.ttm` exposes `DEBUG` (`1`) and `FLAG` (`1`) as top-level `#const` in native `tatum`.
    5. `tatum -E main.ttm` emits expanded pure-assembly text without `#` directives.
    6. `tatum --syntax=nasm --no-preprocess` assembles pre-expanded `.pp` input with `%line` markers; `tatum --no-preprocess` (default `tatum`) fails with `CL007`.
    7. `#macro` under `--syntax=nasm|masm|asm86` does not execute as a tatum directive; `%macro` under `--syntax=tatum` reports `AS165` with actionable guidance.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Keep `--frontend` and `-a`/`--assemble` as deprecated aliases | Preserves the confusing mental model, duplicates option-validation branches in `cli_run.c`, and keeps `lang`/`asm` alive in code and help text. Since tatum is still pre-release (`0.1.0`, no public tags), a clean break is cheaper now than carrying permanent CLI debt. |
| Rename `--syntax` to `--dialect` | While `dialect` is slightly more accurate, `--syntax` is already established across docs, tests, and user memory; keeping `--syntax` avoids unnecessary churn while still eliminating the two-axis conflict. |
| Build a separate hygienic text preprocessor before `lang_parser` | Duplicates lexing, scoping, module closures, and source-mapping already implemented in `lang_exec`, creating a third macro system. Strengthening `#` expansion (starting with `-D` and `-E`, and future `#ident` per ADR-0244) achieves hygiene cleanly with one native macro system. |
| Unify `%macro` and `#macro` into a single macro language | `%macro` must preserve NASM 3.02 token-pasting, lazy expansion, and unscoped text semantics for byte-identical compatibility; `#macro` provides lexically scoped AST metaprogramming and module imports. Merging them compromises both goals. |
| Exclude `asm86` from MASM preprocessing | Leaves `asm86` as the sole dialect without `-E`/`-M`/`--no-preprocess` symmetry, even though it already shares the MASM lexer/expression/segment core (ADR-0217) and targets IBM PC BIOS sources. |
| Auto-select `--syntax` from file extension (`.ttm` vs `.asm`) | Rejected by ADR-0259: implicit magic overrides explicit intent and breaks stdin (`-`) and non-standard extensions. Explicit `--syntax` with `CL025` warning for `.ttm` mismatches is clearer. |

## 4. Consequences

### Positive

- **Single symmetric mental model**: users choose one `--syntax` dialect (`tatum`, `nasm`, `masm`, or `asm86`); every dialect has exactly one macro/expansion system and supports both `-E` and `-M`.
- **No more `-a` trap**: `tatum --syntax=nasm a.asm`, `tatum --syntax=masm a.asm`, and `tatum --syntax=asm86 a.asm` work out of the box.
- **Native `tatum` is self-sufficient**: `-D` build flags and `-E` expansion inspection work natively without falling back to the `%` preprocessor.
- **Retires the awkward `lang` name** from the CLI, public C API, diagnostics, and user docs.
- **Library and CLI defaults match**: zero-initialized `TatumOptions` assembles native tatum source just like `tatum file.ttm`.

### Negative / Migration cost

- **Breaking CLI & C API change**: existing invocations using `--frontend`, `-a`/`--assemble`, or `tatum -E` for NASM `%` macros without `--syntax=nasm` must be updated:

| Previous command | New command |
| --- | --- |
| `tatum a.ttm` / `tatum --frontend=lang a.ttm` | `tatum a.ttm` |
| `tatum -a --syntax=nasm a.asm` | `tatum --syntax=nasm a.asm` |
| `tatum -a --syntax=masm a.asm` | `tatum --syntax=masm a.asm` |
| `tatum --syntax=asm86 pcbios.asm` | `tatum --syntax=asm86 pcbios.asm` (now also supports MASM macros/`-E`/`-M`) |
| `tatum -E a.asm` (NASM `%` preproc) | `tatum --syntax=nasm -E a.asm` |
| `tatum --emit-asm a.ttm` | `tatum -E a.ttm` (or `--emit-asm` for normalized IR dump) |
| `tatum --syntax=nasm --frontend=lang a.pp` | `tatum --syntax=nasm --no-preprocess a.pp` |
| `tatum -M a.asm` (NASM `%include`) | `tatum --syntax=nasm -M a.asm` |
| `tatum -M a.ttm` (tatum `#include`/`#import`) | `tatum -M a.ttm` |

- **One-time test migration**: ~170 test invocations across `tests/golden/run_case.cmake`, `tests/unit_tests.py`, and `tests/test-cases.cmake` require mechanical updates.

## 5. Review triggers

Re-evaluate this decision if:

- Native `tatum` requires hygienic identifier synthesis (`#ident(...)`) or compile-time string operations — handle those in a dedicated follow-up ADR (reopening ADR-0244 Appendix A) without altering the CLI contract established here.
- A future major refactor decides to rename internal `src/lang_*.c` files for code-level consistency.
- `--emit-asm` becomes fully redundant with `tatum -E` and can be retired in a later release.

## 6. Basis & Implementation Checklist

Code and test touchpoints verified against HEAD:

1. **Public API**: `include/tatum/tatum.h` (`TATUM_FRONTEND_*` → `TATUM_MODE_*`, `TatumOptions.frontend` → `TatumOptions.mode`).
2. **CLI parsing & dispatch**: `src/cli_args.c` (remove `--frontend`, `-a`, `--assemble`; add `--no-preprocess`; update `usage()`), `src/cli_internal.h`, `src/cli_run.c` (rewrite normalization/validation for D2–D6).
3. **Core dispatch & dialect isolation**:
   - `src/preproc.c`: dispatch on `opt->mode` and `opt->syntax`; enable `pp_set_masm` for both `TATUM_SYNTAX_MASM` and `TATUM_SYNTAX_ASM86`.
   - `src/lang_exec.c` / `src/lang_run.c`: inject `opt->defines` as top-level `#const` bindings in native `tatum`; wire `TATUM_MODE_PREPROCESS` under `TATUM_SYNTAX_TATUM` to emit expanded assembly text.
   - `src/lang_lexer.c` / `src/lang_run.c` / `src/lang_exec.c`: disable `#` meta-directives when `syntax != TATUM_SYNTAX_TATUM`.
   - `src/lang_asm_directive.c`: update `AS165` wording to point to `#` directives or `--syntax=nasm`.
4. **Tests**: `tests/golden/run_case.cmake`, `tests/unit_tests.py`, `tests/test-cases.cmake` (+ regenerated `docs/test-cases.md`), C unit tests referencing `TATUM_FRONTEND_*` or `opt.frontend`, plus IBM PC 5150 BIOS byte-identity verification.
5. **Docs**: `docs/design-frontends.md`, `docs/keywords.md`, `docs/macro-system.md`, `docs/high-level-design.md`, `docs/guide-user-manual.md`, `docs/requirements.md`, `docs/traceability.md`, `docs/adr/README.md`, and supersession headers on ADR-0006 / ADR-0071 / ADR-0072.
