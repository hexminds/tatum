---
title: Adopt a clang-cl validation baseline and land UBSan in trap mode
adr_id: ADR-0067
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0067 Adopt a clang-cl validation baseline and land UBSan in trap mode

- **Status**: Accepted (funnyddq chose "install clang, enable UBSan / libFuzzer" in the "next step" card on 2026-11-22; adding a second build baseline is L2, needing an ADR + task card TC-099 per `process/change-control.md` §1)
- **Date**: 2026-11-22
- **Scope**: `CMakeLists.txt` (`TATUM_SANITIZE` values and guards), `.gitignore` (two new trees), `docs/08-security-privacy.md` §2/§8/§9, `docs/testing.md` §6/§8, `docs/09-operations.md` §2/§3
- **Related**: ADR-0055 (the previous batch for ASan and mutation fuzz; its §9 review condition 1 is this ADR's entry point), TC-072, TC-085, TC-099

## 1. Background

The blank in `08-security-privacy.md` §2 T-01 has read the same sentence since 2026-11-21: "**UBSan and libFuzzer are not included** (no clang on this machine)". ADR-0055 §9 pinned the door for filling it: **when a clang baseline is introduced (cross-platform validation effort), D1/D4/D7 all need review, and UBSan and coverage-guided fuzz can then be added together**. ADR-0055's rejection table also has a conspicuous record:

> Install LLVM and use clang-cl + `-fsanitize=address,undefined` + libFuzzer — changing the compiler also changes the warning set, inlining and optimization stance, equivalent to introducing a second unverified build baseline; the benefit does not justify the cost.

So this round is not "install a compiler and start running", but **first prove the second baseline holds** (full test suite + byte-for-byte goldens), and only then discuss whether it can catch one more class of defects. Getting the order backwards — "the clang tree is red but nobody looks" — would be the worst outcome.

## 2. Measurements (2026-11-22, this machine: VS 18 Enterprise / MSVC 14.51.36231)

1. **VS does not ship the compiler proper**: `VC/Tools/Llvm/{x64,ARM64}/bin` contains only `clang-format.exe` and `clang-tidy.exe`, no `clang.exe` / `clang-cl.exe`. LLVM must be installed separately.
2. **Toolchain source and verification**: `clang+llvm-23.1.6-x86_64-pc-windows-msvc.tar.xz`, 901 284 676 bytes, `sha256 = 16af0591…ced82b2`, **character-for-character identical** to the `digest` field of that asset on GitHub releases. **The download used the Tsinghua TUNA mirror** (11.4 MB/s); direct GitHub measured only about 0.37 MB/s — the mirror is only a transport means, and the checksum is authoritative from the official asset. It is unpacked outside the repository (`~/tools/llvm`) and does not enter the working tree.
3. **clang-cl finds MSVC and the SDK by itself**: it compiles and links without running `vcvars` (target triple `x86_64-pc-windows-msvc`). But **under the Ninja generator it stalls at `try_compile`'s RC step** — `rc.exe` is not on `PATH`, reporting `RC Pass 1: command "rc /fo ..." failed`. Adding the SDK's `bin/<ver>/x64` and MSVC's `bin/Hostx64/x64` to `PATH` made configuration pass once. This is an operational pit, not a code problem.
4. **The clang tree holds**: all 67 targets build, the full CTest suite is **262/262 passing**, and all `golden_*` and `golden_disasm_*` pass byte-for-byte — **the output text matches the MSVC build**. The extra 11 warnings are of the kind MSVC does not report (several `-Wmissing-field-initializers`, unused `ST_REGS`, unused `addr_reg_width`/`slice_single_reg`), in pre-existing code, outside this card's cleanup scope.
5. **UBSan's runtime is unusable on Windows** (three independent pieces of evidence):
   - the official package's `clang_rt.ubsan_standalone-x86_64.lib` is built against the **dynamic CRT**, and linking with `/MT` reports `undefined symbol: __declspec(dllimport) getenv`;
   - switching to `/MD` still misses `QueryVirtualMemoryInformation` and `CommandLineToArgvW`, and after adding `shell32.lib`/`kernel32.lib` it misses `__coe_win::ContinueOnError`;
   - that library's build path is `D:\a\_work\1\s\src\vctools\asan\…`, i.e. **built on the Microsoft side**, depending on MSVC-private `__coe_win` support symbols that **are not shipped with the LLVM package** (checking each `lib/clang/23/lib/windows/*.lib` finds none); MSVC's own `lib/x64` has only `clang_rt.asan*` and `clang_rt.fuzzer*`, **no ubsan**.
6. **Trap mode holds**: `-fsanitize=undefined -fsanitize-trap=undefined` links no runtime and coexists with the static CRT; a probe (`int x = INT_MAX; x = x + 1;`) hits an illegal instruction when run (SIGILL, exit code 132), which disassembles to `ud1` (`67 0F B9 00`). `ud1` counts in the Tatum binary: **803 in the instrumented tree / 0 in the regular tree** — instrumentation genuinely takes effect. That tree passes the full CTest suite **262/262**, with **zero triggers**.
7. **libFuzzer's runtime does exist**: the clang package ships `clang_rt.fuzzer{,_interceptors,
   _no_main}-x86_64.lib`, and MSVC's `lib/x64` ships `clang_rt.fuzzer_{MT,MD}{,d}-x86_64.lib`.
   "There is no libFuzzer on Windows" is wrong — what is missing is an **in-process harness**, not the library.

## 3. Decision

**D1 Adopt clang-cl as a "validation" baseline, not a release baseline.** The same CMake, changing only `CMAKE_C_COMPILER`, in a separate tree `build-clang/`. `build/` (MSVC) remains the only release stance, and the two artifacts `tatum` / `tatum-dbg` keep their external commitments. Reason: changing the compiler changes the warning set and optimization stance, so using it directly as the release baseline means changing two things at once; limiting it to "run the same test suite again" makes the benefit (a second compiler's perspective + sanitizer) purely additive.

**D2 The hold criterion: full CTest green + byte-for-byte goldens.** Goldens compare text, which is compiler-independent. **A mismatch means the code depends on undefined behavior or compiler-specific behavior**, which is exactly what this layer is meant to catch, and "the clang tree is red but ignored" is not allowed. Binaries need not be comparable (inlining and code layout differ anyway).

**D3 UBSan uses trap mode, not the standalone runtime.** `-fsanitize=undefined -fsanitize-trap=undefined`: links no runtime, coexists with `/MT`, and a UB hit becomes a `ud1` illegal instruction. The cost is **no diagnostic text** (no source line or check type), and the benefit is **zero runtime dependency + no need for /MD**. For the binary question "is there UB", the cost is acceptable; to know "where", use the fault address with `llvm-symbolizer --obj=<exe>`.

**D4 `TATUM_SANITIZE` expands to `OFF` / `address` / `undefined`, guarded by compiler ID.** `address` requires `CMAKE_C_COMPILER_ID == MSVC`, and `undefined` requires `CMAKE_C_COMPILER_ID` to match `Clang`; anything else is a `FATAL_ERROR` with an explanation. **This tightens the previous behavior**: before the change, `if(MSVC)` was also true for clang-cl (clang-cl emulates MSVC), silently entering the ASan branch and computing the runtime directory as LLVM's `bin/` — the wrong directory and the wrong runtime. Both guards were measured (clang-cl + `address` rejected, MSVC + `undefined` rejected; messages in §6).

**D5 The trap criterion: abnormal process termination.** On Windows it is status code `0xC000001D` (`STATUS_ILLEGAL_INSTRUCTION`); under MSYS it is SIGILL/132. The existing test stance "exit code not in {0,1,2} is a failure" covers it naturally, so `fuzz_smoke` and the unit tests need no change for UBSan.

**D6 Four things explicitly not covered.** ① No diagnostic text: only "whether", not "where"; ② it does not replace ASan — the two catch different defects (out-of-bounds vs undefined behavior), and **both must run**; ③ Windows ASan still lacks LSan, so **leak detection is still absent**; ④ UBSan applies only to the clang tree, and the release tree (MSVC) carries no instrumentation.

**D7 libFuzzer is not landed in this ADR, but the fact "the runtime is available" goes into the docs.** Hooking it up needs an in-process harness (all tests currently cross process boundaries), an independent design problem: entry API, corpus, per-round time budget, and a "found means reproducible" dump scheme. Left for the next card; this ADR does not handle it by "just hooking it up along the way".

**D8 Toolchain source and checksum are registered under the T-09 supply-chain stance.** Version, package name, byte count and sha256 go into `09-operations.md` §3; downloading through a mirror does not change "the checksum's authoritative source is the official asset".

## 4. Rejections

| Approach | Rejection reason |
| --- | --- |
| Use the official `clang_rt.ubsan_standalone` runtime | All three measurements fail (§2.5): it will not link with `/MT`, `/MD` still misses symbols, and `__coe_win` is not shipped with the package |
| Change the build to `/MD` for UBSan | Would change the release stance's CRT strategy, and `/MT` is how "no third-party runtime dependency" is delivered (ADR-0055 §1 deliberately left it alone) |
| Use MSVC's `/fsanitize=address` instead of UBSan | Catches different defects; not a substitute |
| Make the clang tree a second release baseline | Two artifact sets and two compatibility responsibilities for the benefit of "one less compiler"; conflicts with D1 |
| Use WSL / Linux for UBSan | Cross-platform is a separate matter; and Linux's libc paths do not cover UB on the Windows CRT |
| Hook up libFuzzer first, UBSan later | Coverage guidance is more valuable but needs a harness; the two are not mutually exclusive, so finish the one that owes no design first |

## 5. Consequences

- **Positive**: T-01's "no UBSan" blank is filled, and filled on the premise that **the second baseline is verified first**; byte-for-byte identical goldens provide evidence that "the clang tree is not another semantics".
- **Cost**: two more build trees (`build-clang`, `build-ubsan`) and one more toolchain to maintain; new code must pass two compilers (clang's warnings are more granular than MSVC `/W4`, as the 11 existing warnings show). Both are written into §6's review conditions.
- **Unchanged**: release stance, CLI contract, artifact bytes (the MSVC tree as before), diagnostic system.

## 6. Review triggers

1. Upgrading a major LLVM version (the `clang_rt` runtime layout and warning set both change).
2. The clang tree's ctest shows a **failure** (not a warning) — first judge "portability defect" vs "toolchain difference"; fix the former and record the latter in this ADR, but **never** rewrite a red tree as green.
3. Hooking up libFuzzer (D7's leftover) — this ADR's D3/D4 must then be reviewed together.
4. Introducing Linux/macOS builds (cross-platform validation effort) — this ADR covers only the compiler dimension.
5. The official UBSan runtime becomes usable on Windows (D3's premise disappears).

## 7. Validation and evidence

| Item | Command | Result |
| --- | --- | --- |
| clang tree holds | `ctest --test-dir build-clang -j 4` | **262/262**, goldens byte-for-byte identical |
| instrumentation effective | `llvm-objdump -d …/tatum.exe \| grep -c ud1` | instrumented tree **803** / regular tree **0** |
| UBSan tree has no UB | `ctest --test-dir build-ubsan -j 4` | **262/262**, zero triggers |
| the trap really fires | probe `int x=INT_MAX; x=x+1` | SIGILL (132), disassembles to `ud1` |
| guard (clang-cl + address) | `cmake -B … -DCMAKE_C_COMPILER=clang-cl -DTATUM_SANITIZE=address` | FATAL: only validated on MSVC |
| guard (MSVC + undefined) | `cmake -S . -B build -DTATUM_SANITIZE=undefined` | FATAL: only available on clang-cl, compiler ID is MSVC |

**Known flake (recorded truthfully)**: in the clang tree's first 4-way-parallel full run, `fuzz_smoke` failed once; a standalone rerun and the following two full runs all passed. That case has a 10 s timeout per child process, and the first run coinciding with real-time scanning of a new binary is a suspected cause, **not located**; it is not written as "resolved".
