---
title: "Default frontend switched to the assembly pipeline: one command produces the artifact"
adr_id: ADR-0072
version: 0.7
status: Superseded
owner: funnyddq
last_reviewed: 2026-12-21
source_of_truth: true
---

# ADR-0072 Default frontend switched to the assembly pipeline: one command produces the artifact

- **Status**: **Superseded** (2026-12-18; the default frontend was flipped from `asm` to `lang` by the direct CLI change `feat(cli): make lang the default frontend (was asm)`, commit `3eb3ac66`, so D1 "default = `asm`" and the derivation/migration clauses that depend on it no longer describe the default. The change was made without a new ADR; the current default contract is documented in [`keywords.md`](../keywords.md) §7 and [`syntax-v0.1.md`](../syntax-v0.1.md) §9.5.)
- **Superseded by**: the 2026-12-18 direct change (default frontend = `lang`), see `keywords.md` §7 and `syntax-v0.1.md` §9.5
- **Date**: 2026-11-22
- **Impact**: `src/cli.c` (default value, `-M` normalization, product-name derivation, help text), `src/diag_codes.def` (new code `CL021`), `docs/diagnostics.md` (generated), `docs/keywords.md` §7, `docs/syntax-v0.1.md` §9.5, `docs/requirements.md` (FR-101), `docs/traceability.md`, `docs/guide-user-manual.md`, `tests/golden/run_case.cmake`, `tests/unit_tests.py`
- **Related**: ADR-0071 (this supersedes its D2), ADR-0070 (the two listing kinds of `-l`), ADR-0071 D5 (`-E`), ADR-0039 (no cascade between layers), ADR-0006 (two frontends, one binary)

## 1. Background

When ADR-0071 was closed, "the default frontend does not move" was written as a hard constraint (D2), on the grounds of "changing the semantics of all existing command lines at once". The user's feedback after testing the next day was:

> `tatum a.tasm` now outputs the macro-expansion result directly, different from before.

First check "whether it was broken". Compare the binary built before TC-103 (`build-clang/bin/Release/ tatum.exe`, 2026-11-22 02:15) with the HEAD binary byte by byte on the same input:

```
$ tatum a.tasm            # three inputs: single macro, with comments and %rep, no macro
mov eax, 42               # both output identical (od -c byte-identical)
```

`git log` also confirms: `TATUM_FRONTEND_PREPROC` took its place as the default in 468e435 (the commit that introduced `--frontend`) and has not moved since; before that the tool had only the preprocess stage, and `tatum a.tasm` likewise spat expanded text to stdout. **There is no behavior regression**.

So the disagreement is not in the implementation but in **the default value itself**: ADR-0071 D2 treated "do not change semantics" as an immovable constraint, but what the user wants is precisely "no option means emit an artifact". D2 was the trade-off of the time, not a criterion; this ADR overturns it per the user's preference and writes the cost out explicitly.

## 2. Decision

### D1 Default frontend = `asm`: one command covers preproc → lang

`tatum a.tasm` equals `tatum --assemble a.tasm`: expand macros first, then assemble. The three values (`preproc` / `lang` / `asm`) and their explicit entries are all kept—`--frontend=preproc`, `--frontend=lang`, and `-a/--assemble` can still be written, and `-a` becomes an "intent spelled out" equivalent spelling because it is already the default.

`-E/--preprocess` is upgraded from "an alias of the default behavior" to the **sole** entry point that emits only expanded text. This is not a new capability but a change of ownership: the macro-expansion result must now be requested by name.

### D2 Without `-o`, derive the product name from the input name

The product lands in the **current working directory**, named = the input file's basename with the last extension stripped + a format-based suffix:

| `-f` | Suffix | Example |
| --- | --- | --- |
| `bin` (default) | `.bin` | `a.tasm` → `a.bin` |
| `elf32` / `elf64` | `.o` | `sub/a.tasm` → `./a.o` |
| `macho32` / `macho64` | `.o` | same as above |
| `win32` / `win64` | `.obj` | `sub/a.tasm` → `./a.obj` |

Putting it in the cwd rather than the input's directory keeps the "input path" and "product path" independent: `tatum sub/a.tasm` will not write into `sub/`, and a read-only mounted source tree will not gain files from a single compile. This is also the default behavior of gcc / NASM.

A derived name equal to the input (`tatum a.bin` with `-f bin`) goes through the existing `CL010` "input and output are the same file" rejection, so the source file is not overwritten.

### D3 Three classes of exceptions are not derived

| Case | Product destination | Reason |
| --- | --- | --- |
| `-E` (expand only) | still writes stdout | the default shape of the macro-expansion result is readable text, not a file |
| `--emit-asm` / `--dump-tokens` | still writes stdout | these two options mean "replace assembly" and produce no artifact themselves |
| `--disasm` / `--show-config` | not involved | the disassembly entry is frontend-independent, and config printing exits early |

Standard input (`tatum -` or a pipe) cannot derive a name: add `CL021`, rc=2, telling the user to use `-o`. `-o -` is still "explicitly want stdout" and remains valid for that case (binary straight into the pipe).

### D4 `-M` implies `preproc`

`-M` (dependency rules) belongs only to the preprocess stage. After the default changes to `asm`, ignoring it would make `tatum -M a.tasm` hit "`--dependencies` and `--assemble` are mutually exclusive" and error out—breaking a working usage. Therefore: **when the frontend is not explicitly specified, `-M` falls the frontend back to `preproc`**; explicit `-a` / `--frontend=asm|lang` together with `-M` is still rejected per `CL007` (they are genuinely contradictory).

### D5 `-l` changes along with the default

The content of `-l` is determined by the **actually executed frontend** (ADR-0070 D1 unchanged):

```
tatum a.tasm -l a.lst              # assembly listing: address + bytes + symbols + xref
tatum -E a.tasm -l a.lst           # preprocessor listing: line number + expanded statement + macro chain
```

`-l -` (listing to stdout) no longer conflicts with the product under derived output—this is exactly the "get the assembly listing in one command" the user wanted last round. `-E -l -` still competes with the expanded text for stdout and keeps `CL010`.

### D6 Breakage and migration

This is an intentional breaking change. Only calls that "give no `-o` and expect text" are affected:

| Old command | Old result | New result | Migration |
| --- | --- | --- | --- |
| `tatum a.tasm` | expanded text → stdout | `a.bin` | `tatum -E a.tasm` |
| `tatum a.tasm -o a.pp` | expanded text → `a.pp` | binary → `a.pp` | `tatum -E a.tasm -o a.pp` |
| `tatum a.tasm -l a.lst` | preprocessor listing | assembly listing | `tatum -E a.tasm -l a.lst` |

Calls that pass `-o` and want a product are unaffected (they should have added `--frontend=asm` anyway; now it is unnecessary).

### D7 Test basis: cases expecting text must name preproc explicitly

The direct consequence of this ADR is that "tests implicitly depending on the default frontend" can no longer hide:

- `tests/golden/run_case.cmake`: when ARGS contains none of `--frontend` / `-a` / `--assemble` / `-E` / `--preprocess` / `--emit-asm` / `--dump-tokens` / `--disasm`, inject `--frontend=preproc` uniformly—this test suite compares preprocess text. (Since 2026-11-22 the implementation injects the short form `-E`, which is synonymous; the criterion is unchanged. The reason for the short form is that the test report should show "the command actually executed", and the short form matches what a person types.)
- `tests/unit_tests.py`: `run_tatum()` likewise injects `-E` (it is the helper that "compares expanded text via stdin"). Cases that test the real default spawn the process themselves, bypassing the helper.
- New cases pin the new default: derived name and bytes, `-E` still emits text, `-M` still emits rules, standard input without `-o` reports `CL021`, default `-l` is the assembly listing.

## 3. Consequences

### Positive

- The behavior of `tatum a.tasm` matches assemblers like NASM: no option means emit an artifact, and `-o` just changes the landing spot. The `-a` added last round becomes a redundant but harmless explicit spelling.
- "Macro-expansion result" and "assembly artifact" each get a unique entry: `-E` and the default. The ADR-0071 D6 ambiguity of "the same `-o` sometimes text, sometimes binary" disappears.
- The two things wanted last round (macro-expansion text, assembly listing) are both reachable in one go on the default command: `-E` and `-l`.

### Negative / cost

- **Breaks existing scripts**: usages like `tatum a.tasm > a.pp` silently become "wrote a.bin, stdout empty". Mitigation: put `-E` in a prominent place in `--help` and the manual; the migration table of this ADR goes into `development-log` and the user manual.
- **Implicit disk writing**: a command that only reads input creates a file in the cwd. Mitigation: the name is uniquely determined by a rule (not a timestamp, not an increment), `-o` can override, and the input itself is not overwritten (`CL010`).
- **Derivation rules need maintenance**: a new object format must also add the suffix mapping, or it falls into `.bin`. Mitigation: the mapping lives in one place, `format_suffix()`, with unknown formats explicitly falling back and named in the ADR.
- **Test surface**: about 95 golden cases and all preprocess unit tests go from "relying on the default" to "relying on the explicit", which each of the two harnesses handles with one injection, without changing case content.

### Rejected alternatives

- **Default `asm` but still write stdout when `-o` is absent**: smears a screen of binary in the terminal, and the pipe usage duplicates `-o -`; what `tatum a.tasm` actually does becomes invisible. The user explicitly wants "emit an artifact".
- **Keep the `preproc` default and add a `--build`-style switch**: the user wants "assemble without writing an option"; adding a switch is solving nothing (the old path of ADR-0071 D2).
- **Derive in the input's directory**: a read-only source tree would be written; products scatter across directories in multi-directory projects, and it disagrees with Makefile `$@`.
- **Use `.out` / no format distinction for the derived name**: still calling it `.bin` under `-f elf64` misleads downstream linkers.

## 4. Verification

| Case | Expectation |
| --- | --- |
| `tatum a.tasm` (in cwd) | produces `a.bin`, bytes same as `tatum -a -o a.bin a.tasm` |
| `tatum -f elf64 a.tasm` | produces `a.o`, byte-identical to the two-step `-f elf64` product |
| `tatum -E a.tasm` | stdout is expanded text, no file produced |
| `tatum -E a.tasm -o a.pp` | `a.pp` is expanded text (byte-identical to TC-105) |
| `tatum -M a.tasm` | still emits dependency rules; no product |
| `tatum a.tasm -l a.lst` | `a.bin` + **assembly listing** (with addresses and bytes), header not `; frontend preproc` |
| `tatum -E a.tasm -l a.lst` | `a.lst` is the preprocessor listing |
| `echo 'nop' \| tatum -` | `CL021`, rc=2, suggests `-o` |
| `echo 'nop' \| tatum - -o -` | rc=0, stdout is binary |
| `tatum --emit-asm a.tasm` (no `-o`) | stdout is the statement IR, no `a.bin` |
| bytes of the default invocation | `golden_cli_default_derives_bin`: `default_derive.bin` appears in cwd, `03 eb fd` |

## 5. Re-review triggers

- "Deriving to cwd" causes steady trouble in multi-directory projects → discuss deriving in the input directory or `--output-dir`, requiring a new ADR.
- Another stable request appears besides `-E` to "want text and a product" → then discuss `--keep-pp`, without changing the default back.
- Flipping the default again (back to `preproc`) → requires new user evidence, not to be reopened within this ADR's validity.
