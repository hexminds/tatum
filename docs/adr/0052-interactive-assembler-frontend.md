---
title: Add the `tatum-dbg` interactive assembler frontend (DOS DEBUG-style A mode)
adr_id: ADR-0052
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0052 Add the `tatum-dbg` interactive assembler frontend

- **Status**: Accepted (2026-11-20; the user confirmed two defaults on the options card: default mode `bits 16` + `org 0x100`, first command set `A/D/O/B/W/Q/?`)
- **Date**: 2026-11-20
- **Scope**: new `src/dbg.c` and build target `tatum-dbg`; `src/lang_asm.{h,c}` gains optional per-statement byte collection (`LangAsmSpans`); `src/lang_run.{h,c}` gains the in-memory assembly entry `lang_run_image`; new `tests/unit_tests_dbg.py` (CTest `unit_dbg`); `docs/operations.md` §2/§4, `docs/testing.md`, `docs/plan/roadmap.md` §12, `docs/development-status.md`, `docs/development-log.md`, new `docs/reference/tatum-dbg.md`
- **Related**: INV-06 (diagnostics carry source locations), INV-07 (CLI contract), P12 in `plan/roadmap.md` §12 (disassembler, **not** done here), ADR-0006 (two frontends, one binary)

## 1. Background and problem

The request was "like DOS DEBUG: go in, type `A`, enter assembly statements line by line, and immediately see the bytes this line produced". The existing `tatum` is a **batch** compiler — input a file, output an artifact; to see "what this line assembled to" you had to write a file and then read the listing with `-l`. That round trip raised the cost of "try an instruction and see how it encodes" to four steps — edit, save, build, read the listing — while what a person exploring encodings really needs is feedback **line by line**.

Three questions had to be answered first, because different answers lead to completely different implementations:

| Question | Options |
| --- | --- |
| Where to put it | a new binary / a `tatum` subcommand / reuse `--frontend lang` with an interactive mode |
| How to get "the bytes of this line" | incremental assembly (one statement in, bytes out) / reassemble the whole session and diff |
| Where to stop | assemble + dump only / add execution (a `G` command) / add disassembly (a `U` command) |

## 2. Decision

### D1 A separate executable target `tatum-dbg`, leaving the `tatum` CLI contract alone

`tatum`'s option names, stdout/stderr split and exit codes are a public contract (INV-07). Cramming an "interactive mode" into the same option table would pollute two things at once: `-o` means output file in `tatum`, while in an interactive tool its most natural meaning is a start address; `-f` means output format, while the interactive tool produces no object file at all. Add an executable that links only `tatum_core`, so each side owns complete option semantics without touching existing Goldens or the configuration merge logic.

Artifact naming and layout follow `tatum`: `bin/<Config>/tatum-dbg(.exe)`, statically linked on non-MSVC platforms too (cross-platform consistency and release shape match, see `operations.md` §5).

### D2 **Reassemble the whole session** per line; no incremental assembly

The session state is "a growing piece of source" plus two leading settings (`bits`, `org`). For every entered line, prepend `bits N` / `org X` and run the whole source through `lex → parse → exec → assemble` again, then echo the addresses and bytes of the **newly added statements**.

Reasons:

1. **Layout is cross-statement**. A line added later pushes the addresses of later statements, and length selection (branch relaxation, immediate/displacement widths) depends on the final layout. Incremental assembly would need its own "go back and patch" logic — that is, rewriting the two-pass layout (ADR-0036) inside the interactive tool.
2. **The symbol table, `bits`, `org` and section state all live inside the assembler**. An incremental entry would expose `Asm`'s intermediate state to the caller, turning the assembler's private layout into a second public contract.
3. **The cost is acceptable**. Interactive input is ten-line units and a full reassembly is milliseconds; the only real cost is O(n²) repetition, bounded by the 1 MiB session source limit (§4).

The price is "one bad line fails the whole run", so **a failing line must be rolled back** (§2 D7): the offending line is withdrawn from the session source and the session stays at the last successful state.

This yields an explicit limit: **every committed line must stand on its own**. A cross-line forward reference (write `jmp l1` before `l1:` exists) is judged `undefined symbol` and rolled back — DOS DEBUG's `A` mode behaves the same way (it does not support symbols at all, only hex addresses). Multiple statements separated by `;` on one line are unaffected: the whole line is parsed and relaxed together, so `jmp l1; l1: ret` works.

### D3 Default `bits 16` + `org 0x100` (DOS style)

The `A` prompt is an address and the origin is `0x100`, matching the DOS DEBUG experience; use `-b 64` or the in-session `B 64` for 64-bit. Both defaults are only **initial values**, changeable through `-b` / `-o` and `B` / `O`; after a switch the current session source is reassembled immediately, and if that reassembly fails the setting is withdrawn with an explanation (otherwise the user would get an empty image and not know who did it).

Bit width only affects operand and address encoding, not other language semantics; `bits` and `org` are injected by the interactive tool as leading lines, and users need not (and cannot) write them in statements.

### D4 First-version command set: `A` / `D` / `O` / `B` / `W` / `Q` / `?`

| Command | Semantics |
| --- | --- |
| `A` | enter assembly mode, `address` as the prompt, an empty line returns to command mode |
| `D [addr [len]]` | hex dump, 16 bytes per line with an ASCII column; defaults from `org` to the end of the image |
| `O [addr]` | show / set the origin (hex) |
| `B [16\|32\|64]` | show / set the bit width |
| `W [file]` | write the current image as a flat binary, default `tatum-dbg.bin` |
| `Q` | quit (end of stdin also quits with exit code 0) |
| `?` | help |

Addresses and lengths are parsed as **hex** (DOS DEBUG semantics), allowing a `0x` prefix; `B`'s widths are decimal `16`/`32`/`64` — `b 16` must mean "16 bits", not `0x16`.

`U` (disassembly) is **not in the first version**: it needs a reverse lookup over `insns.dat`, instruction lengths and operand rendering, which is P12 in `plan/roadmap.md` §12 and requires its own design document and ADR. Typing a bare `U` gives an explicit "not implemented, see P12" hint rather than "unknown command" — the two carry different information for the user. Execution (DOS DEBUG's `G`/`T`/`R`) is likewise not done: this project has no emulator and does not intend to have one. **(The execution part was superseded on 2026-11-29 by ADR-0112: a 16-bit integer subset of `T`/`R` was approved; the rest of this bullet still applies.)**

### D5 "The bytes of this line" come from optional collection added to the assembler, not from parsing listing text

`lang_asm_assemble` already records per-statement layout and bytes internally (`LstRec`, used by the `-l` listing). This ADR exports it on demand as `LangAsmSpans` (`line` / `sec` / `addr` / `len` / `bytes`), enabled by `LangAsmOptions.spans` — **zero extra traversal, zero text parsing**.

Rejected was "have the interactive tool read the `-l` listing text and slice it by columns": the listing is a human-facing format whose column widths change with bit width and which has continuation lines and appendix sections; a regex would fall apart, and it would turn "rendering format" into a "data interface", so changing one column width would silently change the interactive tool's behaviour.

### D6 Prompts only on a terminal; diagnostic positions become session statement numbers

- **Prompts** (the command-mode `- `, the assembly-mode `address`) are printed only when stdin is a terminal. With piped input the output must be pure results, otherwise scripts cannot compare line by line — this is also a testability requirement.
- **Diagnostics**: the session source is synthetic, so the line number in `file:line:col` is "leading lines + statement index". The interactive tool binds its own diagnostic sink, subtracts the line number back to the **session statement number** and uses `<dbg>` as the file name, printing e.g. `<dbg>:3:5: error: value 300 out of range for db`. INV-06 wants "a locatable coordinate"; what is given here is an in-session coordinate, closer to what the user sees than a fake disk line number.

### D7 Failing-line rollback and session limit

- After committing a line, reassembly fails: print the diagnostics, **withdraw that line from the session source**, and keep accepting input. Once the session source is polluted by a bad line, every later line reports the same batch of errors and the interactive session is unusable.
- Session source limit 1 MiB (`DBG_MAX_SRC`): beyond that, reject new lines and explain why. This is the cost gate for the O(n²) reassembly in §4, and it also avoids eating all memory by "typing forever".

## 3. Rejected alternatives

1. **A `tatum` subcommand / interactive mode** — reason in D1: it pollutes the existing CLI contract and option semantics.
2. **Real incremental assembly** — reason in D2: branch relaxation and the symbol table both need cross-statement state, which amounts to copying the two-pass layout into the interactive tool.
3. **Parse the `-l` listing for bytes** — reason in D5: it treats a rendering format as a data interface.
4. **Reuse the preproc (`%` prefix) frontend** — interactive line assembly faces bare statements, where `%`-prefixed macro syntax has no role; the lang frontend is exactly the "a line is a statement" model, where `;` can separate statements and both labels and data directives exist. The six object formats are also outside the interactive tool's scope (only `-f bin`-semantics flat images).
5. **Ship `U` in the first version** — reason in D4: it needs P12's design and data, a separate change.

## 4. Impact and consequences

- Artifacts go from one to two (`tatum`, `tatum-dbg`), and the release manifest is updated together with `operations.md` §5; both depend only on the C11 standard library, with no new dependencies (INV-05).
- `tatum`'s artifacts are **unchanged**: when `spans` is not requested the assembler takes the original path, and bytes, diagnostics and listing format at existing call sites are byte-identical (not a single Golden changed).
- **Cost one (actually hit)**: adding a field to `LangAsmOptions` requires every call site to zero-initialize the whole struct. The batch path `lang_run_stream` used to assign fields one by one, so the new field carried stack garbage and was taken as a "non-NULL collection request", segfaulting on `mov al, bl` — this is recorded in the struct comment in `lang_asm.h`, and that call site got a `memset`.
- **Cost two**: bytes in `spans` are **copies**. Pointing into a `LangObj` section buffer would leave a dangling pointer after the upper layer's `lang_obj_free` (the interactive tool happens to free immediately every round), so `collect_spans` copies and `lang_asm_spans_free` releases.
- The interactive tool's performance is O(n²) (line n reassembles n lines); at the tens-of-lines scale it is still milliseconds, and the 1 MiB session-source limit is an explicit, explainable boundary.
- Cross-line forward references are unavailable (end of §2 D2); this is both a cost and behaviour consistent with DOS DEBUG. Scenarios needing that style are "write a file and assemble", not a goal of the interactive mode.
- No temporary files: the whole assembly happens in memory, `W` is the only disk write, and only on explicit user input.
- Disassembly (`U`) and execution (`G`) are explicitly outside this ADR; the former is P12, the latter outside the project's positioning (the Non-goals in `charter.md`). **(The execution part has been superseded by ADR-0112; see the D4 note above.)**

## 5. Verification

1. **C unit test** (`tests/unit/test_lang_asm.c`): with `spans` enabled on the same source, each statement's `addr` / `len` / `bytes` matches the byte slice of `lang_obj_write_bin` (`addr` uses the same algorithm as the `-l` listing address column, the same `LstRec`); without `spans`, artifact bytes are byte-identical.
2. **Black-box script** (`tests/unit_tests_dbg.py`, CTest `unit_dbg`): feed command sequences through a pipe, compare stdout line by line, assert rc and stderr. Covers: default banner, per-line bytes in `A` (one case each for 16/32/64), branch relaxation across lines (a forward `jmp`), rollback of a bad line followed by continued input, `D` dump, `O`/`B` switching and failed-switch rollback, `W` bytes on disk, rc for `Q` and EOF, `-h`/`-V`, and the hints for unknown commands and `U`.
3. **Regression**: full Debug/Release ctest plus the five documentation gates; Goldens on the `tatum` side unchanged.

## 6. Review triggers

- The latency of a single `A` commit becomes a complaint (the session visibly slows after tens of lines) → re-evaluate D2, and only then discuss an incremental entry or caching the previous layout;
- The P12 disassembler lands → review D4 immediately and wire `U` to the real implementation;
- The interactive tool starts needing in-session switching of `cpu` / `section` / object format → review D3's boundary that "leading lines inject only `bits`/`org`"; the leading lines may need to become an editable settings block;
- An instance appears where "one statement assembles to different bytes in a session than in batch mode" → D2's reassembly model has a state leak, a correctness gap that must be fixed immediately.
