---
title: Build, Release and Operations
doc_id: OPS
version: 0.82
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
category: quality
source_of_truth: true
---

# Build, Release and Operations

> Tatum is a local offline tool: no server, no telemetry, no runtime data. This file therefore covers only five things: **build, artifacts, release, rollback and environment limits**.

## 1. Environment requirements and per-platform configuration

Tool versions and dependency requirements for each platform are listed in the corresponding subsection: Windows in §1.1, Linux in §1.2, macOS in §1.3; cross-platform execution-environment differences and handling of differential-test dependencies are in §1.4/§1.5.

**Path conventions**: below, `~` denotes the current user's home directory (`%USERPROFILE%` on Windows), and `<repo>` denotes the repository root. Concrete usernames, ports and proxy addresses are developer-machine configuration and are **not checked in**; `~` and `$USER` in commands expand at runtime.

### 1.1 Windows

| Item | Requirement |
| --- | --- |
| OS | Windows 10+ |
| C compiler | MSVC 2019+ (verified with Visual Studio 18 2026) |
| CMake | ≥ 3.21 (VS installer component or standalone package) |
| Build generator | Ninja (single-config preset; `python tools/build.py` auto-locates the VS-bundled copy when not on PATH) |
| Python | 3.10+ (python.org install or `py` launcher); generators and check scripts use only the standard library |
| iced-x86 | Needed only by `iced_check_8086`, 1.22.0 (§1.5) |
| NASM | Optional, differential cases only; judged by 3.02 behavior, relevant cases SKIP 77 when missing (§1.5) |
| Node.js | Optional, needed by `lexer_dfa_diff` and `web_demo_smoke`; relevant cases SKIP 77 when missing |

**Setup steps**

1. **Compiler and CMake**: install Visual Studio 2019+ (verified with VS 18 2026) with "Desktop development with C++" checked; CMake can be the VS installer component or a standalone package; confirm `cmake --version` ≥ 3.21.
2. **Python**: install python.org 3.10+ with "Add Python to PATH" checked; the `py` launcher alone also works (`py -3 --version`). CMake detects the interpreter **at configure time**; to specify one use `-DPython3_EXECUTABLE=<absolute path to python.exe>` (see §1.5).
3. **NASM**: get the 3.02 win64 zip from `https://www.nasm.us`, extract to `~\tools\nasm-3.02`, and add that directory to the user PATH (System Properties → Environment Variables, or PowerShell):
   ```powershell
   [Environment]::SetEnvironmentVariable('Path', "$env:Path;$env:USERPROFILE\tools\nasm-3.02", 'User')
   ```
   After reopening the terminal, `nasm -v` should report `NASM version 3.02`. The `ci` workflow's `build-test` job installs the same 3.02 win64 zip per job (SHA-256 pinned) and prepends it to `PATH`, so the Windows cell compares against 3.02 instead of the NASM bundled in the runner image (which is too old and cannot write its output object into a temporary directory whose name contains non-ASCII characters).
4. **iced-x86**: Windows has no PEP 668 restriction, a user-level install suffices:
   ```powershell
   py -3 -m pip install --user iced-x86==1.22.0
   py -3 -c "import iced_x86; print(iced_x86.__file__)"
   ```
   `python -m pip` also works if `python` is on PATH, but it must be the same interpreter CMake detects (see §1.5).
5. **Node.js (optional)**: install LTS and confirm `node --version`; when missing, `lexer_dfa_diff` SKIPs 77.

> PowerShell and Git Bash PATHs are not necessarily identical. If differential cases SKIP in ctest, first run `nasm -v` and `py -3 -c "import iced_x86"` in the **same terminal** to confirm the tools are visible to ctest.

> **Verification shell (Windows)**: launch `tools/build.py`, `tools/verify.py`, `ctest` and every suite runner from **PowerShell**, never from a Git Bash (MSYS2) parent session. In a Git Bash parent, git-for-windows' `sh.exe` fails during msys shared-memory setup — `sh.exe: *** fatal error - NtCreateDirectoryObject(\BaseNamedObjects\msys-...): 0xC0000022`, then `fatal: Could not read from remote repository` — so every case that shells out to `git` fails (`git` suite drops to 1/8), while the same command from PowerShell passes. This is a session-environment hazard (nested MSYS2 named-object namespace collision), not a code defect: on the `0xC0000022` / `NtCreateDirectoryObject` signature, re-run from PowerShell before diagnosing code, and state the launching shell in verification records. Cross-repo source: matum `docs/process/build-environment-requirements.md` §3.

### 1.2 Linux

| Item | Requirement |
| --- | --- |
| OS | Linux (verified with Ubuntu 26.04.1) |
| C compiler | GCC 9+ (verified with GCC 15.2.0) or Clang 10+ |
| CMake | ≥ 3.21 (distro package manager) |
| Build generator | Ninja (single-config preset; distro package `ninja-build`) |
| Python | 3.10+ (verified with 3.14.4); generators and check scripts use only the standard library, CTest interpreter pinned by CMakeCache (§1.5) |
| iced-x86 | Needed only by `iced_check_8086`, 1.22.0; PEP 668 environments need an override (§1.5) |
| NASM | Optional, differential cases only; judged by 3.02 behavior, relevant cases SKIP 77 when missing (§1.5) |
| Node.js | Optional, needed by `lexer_dfa_diff` and `web_demo_smoke`; relevant cases SKIP 77 when missing |

**Setup steps**

1. **Compiler and CMake**: GCC 9+ (verified with GCC 15.2.0) or Clang 10+, CMake ≥ 3.21, all through the distro package manager. GCC 14+ promotes `-Wimplicit-function-declaration` etc. to errors; this project is adapted (see the strict-C11 entry in §3).
2. **Python**: use system 3.10+ (verified with 3.14.4). Scripts use only the standard library, the sole exception being `iced_check_8086` needing iced-x86 (§1.5). The CTest interpreter is pinned by the absolute `Python3_EXECUTABLE` path in CMakeCache, **independent of the shell's `python3` version when invoking `ctest`**; to change interpreters, reconfigure with `cmake -S . -B <tree> -DPython3_EXECUTABLE=$(command -v python3)` and rebuild.
3. **NASM**: prefer the distro package; if the version is not 3.02 and the differential tag does not match, get 3.02 from `https://www.nasm.us` (binary or build from source) into `~/tools/nasm-3.02/bin`, and append to `~/.bashrc`:
   ```sh
   export PATH="$HOME/tools/nasm-3.02/bin:$PATH"
   ```
   `nasm_unimplemented_gen` also needs NASM source `x86/insns.dat`, default location `~/github/netwide-assembler/nasm/x86/insns.dat`; override via the `TATUM_NASM_INSNS` environment variable or `--nasm-insns`, and that case SKIPs 77 when missing. The `ci` workflow's `build-test` job builds this 3.02 source tarball per job (SHA-256 pinned) instead of Ubuntu's 3.01 package and exports `TATUM_NASM_INSNS=${{ github.workspace }}/nasm-3.02/x86/insns.dat` so Linux CI runs both the 3.02 differential baseline and `nasm_unimplemented_gen` without skipping.
4. **iced-x86**: since Ubuntu 26.04 pip is protected by PEP 668 and `--user` is also rejected, an explicit override is needed (writes only `~/.local/lib/python3.14/site-packages`, does not touch system directories):
   ```sh
   python3 -m pip install --user --break-system-packages iced-x86==1.22.0
   python3 -c "import iced_x86; print(iced_x86.__file__)"
   ```
   On distros without PEP 668 just omit `--break-system-packages`.
5. **Node.js (optional)**: distro package or nvm; when missing, `lexer_dfa_diff` SKIPs 77.

### 1.3 macOS

| Item | Requirement |
| --- | --- |
| OS | macOS |
| C compiler | Clang 10+ (Xcode Command Line Tools) |
| CMake | ≥ 3.21 (Homebrew or official package) |
| Build generator | Ninja (single-config preset; `brew install ninja`) |
| Python | 3.10+ (Homebrew or python.org); generators and check scripts use only the standard library |
| iced-x86 | Needed only by `iced_check_8086`, 1.22.0; Homebrew Python is PEP-668 protected (§1.5) |
| NASM | Optional, differential cases only; judged by 3.02 behavior, relevant cases SKIP 77 when missing (§1.5) |
| Node.js | Optional, needed by `lexer_dfa_diff` and `web_demo_smoke`; relevant cases SKIP 77 when missing |

**Architecture status**: CI uses `macos-latest` (Apple Silicon / arm64 runners). Delivered `tatum` / `tatum-link` artifacts are **x86_64**; during the transition the runner executes those x86_64 Mach-O artifacts under Rosetta 2. macOS **arm64** (AArch64 encoding, Mach-O arm64 object/relocations, native arm64 linking and CI) is in scope but pending sliced implementation — see [ADR-0303](adr/0303-macos-arm64-hosted-target-scope.md).

**Setup steps**

1. **Compiler and CMake**: install Xcode Command Line Tools (`xcode-select --install`) for Clang; CMake via Homebrew (`brew install cmake`) or the official package.
2. **Python**: Homebrew or python.org 3.10+. Homebrew Python is likewise PEP-668 protected; install iced-x86 via the `--break-system-packages` or venv approach in §1.5.
3. **NASM**: `brew install nasm`; if the version is not 3.02 and the differential tag does not match, build 3.02 from source from `https://www.nasm.us` into `~/tools/nasm-3.02/bin` and add `export PATH="$HOME/tools/nasm-3.02/bin:$PATH"` to `~/.zshrc`.
4. **Node.js (optional)**: `brew install node`; when missing, `lexer_dfa_diff` SKIPs 77.

### 1.4 Non-interactive shells vs AI tools: PATH differences (all three platforms)

`nasm`/`node` are discovered via PATH, while `python3`'s version is determined by PATH order. Non-interactive shells **do not read** `~/.bashrc` (its header guard `case $- in *i*) ;; *) return;; esac` exits early), so PATH increments set there have no effect in a login terminal; AI-tool processes also inject their own Node/Python/shims at the front of PATH, shadowing system versions. Therefore "works in the terminal, command not found in the AI tool" is not a project defect. Three resolutions, pick by scenario:

1. **Reproduce the login-terminal environment** (Linux/macOS, when system directories must be on PATH):
   ```sh
   env -i HOME=~ USER="$(id -un)" LOGNAME="$(id -un)" SHELL=/bin/bash TERM=xterm \
     PATH='/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin:/usr/games:/usr/local/games:/snap/bin' \
     bash -ic 'cd <repo> && <cmd>'
   ```
   `env -i` removes injections, and the `-i` of `bash -ic` bypasses the `.bashrc` guard. On Windows, set `$env:Path` directly in PowerShell, or invoke via `py -3` / a full path.
2. **Set PATH explicitly**: in the script `export PATH="$HOME/tools/nasm-3.02/bin:$PATH"` before calling ctest; do not rely on `source ~/.bashrc` (the interactive guard exits early).
3. **Align shims**: `unset PYTHONPATH` before tests (baked into `python tools/build.py`); see the safe-delete entry in §3 for concrete injected variables.

### 1.5 Unified resolution of differential-test dependencies

The following table explains all three classes of problem — "not found / wrong version / SKIP" at once. CTest treats missing dependencies as SKIP 77: **a SKIP is neither a pass nor a failure**, so it cannot support a claim of "full pass at Windows parity" (AGENTS.md §2.2).

| Problem | Root cause | Unified resolution |
| --- | --- | --- |
| `nasm` command not found, differential cases SKIP | PATH lacks the NASM directory; or a non-interactive shell does not read `~/.bashrc`, or a host-injected PATH shadows it | Install per §1.1/§1.2/§1.3 and add the directory to PATH; align the execution environment per §1.4; verify `nasm -v` |
| `python3 --version` differs from the login terminal, or is intercepted by an injected shim | Different PATH order; CTest interpreter separately pinned by CMakeCache | Reconfigure with `cmake -S . -B <tree> -DPython3_EXECUTABLE=<python path>` and rebuild; `unset PYTHONPATH` before tests |
| `iced_check_8086` SKIP: `No module named iced_x86` | Package not installed, or installed for an interpreter other than the one CTest pinned | Windows: `py -3 -m pip install --user iced-x86==1.22.0`; Linux/macOS: add `--break-system-packages` or use a venv; then verify with **that interpreter** via `python -c "import iced_x86"` |
| `nasm_unimplemented_gen` SKIP | Missing NASM source `x86/insns.dat` | Place at `~/github/netwide-assembler/nasm/x86/insns.dat`, or add `--nasm-insns <path>` when running the script |
| Fails/SKIPs in AI tools, all green manually in a login terminal | Execution-environment differences (PATH / interpreter / injected shims), not a project defect | First re-run the same command in a normal terminal; if green, align the environment per §1.4 — **do not change criteria, loosen Golden or delete cases to "make the AI environment pass"** (AGENTS.md §8) |

## 2. Build

First configuration (at the repository root):

```sh
cmake --preset debug     # Debug   → build/debug/   (Ninja single-config)
cmake --preset release   # Release → build/release/ (Ninja single-config)
```

**Git commit hooks (Windows / Linux / macOS)**: the first `cmake` configure automatically sets local `core.hooksPath = .githooks` when `.git` is present (including `git worktree` checkouts), `CI` is unset, and `core.hooksPath` is not already configured; existing custom settings are left untouched, and `-DTATUM_INSTALL_GIT_HOOKS=OFF` disables this behavior. For fresh clones before running CMake (or doc-only workflows), either clone with `git clone -c core.hooksPath=.githooks <url>` or run `python tools/setup_hooks.py` (`--check` verifies, `--force` overrides an existing setting).

**Single-config presets (all platforms)**: the cross-repo standard (aligned with matum's `CMakePresets.json`) uses the **Ninja** single-config generator, so each configuration gets its own tree — `debug` → `build/debug/`, `release` → `build/release/` (both ignored by `.gitignore`). Configure with `cmake --preset <name>`, build with `cmake --build --preset <name>`, and run tests with `ctest --test-dir build/<name>` — the `-C <Config>` / `--config <Config>` flag is a multi-config-generator concept and has **no effect** under Ninja. Both configurations have been measured all-green on Ubuntu 26.04.1 / GCC 15.2.0 (TC-292, 2026-12-05). `CMakePresets.json` uses preset schema version 3 (ADR-0275), which requires CMake 3.21 or later; the schema remained valid on newer CMake releases.

The build trees are `build/debug/` and `build/release/` (ignored by `.gitignore`), one per configuration — Ninja is single-config, so Debug and Release no longer share one multi-config tree. Artifacts are flat in `build/<config>/bin/` (the output directory is `${CMAKE_BINARY_DIR}/bin`, no per-config subdirectory). **The exceptions are three verification trees**: `build-asan/` (ASan, ADR-0055), `build-clang/` and `build-ubsan/` (clang-cl baseline and UBSan, ADR-0067) — instrumentation or a compiler change alters code generation and cannot share the regular trees, see the dedicated paragraphs below. Before 2026-11-20 builds were split by config (`temp/build-v2`, `temp/build-rel`); those two are historical archives only, no longer updated; for tests use `build/debug`/`build/release` (`tests/unit_tests.py`'s auto-discovery enumerates these trees and ultimately takes the "most recently linked" binary).

Daily build and test (recommended entry, parallelism and environment cleanup baked in, see TC-052 and [`process/dev-test-playbook.md`](./process/dev-test-playbook.md); check your host first with `python tools/doctor.py` — see [`process/environment-reproducibility.md`](./process/environment-reproducibility.md)):

```sh
python tools/build.py                    # full Debug
python tools/build.py -c release         # full Release
python tools/build.py -t test_lang_asm   # targeted development build (full only at closeout)
python tools/build.py --fast             # build + fast CTest (skip 5 heaviest suites)
python tools/build.py --no-build -R test_lang_asm  # re-run one suite without building
python tools/build.py --docs-only        # run all 8 doc/mirror/index/budget/architecture gates (no CMake)
python tools/build.py -c both --test     # build both configs + full ctest for each
```

`python tools/build.py -j <n>` sets the parallelism of `cmake --build` (default 6); `--test-jobs <n>` sets CTest parallelism (default 16, overridable via `CTEST_PARALLEL_LEVEL=<n>`).

The `--docs-only` tier runs **10** gates, in this order: `check_docs`, `mirror_parity`, `gen_test_docs --check`, `doc_version --check`, `version --check`, `gen_ai_index --check`, `check_arch_docs`, `check_context_budget`, `check_context_budget --boot`, `check_copyright`. `check_arch_docs` keeps `src/CMakeLists.txt` and `docs/high-level-design.md` in sync with the `src/**/*.c` translation units and the executable targets (TC-456).

The slowest CTest case, `unit_python` (505 black-box cases), runs in parallel shards: the `TATUM_UNIT_PYTHON_JOBS` cache variable (default 4, set it to 1 for the serial behaviour) is passed to the runner as `--jobs N`. The same switch works by hand: `python tests/unit_tests.py --jobs 4 --tatum build/debug/bin/tatum.exe`. Shards split the case list by index and run in separate processes, so the case set and the verdict are identical to the serial run.

Equivalent manual commands (what the script executes internally):

```sh
cmake --build --preset debug
ctest --test-dir build/debug -j 16 --output-on-failure < /dev/null

cmake --build --preset release
ctest --test-dir build/release -j 16 --output-on-failure < /dev/null
```

Artifacts: `build/<debug|release>/bin/tatum` (`tatum.exe` on Windows), `tatum-dbg` (`tatum-dbg.exe`), `tatum-link` (`tatum-link.exe`, ADR-0219 / ADR-0220 / ADR-0221 / ADR-0222 / ADR-0223; outputs PE32+/PE32, Linux ELF64/ELF32 ET_EXEC, macOS Mach-O 64/32 MH_EXECUTE or 16-bit DOS MZ EXE/`.COM` by input format and bitness, with Linux/macOS artifacts given the execute bit when written on a non-Windows host). Both are single-file, statically linked, depending only on the C runtime; `tatum-dbg` is the interactive front end (ADR-0052), buildable as a target on its own:

```sh
python tools/build.py -t tatum-dbg
```

**Layered library targets (TC-423)**: the shared code is compiled into three static libraries whose dependency direction is the one-way direction declared in [`docs/high-level-design.md`](./high-level-design.md) §1 — `tatum_util` (leaf: allocator, diagnostics, string/JSON helpers, theme, options, config, console, line editor, pool, the generated CPU/instruction tables and `outfile`), `tatum_asm` (language front end, assembler, encoder, disassembler, interpreter and object writers) and `tatum_preproc` (text preprocessor family: scanner, macro table, expression evaluation, per-dialect directives), linked `tatum_preproc` → `tatum_asm` → `tatum_util`. Each executable links only the layer it needs: `tatum` links `tatum_preproc`, `tatum-dbg` links `tatum_asm`, and `tatum-link` / `tatum-ar` / `tatum-nm` link `tatum_util` only — so a change inside the assembler rebuilds neither the linker, the archiver nor `tatum-nm`. The unit-test programs link the layer their subject belongs to. The split changes no behaviour, no emitted byte and no CLI contract (INV-07, INV-08); it only narrows what a change invalidates.

Build rules (non-negotiable, originally `AGENTS.md` §7):

1. Use the project's established build system and existing configuration; do not change compiler options, warning levels or lower the language standard on your own.
2. Debug and Release must both build and pass the full test suite; Release has a separate `NDEBUG` path, Debug-green does not imply Release-green (`process/definition-of-done.md` §5).
3. New source files must update `CMakeLists.txt` and `tests/test-cases.cmake` (when CTest cases are involved), otherwise it is as if not implemented.
4. After changing a public header or module interface, confirm all dependent modules compile.
5. Builds must not depend on non-essential environment configuration on the developer's machine; machine-specific proxies, `PYTHONPATH`, CMake install location and stdin interference for background tests are in §3.

**Debugging the build directory**: if a `build/<config>/` cache came from another path (e.g. the repo moved), CMake reports a generator or source-path mismatch. The correct fix is to delete `build/<config>/CMakeCache.txt` and `build/<config>/CMakeFiles/` then reconfigure, not to hand-edit paths in the cache.

**Performance baseline measurement**: performance conclusions are judged only by `tools/bench/bench_assemble.py`'s end-to-end methodology — Release binary, synthetic source, min/med after 1 warm-up. The script is **not in CTest**: timing assertions necessarily jitter on shared machines. Methodology and historical figures are in [`adr/0029-perf-reg-lookup.md`](./adr/0029-perf-reg-lookup.md) §4.

```sh
python tools/bench/bench_assemble.py --exe build/release/bin/tatum \
    --lines 200000 --profile int --reps 7
```

**Memory stress baseline**: T-02 is judged only by `tools/bench/bench_memory.py` — the same Release binary, the same `bench_assemble` synthetic corpus, peak taken from the kernel-maintained `PeakWorkingSetSize` (`OpenProcess` immediately after `Popen`, read after `wait()`, no polling). Also **not in CTest**: peak varies with OS version, page size and CRT, so an assertion would jitter. Numbers are in [`security-privacy.md`](./security-privacy.md) §2.1.

```sh
python tools/bench/bench_memory.py --exe build/release/bin/tatum --reps 3
```

Two usage constraints:

1. **Run only on Windows**. Under POSIX the script explicitly refuses and points to `/usr/bin/time -v`'s "Maximum resident set size" — it deliberately offers no `resource.RUSAGE_CHILDREN` fallback, which is the historical maximum across all children, not a single-run peak, and would give a **wrong** number.
2. **Measure only on Release**. Debug assertions and lack of optimization raise the baseline overall; the historical numbers in ADR-0037/0038 are also Release-based.

**Disassembly throughput**: `tools/bench/bench_disasm.py` (also **not in CTest**) measures `--disasm` throughput separately for four input classes — real bytes assembled by ourselves, repeated known instructions, uniform random bytes, prefix-dense bytes. The methodology has two views: **input MB/sec** plus **per-instruction**: looking only at MB/s is deceived by "average instruction length", and 86.6% of random bytes actually decode into legal instructions (`design-disassembler.md` §8.3).

```sh
python tools/bench/bench_disasm.py --exe build/release/bin/tatum --reps 5
```

Disassembly has **no performance NFR**; this table is a baseline, not an acceptance line; establish a requirement before optimizing.

**Memory-safety verification (ASan)**: an optional second build tree `build-asan/` (ignored by `.gitignore`). It enables MSVC's AddressSanitizer with `-DTATUM_SANITIZE=address` and **cannot share** the regular `build/debug`/`build/release` trees — instrumentation changes each compilation unit's code generation.

```sh
cmake -S . -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DTATUM_SANITIZE=address
cmake --build build-asan --target tatum
python tests/fuzz/fuzz_smoke.py --tatum build-asan/bin/tatum.exe \
    --iterations 3000
```

A long-run summary must show both counters (`assemble=` / `disasm=`, ADR-0055 D8): if both are 0, the exits were not switched over and that "zero findings" does not count. To verify one exit alone, use `--disasm-share 1.0` (disassembly only) or `0` (assembly only).

**Coverage-guided fuzz (libFuzzer)**: a fourth optional tree, enabling the in-process harness with `-DTATUM_FUZZ=ON` (ADR-0105 / TC-145). It must use clang-cl + Ninja: CMake defaults to `vs_link_exe` for MSVC-style toolchains, on which `-fsanitize=fuzzer` never reaches the clang driver (ADR-0105 §7.3). **The default tree and CI are completely unaffected** — the option defaults to `OFF`, and this tree produces only the single target `fuzz_tatum` (§7.4).

```sh
cmake -S . -B temp/fuzz -G Ninja \
    -DCMAKE_C_COMPILER=<llvm>/bin/clang-cl.exe \
    -DCMAKE_MAKE_PROGRAM=<vs>/Ninja/ninja.exe \
    -DCMAKE_BUILD_TYPE=Release -DTATUM_FUZZ=ON
cmake --build temp/fuzz --target fuzz_tatum
ctest --test-dir temp/fuzz                   # only fuzz_short (20k rounds, ~40 s)
```

Long runs use a manual command (`-max_total_time` in seconds):

```sh
temp/fuzz/tests/fuzz_tatum.exe -max_total_time=86400 -max_len=65536 \
    -dict=tests/fuzz/tatum.dict temp/fuzz/tests/fuzz/corpus
```

**It is not an ASan tree** (ADR-0105 §7.2: the local LLVM has only dynamic ASan, which mixed with the libFuzzer runtime of the bundled static CRT causes false crashes inside libFuzzer). So the grown corpus must be replayed in an ASan tree:

```sh
for f in temp/fuzz/tests/fuzz/corpus/*; do
    build-asan/bin/tatum.exe --lang "$f" -o /dev/null 2>&1 | head -3
done
```

Crash artifacts are `crash-*` in the build directory: minimize with `-minimize_crash=1` first, then open a separate BUG card to characterize — **do not fix in a fuzz case** (ADR-0105 D8).

**clang-cl verification baseline (incl. UBSan)**: two more optional trees, `build-clang/` (runs the same test suite unchanged) and `build-ubsan/` (adds `-DTATUM_SANITIZE=undefined`). Both are products of ADR-0067 / TC-099, **for verification only**; the release basis remains MSVC's `build/`.

Toolchain: VS ships only `clang-format`/`clang-tidy`, **no compiler**, so LLVM must be installed separately. Locally registered at `~/tools/llvm` (outside the repo, not in the working tree):

| Item | Value |
| --- | --- |
| Package | `clang+llvm-23.1.6-x86_64-pc-windows-msvc.tar.xz` |
| Bytes | 901 284 676 |
| sha256 | `16af05919cf36958dfb4ddaa4fc4d9d4ff577f5daeb76bc112ea49cd8ced82b2` (matching the GitHub asset `digest`) |
| Download | Tsinghua TUNA mirror 11.4 MB/s; GitHub direct ~0.37 MB/s (the mirror is only a transfer means, checksum follows the official asset) |

```sh
# Under the Ninja generator rc.exe must be visible, or configuration stalls at try_compile's RC step
export PATH="/c/Program Files (x86)/Windows Kits/10/bin/<ver>/x64:/c/Program Files/Microsoft Visual Studio/18/Enterprise/VC/Tools/MSVC/<ver>/bin/Hostx64/x64:$PATH"

cmake -S . -B build-clang -G Ninja -DCMAKE_C_COMPILER=~/tools/llvm/c/bin/clang-cl.exe
cmake --build build-clang && ctest --test-dir build-clang -j 4

cmake -S . -B build-ubsan -G Ninja -DCMAKE_C_COMPILER=~/tools/llvm/c/bin/clang-cl.exe \
      -DTATUM_SANITIZE=undefined
cmake --build build-ubsan && ctest --test-dir build-ubsan -j 4
```

UBSan is in **trap mode** (`-fsanitize-trap=undefined`): the official package's `clang_rt.ubsan_standalone` cannot link on Windows (built `/MD`, depending on MSVC-private `__coe_win` whose symbols are not shipped), so no runtime is linked and a UB hit becomes an `ud1` illegal instruction terminating the process with `0xC000001D`. The cost is **no diagnostic text**; a trapped process terminates outright, yielding no traceable fault address — use the report mode below when source lines are needed. Whether instrumentation is active can be checked by counting `ud1`: hundreds in the instrumented tree, 0 in the regular tree (`llvm-objdump -d … | grep -c ud1`).

**UBSan source-line location (report mode)**: a fifth optional tree, using `-DTATUM_SANITIZE=undefined-report` (ADR-0107 / TC-148). It likewise uses only clang-cl + Ninja, keeps `-fsanitize=undefined` at compile time but adds no trap, excludes the official `clang_rt.ubsan_standalone` at link time, and implements `__ubsan_handle_*` itself in `tests/ubsan/ubsan_report.c`:

```sh
cmake -S . -B build-ubsan-report -G Ninja \
    -DCMAKE_C_COMPILER=~/tools/llvm/c/bin/clang-cl.exe \
    -DTATUM_SANITIZE=undefined-report
cmake --build build-ubsan-report --target ubsan_probe
./build-ubsan-report/ubsan_probe.exe
# stderr: runtime error: signed integer overflow at .../tests/ubsan/probe.c:12:11
```

The `runtime error` prefix matches standard UBSan, so `fuzz_smoke.py`'s criteria need no change to recognize it; `abort()`'s exit code `0xC0000409` is still outside the contract set `{0,1,2}`. The two trees (`undefined` and `undefined-report`) use the same instrumentation, differing only in hit behavior, and can be kept in parallel: the former guards "zero runtime", the latter is for location. Handler list and measured figures are in ADR-0107 §8.1.

**Windows + clang-cl notes** (TC-149 / ADR-0107 §8.2): as the MSVC toolchain is upgraded, the local `clang_rt.ubsan_standalone` references private symbols not shipped with the package; the fuzz branch now automatically compiles `tests/fuzz/win_sanitizer_shims.c`, links `dbghelp` / `ntdll` and uses `/FORCE:MULTIPLE` to let the shims override two functions in the library that falsely report free failures. Two `duplicate symbol` warnings at link time are expected, not errors. The shims take effect only under `TATUM_FUZZ=ON` and do not enter product artifacts; the Linux/macOS fuzz trees are not verified locally.

Three pitfalls (measured in ADR-0055 §1, 2026-11-21):

1. The ASan runtime is a **dynamic DLL** (`clang_rt.asan{,_dbg}_dynamic-x86_64.dll`) under `VC/Tools/MSVC/<ver>/bin/Hostx64/x64`. Without it the process exits with **127 and no output** — it looks like "Tatum not found" but is actually a missing runtime library. CTest case `fuzz_smoke` injects that directory automatically via CMake; only manual runs need to add `PATH` themselves.
2. ASan **coexists** with the release build's **static CRT (`/MT`)**; there is no need to change `CMAKE_MSVC_RUNTIME_LIBRARY`. This is a local empirical result overturning the common claim that "MSVC ASan requires `/MD`"; changing toolchains requires re-running that measurement (ADR-0055 §6).
3. Timing from `tools/bench/bench_assemble.py` **must not** be taken on an ASan tree: instrumentation slows end-to-end by 2–5×, which is a verification cost, not a performance regression.

**Python output encoding** (`PYTHONIOENCODING=utf-8`): the repository's Python tools print Chinese messages, so a stdout whose encoding cannot represent them aborts the script with `UnicodeEncodeError: 'charmap' codec`. On Windows the console code page decides (a cp1252 code page cannot encode Chinese); the GitHub Actions Windows runners use cp1252, which is why `.github/workflows/ci.yml` sets `PYTHONIOENCODING: utf-8` at the workflow level. Locally `tools/env_config.py:sanitized_env()` already forces the same variable (`docs/process/environment-reproducibility.md` §1); set it by hand when running a tool from a legacy `cmd.exe` with a Western code page.

**Sanitizer trees link dynamically** (`TATUM_STATIC_LINK=OFF`): the standalone binaries (`tatum`, `tatum-dbg`, `tatum-link`, `tatum-ar`, `tatum-nm`) link with `-static` on non-MSVC, non-Apple platforms. ASan/UBSan need a dynamic loader, and a statically linked sanitizer runtime fails at link time with `undefined reference to _DYNAMIC` — the reason the `sanitizers` CI job could not build. `TATUM_STATIC_LINK` (default `ON`) turns the static link off for such trees; `.github/workflows/sanitizers.yml` passes `OFF`.

**TinyCC builds link dynamically** (`TATUM_STATIC_LINK=OFF`): when building `tatum` and `tatum-link` on Linux x86-64 with TinyCC (`tcc 0.9.28rc`, measured in `matum` `ADR-0070` / `TC-0289`), pass `-DTATUM_STATIC_LINK=OFF`. With the default `ON` (`-static`) on glibc, `tcc` fails to link because it does not ship static `libgcc` / `libgcc_eh` archives (`unresolved reference to '_Unwind_Resume'` etc.); with `OFF`, `tatum` and `tatum-link` build 109/109 cleanly (two C11 warnings fixed in `TC-503`: `<stdlib.h>` in `src/link/link_ehframe.c` and `(const char *)body[i]` in `src/lang_obj_macho.c`).

## 3. Local environment limits (measured)

The following are not project defects but can distort verification results. Except for the **proxy entry** (machine-specific, only troubleshooting methods and principles are given — concrete ports/protocols must not be written into the repo, that is developer-machine configuration), copy the "Handling" column verbatim for the rest.

**Linux / GCC strict-C11 build** (TC-292 / BUG-052, measured 2026-12-05 on Ubuntu 26.04.1 + GCC 15.2.0): GCC 14+ promotes `-Wimplicit-function-declaration` and `-Wincompatible-pointer-types` to errors, exposing 7 defects that MSVC had leniently hidden; all fixed: feature-test macro uses `_XOPEN_SOURCE=700` (yielding `fileno` and `realpath` declarations), two `src_init_lines()` calls get explicit `const char *const *` casts, `tatum_core` links `m` on non-MSVC platforms, `test_lang_asm.c` adds `<unistd.h>`, and two `??)` are written as `\?\?)` to avoid C trigraphs (strict-C11 GCC replaces `??)` with `]`, MSVC does not implement trigraphs). Zero changes on Windows. All 7 are "same source across platforms" issues, not language-behavior changes.

| Symptom | Root cause | Handling |
| --- | --- | --- |
| `No CMAKE_C_COMPILER could be found` although `cl.exe` exists | Host injects both `HTTPS_PROXY` and `https_proxy`; MSBuild inserts twice into a case-insensitive dictionary, throws `MSB6001`, and cl never launches | `unset https_proxy http_proxy` before building |
| `unit_python` reports `SystemExit: 1`, or output contains `[safe-delete][SAFE_DELETE_BULK_CONFIRM_REQUIRED] {"count":50,"threshold":50,...}` | Injected `PYTHONPATH` points to a safe-delete shim intercepting the test's temp-file deletion; **the gate counts cumulative deletions in a turn**, a full run deletes 150–200, so the first 50 pass and the 51st errors — it looks like "random failure" but is the environment | `unset PYTHONPATH` before Python tests (baked into `python tools/build.py`); **do not work around by "putting temp files in one directory then deleting it"** — the gate recursively counts files inside the directory |
| stderr shows `[safe-delete][SAFE_DELETE_BULK_CONFIRM_REQUIRED] {"count":50,"threshold":50,"scope":"turn"}` followed by `SystemExit(1)` | Besides path interception, the shim has a **bulk-delete gate** (`safe-delete-bulk-guard.cjs`): default threshold 50, counting files in the **whole tree** under deleted paths for the turn, a popup confirmation in interactive sessions, fail-closed when unanswered. Triggered when `CODEBUDDY_SAFE_DELETE_BULK_STATE_DIR` and `CODEBUDDY_TOOL_CALL_ID` exist — i.e. the command is derived from an Agent tool call; **plain terminals inject neither variable, so the gate does not exist** | `unset PYTHONPATH` before Python tests (baked into `python tools/build.py`). A full `unit_python` deletes ~150–200 temp artifacts (83 normal + 69 error golden cases each), necessarily crossing 50, so **there is no alternative**: for a clean full result run `ctest` in a plain terminal or CI. **"Stuffing temp artifacts in one directory then deleting the directory" does not bypass it**: the guard's `countTarget()` recursively `opendir`s and counts files inside, so deleting 200 files and deleting one directory containing 200 files is the same count, with added directory-traversal overhead |
| Test residue `tests/golden/_temp_*.tmp` | Left by an intercepted cleanup above | Delete manually; confirm `git status` clean |
| `cmake` / `ctest` command not found | Standalone CMake not installed, only a copy inside the VS install directory | Call via full path: `"<VS>/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/{cmake,ctest}.exe"`; note unit tests' **build target names equal ctest names** (e.g. `test_lang_asm`), not `unit_lang_asm` |
| Changing one data-table line takes nearly an hour to build, looks hung: a single `lang_asm.c` compile ~3 min, each unit-test executable relink 1–3 min | Generated tables are included only by `lang_asm.c`, but 16 unit-test executables and `tatum` all link `tatum_core` and must relink; MSBuild links projects **serially** by default. **The main cause is serialization, not antivirus**: 16 targets × ~3 min ≈ 48 min, plus 3 min compile ≈ 51 min, matching the measured 54 min 51 s; the 6-way parallel upper bound `ceil(16/6) × 3 + 3` ≈ 12 min, matching the measured 12 min 29 s | Use `python tools/build.py` (parallelism and `unset` cleanup baked in, TC-052): `-t test_lang_asm` targeted during development, no args for full, `-c release`/`-c both`, `--test` to also run ctest (default `-j 16`, `CTEST_PARALLEL_LEVEL` overrides). Manual equivalent: ① `export CMAKE_BUILD_PARALLEL_LEVEL=6`; ② development `--target test_lang_asm` (or `--target tatum`), full + `ctest` only at closeout. Judge "really hung" by artifact timestamps: `find build -name '*.exe' -newermt '-3 minutes'` showing new files means progress |
| Want to confirm a Defender exclusion took effect, but `Get-MpPreference \| Select ExclusionPath` only returns `N/A: Must be an administrator to view exclusions` (registry `HKLM\SOFTWARE\Microsoft\Windows Defender\Exclusions\Paths` likewise denies access) | Reading the exclusion list requires admin rights, regardless of whether it is configured | A non-admin session cannot verify, **and must not infer "exclusion not applied" from this**. Build-time improvement depends only on parallelism and targeted goals: the timing breakdown above shows 4.4× comes almost entirely from parallelization, antivirus scanning is a constant cost within each link. To check exclusions open a separate admin terminal |
| `MSB6003` (`link.write.1.tlog` access denied), `C1090 PDB API call failed error code 5`, `LNK1209 program database differs from the previous link` | Antivirus/indexer transiently locks freshly written PDB and tlog; half-written state left by an interrupted build | All three: **re-run the same target**; for `LNK1209` first delete that target's `.pdb` and `<proj>.dir/*/*.tlog` then rebuild the single target — **do not delete the whole build tree** (recompiling a 3-minute TU is not worth it) |
| Background `ctest` hangs entirely, a `tatum` process at 0 CPU with no output for ten-plus minutes | `tests/unit_tests.py` runs `tatum --no-config -` reading stdin; a background pipe never returns EOF | Background/non-interactive runs must redirect: `ctest ... < /dev/null` |
| After exiting `tatum-dbg`, typed characters in the shell **do not echo** and newlines are abnormal | The interactive front end disables terminal line discipline (`ICANON`/`ECHO`, on Windows `ENABLE_LINE_INPUT`/`ENABLE_ECHO_INPUT`) in a terminal to do its own line editing and live highlighting (ADR-0104). Normal exit, `Ctrl-D` and read-error paths all restore the terminal with `atexit` backup, so this should only appear when the process is force-killed (Task Manager, crash, disconnected SSH) | POSIX: type `stty sane`; Windows: type `reset` (or close and reopen that terminal window). To confirm: in `stty -a`, `icanon`/`echo` are prefixed with `-`. **Do not** revert the interactive front end to line mode because of this — that is a second criterion besides `--color=never`, rejected in ADR-0104 D1 |
| `tatum` / `tatum-dbg` output in a terminal has **no color** (or a redirected log contains `ESC` escapes) | Color defaults to `auto`: decided **separately** for stdout/stderr — not a terminal, `NO_COLOR` non-empty, `TERM=dumb`, Windows console without VT enabled all disable it; conversely `--color=always` and `CLICOLOR_FORCE` force SGR even into pipes | First `--color=always` to confirm the palette itself works; then check the three env vars `NO_COLOR` / `CLICOLOR_FORCE` / `TERM`. On Windows, `warning[CL024]` (`tatum`) or `warning[DB010]` (`tatum-dbg`) means the console refused `ENABLE_VIRTUAL_TERMINAL_PROCESSING` (old conhost) — switch terminals or stay monochrome. A wrong theme file is `error[CL013]` / `error[DB009]` (with `file:line`), not this |
| Chinese typed in the terminal or Chinese-containing output (listing annotation `; occupies N bytes`, `tatum-dbg` source echo) shows as mojibake, `中` becomes `涓` etc. | Internally everything is UTF-8 bytes; the Chinese Windows console code page defaults to **936 (GBK)**, so the same bytes interpreted as GBK become mojibake. There are now two input paths: the VT byte path delivers bytes per the console's **input** code page (the same startup switch sets it to 65001, so bytes arrive as UTF-8), the native key-event path reads UTF-16 units from `ReadConsoleInputW` regardless of code page — mojibake only occurs at the **echo decoding** step | `tatum` / `tatum-dbg` switch the console output (and input, if `stdin` is the console) code page to 65001 at startup and restore via `atexit` on exit (TC-147). If still mojibake, check in order: ① `chcp` — is it 936?; ② was the process force-killed (no restore, just reopen the terminal)?; ③ when reading only a redirected file, open it as UTF-8, not in a GBK editor — those bytes are UTF-8 already |
| Pasting multi-line assembly into `tatum-dbg` gets **submitted line by line**, and the first lines already executed | Bracketed-paste markers (`ESC[200~`) reach the application only through the VT input byte stream (ADR-0108). On Windows, terminals where `ENABLE_VIRTUAL_TERMINAL_INPUT` setup fails fall back to the `ReadConsoleInputW` key-event path, the marker never arrives and a newline is a plain `VK_RETURN` (BUG-028) | Use a terminal supporting VT input, e.g. Windows Terminal; if still line-by-line, the current terminal does not support it — paste line by line, or write the code to a file and assemble with `tatum -f <fmt> in.asm`. **There is no "paste mode" switch**, and do not guess by key timing or clipboard contents — that would misjudge normal fast input |
| `git push` reports `Recv failure: Connection was reset` or stalls ~80 s then TLS EOF | When accessing GitHub via a socks/HTTP proxy: ① Git for Windows' default schannel backend may be reset by the peer after TLS renegotiation; ② a proxy host written as `localhost` first resolves to `::1` while the proxy listens only on IPv4 | **Proxy is developer-machine configuration, not checked in** (port and protocol vary by machine). Troubleshooting order: first `git config --get-regexp 'proxy|sslBackend'` to confirm values match the local client; then try `git -c http.sslBackend=openssl`, and if it works make it repo-local config; use `127.0.0.1` for the proxy to avoid `::1`; use `socks5h` for socks so DNS resolves at the proxy. Repo-local config is not carried to a fresh clone — reconfigure |
| `git push` reports `Permission denied (publickey)` but pushes fine in the login terminal | When reproducing the login terminal with `env -i`, `SSH_AUTH_SOCK` was cleared too, making the agent's login key invisible to Git; SSH login and commit signing are two independent paths | Preserve or explicitly pass `$SSH_AUTH_SOCK` when reproducing the environment; first `ssh-add -l` to confirm the agent holds the login key, and if needed specify SSH config via `GIT_SSH_COMMAND`. Do not change signing config because of this |
| `git commit` signing fails, or the signature shows Unverified on GitHub | Repo-level `gpg.format` / `user.signingkey` / `commit.gpgsign` override global `.gitconfig`; this Git version's OpenPGP format name is `openpgp` (not `gpg`). GPG must write a lock file under `~/.gnupg` on each call; a read-only mount reports `can't allocate lock`; local `%G?=U` means a valid signature not marked trusted, not a failure | Use `git config --show-origin --get gpg.format` / `user.signingkey` / `commit.gpgsign` to find the effective source; to let the global GPG fingerprint take effect delete the repo-level overrides, keeping only the needed `commit.gpgsign`. Whether GitHub shows Verified depends on whether the corresponding public key is registered to the account, unrelated to local `%G?` |

PATH and Python-interpreter differences between AI tools/non-interactive shells and login terminals, and installation/SKIP handling of differential dependencies (NASM / iced-x86 / Node), are unified in §1.4/§1.5; this section records only **toolchain and environment noise** outside the project itself.

Registered as BUG-001–BUG-003 in `tracking/bug-log.md`.

## 4. Running

```sh
build/release/bin/tatum --help
build/release/bin/tatum -f elf64 -o out.o in.asm
build/release/bin/tatum --show-config default

# interactive assembly front end (command reference in reference/tatum-dbg.md)
build/release/bin/tatum-dbg
build/release/bin/tatum-dbg -b 64

# disassemble a flat binary (P12, ADR-0053)
build/release/bin/tatum --disasm out.bin
build/release/bin/tatum --disasm out.bin --disasm-bits 16 --base 0x100

# disassemble a produced container executable (Mach-O / ELF / PE auto-detected, ADR-0304)
build/release/bin/tatum --disasm --color=never build/release/bin/tatum-link

# opt-in native symbol table + labels on Mach-O images (ADR-0305 / ADR-0306 / ADR-0307)
build/release/bin/tatum -g -f macho64 -o app.o app.asm
build/release/bin/tatum-link -g -e _start -o app app.o
build/release/bin/tatum-link -g -l system -e _start -o dyn_app app_dyn.o
build/release/bin/tatum --disasm --disasm-symbols --color=never app

# PE DLL named exports as disassembly labels (ADR-0308)
build/release/bin/tatum -f win64 -o lib.obj lib.asm
build/release/bin/tatum-link -shared --export addone -o lib.dll lib.obj
build/release/bin/tatum --disasm --disasm-symbols --color=never lib.dll

# PE CodeView S_LABEL32 records as disassembly labels (ADR-0309, -l DLL imports ADR-0315)
build/release/bin/tatum -g -f win64 -o app.obj app.asm
build/release/bin/tatum-link -g -e _start -l kernel32 -o app.exe app.obj
build/release/bin/tatum --disasm --disasm-symbols --color=never app.exe
build/release/bin/tatum -g -f win64 -o dbg.obj dbg.asm
build/release/bin/tatum-link -g -e _start -o dbg.exe dbg.obj
build/release/bin/tatum --disasm --disasm-symbols --color=never dbg.exe

# 16-bit DOS: OMF object → MZ EXE (default) or .COM (ADR-0223)
build/release/bin/tatum -f omf --syntax nasm -o app.obj app.asm
build/release/bin/tatum-link -o app.exe app.obj
build/release/bin/tatum-link -o app.com app.obj

# groups (GRPDEF/DGROUP, ADR-0223 D9): members must be contiguous in the final section order
build/release/bin/tatum -f omf --syntax nasm -o grp.obj \
    tests/link/fixtures/omf16_group.asm
build/release/bin/tatum -f omf --syntax nasm -o grp_lib.obj \
    tests/link/fixtures/omf16_group_lib.asm
build/release/bin/tatum-link -o grp.exe grp.obj grp_lib.obj

# common symbols (COMDEF, ADR-0223 D11): linked into .common (merged into DGROUP when a single group, D12)
build/release/bin/tatum -f omf --syntax nasm -o common.obj \
    tests/link/fixtures/omf16_common.asm
build/release/bin/tatum -f omf --syntax nasm -o common_lib.obj \
    tests/link/fixtures/omf16_common_lib.asm
build/release/bin/tatum-link -e start -o common.exe common.obj common_lib.obj

# archiving (tatum-ar, ADR-0226/0227): OMF objects → Microsoft Library, pulled by -l
build/release/bin/tatum-ar r app.lib app.obj lib.obj  # create if absent
build/release/bin/tatum-ar r app.lib new.obj  # merge if present: same-named replaced in place, new appended
build/release/bin/tatum-ar d app.lib lib.obj  # delete member (may empty it, two linker members remain)
build/release/bin/tatum-ar t app.lib          # one member name per line
build/release/bin/tatum-ar x app.lib lib.obj  # extract to the current directory
build/release/bin/tatum-link -e start -o app.exe -l app.lib app.obj
```

Option semantics, stdout/stderr split and exit codes are a public contract (INV-07), governed by `keywords.md`, `reference/tatum-dbg.md` and CLI Golden. `tatum-dbg`'s stdin pipe is equivalent to script mode: the prompt is printed only when both stdin and stdout are terminals.

## 5. Release

There is currently **no CI release pipeline**. Release means "build on the target platform, pass the full ctest, then distribute". Packaging and installation go through CMake's installer (`install()` + CPack), described below:

1. Confirm `master` all-green (Debug + Release, full ctest).
2. Confirm `git status` clean and generated artifacts consistent with `--check`.
3. Record the release commit hash, build platform and compiler version in `../tracking/development-log.md`.
4. Distribute `build/release/bin/tatum`, `build/release/bin/tatum-dbg`, `build/release/bin/tatum-link` and `build/release/bin/tatum-ar` — or the CPack archive produced by `cpack`.

Installer commands (CMake `install()` + CPack, no third-party tooling):

```sh
cmake --install build/release --prefix <prefix>          # Release tree (single-config, all platforms)
cd build/release && cpack                                # tatum-<version>-<platform>.tar.gz / .zip
```

`cmake --install` puts the four tools into `<prefix>/bin/`; `cpack` builds a self-contained `TGZ`/`ZIP` archive from the same install rules.

Version-number changes follow `technology-selection.md` §6 and are L2 changes.

**Version identity** (ADR-0312): every user-facing binary prints
`<tool> <X.Y.Z>[+g<rev12>][.dirty]` on stdout for `-V`/`--version` (exit 0, empty stderr),
and `--help` starts with the same identity line. `<X.Y.Z>` comes from `CMakeLists.txt`
`project(tatum VERSION ...)` and the newest released `CHANGELOG.md` section; `+g<rev12>` is
the first 12 lowercase hex chars of `HEAD`; `.dirty` marks a worktree with uncommitted or
untracked changes (only when a revision exists). `tools/version.py --check` (a docs gate,
also run by `tools/verify.py --gates-only`) requires both declared versions to agree, the
version to stay pure `X.Y.Z`, and any `vX.Y.Z` tag on HEAD to match. Release version flow:
bump the two declared versions in the release commit, tag that commit `vX.Y.Z`, build, and
on a clean tree confirm `build/release/bin/tatum --version` prints `tatum X.Y.Z+g<rev12>`
without `.dirty`. "Release versus development" is decided by the tag, never by the version
string alone.

### 5.1 Docs-site release (hexminds.com)

The docs site <https://tatum.hexminds.com> is **published uniformly to hexminds.com** at `/var/www/tatum/`, served by nginx as a subdomain. **GitHub Actions is not a release dependency**: `.github/workflows/docs-deploy.yml` retains only a manual trigger as a backup; Actions billing/limits do not affect publishing and are not the criterion of release success.

With a clean working tree and `master` pushed:

1. Build the site:

   ```sh
   cd website
   npm ci
   npm run docs:build
   ```

2. Verify locally: `python tools/docs/check_doc_links.py --site --docs website/.docs` passes, and `website/.vitepress/dist/index.html` exists.

3. Back up the live old version (keep one for rollback):

   ```sh
   ssh <deploy-user>@hexminds.com \
     "rm -rf /var/www/tatum.old && cp -a /var/www/tatum /var/www/tatum.old"
   ```

4. Upload the new build:

   ```sh
   rsync -az --delete website/.vitepress/dist/ \
     <deploy-user>@hexminds.com:/var/www/tatum/
   ```

5. Restore attributes (per the actual server account, currently `deploy:deploy`):

   ```sh
   ssh <deploy-user>@hexminds.com "chown -R deploy:deploy /var/www/tatum"
   ```

6. Verify live:

   ```sh
   curl -I https://tatum.hexminds.com/
   curl -I https://tatum.hexminds.com/guide-user-manual.html
   ```

   And compare the SHA-256 of local and live `index.html`; release succeeds only when they match and key pages return 200.

7. Rollback: once `/var/www/tatum.old` is confirmed usable, swap it back to `/var/www/tatum`, or rebuild from the previous release commit and repeat 1–6.

Constraints:

- Host, account, key and fingerprint are not checked in; use the existing deploy account and SSH agent.
- Confirm `git status` clean before release; after release record the commit hash, time and verification result in `development-status.md` or that round's handoff record.
- Release status is no longer judged by Actions results; the live hash and HTTP 200 are authoritative.

## 6. Rollback

- **Code rollback**: make a reverse change in a new commit, do not use `reset --hard` (`branching-strategy.md` §6).
- **Build-artifact rollback**: rebuild from the commit hash in the release record, no binary caching.
- **Docs rollback**: likewise via a new commit; the `Deprecated` status preserves rather than deletes history.

## 7. Monitoring and diagnostics

No server, no monitoring metrics. Diagnostics rely on:

- Exit codes: `0` success, non-`0` errors (`1` has error diagnostics, `2` fatal: usage error or allocation failure; details in `keywords.md` §7 and §7.3).
- stderr: diagnostics must carry a source location (INV-06) and always a stable code, in the form `file:line:col: error[AS014]: message` — the code is a required contract, there is no uncoded form (ADR-0056 D9, code table in `diagnostics.md`); a usage error with no file context is `tatum: error[CL005]: message`.
- Suppression: `--suppress <code|prefix>` (or env var `TATUM_SUPPRESS`, config key `"suppress"`) turns off `warning` and `note`, three sources unioned; `error` cannot be suppressed, specifying an error code gives `error[CL017]` exit 2. Suppression drops in place (no output, no count), effective table in `--show-config actual` (ADR-0057).
- `--show-config actual`: inspect the merged config result.
- `--dump-tokens`: inspect lexer-layer problems.
- `--disasm <file>`: disassemble an input into three columns `address  bytes  text`. By default (neither `--disasm-bits`, `--base`, nor `--disasm-flat` supplied), Mach-O (32/64), ELF (32/64), and PE/COFF (x86/x64) containers are auto-detected by magic: the decode width comes from the container class and each executable code section (`__TEXT,__text`, `SHF_EXECINSTR`, `IMAGE_SCN_CNT_CODE`/`IMAGE_SCN_MEM_EXECUTE`) is decoded at its virtual address; malformed, truncated, or non-x86 containers fall back to flat decoding. `--disasm-flat` forces flat decoding for blobs that start with a container magic (it requires `--disasm`, otherwise `CL006`); an explicit `--disasm-bits <16|32|64>` (default 16) or `--base <addr>` (default 0, affects branch targets and the address column) also selects flat mode and keeps the legacy flat contract exactly. It only reads input and writes no artifact, so it is mutually exclusive with `-o`/`--list`/`--emit-asm`/`--dump-tokens`/`--show-config`; unrecognized bytes are listed verbatim as `db 0xXX`, never silently skipped. 64-bit RIP-relative addressing is marked `; rip-rel` at line end (the source language has no equivalent, so that line does not satisfy the round-trip criterion). `tatum-dbg`'s `U` command shares the same render function. `--disasm-symbols` (opt-in, requires `--disasm` else `CL006`; ADR-0305 / `TC-520`) prepends plain `ADDR  NAME:` label rows before instructions at symbol addresses from the container's Mach-O `LC_SYMTAB`, ELF `SHT_SYMTAB`/`SHT_DYNSYM`, or PE/COFF symbol table, and — for PE32/PE32+ images — the named exports of the export directory (`.edata`, ADR-0308 / `TC-523`) and the CodeView `S_LABEL32` records of the `.debug$S` section (ADR-0309 / `TC-524`); default output is unchanged, flat mode has no label rows, malformed symbol tables, export directories or `.debug$S` data are ignored silently, and instruction operands stay numeric. Coverage (legacy map, VEX, EVEX — all three batches implemented) is in `design-disassembler.md` §7.
- Single-instruction encoding anatomy (`--explain` / `--explain-bytes`, ADR-0310 / `TC-527`): `tatum --explain "<text>"` assembles one inline instruction through the in-memory pipeline (active `--syntax`; effective width from a leading `bits 16|32|64` line, else the dialect default — `tatum` 64, `nasm`/`masm`/`asm86` 16) and requires exactly one emitting statement; `tatum --explain-bytes "<hex>"` decodes hex tokens (spaces/commas separated, optional `0x` prefix) at `--disasm-bits` (default 16) and consumes every byte. Both print one pinned stdout block — `text:` (decoder's normalised rendering, bytes mode omits it), `bits:`, `length:` (total bytes in hex), `fields:` (every anatomy span with per-kind raw bit detail: legacy prefix meanings, REX/REX2/VEX/EVEX/XOP bit fields, opcode map/W, ModRM/SIB splits, disp with disp8×N scaling, imm), and `cpu:` (the matched form's ISA requirement, `none` when unrestricted). The two modes are mutually exclusive and exclusive with every other output mode and `-o`/`--list`/`-E`/`-M`/`-g` (`CL006`); usage/input failures are `CL026` (invalid hex), `CL027` (trailing bytes after one instruction), `CL028` (not exactly one instruction in text), `CL029` (bytes match no known form) — bytes-mode decode failure is a strict error, unlike fail-soft `--disasm`. Text-mode assembly diagnostics keep their `AS`/`EX` codes with the `<explain>` location. Exit 0 on success, 2 on any explain diagnostic.
- Minimum-ISA audit report (`--report-isa`, ADR-0311 / `TC-531`): assembles the source through the in-memory pipeline (same optional text-preprocessing path as the embedding API for `nasm`/`masm`/`asm86`) and prints one report block to stdout instead of writing an output file: `source:` (the input path as given), `statements:` (`N gated, M no-data-row` — statements gated by the matched data row's `feat` union at the encoder win point vs statements encoded by hand-written families, which carry no ISA keys), `isa:` (union of the matched forms' gates as `CPU_FEAT_NAMES` display names, `none` when empty), `min-profile:` (subset-minimal `cpus.dat` models whose closures cover the union, one representative per distinct closure, sorted by name, `none` when no model covers it); with `--target-cpu <model>` (valid only with `--report-isa`, else `CL030`; unknown model name `CL031`) a `target: <name> (N violations)` line plus one `violation:` line per violating statement in source order (`line 412: vpbroadcastd ymm0, xmm0 — requires AVX2`). Report-only: `-o` and every other output mode are rejected (`CL006`); missing option argument is `CL011`; assembly failures keep their `AS`/`EX` diagnostics, print no report, and exit 2; violations never change the exit code (0 whenever a report is printed). Output is deterministic (INV-08).
- Disassembly diagnostics (`DS001`–`DS005`, ADR-0058): when `--disasm` cannot recognize bytes it explains why on stderr — unknown opcode / truncated instruction / prefix only / "legal x86 but not writable by Tatum" — plus a summary at run end (how many bytes left as data, how many of each class). On by default, first item per class only, coordinates are **input file + byte offset** (`s.bin:+0x1A:`); `--suppress DS` turns it off entirely, `--suppress DS001` only one class (suppressed classes are excluded from the summary). **`--disasm` reads the config file** (consistent with batch mode), so an illegal `tatum.jsonc` reports `CL013` exit 2 rather than outputting as usual — write `--no-config` to bypass config.
- Suppression statistics (`--show-suppressed`, ADR-0059): when enabled, the run ends with `tatum: note[CL020]: suppressed 15 diagnostics: AS014 x3, PP072 x12`, stating how many were dropped and by which codes. Suppressed diagnostics are **still dropped** (no output, no count, no exit-code effect); this statistic is only a self-check channel and **bypasses the suppression table** — it is emitted even with `--suppress CL`. Effective for both batch and `--disasm` exits. Per-file suppression is **not done**: Tatum assembles one file at a time, so `--suppress` is already single-file granularity (ADR-0059 D1).
- Interactive front-end diagnostics (`DB001`–`DB008`, ADR-0058 D6): `tatum-dbg`'s tool-level messages (startup args, command args, out-of-range address, file-write failure, unknown command) render as `tatum-dbg: error[DB00x]: …`, while errors in the statements themselves remain `<dbg>:<session-stmt-seq>: error[ASxxx]: …`. **Exit codes are not driven by diagnostics**: errors in a session still exit 0, only a startup-argument error exits 2; interactive sessions have no error cap (many bad commands in a row are not stopped by a "too many errors" gate). Code table and lookup are in [`diagnostics.md`](./diagnostics.md).

## 8. Backup and disaster recovery

There are two copies: the local git repo plus working tree, and the remote `origin` (`https://github.com/hexminds/tatum.git`). **Committing without pushing still means only one copy** — on 2026-11-21 there were 13 unpushed commits, recorded then as "the biggest operations risk"; the current rule is **push at closeout**: push right after a batch (or a card) is committed, do not accumulate.

Note for concurrent development: `master` and experimental branches (e.g. `exp/modern-macro`) each track their remote branch of the same name; before pushing use `git status -sb` to confirm the `ahead` count and current branch.
