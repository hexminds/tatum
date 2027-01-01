---
title: Tatum Security and Privacy Design
doc_id: SEC
version: 0.19
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
category: overview
source_of_truth: true
---

# Security and Privacy Design

This file is the **single source of truth** for security- and privacy-class facts about Tatum: trust boundaries, threat model, resource limits, filesystem boundary and security gaps are all written here. Scope and invariants are in [`charter.md`](./charter.md) §5, test means in [`testing.md`](./testing.md).

## 1. Security goals and trust boundaries

Tatum is a **local command-line tool**: it reads source and config files and produces binary or object files. It does not access the network, has no account system, no telemetry, and **does not execute** the code it assembles (no JIT, no "assemble-then-run" path). The security goals therefore reduce to three:

| Goal | Meaning |
| --- | --- |
| No out-of-bounds | When processing malformed input, never read/write out of bounds or crash on undefined behavior |
| No runaway | Resource consumption (time, memory, recursion depth) must have limits and be diagnosable |
| No privilege escalation | Read/write only files the user explicitly specified; never silently overwrite or write outside the user's directory |

### 1.1 Trust boundaries

| Component / input | Trust level | Note |
| --- | --- | --- |
| Command-line arguments | Trusted | Provided by the runner, but still fully validated (illegal values rejected with exit code 2) |
| Source files, `%include` targets | **Untrusted** | May come from others, a repo or a CI cache; any bytes may appear |
| Config file `tatum.jsonc` | Trusted (weak) | Local file, parse failures treated as errors, no code execution |
| Output path | Trusted | Specified by the runner; same-file and unwritable paths rejected before writing |
| System calls / platform APIs | Trusted | Isolated in `src/compat.h` and `src/outfile.c` |

## 2. Threat model

The assembler does not execute input; threats concentrate on **memory safety**, **resource exhaustion** and **filesystem side effects**:

| ID | Threat | Trigger surface | Current state | Gap |
| --- | --- | --- | --- | --- |
| T-01 | Out-of-bounds read/write / undefined behavior | Lexing, parsing, macro expansion and encoding of malformed tokens and overlong lines; disassembly of arbitrary bytes (prefix-dense, truncated, empty files) | Routine bounds checks + assertions; illegal data rows rejected by the generator (`check_insn_tables` covers 9 cases); ASan build (`-DTATUM_SANITIZE=address`) and mutation fuzz (CTest `fuzz_smoke`, ADR-0055 / TC-072; **both exits fuzzed**: assembly 2/3, disassembly 1/3, TC-085 / ADR-0055 D8); **UBSan trap-mode build** (`-DTATUM_SANITIZE=undefined`, clang-cl tree, ADR-0067 / TC-099: UB → `ud1` illegal instruction, 803 instrumentation points, zero triggers across all 262 cases); **UBSan source-line location** (`-DTATUM_SANITIZE=undefined-report`, ADR-0107 / TC-148: custom `__ubsan_handle_*` prints `runtime error: <type> at <file>:<line>:<col>` then `abort()`, no official runtime linked, probe confirms correct line numbers) | **No leak detection** (Windows ASan has no LSan); **fuzz input and ASan still cannot be active together** (ADR-0105 §7.2) |
| T-02 | Memory exhaustion | Huge files, overlong lines, massive macro expansion | Buffers grow on demand; macro expansion, `%include`, `%rep` have hard limits (§3); **peak quantified** (§2.1, TC-086): peak ≈ source text ×19 + 9.7 MB floor, disassembly ≈ input ×2; `%rep` at the limit (1e6) still only 9.9 MB | **No limit on input size** (same as NASM): a 26.7 MB source (1.6M lines) measured 522 MB peak, growing linearly beyond; denial of service can only be handled by outer resource limits |
| T-03 | Infinite recursion / infinite loop | Recursive macros, self-including `%include`, large `%rep` iterations | Depth and iteration count limits + explicit diagnostics | No fuzzing; limit-combination scenarios not systematically covered |
| T-04 | Silent overwrite of user files | `-o` pointing at an existing file or the same file as input | Temp file + atomic replacement; input=output rejected; `-l` and `-o` with the same name rejected | None (fixed 2026-11-18 for `-l` against a not-yet-created target) |
| T-05 | Half-written output | Failure mid-write | Atomic replacement after successful write; temp file removed on failure | — |
| T-06 | Reading unintended files | `%include` accepts absolute paths and `-I` directories | Same as NASM behavior: **no root-directory sandbox** (see §4.1) | Handling untrusted repos needs outer isolation (container / low-privilege user), not provided by the tool |
| T-07 | Terminal control-sequence injection | Diagnostics write file names and raw token text to stderr | Output verbatim | **No control-character escaping** (see §5) |
| T-08 | Hand-edited generated artifacts cause behavioral drift | Instruction-table headers, test docs, DFA | Generated artifacts compared byte-for-byte with generators (`check_insn_tables`, `gen_test_docs --check`, `check_lexer_dfa`) | — |
| T-09 | Supply-chain poisoning | Build- and test-time tools | Zero third-party runtime dependencies; test-time tools do not enter artifacts; **LLVM pinned by sha256** (`16af0591…ced82b2`, matching the official asset `digest`, ADR-0067 §2) | Other test-time tools (NASM/MASM/iced) still record only version numbers, no checksum lock |
| T-10 | Privacy leak | Any path | No network, no writes outside the user's directory, no telemetry | — |
| T-11 | Source-specified write path | NASM-dialect `[map …]` directive (ADR-0212) | Written directly relative to the current working directory; open failure reported. Same as NASM | No atomic replacement/overwrite protection; path comes from the source file, so handling untrusted source needs outer isolation (see §4.2) |

**Conclusion (no hedging)**: this project has **partial memory-safety verification only**. Since 2026-11-21 there are three: the ASan build with `-DTATUM_SANITIZE=address` (ADR-0055, confirmed compatible with the static CRT), deterministic mutation fuzz via the CTest case `fuzz_smoke` — **both exits fed** (assembly source mutation ~2/3, disassembly arbitrary bytes ~1/3, ADR-0055 D8 / TC-085), and since 2026-11-22 the **UBSan trap-mode build** (ADR-0067 / TC-099: clang-cl tree, `-fsanitize=undefined` / `-fsanitize-trap=undefined`, UB → `ud1`, zero runtime, zero triggers across all 262 cases). Since 2026-11-27 a **coverage-guided in-process fuzz** was added (ADR-0105 / TC-145: libFuzzer drives `tests/fuzz/fuzz_tatum.c`, 20k rounds at 465 exec/s, `cov 3452` / `ft 13280`, `fuzz_short` registered only in the `-DTATUM_FUZZ=ON` clang-cl tree). Since 2026-11-28 a **UBSan source-line-location mode** was added (ADR-0107 / TC-148: `-DTATUM_SANITIZE=undefined-report`, a custom handler prints `runtime error: <type> at <file>:<line>:<col>` without linking the locally unavailable official runtime; probe confirms correct line numbers, and that tree shows zero UB triggers across 282 functional/golden items). Since 2026-11-28 TC-149 restored the local `-DTATUM_FUZZ=ON` tree: `LLVMFuzzerCustomMutator` is confirmed to take over, `fuzz_short` 20k rounds green, and two runs with the same seed agree (ADR-0107 §8.2).

**Still absent**: fuzz input and ASan active together (the local LLVM 23 has only dynamic ASan, which mixed with the libFuzzer runtime of the bundled static CRT causes false crashes inside libFuzzer, so ADR-0105 §7.2 does coverage instrumentation only — grown corpus must be replayed in an ASan tree), **leak detection** (Windows ASan has no LSan). The T-02 stress baseline has been added (§2.1, TC-086), but it gives **numbers**, not a limit: memory still grows linearly with input size. Externally we may only say "crashes, out-of-bounds and common undefined behaviors have been covered with ASan + UBSan (trap/line-location) + mutation fuzz"; we must **not** claim "memory safety verified" or "no undefined behavior", nor write "fuzz found nothing" as "no leaks". This boundary is written in ADR-0055 §2 D7, ADR-0067 D6 and ADR-0107 §8; changing it requires a new ADR.

### 2.1 Stress baseline (T-02, measured 2026-11-21)

Script `tools/bench/bench_memory.py` (under `tools/`, **not in CTest**). Three methodology points: Release binary; peak taken from the kernel-maintained `PeakWorkingSetSize` (not polling sampling, see the script docstring); each case run 3 times taking the maximum peak, the disassembly case once. Corpus reuses `tools/bench/bench_assemble.py`'s `int` profile and `build_source()` — only with the same source can new numbers be compared horizontally with the historical numbers of ADR-0037/0038.

| Case | Input | rc | Peak working set | First diagnostic | Time |
| --- | --- | --- | --- | --- | --- |
| Startup floor | `--version` | 0 | 9.7 MB | — | 0.01s |
| 200k lines | 200 003 lines / 3.3 MB | 0 | 74.2 MB | — | 0.27s |
| 800k lines | 800 003 lines / 13.3 MB | 0 | 265.8 MB | — | 1.03s |
| 1600k lines | 1 600 003 lines / 26.7 MB | 0 | 521.7 MB | — | 2.05s |
| 1 MiB overlong line | **1 line** / 5.0 MB | 0 | 111.7 MB | — | 0.17s |
| 4 MiB overlong line | **1 line** / 20.0 MB | 0 | 414.7 MB | — | 0.63s |
| `%rep` 1 000 000 (exactly the limit) | 1 million expanded `nop`s | 0 | 9.9 MB | — | 0.23s |
| `%rep` 1 000 001 (over the limit) | same +1 | 1 | 9.9 MB | `PP068` | 0.01s |
| Disassemble 64 MiB | 64.0 MB arbitrary bytes | 0 | 137.9 MB | — | 45.12s |

Four conclusions:

1. **Peak grows linearly with source text, coefficient ≈ 19**. After subtracting the 9.7 MB floor, 200k / 800k / 1600k are 64.5 / 256.1 / 512.0 MB for 3.3 / 13.3 / 26.7 MB source text, giving **19.5 / 19.3 / 19.2 MB peak per MB of source**; 8× the lines gives 7.94× the peak (floor removed), so the linear relationship holds with no hidden quadratic term. The absolute amount also **lines up** with ADR-0038's "200k lines 74.3 MB" (74.2 MB here) — showing the measurement methodology is comparable to history, not a new ruler.
2. **Overlong lines do not amplify further**. 4 MiB of data crammed into one line (20 MB text) and 20 MB of ordinary source have the same coefficients 20.3 / 19.2, showing the lexer cuts by line but does not cache by line: a single line does not push the peak into "line-length-squared" territory. A 1 MiB single line measured 0.17 s, 4 MiB 0.63 s.
3. **Massive macro expansion is a time risk, not a memory risk**. `%rep` at the default limit of 1 million still peaks at only **9.9 MB** (0.2 MB above floor) — expansion is produced in a stream, not materializing all 1 million statements at once; the over-limit case exits in 0.01 s with `PP068`. So T-02 on the `%rep` surface is covered by §3's limits and needs no extra memory protection.
4. **The disassembly coefficient is 2**. 64 MB of arbitrary bytes → 137.9 MB (128.2 MB above floor, ≈ 2× input), because the whole file is read into memory at once and decode results do not accumulate. **An observation unrelated to memory was measured along the way**: the same 64 MB of fully random bytes took 45 s (~1.4 MB/s; this figure is the TC-086 time point, after TC-090 the same tier is ~19 s, memory peak unchanged). This number is **not representative of typical input**, and the cause is the opposite of the initial guess — `tools/bench/bench_disasm.py` measured (TC-087) that only **13.4%** of fully random bytes degrade to `db`, the other 86.6% decode into legal instructions; the slowness is the **instruction count** (26M instructions × ~630k/sec), not "byte-by-byte retry"; the known-encoding tier is in [`design-disassembler.md`](./design-disassembler.md) §8.3. Disassembly has no performance requirement (no matching NFR in `requirements.md`), registered as an observation, not a defect of this card.

**Boundary (no hedging)**: this section is **quantified**, not **capped**. Apart from the three items in §3 (macro depth, `%include` depth, `%rep` count), input files have **no limit on size, line count or single-line length** — same as NASM. Therefore, against untrusted input, the memory-exhaustion defense remains external (ulimit / container memory limit / task timeout), not provided by this tool. Conversely, this section **cannot** be cited as "memory usage is controllable": 26.7 MB of source requires a 522 MB peak, and that ratio is itself a usable denial-of-service lever.

## 3. Resource constraints and denial of service

All limits are **explicit config items**; exceeding them gives a diagnostic and exits, never silent truncation:

| Limit | Default | Config entry | Over-limit behavior |
| --- | --- | --- | --- |
| Macro expansion recursion depth | 256 | `--max-depth` / `max-depth` | Error naming the owning macro |
| `%include` nesting depth | 64 | `--max-include` / `max-include` | Error naming the include-chain location |
| `%rep` single-iteration count | 1 000 000 | `--max-rep` / `max-rep` | Error (equal to the limit allowed, exceeding rejected) |
| Per-file input bytes | 0 (unlimited) | `--max-input-bytes` / `max-input-bytes` | `IO008` when `> limit` (`ADR-0301`) |
| Per-line bytes (excl. EOL) | 0 (unlimited) | `--max-line-bytes` / `max-line-bytes` | `IO009` when `> limit` (`ADR-0301`) |

Boundary-value semantics (equal to the limit allowed) are pinned by cases such as `golden_max_rep_cli` (5 iterations exactly at the limit) and `golden_max_rep_exceeded`, see [`testing.md`](./testing.md) §4.2 and [`test-cases.md`](./test-cases.md).

## 4. Filesystem boundary

### 4.1 Input: `%include` and config file

Search order: the source file's directory → `-I` directories (in given order); absolute paths used directly. **No root-directory restriction**, same as NASM — a deliberate design choice of a local tool, not an omission:

- Benefit: consistent with existing assemblers, build scripts can be reused directly;
- Cost: in the "assemble a repo provided by someone else" scenario, `%include` can read any file the process has permission for. Isolation in that case is the job of an outer layer (container, low-privilege user, CI sandbox), not the tool.

`%pathsearch` and `%depend` reuse the same search function with identical behavior.

### 4.2 Output: atomic replacement and overwrite protection

| Scenario | Behavior | Basis |
| --- | --- | --- |
| `-o` points at an existing file | Write `<output>.tmp`, atomically replace on success (Windows `MoveFileExW`, POSIX `rename`) | `src/outfile.c` |
| Input and output the same file | Reject, exit code 2 | `outfile_same` |
| `-l` and `-o` the same file (incl. a not-yet-existing new file) | Reject, exit code 2 | `outfile_same_path` |
| `-l` and binary both stdout | Reject, exit code 2 | `src/cli.c` |
| Directory unwritable / disk full | Error, no half-written artifact left | `src/outfile.c` |
| Mapping path specified by `[map]` | Written directly (no `.tmp`/atomic replacement); open failure reported; no filename writes stdout | `src/lang_run.c`, ADR-0212 |

## 5. Diagnostic output and terminal injection

Diagnostics (`src/diag.c`) write file names, line numbers and raw token text to stderr. Currently **no control-character escaping** (T-07): if a source file contains bytes such as `ESC`, the terminal may change colors, move the cursor or rewrite the title. The risk surface is limited to "viewing diagnostic output of someone else's source file in a terminal"; severity is low but it is a real gap.

Fix direction (not scheduled): when rendering diagnostics, escape `0x00`–`0x1F` and `0x7F` as `\xNN` while preserving readable Unicode. Any implementation must first add a golden case pinning that "file names and tokens containing ESC are not output verbatim".

## 6. Data and privacy

- **No collection**: no telemetry, no statistics reporting, no accounts.
- **No network**: the process makes no network requests (including update checks).
- **On-disk scope**: only the output specified by `-o`, the listing specified by `-l`, the mapping file specified by `[map]`, and the `<name>.tmp` temp files for the first two (deleted/renamed on success).
- **No traces**: no writes to cache directories, no writes to `HOME`.

## 7. Dependency supply chain

| Category | Content | Risk handling |
| --- | --- | --- |
| Runtime dependencies | No third-party libs; C99 + platform APIs (isolated in `src/compat.h`) | Attack surface is only our own code and system calls |
| Build time | CMake, MSVC / GCC / Clang | Use distro/official installers, checksums not pinned |
| Test time | NASM 3.02, iced-x86 1.22.0, Node.js, Graphviz | **Must not become runtime dependencies** (AGENTS §7.1); versions recorded in test comments and `../tracking/development-log.md` |
| Generated artifacts | Instruction/CPU table headers, DFA, test docs | Byte-for-byte comparison against generators, preventing hand-edit drift (T-08) |

## 8. Security test checklist

| Check | Means | Location |
| --- | --- | --- |
| Illegal data rows rejected | Generator self-test (9 illegal + 3 legal cases) | `tests/check_insn_tables.py` |
| Resource limits and boundary values | `golden_max_rep_cli` (boundary) / `_config` / `_exceeded`, `golden_max_depth_cli`, `golden_max_include_cli` | `tests/golden/CMakeLists.txt` |
| Four classes of output-file safety | duplicate output, empty filename, input=output, unwritable | `golden_cli_*` |
| Listing/output conflicts | same file, both stdout, mutual exclusion with `--emit-asm`/`--dump-tokens` | `golden_lang_list_*` |
| Diagnostic and exit-code contract | stdout, stderr, rc triple on success/failure paths | `testing.md` §4 |
| Memory safety (partial) | ASan build + mutation fuzz smoke (crashes / out-of-bounds / infinite loops), both assembly and disassembly exits covered; plus coverage-guided in-process fuzz (clang-cl tree only, **without ASan**, ADR-0105 §7.2) | `tests/fuzz/fuzz_smoke.py`, `tests/fuzz/fuzz_tatum.c`, `-DTATUM_SANITIZE=address`, `-DTATUM_FUZZ=ON`, ADR-0055 (D8), ADR-0105 |
| Undefined behavior (partial) | UBSan trap-mode build: a hit becomes an `ud1` illegal instruction, zero runtime; **presence only, not location** | `-DTATUM_SANITIZE=undefined` (clang-cl tree), ADR-0067 |
| Undefined-behavior location | report mode: custom handler prints `runtime error: <type> at <file>:<line>:<col>` then aborts, no official ubsan runtime linked; probe confirms correct line numbers | `-DTATUM_SANITIZE=undefined-report`, `tests/ubsan/probe.c`, ADR-0107 §8.1 |
| Memory safety (uncovered) | **Missing**: fuzz input and ASan active simultaneously (needs LLVM with static ASan, or a separate MSVC-side harness), leak detection (no LSan on Windows), effective validation of structured mutation; the local fuzz tree is currently unlinkable | see §2 T-01, ADR-0105 §7.2, ADR-0107 §8.2 / TC-149 |
| Resource exhaustion (partial) | Peak **quantified** (§2.1: source text ×19, disassembly ×2, `%rep` within limit 9.9 MB) but **no input-size limit**; rejection of `%rep`/depth/include-depth pinned by Golden | `tools/bench/bench_memory.py` (not in CTest), `tests/golden/CMakeLists.txt`, §2 T-02 |

## 9. Review triggers

Any of the following requires re-reviewing this file (and tiering per `process/change-control.md`):

1. Introducing any third-party runtime dependency (currently zero, breaking it is L3).
2. Adding an output format or allowing writes to a new path category.
3. Supporting remote/URL-form `%include` or config files.
4. Adding an "assemble-then-execute" convenience feature.
5. Starting to use Tatum as a server-side component or in a CI stage handling untrusted repos.
6. After completing ASan/UBSan or fuzz (requires syncing §2 conclusions and §8 checklist). **Triggered twice**: 2026-11-21 (ADR-0055) landed ASan + mutation fuzz; 2026-11-22 (ADR-0067) landed the clang-cl verification baseline and UBSan trap mode, with §2 conclusion, T-01/T-09 and §8 checklist all synced. **Third trigger 2026-11-27** (ADR-0105 / TC-145): libFuzzer coverage guidance landed, §2 conclusion and T-01/§8 checklist synced; but fuzz input and ASan still cannot be active together (same LLVM has only dynamic ASan, see ADR-0105 §7.2), leak detection still missing, re-review when filled. **Fourth trigger 2026-11-28** (ADR-0107 / TC-148): UBSan source-line location landed, §2 conclusion, T-01 and §8 checklist synced; structured mutation not validated and the local fuzz tree is now unlinkable (ADR-0107 §8.2, assigned to TC-149), these gaps are honestly preserved.
7. **§2.1 stress-baseline numbers change by an order of magnitude**, or a hard limit is introduced for input size or line length (that would change §3's config table and the CLI contract, a red-zone change). The first measurement on 2026-11-21 (TC-086) does not trigger review: it only turned "unmeasured" into "measured" without changing the status quo.

## 10. Related

- Scope and invariants: [`charter.md`](./charter.md) §5, §7 (summary and pointers)
- Build and runtime environment: [`operations.md`](./operations.md)
- Selection and dependency list: [`technology-selection.md`](./technology-selection.md)
- Test strategy and tool versions: [`testing.md`](./testing.md)
- External sources: [`reference/sources.md`](./reference/sources.md)
