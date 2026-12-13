---
title: Preprocessor switchable streaming input and buffer growth
adr_id: ADR-0096
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0096 Preprocessor switchable streaming input and buffer growth

- **Status**: Accepted (2026-11-25; approved after the user chose the ring-buffer approach)
- **Date**: 2026-11-25
- **Impact**: `src/preproc.{c,h}`, `src/cli.c`, `src/config.{c,h}`, `include/tatum/tatum.h`, `src/diag_codes.def` (reusing an existing code), `tests/unit_tests.py`, `tests/unit/test_config.c`, `tests/golden/expected/show_config_*.json`, `tools/bench/` and documentation.
- **Related**: ADR-0071 (two-stage pipeline), ADR-0074 (NASM byte-for-byte criterion), ADR-0095 (position map), `src/preproc.c:4565` (`read_logical_line`)
## 1. Background

`read_logical_line()` at `src/preproc.c:4565` reads physical lines in chunks via `fgets` + a stack `char buf[4096]`, merges backslash continuations into logical lines, and appends line content to `SBuf` (`src/strutil.c:25-39` already implements capacity doubling). This leads to two facts:

- Benefit: the line is the common unit of `-E` output, `%line`, diagnostics, and the byte-identical fast path for `line_changed` (`src/preproc.c:8098`); it matches NASM's own text preprocessing model.
- Cost: regardless of line length it goes through `fgets` + `strlen`, so every physical line incurs at least one libc call; the buffer size is fixed and users cannot tune it to corpus characteristics.

The user asked for a new command-line + config-file option allowing the frontend to read by stream, with an adjustable buffer size and automatic growth when full, requiring efficiency, low cost, and a later measured comparison of the two approaches.

## 2. Measured facts and constraints

- `read_logical_line()` has only two call sites (`src/preproc.c:4665`, `:4681`), both in the file-source branch of `src_next()`; stdin, `%include` and file sources are unified as `FILE *`, all going through `src_init_file()` (`:4636`). Macro bodies and `%rep` bodies are in-memory sources and do not enter the input layer.
- `Src` is a per-instance allocated struct (`:4621-4634`), and `%include` recursion puts several `Src` on the stack at once. **The input state must hang off the `Src` instance, not a function static.**
- Semantics must be reproduced byte for byte: physical line counting `*cur` (incremented only when `fgets` succeeds; the final EOF segment does not increment), stripping all trailing `\n`/`\r`, deleting the trailing `\` of a continuation and continuing to read, and, for an unclosed block comment, continuing to take lines via `src_next()` and concatenating with `\n`.
- The line buffer `SBuf` grows from `cap ? cap : 64`, doubles on demand, and always keeps 1 byte for `'\0'` (`src/strutil.c:25-39`); no new buffer type is needed.
- `read_all()` at `lang_run.c:37` is already a `fread` loop reading the whole file, so there is no "read line by line" problem; this round does not touch it.
- An illegal CLI numeric argument uses `CL003` (`src/diag_codes.def:20`); config key parsing is at `src/config.c:634` (`key_kind`) and `:707` (`parse_object`), and `--show-config` has two goldens: `tests/golden/expected/show_config_*.json`.

## 3. Decision

### D1 One integer option expresses both mode and block size

Add `--read-buffer <N>` and the config key `read-buffer` (kebab-case, in the same family as `max-depth`/`comment-priority`). `N = 0` (default) keeps the current `fgets` line mode; `N > 0` enables stream mode, with the value being the byte count per `fread`. Allowed range `1 … 16777216` (16 MiB); non-numeric and out-of-range values other than 0 uniformly report the existing `CL003`, with no new diagnostic code. The command-line value takes precedence over the config-file value.

One option rather than two ("mode + size"): 0 is naturally a "not enabled" sentinel, consistent with the sentinel convention of numeric options such as `max_depth` in the project, saving one key and one mutual-exclusion check.

### D2 Ring buffer, self-doubling growth when full (chosen by the user)

In stream mode each file source holds a ring buffer of capacity N (`char *ring` + `head`/`tail`/`used`), initially allocated by `malloc(N)`. When `fread` fills the free region it may wrap to the head of the array, filling **in two segments** without `memmove`; scanning for `\n` and extracting slices likewise proceeds in the logical `head..tail` two-segment order, appending slices to the existing `Src.buf`. When the ring is full and still has no `\n` (a line longer than N), the capacity doubles, linearizing `[head, head+used)` into `[0, used)` of the new buffer, then reading continues.

The fundamental difference from a fixed read block is: **growth happens in the read buffer itself**, directly delivering the user's "grow automatically when the buffer is full"; refill avoids the `memmove` that would otherwise move the remaining tail bytes to the head (the head/tail two-segment model of Linux kfifo / Boost.CircularBuffer). The cost is two-segment scanning/copying and linearization on growth, which special-purpose cases must guard (see TC-132's wrap-around and N−1/N/N+1 boundary tests).

### D3 State hangs off the `Src` instance, input function signature narrowed

`read_logical_line()` changes to accept `Src *` (internally holding `ring`, `ring_cap`, `ring_head`, `ring_tail`, `ring_used`), taking state from `Src` and writing back to `s->buf`; `src_init_file()` allocates the ring buffer per N, and `src_destroy()` frees it. The two calls in `src_next()` are adjusted accordingly. The rules for `*cur`/`*start`, continuations, stripping `\r\n`, EOF and block-comment cross-line concatenation **do not change**. `--syntax`, `--frontend`, `-E`, the macro engine, the position map and encoding show zero change across the board.

### D4 Identity criterion: both modes must be byte-for-byte identical

For the same source file under `N = 0` and any legal `N > 0`, the `-E` expansion text, `%line` markers, `__LINE__`, diagnostic line numbers/file names and all object-format artifacts must be byte-for-byte identical. This is this card's most important acceptance condition, guarded by dual-mode comparison cases; the three criteria (syntax matrix, macro matrix, real corpus) and all existing goldens must not drift.

### D5 NUL bytes are not a supported input

`fgets` + `strlen` truncates a chunk at NUL, whereas `fread` + `memchr` treats it as an ordinary byte. Assembly source containing NUL is malformed input, and this decision **makes no compatibility promise for it**; the two modes may differ and this is registered as an intentional deviation; test corpora contain no NUL. If support is needed later, open a new card to unify the byte semantics of both paths.

### D6 No scope expansion

Only the preprocessor's file-source input (including stdin and `%include`). Do not change `read_all()` in `lang_run.c`, do not change the growth strategy in `src/strutil.c`, do not add a diagnostic code, and do not change the `EXPECT` labels of the NASM comparison matrix. The performance comparison is delivered as a one-off benchmark script and report, not part of the CTest gate (to avoid unstable failures caused by machine differences).

## 4. Rejected alternatives

| Alternative | Reason for rejection |
| --- | --- |
| Replace line-by-line input with a whole-file token stream | Loses the byte-identical `line_changed` fast path (`:8098`), so `-E` whitespace fidelity and the NASM byte-for-byte criterion would both produce `diff`; the benefit does not justify the risk |
| Fixed read block + doubling line buffer (the initial plan) | Each refill must `memmove` the unconsumed tail bytes to the block head (≤ N bytes each time), and long lines need multiple slice appends to SBuf; the user chose the ring buffer to avoid this move |
| Ring buffer but never grows, relying only on SBuf to accumulate long lines | Violates the "grow automatically when full" requirement; once N is chosen small, long-line scenarios degrade to slice-by-slice appends |
| Add only a config key, no command line | The user explicitly required both the command line and config to work, and CLI overriding config is an existing convention |
| Also add a same-named option to the `lang` frontend | `lang_run.c:37` already reads the whole file with `fread`, so there is no "line-by-line" problem; expanding scope would only complicate the dual-mode criterion |
| Add a dedicated diagnostic code | `CL003` fully covers illegal numeric arguments, and a new code would only add code-table and coverage maintenance cost |

## 5. Consequences

**Positive**

- Users can tune the read block size to the corpus; large files and long lines have a chance to reduce the number of libc calls.
- The default `N = 0` fully preserves current behavior, with zero change for existing users and all goldens.
- Reusing `SBuf` and `CL003`, the only new concepts are one integer and one state-struct field.

**Negative**

- Two input paths coexist long-term; any future input-semantics change must satisfy dual-mode identity at the same time, or tests go red — a necessary ongoing cost.
- The ring buffer's head/tail two-segment logic and growth linearization are more complex than a fixed block: wrap-around, exactly-full, `N = 1` and similar boundaries must be guarded by special-purpose cases, or silent wrong bytes become likely.
- The read-buffer capacity doubles with the longest logical line, so under `%include` recursion each `Src` holds up to about `2 × longest line`; the linearization copy on growth is O(used), non-negligible for extreme long lines.
- The two `--show-config` goldens and the user manual's option/config tables must be updated in sync.
- NUL input differs between the two modes (D5) and must be stated in the documentation.
- The performance benchmark script and report need maintenance; absolute values on different machines are not directly comparable.

## 6. Re-review triggers

1. Any failing dual-mode identity case → fix or roll back stream mode immediately; do not change goldens to hide it.
2. The benchmark shows stream mode is more than 5% slower than line mode on common corpora → re-evaluate the defaults and the block-size upper bound.
3. The ring buffer grows beyond 8× N and this reproduces reliably → re-review D2's growth strategy and default block size.
4. NASM rewrites its preprocessor input layer and changes the `-E` whitespace layout → re-check the D4 criterion.
5. Need the `lang` frontend or `tatum-dbg` to support a block-size setting too → open a new card, do not pile it onto this ADR.
6. A real input need containing NUL appears → open a new card to unify the two paths' byte semantics.

## 7. Evidence

- Code: `src/preproc.c:4565-4614` (`read_logical_line`), `:4621-4660` (`Src` / `src_init_file` / `src_destroy`), `:4662-4702` (`src_next`), `:8092-8111` (byte-identical fast path), `:8118-8147` (`pp_do_stream`); `src/strutil.c:25-39` (SBuf doubling); `src/cli.c:19-56` (option table), `:223-271` (`parse_limit`), `:874-954` (config merge); `src/config.c:634-678` (`key_kind`), `:707-1040` (`parse_object`), `:1144-1194` (`config_print`); `src/diag_codes.def:20` (`CL003`).
- External design references: the `head`/`tail` two-segment model of Linux kfifo / Boost.CircularBuffer (ring filling without moving); on-demand growth of the target buffer in C++ `std::getline` / Rust `BufReader::read_line()`.
- User choice (2026-11-25 option card): picked the ring buffer over a fixed read block, accepting the implementation complexity of two-segment logic in exchange for no `memmove` on refill.
- Prior discussion conclusion: line-based I/O and token-stream semantics are two separate dimensions; under the NASM byte-for-byte criterion, keeping line semantics and replacing only the input strategy is the lowest-cost path.
