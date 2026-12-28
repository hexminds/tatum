---
title: Environment and First Build
doc_id: ONBOARDING-ENV
version: 0.9
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-28
source_of_truth: false
---

# Environment and First Build

> Applies to: anyone holding written authorization who may clone, build and run Tatum. External readers should read the license boundary in [`README.md`](./README.md) §0 first; without authorization, read only and do not build. The authoritative detail on building and environments is [`../operations.md`](../operations.md); this page gives newcomers the shortest path and the troubleshooting entry points.

## 1. What You Need

| Tool | Version | Purpose | Required |
| --- | --- | --- | --- |
| Git | any recent | Clone, commit, hooks | Required |
| C compiler | MSVC 2019+ / GCC 9+ / Clang 10+ | Compile C11 | Required |
| CMake | ≥ 3.21 | Build | Required |
| Python | 3.10+ | Generators and check scripts, standard library only | Required |
| NASM | around 3.02 | `tests/compare_nasm/`, corpus differential runs | Optional; without it the related cases are SKIP 77 |
| iced-x86 | Python package | Disassembly cross-check | Optional; without it the related cases are SKIP 77 |
| Node.js | 22+ | Documentation centre, lexer diff, headless demo smoke test | Optional |

Do not install the "not yet adopted" dependencies listed in `technology-selection.md` §5; do not disable warnings or change compiler options just to get a green run.

## 2. Ten-Minute Environment Check

Open a terminal at the repository root and run each command, confirming it prints a version:

```sh
git --version
cmake --version
python --version
```

On Windows (PowerShell), check the compiler:

```powershell
cl
```

If `cl` is not recognised, open "Developer PowerShell for VS 2026" and retry. On Linux/macOS:

```sh
cc --version
```

Optional tools:

```sh
nasm -v
python -c "import iced_x86; print(iced_x86.__version__)"
node --version
```

**Not finding `cmake` on Windows is common**: Visual Studio ships one, but it is not on PATH. Locate it with `vswhere`:

```powershell
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$root = & $vswhere -latest -products * -property installationPath
$cmake = Join-Path $root "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
& $cmake --version
```

Wherever `cmake`/`ctest` appears below, `& $cmake` / `& $ctest` can be substituted.

## 3. Get the Code and Enable the Hooks

```sh
git clone https://github.com/hexminds/tatum.git
cd tatum
git config core.hooksPath .githooks
git status
```

Expected: `git status` reports `On branch master` and a clean working tree. The hook is configured once; before a commit it runs `check_docs.py`, `gen_test_docs.py --check`, `doc_version.py --check`, and `tools/format.py --check --staged` on the staged C/H files.

## 4. First Build

### 4.1 Recommended: the single entry point (all platforms)

```sh
python tools/build.py
```

It uses only the Python 3 standard library and, on Windows, locates Visual Studio's Ninja and `cl.exe` itself. It clears proxy variables and `PYTHONPATH` that interfere with the build, sets the parallelism, and builds the full Debug tree (Ninja preset `debug`). Expect exit code 0 and these artifacts:

```text
build/debug/bin/tatum       # Linux / macOS
build/debug/bin/tatum.exe   # Windows
build/debug/bin/tatum-dbg
build/debug/bin/tatum-link
build/debug/bin/tatum-ar
```

To compile only one test target (faster while developing):

```sh
python tools/build.py -t test_lang_asm
```

Release build:

```sh
python tools/build.py -c release
```

Both configurations plus each full test run (for closing out; slow):

```sh
python tools/build.py -c both --test
```

### 4.2 Equivalent manual CMake (all platforms)

```sh
cmake --preset debug         # configure build/debug (Ninja single-config)
cmake --build --preset debug
```

**The first build is slow**: a single compile of `lang_asm.c` takes minutes, and linking several test targets is serialised. To tell whether it is progressing, watch the artifact timestamps; do not kill the process just because it printed nothing for a few minutes. For a fuller explanation of the timings see [`../operations.md`](../operations.md) §3.

## 5. First Run

Create `hi.asm` (the commands below assume bash/Git Bash; on Windows PowerShell create the file in an editor and change the run path to `.\build\debug\bin\tatum.exe`):

```asm
// hi.asm
// In the default dialect ; separates statements on a line and // or /* */ start comments;
// only under --syntax nasm does ; act as a line comment, as NASM does.
bits 16
db "Hi"
```

Run it:

```sh
build/debug/bin/tatum hi.asm
```

Windows PowerShell:

```powershell
.\build\debug\bin\tatum.exe hi.asm
```

Expected: `hi.bin` is produced with the two bytes `48 69`:

```sh
od -An -tx1 hi.bin
```

Without `od` on Windows:

```powershell
Format-Hex hi.bin
```

Then try the other execution modes:

```sh
# Macro expansion only
printf '%%define GREETING "Hi"\ndb GREETING\n' > macro.asm
build/debug/bin/tatum -E macro.asm

# ELF64 object file plus listing
cat > hello.asm <<'EOF'
bits 64
global _start
section .text
_start:
        mov eax, 60
        ret
EOF
build/debug/bin/tatum -f elf64 -g -l hello.lst -o hello.o hello.asm

# Disassemble a flat binary
build/debug/bin/tatum --disasm --disasm-bits 64 hi.bin
```

`tatum --help` is the authoritative option list; `-E`/`--preprocess` stops after macro expansion and writes text, and `--no-preprocess` assembles already-expanded input (`nasm`/`masm`/`asm86` only).

## 6. First Test Run

Full Debug test run:

```sh
ctest --test-dir build/debug --output-on-failure
```

Only one class:

```sh
ctest --test-dir build/debug -R test_lang_asm --output-on-failure
ctest --test-dir build/debug -R golden --output-on-failure
ctest --test-dir build/debug -R nasm_diff --output-on-failure
```

Python black-box tests:

```sh
python tests/unit_tests.py
python tests/unit_tests.py -k aranges
```

Documentation gates:

```sh
python tests/check_docs.py
python tests/gen_test_docs.py --check
python tests/doc_version.py --check
```

Expected: CTest is all green; without NASM or iced-x86 the related differential cases report `SKIP 77` rather than failing; all three documentation gates print OK.

## 7. Common Environment Pitfalls

| Symptom | Cause | Fix |
| --- | --- | --- |
| `cmake` / `ctest` not found | Only the CMake bundled with VS is installed and it is not on PATH | Use the full path from §2, or Developer PowerShell |
| `No CMAKE_C_COMPILER could be found` although `cl.exe` exists | Both `HTTPS_PROXY` and `https_proxy` are set; MSBuild is case-insensitive and they collide | `unset https_proxy http_proxy` before building; `python tools/build.py` already does this |
| `unit_python` reports `SystemExit: 1` or `safe-delete` | An injected `PYTHONPATH` points at a safe-delete shim | `unset PYTHONPATH` before running Python tests; use a plain terminal or CI |
| CTest hangs when run in the background | A unit test runs `tatum --no-config -` reading stdin, and the background job never sends EOF | Redirect: `ctest ... < /dev/null`; an interactive terminal usually does not hit this |
| Tests leave `tests/golden/_temp_*.tmp` behind | A cleanup that was blocked last time | Delete them by hand and confirm `git status` is clean |
| Changing one data table row still takes ages to build | MSBuild links several test targets serially | Use the parallelism of `python tools/build.py` and target with `-t` |
| `nasm_diff` / `iced_check` report SKIP | NASM or iced-x86 missing locally | Install and rerun; CI installs them |
| `LNK1209`, `C1090`, `MSB6003` | Antivirus/indexer briefly locked a PDB or tlog | Rerun the same target; for `LNK1209` delete that target's `.pdb` and tlog first, never the whole build tree |

The full troubleshooting table is in [`../operations.md`](../operations.md) §3.

## 8. IDE Suggestions

- VS Code: install C/C++ and CMake Tools, point them at the directory holding `build/CMakeCache.txt`; if you want clangd, add `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON` at configure time.
- Visual Studio: open the repository root directly and pick the existing configuration under `build/`; do not create a second `.sln` that overrides the project configuration.
- Debugging the CLI: run `tatum --help` and `-E` first, then go into `tatum-dbg`; the command reference is [`../reference/tatum-dbg.md`](../reference/tatum-dbg.md).

## 9. Completion Criteria for This Page

- [ ] `git config core.hooksPath .githooks` has been run;
- [ ] Debug and Release have each built successfully at least once;
- [ ] the full Debug CTest has run once and you know what SKIP 77 means;
- [ ] `hi.asm` produces `48 69`;
- [ ] the three documentation gates have run;
- [ ] when a build error appears, you check §7 and `operations.md` §3 before touching compiler options or skipping tests.

Next: [`workflow.md`](./workflow.md).
