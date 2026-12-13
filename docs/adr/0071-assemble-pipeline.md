---
title: The classic frontend does "macro expansion + assembly" in one command, and -E emits only the macro-expansion result
adr_id: ADR-0071
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0071 The classic frontend does "macro expansion + assembly" in one command, and `-E` emits only the macro-expansion result

- **Status**: Accepted (funnyddq 2026-11-22 chose: the classic frontend supports both "macro-expansion output" and "listing output", while the lang frontend supports only listing output; the preprocessor listing of TC-104 is kept per frontend. A CLI contract change plus a new execution path, L2 under `process/change-control.md` §1, requiring an ADR + task card TC-105)
- **Date**: 2026-11-22
- **Impact**: `include/tatum/tatum.h` (`TATUM_FRONTEND_ASM`), `src/cli.c` (new option and validation matrix, help text), `src/preproc.c` (`run_stream_into()` / `run_pipeline()` / dispatch), `src/lang_asm.c` (header dedup), `docs/keywords.md` §7, `docs/syntax-v0.1.md` §9.5.1, `docs/03-requirements.md` (FR-100), `docs/07-traceability.md`
- **Related**: ADR-0070 (the two listing kinds of `-l`), ADR-0063 / ADR-0064 (`%line` source-position table and expansion chain), ADR-0039 (no cascade between layers), ADR-0068 (frontend ownership of `-f` and `--number-overflow`)

## 1. Background

The user's request breaks into two sentences:

> Macro expansion outputs the result after macro substitution. The listing feature outputs the assembled code.

Today **each can be done separately, but not together, and the default path cannot produce the second**:

```
$ tatum a.tasm -o a.pp                     # macro-expansion result, rc=0
$ tatum --frontend=lang a.pp -l a.lst -o a.bin   # assembly listing, rc=0
```

Feeding the source file straight to the lang frontend blows up—lang does no preprocessing:

```
$ tatum --frontend=lang -f bin -l a.lst a.tasm
a.tasm:1:1: error[AS165]: expected label, directive or instruction, got '%'
a.tasm:5:1: error[AS121]: unsupported instruction 'm'
```

Under the default frontend, `-l` yields a preprocessor listing (ADR-0070): line numbers, expanded statements, macro chains, **no addresses or bytes**—because the preprocess stage has no section layout and no encoding.

So "the listing feature outputs the assembled code" is unreachable on the default frontend: either the user runs two commands, or switches `--frontend=lang` and gets blocked by macros. **What is missing is not either feature, but the step that joins the two.**

There is also a hidden trap: for the listing to show **source line numbers and macro chains**, the first step must manually add `--line-markers`:

```
$ tatum a.tasm -o a.pp                     # forgot --line-markers
$ tatum --frontend=lang -l a.lst a.pp
   10  0003  B8 34 12                 mov ax, 0x1234    # line numbers are .pp's, no macro chain
```

This precondition is not prominent anywhere it is written, and in practice it is almost always forgotten.

## 2. Decision

### D1 `--frontend` gains a third value `asm`, with `--assemble` as its alias

`asm` means **one command covering both stages**: preproc → lang. `lang` keeps its meaning (the input **already** is expanded text), and `preproc` keeps its meaning (expand only).

`--assemble` (boolean, no short option) is exactly equivalent to `--frontend=asm`, giving the "I just want to add an assembly step to the classic frontend" use a handy spelling. Passing both with the same value is not a conflict; passing `--assemble` together with `--frontend=preproc` / `--frontend=lang` is rejected as a usage error (they contradict each other). `tatum --help` presents `asm` and `--assemble` as two spellings of the same thing.

### D2 The default frontend stays `preproc`, zero breakage

> **Superseded by ADR-0072 (2026-11-22)**: the default frontend becomes `asm`, the product is derived from the input name when `-o` is absent, and `-E` becomes the sole entry point for "emit only expanded text". This section is kept to record the trade-off and cost estimate at the time (what overturned it was precisely the 271 test cases and user scripts in that estimate—the cost was estimated correctly, but the user chose to pay it). D1 / D3–D8 remain valid.

Do not "change the default to the assembler". The reason is not conservatism, but that **the same batch of command lines would collectively change semantics**: `tatum a.tasm` currently writes expanded text to stdout, and `-o` is text; after the switch, `tatum a.tasm` would spit binary to stdout and `-o` would be a product. The vast majority of the 271 existing test cases depend on the former, as do user scripts. To make the switch in one step would require an "old behavior" switch, which is solving one switch's problem with two switches.

### D3 The two stages pass through an in-memory temporary stream, no intermediate file

`run_stream()` is split into `run_stream_into()`, separating "which `FILE *` to write to" from the on-disk logic of "do not overwrite the product on failure". The pipeline uses `tmpfile()` as the intermediate stream, writes, then `fflush` + `rewind`, hands it straight to `lang_run_stream()`, and `fclose`s it when done.

Reasons not to write an intermediate `.pp`: ① the user did not ask for this file, and writing it would mean managing naming, overwriting and cleanup; ② `tmpfile()` has its lifetime managed by the CRT, leaving no garbage even on abnormal exit; ③ once an intermediate product is visible, it becomes a contract (the pre-TC-104 preproc listing was the cautionary tale of the opposite).

**Failure does not cascade** (ADR-0039 D2): when preprocess `rc != 0`, return immediately without entering the lang stage. Otherwise upstream reports `PP010`, downstream reports a series of `AS165` on half-expanded text, and the noise drowns out the root cause.

### D4 The pipeline forces `emit_line_markers` internally; the user does not pass it

In `asm` mode the preproc stage always turns line markers on, because:

- the line-number column of the assembly listing goes through `LangSrcMap` (ADR-0063 D5), and without markers only `.pp` line numbers remain;
- the `line` column of the symbol table and the `; source` switch markers likewise.

No user-visible product contains `%line` (the intermediate stream is not written to disk and does not enter `-o`), so this forcing changes no output contract. `-E` mode **does not** turn markers on: the default shape of the macro-expansion result is clean expanded text.

### D5 `-E` / `--preprocess` explicitly means "stop at macro expansion"

`-E` is synonymous with GCC/NASM's `-E`: preprocess only, emitting expanded text. Today it equals the existing behavior of the default frontend; the reason to add it is to elevate "macro expansion" from "default behavior" to a **nameable feature**:

- `-E` is mutually exclusive with `--assemble` / `--frontend=asm` / `--frontend=lang` (`CL006`)—they mean "do not assemble", so assembly cannot be requested at the same time;
- `-E -l` is allowed and produces the preprocessor listing (i.e. the one from ADR-0070), where `-o` is the expanded text and the listing goes through `-l` separately;
- `-E` does not change the default frontend; it only writes the intent on the command line and prevents user scripts from silently changing semantics when the default changes in the future.

### D6 The semantics of `-o` and `-l` are split strictly by mode

| Command line | `-o` product | `-l` listing |
| --- | --- | --- |
| `tatum a.tasm` / `tatum -E a.tasm` | expanded text | preprocessor listing (ADR-0070) |
| `tatum --assemble a.tasm` | binary / object file | assembly listing (address + bytes) |
| `tatum --frontend=lang a.pp` | binary / object file | assembly listing |

In one command `-o` carries only one kind of product; there is no "sometimes text, sometimes binary". This is a direct consequence of D2 and the reason D8 was rejected.

### D7 The validation matrix is rewritten by "will it assemble", not patched per enum value

All existing criteria of `frontend != TATUM_FRONTEND_LANG` are flipped to the side of "`frontend == TATUM_FRONTEND_PREPROC`":

- `-f <non-bin>`, `--emit-asm`, `--dump-tokens` also work under `asm` (they act on the lang stage of the pipeline);
- `-M` and `asm` are mutually exclusive (`CL006`): `-M` means "emit dependency rules and discard the preprocess result", and there is nothing left to assemble;
- `--number-overflow` / `--branch-relax` / `--max-errors` take effect under `asm`, consistent with `lang`.

**Known side effect, accepted**: one run has only one `Diag`, and in `asm` mode the lang error limit (`--max-errors`, default 20) is set at bind time, so the upstream preprocess stage is constrained by the same limit (the statement in ADR-0039 §5 that "the limit only applies to the lang frontend" needs one qualifying clause in `asm` mode). This is consistent with the existing structure of "one diagnostic context per run"; giving `Diag` a stage concept to split limits per stage has insufficient payoff.

### D8 Listing header dedup: `for a.tasm` no longer repeats `(source a.tasm)`

`render_listing()` currently appends `(source <file>)` whenever the input carries `%line`. In `asm` mode, `a->file` (the input name fed to lang) is the source file itself, so it would print `for a.tasm (source C:/.../a.tasm)`. Change to: omit `(source ...)` when there is exactly one source file and it equals the input name (`strcmp`). The `lang` frontend is two-step, with the input name `.pp` and the source file `.tasm`; the two differ, so **the header is unchanged by one word**.

## 3. Consequences

### Positive

- "Macro expansion + assembly" goes from two commands to one, and the listing automatically carries source line numbers and macro expansion chains, no longer depending on the user remembering to pass `--line-markers`.
- The three frontend values map to three clear stages: `preproc` (expand only), `lang` (assemble only), `asm` (both). No implicit switching.
- Object formats such as `-f elf64` are directly usable under `asm`: the user need not write a `.pp` first.

### Negative / cost

- **One more execution path to maintain**: `-l`, `-o`, `--emit-asm`, `--dump-tokens`, `-f`, `--number-overflow` all have two routes, `asm` and `lang`, so the regression surface at least doubles. Mitigation: `asm` is only "preproc then lang", making no rendering or encoding decision of its own, so regression concentrates on "whether the product after chaining matches the two-step form".
- **Diagnostic ownership becomes more complex**: in one run `PP*` / `LX*` / `AS*` intermix, and the user may not tell which stage a message comes from. Mitigation: the diagnostic prefix already distinguishes stages, so no extra marker is added.
- **`-E` duplicates the default behavior**: two equivalent entry points, so the docs must state clearly "no `-E`, no `--assemble` means `-E`". This is **intentional**: make the feature nameable, rather than letting its discoverability depend on "the default happens to be so".

### Rejected alternatives

- **Change the default frontend to `asm`** (D2): would change the semantics of all existing command lines at once, with many of the 271 test cases needing new expectations and user scripts silently changing behavior.
- **Implicitly chain the two stages when `-l` appears**: with `-l` + `-o`, whether `-o` is text or binary is unclear, and the same source produces different products with or without `-l`—the worst kind of implicit behavior.
- **Keep only one of `--assemble` and `--frontend=asm`**: keeping only the enum value is not handy (you have to think "which value do I fill"), while keeping only the switch fights the existing `--frontend` axis. Both are equivalent and accepted together, at the cost of one normalization line.
- **Write the intermediate product to `<input>.pp` and then assemble**: the user did not ask for this file; once visible it becomes a contract (overwrite policy, naming conflicts, `--include` relative-path bases all follow).
- **Keep `%line` markers in the `-E` output**: the value of the macro-expansion result is that it is "clean, directly readable/feedable to any assembler". Those who want markers can pass `--line-markers` explicitly.

## 4. Verification

The criterion is "one command's product ≡ two commands' product", compared byte by byte:

```
tatum --assemble -f bin -o a.bin -l a.lst a.tasm
tatum --line-markers -o a.pp a.tasm && tatum --frontend=lang -f bin -o a.bin -l a.lst a.pp
```

The `a.bin` of the two paths must be byte-identical; `a.lst` must be identical except for the `for <name>` header line (the intermediate stream is not written to disk, and `a->file` is the source filename).

Others:

| Case | Expectation |
| --- | --- |
| `-E` output | byte-identical to the default frontend's stdout |
| `-E --assemble` | `CL006`, rc=2 |
| `--assemble -M` | `CL006`, rc=2 |
| `--assemble --frontend=lang` | `CL006`, rc=2 |
| preprocess failure (`%error`) | rc=1, no `-o` or `-l` file produced |
| `--assemble -f elf64` | byte-identical to the two-step `--frontend=lang -f elf64` product |

## 5. Re-review triggers

- A stable request appears to "get both the `.pp` and the product in one command" → then discuss `--keep-pp <file>`, without surreptitiously writing the intermediate stream to disk.
- The preprocess stage's error limit is truncated by the `asm` mode limit in practice and causes trouble → give `Diag` a stage concept, rather than raising the limit.
- Whether to flip the default frontend (D2) → requires new user research and a migration plan, not to be reopened within this ADR's validity.
