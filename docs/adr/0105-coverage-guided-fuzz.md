---
title: Coverage-guided fuzz: an in-process libFuzzer harness
adr_id: ADR-0105
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0105 Coverage-guided fuzz: an in-process libFuzzer harness

- **Status**: Accepted (2026-11-27; the user confirmed the start; implementation conclusion in §7)
- **Date**: 2026-11-27
- **Scope**: `tests/fuzz/fuzz_tatum.c` (new), `tests/fuzz/tatum.dict` (new), `tests/fuzz/corpus/` (new seeds), `CMakeLists.txt` (new option `TATUM_FUZZ`, default `OFF`), `tests/CMakeLists.txt` (the `fuzz_short` target, **not part of the default CTest**), `docs/security-privacy.md` §2/§8, `docs/testing.md` §1.1, status and log
- **Related**: ADR-0055 (ASan + `fuzz_smoke` mutation smoke), ADR-0067 (UBSan trap mode), `docs/security-privacy.md` T-01, TC-072 / TC-085 / TC-086 / TC-099, INV-05 (zero third-party runtime dependencies)

## 1. Problem

The existing `tests/fuzz/fuzz_smoke.py` (347 lines) is **black-box deterministic mutation**: randomly mutate seed bytes, start a `tatum` process, and check only three things—the exit code is in `{0,1,2}`, stderr carries no sanitizer report, and there is no timeout. It holds the line on "must not crash", but has three structural limitations:

1. **Mutation is blind**. Without coverage feedback, random byte changes only reach the seed's neighborhood; deep paths such as `%rep` nesting, macro recursion and EVEX tuple compression depend on luck.
2. **One process per round**. The hot path accounts for a tiny fraction of each round's time, which is why `fuzz_smoke` dares to run only 120 rounds (see the comment in `tests/CMakeLists.txt`).
3. **Exit code only**. The ASan tree catches memory errors but not "contract broken": for example, `tatum_run_stream()` returns 0 while writing nothing, or returns nonzero while leaving half-written output.

`docs/security-privacy.md` §2 lists this as the **only security item not yet completed**: "libFuzzer's coverage guidance (the runtime is there; what is missing is the in-process harness)".

## 2. Decisions

### D1 Shape: a single-file harness + the libFuzzer runtime

Add `tests/fuzz/fuzz_tatum.c`, implementing only `LLVMFuzzerTestOneInput`. No `main`—use `clang_rt.fuzzer` (the one with `main`). The runtime is already available on this machine: `~/tools/llvm/c/lib/clang/23/lib/windows/clang_rt.fuzzer-x86_64.lib` and `clang_rt.fuzzer_no_main-x86_64.lib` (clang 23.1.6).

### D2 Mode dispatch: the first byte selects the exit; ratios match the existing smoke

`b = data[0] % 3`:

| `b` | Exit | Entry |
| --- | --- | --- |
| `0` | Full frontend `asm` (macro expansion + assembly, flat bin) | `tatum_run_stream()`, `frontend = TATUM_FRONTEND_ASM` |
| `1` | `lang` frontend (assembly only, rendered through `emit_asm`) | `tatum_run_stream()`, `frontend = TATUM_FRONTEND_LANG` |
| `2` | Disassembly | `lang_disasm_one()` consumes bytes one instruction at a time until exhausted |

The ratios follow ADR-0055 D8's "assembly 2/3, disassembly 1/3" and introduce no new criterion.

### D3 Entry points use only the public API (assembly side); disassembly uses the internal header

`run_pipeline()` is a `static` in `src/preproc.c`, not a callable entry. The assembly side always goes through `tatum_run_stream()` from `include/tatum/tatum.h`—its contract ("return 0 means success; failure does not damage an existing output") is itself the fuzz target. Disassembly has no public API, and the harness is in-tree, so it includes `lang_disasm_one()` from `src/lang_disasm.h` directly: it writes no `FILE*` and decodes exactly one instruction, ideal for feeding arbitrary bytes.

### D4 Output and diagnostics: neither touches disk

- Output: `tmpfile()`, rewound and reused each round, `fclose` at harness exit.
- Diagnostics: swap `TatumOptions.diag_sink` for a **counting-only** sink (`diag_user` points at a `long`), no stderr writes. Reason: the default sink flushes every diagnostic to stderr, the largest I/O cost during fuzzing, and libFuzzer would mix the noise into its own reports.
- `max_errors = 8`: an error storm only slows a round and does not affect the "find crashes" goal.
- `max_depth` / `max_include` / `max_rep` / `read_buffer` use built-in defaults—they are the key to preventing blowups, and lowering them would bypass deep paths.

### D5 Build: new option `TATUM_FUZZ`, default `OFF`, clang-cl only

Do not reuse `TATUM_SANITIZE`: that option's values are `OFF|address|undefined`, and ADR-0055 D1 limits `address` to MSVC while ADR-0067 limits `undefined` to clang-cl, so its semantics are already full. The new option `TATUM_FUZZ=ON` requires the C compiler to be clang-cl (otherwise `message(FATAL_ERROR)`) and brings:

- `tatum_core` compiled with `-fsanitize=fuzzer-no-link,address`;
- the `fuzz_tatum` target compiled with `-fsanitize=fuzzer,address`;
- the runtime DLL directory added to `PATH`, following the `TATUM_SANITIZER_RUNTIME_DIR` approach.

The behavior of the default MSVC tree, CI (MSVC), and the three existing trees `build-asan` / `build-clang` is **completely unchanged**: the option defaults to `OFF` and the target is not generated.

### D6 Corpus and dictionary: seeds go into the repository, crash artifacts do not

- `tests/fuzz/corpus/asm/`: 20–30 source files drawn from `tests/cases/` covering different features (a few each of macros, `%rep`, NASM dialect and object formats);
- `tests/fuzz/corpus/disasm/`: one slice each from `tests/golden/` and the corpus binaries;
- `tests/fuzz/tatum.dict`: mnemonics, pseudo-instructions, `%` directives, decorators (`{k1}`/ `{z}`/`{1toN}`), segment prefixes.
- Crash artifacts go to `--failures-dir` (`temp/fuzz-failures/`, already covered by `.gitignore`) and **do not enter the repository**.

### D7 Gates: `fuzz_short` is registered separately, not in the default CTest

The default CTest runs only on the MSVC tree, which has no `clang_rt.fuzzer`, so `fuzz_short` (`-runs=20000 -max_len=65536 -timeout=10`) is registered only in `TATUM_FUZZ=ON` trees. Long runs (`-max_total_time=86400`) are manual. CI does not hook this—CI is MSVC, so hooking it would only produce a SKIP and add noise.

### D8 Failure handling: this card covers "runs and reproduces", not fixes

After a crash is found: archive the artifact directory → minimize (libFuzzer `-minimize_crash=1`) → open a separate BUG card (numbering continues the `BUG-` ledger) and characterize before fixing per the "evidence tiers". This card's acceptance is "the harness runs continuously, reproduces reliably, and has coverage numbers"; it **does not promise zero findings**.

## 3. Alternatives and rejections

- **Only raise the round count of `fuzz_smoke`**: rejected. It is still blind mutation with a process per round; raising the count only burns time on process creation, and coverage does not grow.
- **AFL++ / honggfuzz**: rejected. On Windows they need either WSL or a whole extra toolchain and runtime; INV-05 does not introduce third-party runtime dependencies, and test tooling is no exception. clang's bundled fuzzer runtime adds zero new dependencies.
- **External mode (`tatum.exe` + libFuzzer's `-fork`)**: not adopted. Coverage is only available in-process; `-fork` on Windows relies on POSIX `fork()`, whose availability this project has not verified, so it is not used as a design premise.
- **Writing our own coverage instrumentation (`-fsanitize-coverage=trace-pc-guard` + a custom driver)**: rejected. That amounts to rewriting an inferior libFuzzer, with maintenance costs far exceeding the benefit.

## 4. Consequences

**Benefits**: both exits gain coverage feedback; a round drops from "start a process" to "call a function", so the same time runs two to three orders of magnitude more inputs; crashes can be minimized and regressed (the artifact directly becomes a seed).

**Costs**: one more build option that is off by default and one target that exists only in clang-cl trees; the corpus enters the repository (target < 64 KB); the "still missing" row in `security-privacy.md` §2 must be rewritten, and `docs/testing.md` §1.1 must state that this is not in CI.

**Unaffected**: the default MSVC tree, CI, and the CTest case count (`fuzz_short` is registered only under `TATUM_FUZZ=ON`); not a single byte in `src/` changes.

## 5. References

- ADR-0055 D8 (the 2/3 + 1/3 ratio of the two exits and the principle "hit both exits").
- ADR-0067 (sanitizer usage and the runtime directory on clang-cl).
- The `tatum_run_stream()` contract in `include/tatum/tatum.h`.
- `lang_disasm_one()` in `src/lang_disasm.h` (writes no `FILE*`, returns the number of bytes consumed).
- Local measurements: `clang-cl --version` = 23.1.6; `clang_rt.fuzzer{,_no_main}-x86_64.lib` both present under `lib/clang/23/lib/windows/`.

## 6. Revisit triggers

- A harness round exceeds 50 ms → `max_len` or `max_errors` is not tuned right; reduce the per-round cost before talking about coverage.
- A 24 h run stalls in coverage and `ft` (features) stops growing → change the corpus and extend the dictionary, not the time.
- A third exit needs fuzzing in the future (listings `-l`, object-format writing, `-M` dependency output) → re-evaluate the harness dispatch; D2 of this ADR covers only assembly and disassembly.
- clang's fuzzer runtime changes ABI on Windows → revisit D5's linking approach.

## 7. Implementation conclusion (2026-11-27)

The landed files match D1–D8, but four deviations must be recorded—the first changes the expectation that "ASan is also running", directly affecting the conclusion in `security-privacy.md`.

### 7.1 Measured numbers

`temp/build145-fuzz` (clang-cl 23.1.6 + Ninja + `-DTATUM_FUZZ=ON`, Release):

| Metric | Value |
| --- | --- |
| 20,000-round wall time | 43 s (37 s in CTest, including corpus copy) |
| Execution speed | 465 exec/s |
| Coverage | `cov: 3452` edges, `ft: 13280` features |
| Corpus growth | 11 seeds → 1512 units / 451 KB (build directory, not in the repository) |
| Crashes | 0 (within 20,000 rounds) |

The slowest round was 0 s (`slowest_unit_time_sec: 0`) and peak RSS was 45 MB—the bounds of `max_len=65536` and `max_errors=8` are sufficient, no case of "deep recursion dragging a round to seconds" appeared, and D4's concern did not materialize on this corpus.

### 7.2 Deviation 1 (important): no ASan on top

D4/D5 say "ASan + coverage". That turned out to be impossible because LLVM 23 on this machine ships only **dynamic** ASan (`clang_rt.asan_dynamic-x86_64.dll`, requiring `/MD`), while the same version's `clang_rt.fuzzer-x86_64.lib` bundles a **static** CRT object. Linking both:

- produces hundreds of `LNK4217 locally defined symbol imported` warnings at link time (libFuzzer's `fwrite`/`fclose`/`abort` collide with libucrt's symbols of the same name);
- reports `AddressSanitizer: global-buffer-overflow` at run time on **empty input**, with the stack `_asan_wrap_strlen` ← `LLVMFuzzerMutate`—the error is inside libFuzzer itself, a false report from the two CRTs interleaving.

So the harness does **coverage instrumentation only** (`-fsanitize=fuzzer`, static CRT `/MT`, consistent with the libFuzzer runtime). Memory safety remains the job of the MSVC ASan tree (`build-asan`) + `fuzz_smoke`: corpus grown by fuzzing must be replayed on that tree, with commands in `docs/operations.md`. **This is not glossed over**: `security-privacy.md` §2's "libFuzzer coverage guidance" can be marked "hooked up", but "ASan covers fuzz input" still does not count as complete—completing it would require a different LLVM with static ASan, or a separate harness on the MSVC side (MSVC has no libFuzzer instrumentation and can only do coverage-agnostic mutation).

### 7.3 Deviation 2: linking is driven by clang-cl

For MSVC-style toolchains CMake defaults to wrapping with `cmake -E vs_link_exe` and ultimately calls `lld-link` directly. On that path `-fsanitize=fuzzer` never reaches the clang driver and the runtime library is not added (first the missing `__sanitizer_cov_8bit_counters_init`, then after adding the library by hand, the false crash of 7.2). The fix: under `TATUM_FUZZ=ON`, override

```cmake
set(CMAKE_C_LINK_EXECUTABLE
    "<CMAKE_C_COMPILER> <OBJECTS> -o <TARGET> -fsanitize=fuzzer <LINK_LIBRARIES>")
```

Note that `<LINK_FLAGS>` must not be expanded: it holds linker switches such as `/machine:x64` and `/subsystem:console`, and the clang-cl driver would treat them as input files (measured: "no such file or directory: '/machine:x64'"). The cost is no embedded manifest, which the test binary does not need.

### 7.4 Deviation 3: the fuzz tree produces only the harness

The core library is instrumented with `fuzzer-no-link`, but `tatum` / `tatum-dbg` / the unit tests link the same library without the sancov runtime, so linking necessarily fails. Therefore `src/CMakeLists.txt` and `tests/CMakeLists.txt` `return()` early when `TATUM_FUZZ=ON`: in that tree there is only the `fuzz_tatum` target and only the `fuzz_short` CTest entry. The default tree is not affected by a single line (measured: the Debug tree is still 282/282).

### 7.5 Deviation 4: the corpus is copied into the build directory

Fuzzing **grows** the first corpus directory (1415 extra units in 20,000 rounds). Using `tests/fuzz/corpus` directly would dirty the repository. Instead `file(COPY ...)` to the build directory, and CTest runs the writable copy; crash artifacts (`crash-*`) also land in the build directory.

### 7.6 One observation (not deliberately handled)

At link time clang-cl also automatically pulls in `clang_rt.ubsan_standalone-x86_64.lib` (again a string of `LNK4217` warnings). That is, these objects actually run with UB checking—one layer more protection than expected, at the cost of hundreds of link warnings. It is not turned off: the warnings do not affect the artifact, and turning them off would require finding the right place for `-fno-sanitize=undefined`; if silencing is wanted in the future, first confirm it is genuinely not a required dependency of `-fsanitize=fuzzer`.
