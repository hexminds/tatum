---
title: "Memory safety validation: ASan build configuration and a mutation-fuzz smoke entry"
doc_id: ADR-0055
adr_id: ADR-0055
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0055 Memory safety validation: ASan build configuration and a mutation-fuzz smoke entry

- Status: Accepted (2026-11-21)
- Related: T-01 in `08-security-privacy.md` §2, RISK-08 in `plan/risks.md`, `testing.md` §1.1, `09-operations.md` §2, TC-072
- Upstream: the user's 2026-11-21 instruction "continue development" and their choice to "start the memory-safety validation effort"

## 1. Background

The conclusion in `08-security-privacy.md` §2 is blunt: this project has **no systematic memory safety validation** — no sanitizer build, no fuzz target, no stress baseline, and "must not claim memory safety is validated before the effort is started". RISK-08 has therefore long been "active", and `01-charter.md` §7 also lists this as a known gap.

The blocker is now gone: P9–P15 are all closed and the defect ledger has no open items, so this is the window to pay down this engineering debt. Before landing it, four questions must be answered: is a usable sanitizer available on this machine, does it conflict with the existing static CRT decision, how to fuzz without clang, and at what point it counts as closed.

**Measured conclusions (2026-11-21, this machine: VS 18 Enterprise / MSVC 14.51.36231)**:

1. MSVC's `/fsanitize=address` is available, and its runtime is a dynamic DLL: `VC/Tools/MSVC/<ver>/bin/Hostx64/x64/clang_rt.asan{,_dbg}_dynamic-x86_64.dll`, with the import library at `lib/x64/clang_rt.asan{,_dbg}_dynamic-x86_64.lib`.
2. **ASan can coexist with the static CRT (`/MT`)**. A probe (deliberately writing 1 byte out of bounds on the heap) compiled, linked and ran successfully under `CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded`, and correctly reported `heap-buffer-overflow`. This contradicts the common claim that "MSVC ASan requires `/MD`"; measurement refutes it — so the release build's CRT strategy **need not change**.
3. At runtime the above DLL must be findable, otherwise the process exits directly with `127` (`STATUS_DLL_NOT_FOUND`) and not a single line of report appears. Injecting it into `PATH` makes it normal.
4. This machine has **no clang / clang-cl**, hence no libFuzzer and no UBSan.

## 2. Decision

**D1 Add a CMake option `TATUM_SANITIZE`, valued `OFF` (default) and `address`.** When enabled, append `/fsanitize=address /Zi /Oy-` to all targets plus the link option `/INCREMENTAL:NO`. Non-MSVC toolchains get a direct `FATAL_ERROR` — no "looks supported" illusion is left on combinations not verified on this machine.

**D2 ASan uses a separate build tree `build-asan`, never reusing `build/`.** `/fsanitize=address` changes code generation of every translation unit and cannot coexist with the regular tree's `CMakeCache` and its artifacts; mixing the two in one tree only turns "which binary ran this time" into a memory burden (this road was already walked once when TC-062 unified the build directories). The release build's CRT strategy (static `MultiThreaded`) is **unchanged**; rationale in §1 measurement 2.

**D3 The ASan runtime directory is injected by CTest; users need not set `PATH` by hand.** `tests/CMakeLists.txt` uses `ENVIRONMENT_MODIFICATION` when `TATUM_SANITIZE=address` to prepend the directory of `CMAKE_C_COMPILER` (i.e. `bin/Hostx64/x64`) to `PATH`. Without this step the failure mode is **exit code 127 with no output at all**, extremely hard to distinguish from "the assembler crashed", so it must be automated.

**D4 Fuzz via a Python-driven mutation fuzz, without introducing libFuzzer.** The reason is no clang on this machine (§1 measurement 4); installing LLVM just for fuzz would drag the "different compiler" byte/warning stance in with it. Approach: a seed corpus + a deterministic PRNG with a fixed `--seed`; each round does byte substitution/insertion/deletion/block copy, writes the variant to a temp file, and feeds it to `tatum`.

**D5 The fuzz criterion is "three must-nots", not "must error".** Each round asserts only: (a) exit code ∈ {0, 1, 2} (the `keywords.md` §11 contract, i.e. neither a crash nor an assertion); (b) stderr contains neither `AddressSanitizer` nor `runtime error`; (c) `--timeout` (default 10s) is not exceeded. It does not compare diagnostic text and does not require bytes to be emitted — the purpose of fuzz is to find crashes, not semantic errors, which belong to golden and comparison tests. On failure the variant and stderr are written to `temp/fuzz-failures/` and the run exits 1.

**D6 One script, two uses: a short CTest run + a long manual run on the ASan tree.** The CTest case `fuzz_smoke` is registered on the regular tree (default 120 rounds, about a dozen seconds), guarding "the regular build also does not crash or loop forever"; the ASan tree does not run the whole ctest suite (16 unit-test executables are an order of magnitude slower under ASan and low-yield), but runs `python tests/fuzz/fuzz_smoke.py --tatum build-asan/bin/Debug/tatum.exe
--iterations 2000` directly. Both paths share the same criterion code.

**D7 UBSan is explicitly not done; the gap stays logged.** MSVC does not provide UBSan; impossible is impossible. T-01 in `08-security-privacy.md` §2 changes from "none" to "partially filled", and the **uncovered items** are written out: no UBSan, no libFuzzer-style structured mutation, no coverage feedback, no stress baseline (T-02 remains open). "ASan + mutation fuzz" must not be written as "memory safety validated".

**D8 Coverage is counted by "exits", not by "rounds": fuzz must hit both assembling and disassembling.** (2026-11-21 / TC-085 addendum) When D4–D6 landed, `fuzz_smoke` fed only assembly source, going through `--frontend lang|preproc -f bin|elf64`; the `--disasm` branch (read arbitrary binary → decode instruction by instruction with `lang_disasm_one` → render with `disasm_run_file`) **was never fuzzed even once**, while the changes in TC-082/084 all lived there. A 3000-round ASan long run therefore concluded "zero findings" while actually recording a coverage segment that did not exist.

Terms:

1. **Each round first rolls for an exit**; disasm takes about 1/3 (`--disasm-share` is adjustable; the gate uses the default). A disasm round is much cheaper (one linear scan, no macro expansion, no layout pass), so at the same round count 1/3 is enough to cover its branches; the three assembling combos keep their original density.
2. **Disassembly input is arbitrary bytes**; the focus is not "legality" but **prefix density** (`66/67/
   F2/F3/REX/C4/C5/62`): out-of-bounds and truncation hide most easily in these bytes, and purely random bytes mostly
   become `UNKNOWN` at the first byte. Lengths must include **0**, and periodically point at **a nonexistent path** to hit the early return of the `read_all` failure.
3. **The two exits share the same criterion code** (`check_result`). No second CTest case is registered — two copies of the criterion will eventually drift, and the ASan long run will automatically include disassembly.
4. **The determinism stance becomes "same seed + same script version"**: adding an exit changes the PRNG consumption order, so old seeds yield new sequences on the new script. This is a tightening note on D6's "same seed must give the same sequence", not an overturn.
5. **When adding an exit, sync the wording in `tests/test-cases.cmake`, `testing.md` and `08-security-privacy.md` §2** — the meaning of "zero findings" must match "which exits were fed", otherwise it manufactures false evidence in a report (the evidence-criterion hierarchy of ADR-0054 applies here too: a coverage claim is criterion as well).

## 3. Alternatives and rejection reasons

| Approach | Rejection reason |
| --- | --- |
| Install LLVM and use clang-cl + `-fsanitize=address,undefined` + libFuzzer | Changing the compiler also changes the warning set, inlining and optimization stance, equivalent to introducing a second unverified build baseline; the benefit (UBSan + coverage guidance) does not justify the cost |
| Change the release build to `/MD` to enable ASan | §1 measurement 2 already proves it unnecessary; and it would overturn the established decision in `CMakeLists.txt` to "statically link the C runtime so artifacts do not depend on redistributables" |
| Do fuzz only, no sanitizer | Out-of-bounds reads often change neither the exit code nor the output; without ASan they are invisible, which is exactly T-01's core threat |
| Use `gflags`/`_CrtSetDbgFlag` or the like instead of ASan | They only check the heap, not stack or global overflows, nor the immediacy of use-after-free |
| Fuzz by "randomly generating whole source files" rather than mutating seeds | Purely random text is almost entirely rejected at the lexical stage and cannot reach the encoder; mutated seeds preserve structure |
| Register a separate `fuzz_disasm_smoke` case for disassembly (TC-085 alternative) | The criterion code would need a copy, and the two copies will drift; and the ASan long run (which per D6 runs only `fuzz_smoke`) would not automatically include it. Adding a mode preserves "one criterion" and lets both paths share the same round count and the same failure-dump logic |

## 4. Consequences

- A new **optional** build path and one CTest case; the default build (`build/`, no options) sees zero change in artifact bytes, diagnostics, or CLI contract.
- The cost is that `build-asan/` occupies disk separately (about 1.5× the source size), and runs 2–5× slower under ASan — used only for validation, never for daily development or benchmarks (numbers from `tools/bench_assemble.py` **must not** be taken on the ASan tree).
- Crashes found by fuzz are logged per `.ai/bug-log.md`; no new "fuzz defect" category is created: what it exposes is a defect in an existing module, filed under that module's number sequence.
- The case enters `tests/test-cases.cmake` and `docs/test-cases.md` (generated), so closing it out requires regeneration and `--check`.

## 5. Validation

- **Probe level**: `temp/asan_probe.c` (not committed) verifies that ASan on this machine really reports `heap-buffer-overflow`, covering both dynamic and static CRT configurations.
- **Build level**: `cmake -S . -B build-asan -DTATUM_SANITIZE=address` configures successfully, and `--build build-asan --config Debug --target tatum` produces the executable.
- **Case level**: `ctest -R fuzz_smoke` passes on the regular Debug/Release trees; a manual `--iterations 3000` on the ASan tree shows no `AddressSanitizer` strings, and both the `assemble=` / `disasm=` counters in the summary are nonzero (D8: proof both exits really ran).
- **Coverage level (D8)**: run one short round each with `--disasm-share 1.0` and `0`, confirming that single-exit configurations also do not crash — preventing "added a mode but never entered it" fake coverage.
- **Regression level**: full Debug/Release ctest is green on the regular tree, and the full round-trip numbers are unchanged (`ok 2719 / bad 5`).

## 6. Review triggers

1. When a clang baseline is introduced (cross-platform validation effort): D1/D4/D7 of this ADR all need review, and UBSan and coverage-guided fuzz can then be added together.
2. When fuzz runs many rounds with zero findings and the count reaches tens of thousands: consider lowering the CTest short-run round count, so that a gate that "runs long but never goes red" does not become a formality.
3. When ASan reports its first real defect: log it per bug-log and append a sentence to §4 of this ADR with the time and number of the "first real finding" — this is the only evidence of whether the investment was worth it.
4. When an MSVC upgrade changes the ASan runtime path or `/MT` compatibility: the three measurements in §1 must be rerun.
