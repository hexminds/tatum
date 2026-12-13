---
title: Diagnostics in the disassembler and the interactive frontend (DS / DB)
doc_id: ADR-0058
adr_id: ADR-0058
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0058 Diagnostics in the disassembler and the interactive frontend (`DS` / `DB`)

- Status: Accepted (2026-11-21, D1–D9 confirmed via a user card)
- Related: `ADR-0056` (diagnostic codes and grading), `ADR-0057` (per-code suppression), `ADR-0053` (shared data table for the disassembler), `ADR-0052` (`tatum-dbg`), `design-disassembler.md` §7/§8, `diagnostics.md`, `reference/tatum-dbg.md`
- Upstream: among the 11 prefixes in ADR-0056 D1, `DS`/`DB` still have zero codes; ADR-0056 D2's "code-less output path has been deleted" has not yet landed in these two modules

## 1. Background

ADR-0056 pinned down "codes are a mandatory contract", TC-080 deleted the code-less output paths, and TC-079 reported coverage 592/592 = 100%. But that 100% counts **`diag_*` call sites**, excluding raw `fprintf(stderr, ...)`. Measured, `src/` still has **27 raw stderr outputs**: 23 in `dbg.c`, 4 in `disasm_cmd.c` (the 4 in `diag.c` are inside the renderer and legal). That is, the DS/DB prefixes are not "awaiting new features"; they are **already-existing code-less exits** kept outside the gate by a statistics blind spot.

The second gap is worse: **the disassembler's "unrecognized" is completely silent**. `lang_disasm_one()` is designed to "never fail"; when it cannot recognize, it degrades to `db 0xXX`, and the upper layer only gets a `known = 0` boolean. Measured, `--disasm-bits 32` processing `90 66 8E C0 D6 66 67`:

```text
00000000  90                       nop
00000001  66 8E                    db 0x66, 0x8E
00000003  C0 D6 66                 rcl dh, 0x66     ← resynchronizes mid-instruction
00000006  67                       db 0x67
```

After failing to recognize `66 8E` it consumes only 2 bytes then resynchronizes, decoding the following data into a nonexistent `rcl dh, 0x66`. **Not a word on stderr, exit code 0**. The single `known = 0` boolean mixes four cases of completely different nature:

| Case | Code path | What the user should do |
| --- | --- | --- |
| Unknown opcode | no form matches | this region may not be code at all |
| Instruction truncated | `trunc:` label, not enough bytes left | the file was truncated, or the start is wrong |
| Only prefixes, no opcode | `!scan_prefixes(&c)` | same as above |
| Decodes but Tatum cannot assemble back to the original bytes | `store_mem_width_differs` / `unrep_len` | the binary came from another assembler, a syntax-expressiveness boundary |

The first two are "this region is not valid x86"; the latter two are "it is valid x86, just not something Tatum can write" — mixed together, the user can neither judge the nature of the problem nor know whether to keep reading the listing.

The third small gap: `tatum-dbg`'s 23 tool-level messages (`tatum-dbg: unknown command
'x'`) have no level and no code, and are a second form alongside the assembly diagnostics going through `dbg_sink`
in the same process (`<dbg>:3: error[AS014]: ...`).

## 2. Decision

**D1 The engine adds only a "reason"; the "never fail" contract is unchanged.**

`LangDisasmInsn` gains a field

```c
/* Reason for non-recognition (ADR-0058 D2). Always DS_REASON_NONE when known == 1. */
int reason;
```

valued `LANG_DISASM_OK / UNKNOWN / TRUNCATED / PREFIX_ONLY / UNENCODABLE`.

`lang_disasm_one()`'s return-length contract, `known` semantics, and `db`'s output shape are **all unchanged**: the disassembler still has no "error" exit (`design-disassembler.md` §8). `reason` merely reports the existing four internal paths truthfully; logging and statistics are entirely decided by the exit layer.

The reason is not written into the `db` text (`db 0x66 ; unknown`) — the text must always be reassemblable by Tatum to the same bytes, and a comment would break the round-trip criterion.

**D2 One code per unrecognized class, plus one summary code, all `warning`.**

| Code | Level | Trigger | Message shape (English, consistent with existing diagnostics) |
| --- | --- | --- | --- |
| `DS001` | warning | no form matches | `no instruction matches 0x66 0x8E` |
| `DS002` | warning | not enough bytes left for an instruction | `instruction truncated: 3 of 5 bytes available` |
| `DS003` | warning | prefixes but no opcode | `prefix byte 0x67 with no following opcode` |
| `DS004` | warning | decodes but Tatum cannot assemble back to the original bytes | `bytes 0x66 0x8E 0xC0 are valid x86 but not expressible in tatum syntax` |
| `DS005` | warning | summary at end of run | `3 of 7 bytes (42.9%) left as data: DS001 x2, DS003 x1` |

The four classes are separated because **their handling is completely different** (see the table in §1): merging DS001 and DS004 would erase the distinction between "this is not code" and "this is code, Tatum just cannot write it", and the latter is exactly the kind of boundary that `design-disassembler.md` §8.1 has been maintaining.

`DS005`'s percentage `P` keeps one decimal place; the denominator is the total number of input bytes this run, and the numerator is the sum of all `db` sequence lengths (bytes consumed by DS002/DS003 are also counted).

The 4 existing raw outputs in `disasm_cmd.c` switch to **existing** IO codes, with no new codes: cannot open input = `IO006`, `malloc/realloc` failure = `IO001`, read failure = `IO005`. Level `error`, exit code 1 as now.

**D3 The coordinate is "input file + byte offset", rendered `file:+0x1A:`.**

The disassembler has no source line numbers; forcing `line` would render coordinates like `s.bin:1:` that look like line numbers but are actually offsets. ADR-0052 D6 already treats "session sequence number" as `tatum-dbg`'s coordinate (rationale: INV-06 wants **a locatable coordinate**, not "a disk line number"), and this ADR follows the same judgment: for disassembly, the most natural coordinate is the byte offset.

Implementation-wise **`diag.c` is untouched and the `TatumDiagSink` signature is untouched**: `disasm_cmd.c` carries its own `disasm_sink()` (the same pattern as `dbg.c`'s `dbg_sink`), and after `diag_bind` all DS diagnostics render through it:

```text
s.bin:+0x1: warning[DS001]: no instruction matches 0x66 0x8E
```

The offset is uppercase hex, prefixed `+0x`, **not zero-padded** (direct `%X`), hex like the listing's address column so it aligns with lines. The `line` field carries the offset in the disasm context (with `DIAG_MAX_OFFSET =
INT_MAX` as the upper bound, beyond which it degrades to the positionless form); this convention is written only in `disasm_cmd.c` and does not change
the public header.

**Empty position uses `-1`, not `0`**: `line == 0` in `diag`'s public semantics means "no line number", but offset `0` is a legal coordinate (the first byte of the file being unrecognized is the most common case), and the two can only be told apart by sign. Therefore `disasm_sink` renders the offset when `line >= 0` and degrades to the positionless form only when `line < 0`; the summary line deliberately passes `-1` (it is not the coordinate of some byte, but a statistic of the whole input). This was discovered during landing: it was originally judged by `line > 0`, so input like `8C 00` — "the first byte cannot be written" — always lost its coordinate.

**D4 On by default, aggregated by "class": report only the first of each class + one summary line at the end of the run.**

A 1 KB block of random bytes was measured to have 433 instructions and 19 `db`; one byte per line in non-code regions would flush thousands of stderr lines on a file of a few KB, crowding out the listing one actually wants to see.

Rules:
1. when each class appears for the **first** time, emit one full diagnostic (with that item's own offset and bytes);
2. subsequent items of the same class are only counted, not output;
3. at the end of the run, if any counter is nonzero, emit one `DS005` summary (with the per-class counts);
4. classes suppressed by `--suppress` are **not counted** — the semantics of suppression is "I don't care about this", and having it reappear in the summary would contradict ADR-0057 D4's "complete discard".

**D5 `--disasm` starts reading the config file; the three suppression sources align with batch mode; a bad config errors out and terminates.**

`--disasm` previously deliberately "does not enter the frontend, does not read config, does not write artifacts" (the `cli.c` comment and `guide-user-manual.md` both say so). This ADR **overturns the "does not read config" part**:

- the three suppression sources (`TATUM_SUPPRESS` / `"suppress"` / `--suppress`) must agree, otherwise "I turned off DS001 in `tatum.jsonc`, why does disassembly still report it" is a question bound to arise;
- an invalid config file is **a mistake the user already made**, and silently skipping it amounts to hiding it. The user's stance: "a bad config file should be reported directly and terminate the program" — fully consistent with the tool's other paths (`CL012`/`CL013`, exit 2).

```text
$ echo '{ bad json' > tatum.jsonc
$ tatum --disasm fw.bin
tatum: error[CL013]: tatum.jsonc:2: ... : invalid JSON
$ echo $?
2
```

The cost is that `--disasm` no longer "runs in any directory": it fails when the working directory has a broken `tatum.jsonc`. This cost is accepted, because consistency matters more than the convenience that "disassembly happens not to need configuration", and the user can explicitly bypass it with `--no-config`.

Implementation order: `--disasm`'s **option-conflict checks stay in place** (`CL008` no input, `CL006` mutual exclusion with `-o`/`--list`/`--emit-asm`/`--dump-tokens`), and the **execution point moves after config merging**, before `--show-config actual` — preserving the existing priority (`--disasm` still overrides `--show-config actual`). The `--config`/`--no-config` mutual-exclusion check (`CL006`) therefore also starts applying to `--disasm`.

**D6 `tatum-dbg`'s 23 tool-level outputs get codes, in the form `tatum-dbg: <level>[<code>]: msg`.**

`dbg_sink` gains a branch: when `file == NULL && line == 0` it renders the tool-level form (`tatum-dbg: error[DB007]: unknown option`), and the other branches are unchanged (session diagnostics remain `<dbg>:N:`). `main()` calls `diag_init` + `diag_bind` **before** constructing `Dbg`, so startup-argument errors during `parse_args` also go through the same sink — otherwise the 5 startup-period errors would fall to `diag.c`'s default sink and render as `tatum: ...`, giving one process two prefixes.

Codes are split by semantics (not by call site):

| Code | Trigger |
| --- | --- |
| `DB001` | session input line too long, discarded |
| `DB002` | assembly source buffer full, statement discarded |
| `DB003` | disallowed instruction/directive entered in the interactive session (`b`/`bits`/`org` and the like) |
| `DB004` | illegal command argument value (hex address/count, `org`, `B`'s bit width) |
| `DB005` | address outside the image range (`D`/`U`) |
| `DB006` | `W` fails to write a file (cannot open, write fails, close fails) |
| `DB007` | illegal startup option (`-b`/`-o` values, unknown option, unexpected argument) |
| `DB008` | unknown command |

Level is uniformly `error`: what is rejected is "this one input from the user", and the session continues. Note that `tatum-dbg`'s **exit code is not driven by diagnostics** (an interactive session returns nonzero only on startup failure), which differs from batch mode's "an error's presence means exit 1", and must be written into `reference/tatum-dbg.md`.

**D7 The first version of the `U` command does not emit DS diagnostics.**

Each line of `U` already shows both bytes and the `db` text, so "which few were not recognized" is visible at a glance in an 8-line dump; layering an aggregate line onto the interactive interface would pollute `U`'s layout (that is a contract, see `design-disassembler.md` §9). Same trade-off as ADR-0057 D7's "the first version does not cover `tatum-dbg`". To enable it, see §6 condition 3.

**D8 The gate gains a 7th check: raw stderr may appear only inside `*_sink` function bodies.**

`diag_codes_check` currently looks only at `diag_*` call sites, which is exactly why the 27 raw outputs were never caught. The 7th check identifies them by **structural feature** (the same technique as the 5th check for formatted-helper exits): scan `src/*.c`, and every occurrence of `fprintf(stderr` / `fputs(..., stderr)` must fall inside a function body whose name ends in `_sink`; otherwise go red and print the file and line.

After landing, the only raw stderr in `src` is the three renderers `diag.c:default_sink`, `dbg.c:dbg_sink`, `disasm_cmd.c:disasm_sink`, all legal exits.

**D9 Exit codes unchanged.**

`tatum --disasm` not fully recognizing a binary is not a failure: DS are all `warning`, and the exit code is always 0; only when the input cannot be opened/read (`IO001`/`IO005`/`IO006`) does it return 1. This is consistent with `design-disassembler.md` §8's "never fail" and INV-07.

## 3. Alternatives and rejection reasons

| Approach | Rejection reason |
| --- | --- |
| Report unrecognized bytes directly as `error` and exit 1 | Directly conflicts with "the disassembler never fails"; `U`'s purpose is dumping arbitrary bytes, and exit 1 would make the tool unusable |
| Write the reason into the `db` text (`db 0x66 ; unknown`) | A comment breaks the round-trip criterion: the text must be reassemblable by Tatum to the same bytes |
| Merge the four classes into one `DS001`, with the detail only in the message | Troubleshooting could not filter for "truly unknown"; the four classes are handled completely differently |
| Report per item (no aggregation) | 1 KB of random data gives 19 lines, non-code regions thousands, crowding out the listing; and the common `--disasm` call is "run a whole binary through once" |
| Off by default, with a new `--disasm-diag` | By default problems would not be found, equivalent to not doing it; the option would also take a CLI slot |
| Coordinate as `tatum: warning[DS001]: ... at offset 0x1` | The offset could only be crammed into the message; and it would create an exception to INV-06's "must carry a source position" (CL already does so de facto, but with no contract text) |
| Put the offset in the existing `line` field without changing rendering | Renders as `s.bin:1:` (decimal, looking like a line number) with an ambiguous coordinate unit |
| Change the `TatumDiagSink` signature to add an offset parameter | Breaks the public ABI; changing a public contract for one internal need |
| Let `--disasm` keep not reading the config file (environment + command line only) | "DS001 disabled in `tatum.jsonc` but not taking effect" is a question bound to be asked; and silently skipping an invalid config hides the user's existing mistake. Consistency first (D5) |
| Make `U` emit DS diagnostics too | In the interactive 8-line dump the `db` and bytes are already visible; an aggregate line would pollute `U`'s fixed layout |
| Change all 27 raw `fprintf` to `diag_*` without adding a gate | The next new raw output would again rely on human eyes; ADR-0056 D2's promise (code-less paths deleted) must be guaranteed by a gate |

## 4. Consequences

- **5 new codes**: `DS001`…`DS005`; **8 new codes**: `DB001`…`DB008`. The code table goes 424 → **437**.
- **`lang_disasm.h` gains a `reason` field and four enum values** (internal header, not public API).
- **`disasm_cmd.c`**: adds `disasm_sink()`, aggregate counters and the `DS005` summary; 4 raw outputs become `IO006`/`IO001`/`IO005`.
- **`cli.c`**: `--disasm`'s option-conflict checks stay in place, and the **execution point moves after config merging** (D5); before calling `disasm_run_file`, build the `Diag` with the merged three-source suppression table and `diag_bind`, and add a suppression-spec parameter to the signature. The "does not read config" comment in `cli.c` and the corresponding statements in `guide-user-manual.md`/`09-operations.md` change together.
- **`dbg.c`**: `dbg_sink` gains the tool-level branch; `main()` calls `diag_init` earlier; 21 raw outputs become 8 DB codes.
- **`tests/gen_diag_codes.py`**: adds the 7th check + `--self-test` 8/8.
- **User-visible output change**: `tatum --disasm` emits extra stderr by default (can be turned off with `--suppress DS`); `tatum-dbg`'s 21 messages gain `error[DB00x]:`. Both require syncing goldens and docs.
- **`--disasm` behavior change (D5)**: it starts reading the config file, so an invalid config file (`CL012`/`CL013`) makes it exit 2 — whereas today it outputs the listing as usual.
- **Unchanged**: `--disasm`'s stdout byte-for-byte (the most important regression item); `U`'s layout; exit codes.

## 5. Validation

- **Mechanism level** (`test_lang_disasm`): one case per `reason` — `D6` (unknown), `B8 01 00` (truncated), `66 67` (prefixes only), `66 8E C0` (decodes but cannot assemble back); and assert `reason == OK` when `known == 1`.
- **Contract level** (golden): `s.bin` (`90 66 8E C0 D6 66 67`) under `--disasm-bits 32` produces three stderr lines (`+0x1` DS001, `+0x6` DS003, the trailing DS005 summary `3 of 7 bytes (42.9%)`), with stdout byte-for-byte identical to today and exit code 0; `s2.bin` (`8C 00 B8 01 00`) verifies DS004 and DS002 each get their own code and offset 0 renders as `+0x0`; after `--suppress DS` stderr is empty; after `--suppress DS001` the summary does not contain DS001; with `"suppress": ["DS"]` written in `tatum.jsonc` stderr is likewise empty (D5's three-source alignment); with a syntactically broken `tatum.jsonc` in the working directory it exits **2** and reports `CL013` (D5's cost).
- **Gate level**: the 7th check goes red when one raw `fprintf(stderr)` is injected; `--self-test` 8/8; `diag_codes_check --check` reports `OK 437`.
- **Interactive level** (`test_dbg`, if any): `tatum-dbg` entering the `x` command outputs `tatum-dbg: error[DB008]: unknown command 'x'`.
- **Regression level**: full Debug + Release ctest is green; `--disasm` and `U`'s stdout are byte-for-byte unchanged.

## 6. Review triggers

1. `--disasm` fails because "the directory has a broken `tatum.jsonc`" and users call it noise: fall back to "read config only with an explicit `--config`", or let `--disasm` read config only for the single `suppress` key.
2. Need "unrecognized bytes error and affect the exit code" (e.g. as a binary validator): that is a new use requiring an independent switch and exit-code definition; D9's default cannot change.
3. `U` needs in-line DS diagnostics: then first decide "on which side of the dump the diagnostic is inserted" before changing the layout; the layout itself is a contract (`design-disassembler.md` §9).
4. `DB` codes need to be suppressible: an interactive session has no config entry, so an interactive command or a `tatum-dbg` startup option must be added (the same class of problem as ADR-0057 §6 condition 4).
