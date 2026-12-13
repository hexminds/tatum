---
title: UBSan source-line locations and libFuzzer structured mutation
adr_id: ADR-0107
version: 0.7
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0107 UBSan source-line locations and libFuzzer structured mutation

- **Status**: Accepted (2026-11-28; the user chose "do both pieces" on the "start confirmation" card; implementation conclusion in §8)
- **Date**: 2026-11-28
- **Scope**: `CMakeLists.txt` (new `TATUM_SANITIZE` value, link options), `src/CMakeLists.txt` / `tests/CMakeLists.txt` (build branches for the new mode), `tests/ubsan/` (handler and probe, new), `tests/fuzz/fuzz_tatum.c` (custom mutator), `docs/security-privacy.md` §2/§8/§9, `docs/testing.md` §1.1, `docs/operations.md` §2/§3, status and log
- **Related**: ADR-0067 (UBSan trap mode, §6 revisit triggers 3/5), ADR-0105 (libFuzzer harness, the ASan deviation in §7.2), ADR-0055 (ASan + mutation smoke), TC-099 / TC-145, INV-05 (zero third-party runtime dependencies)

## 1. Problem

`security-privacy.md` §2 T-01's "still missing" row still has two items:

1. **UBSan has no source-line locations**. ADR-0067 D3 chose trap mode because the official `clang_rt.ubsan_standalone` does not link on Windows (the three measurements in that document's §2.5); the cost is that a UB hit yields only `ud1`, with no diagnostic text. The original plan said "look up the fault address with `llvm-symbolizer` afterwards", but `ud1` terminates the process immediately, so under fuzz input not even the fault address survives.
2. **No structured mutation**. ADR-0105's in-process harness relies on libFuzzer's default byte-level mutation; structured inputs such as lexemes, macros and pseudo-instructions mostly die on the first line. The vocabulary pool (`VOCAB`) in `fuzz_smoke.py` proves that "mutate by word" gets deeper, but it is black-box and still starts a process per round.

Neither can be fixed by "adding a switch": the former must work around an official runtime that measurements show to be unusable, and the latter must define a new entry inside the harness. So this gets its own ADR rather than being squeezed into the "implementation conclusion" of ADR-0067 or 0105 as an already-decided item.

## 2. Local probes (2026-11-28, clang 23.1.6)

Prove things false before acting, to avoid treating a nonexistent capability as a design premise as in TC-146:

1. **The official UBSan runtime really is unusable**: `clang-cl -fsanitize=undefined` (without `-fsanitize-trap`) automatically links `clang_rt.ubsan_standalone-x86_64.lib` and reports a string of undefined symbols such as `__declspec(dllimport) getenv`, `QueryVirtualMemoryInformation`, `CommandLineToArgvW`, `__coe_win::ContinueOnError`—consistent with the three pieces of evidence in ADR-0067 §2.5, not environmental drift.
2. **A custom handler does not depend on that runtime**: the `.drectve` in the compiled output requests `clang_rt.ubsan_standalone`; adding `-Wl,/NODEFAULTLIB:clang_rt.ubsan_standalone-x86_64.lib` at link time excludes it, and supplying our own handler implementation makes the link succeed. The handler's first parameter is `{ const char *file; unsigned line; unsigned column; }` (x64 layout); the probe measured on `INT_MAX + 1` outputs: `UBSAN: temp\probe-ubsan.c:6:11: signed integer overflow`, exit code `0xC0000409` (`abort()`'s Fast Fail, still outside the contract set `{0,1,2}`).
3. **The handler set can be completed incrementally**: implementing only 4 handlers (`add_overflow` / `type_mismatch_v1` / `shift_out_of_bounds` / `builtin_unreachable`) already runs the overflow probe; checks that are not implemented fail at link time with `undefined symbol`, and can be added one by one, with no need to guess the full list.
4. **libFuzzer's custom mutation entry is available**: `clang_rt.fuzzer-x86_64.lib` contains `LLVMFuzzerCustomMutatorDef` (weak default) and a reference to `LLVMFuzzerCustomMutator`; defining a function of the same name takes over mutation, with no extra header or runtime.

## 3. Decisions

### D1 UBSan gains an orthogonal mode `undefined-report`, `undefined` is unchanged

`TATUM_SANITIZE` grows to four values: `OFF` / `address` / `undefined` / `undefined-report`. The latter is available only on clang-cl, with compile option `-fsanitize=undefined` (**without** `-fsanitize-trap=undefined`), and the official ubsan runtime is excluded at link time. The existing `undefined` trap behavior does not change by a single byte—it is already an all-green verification baseline (ADR-0067 §7) and must not be swapped out just to get line numbers.

### D2 Handlers are implemented locally, with output compatible with the standard UBSan format

Add `tests/ubsan/ubsan_report.c`, implementing the set of `__ubsan_handle_*` the project actually triggers (completed incrementally from link errors, list in §8). Each handler takes `file`/`line`/`column` from its first parameter and writes to stderr:

```
runtime error: <check type> at <file>:<line>:<column>
```

The `runtime error` prefix is deliberate: `SANITIZER_MARKERS` in ADR-0055's `fuzz_smoke.py` already contains it, so the report naturally falls into the existing criteria without script changes. Then `abort()`: exit code `0xC0000409` still satisfies ADR-0067 D5's "an exit code outside `{0,1,2}` means failure". The handler file itself is compiled with `-fno-sanitize=undefined` (avoiding bootstrapping) and is built only in `undefined-report` mode, so release trees never see it.

### D3 Only the diagnostic method changes; instrumentation coverage does not

`undefined-report` and `undefined` use the same set of UBSan checks (only the handlers differ). The criteria are therefore identical: the full CTest triggers nothing and goldens are byte-for-byte identical. They run in parallel; `undefined` continues to guard "zero runtime", and `undefined-report` is enabled only when localization is needed.

### D4 Structured mutation via `LLVMFuzzerCustomMutator`, no pre-generated corpus

Define a custom mutator in `tests/fuzz/fuzz_tatum.c`:

- **The first-byte selector is untouched** (ADR-0105 D2, `data[0] % 3` selects the exit); mutation acts only on subsequent bytes, keeping the assembly/disassembly ratio at 2:1;
- **Split tokens by line and whitespace**, randomly performing replace (pick from tokens already in the same input), delete, insert (copy from tokens already in the input) and swap; line structure is preserved, so mutated assembly input is still multi-line source that can pass through the lexer and macro expansion;
- **The disassembly exit mutates by byte blocks** (no token splitting), preserving arbitrary-byte semantics;
- **The `seed` passed by libFuzzer determines all random choices**, with no global `rand()`—the same `seed` must reproduce the same mutation sequence;
- **Fall back to `LLVMFuzzerMutate`** (the default mutation entry exported by libFuzzer) when the structure cannot be parsed, so coverage does not collapse because of the mutator's own boundary conditions.

No separate dictionary: libFuzzer's `-dict=tatum.dict` is still used by the default mutator, and the custom mutator only preserves structure, avoiding a second drifting vocabulary.

### D5 `fuzz_short` criteria unchanged; coverage is recorded, not thresholded

Fuzzing is inherently random, and making `cov`/`ft` gate thresholds would turn green trees randomly red. Acceptance pins only: 20,000 rounds with zero crashes, no round over 10 s, and the default tree's CTest case count unchanged; coverage numbers go into §8 for reference with no threshold. The custom mutator's determinism is verified separately by "two runs with the same `-seed` yield the same `cov`/`ft`".

### D6 Neither path touches release artifacts

The new build mode and the custom mutator exist only in validation trees; the default MSVC tree's sources, compile options, link options, CTest case count and artifact bytes are all unchanged. `TATUM_FUZZ=ON` remains mutually exclusive with `TATUM_SANITIZE=undefined` / `undefined-report` (the latter two do not link the sancov runtime); this guard follows the reasoning in ADR-0105 §7.3.

## 4. Alternatives and rejection reasons

| Option | Rejection reason |
| --- | --- |
| Link the official `clang_rt.ubsan_standalone` | Double-confirmed by §2.1 and ADR-0067 §2.5: missing `getenv` / `__coe_win` / `Sym*` and other symbols, and it cannot coexist with `/MT` |
| Trap mode + `llvm-symbolizer` lookup of the fault address (ADR-0067 D3's original idea) | The process is terminated directly by `ud1`; obtaining the exception address on Windows requires SEH or a dump, violating INV-05; under fuzz input there is no usable address at all |
| Turn `undefined` into report mode | That changes the instrumentation semantics of an all-green verification baseline and removes the existing "zero runtime" property; a new orthogonal mode gets both |
| Have handlers print a self-designed `UBSAN: ...` format | Disconnects from `fuzz_smoke.py`'s `runtime error` criterion, requiring changes in both the script and the docs; the standard prefix is free to reuse |
| Pre-generate a structured corpus in Python for the default mutator | Still blind mutation, with the same per-round process cost; libFuzzer's custom mutation is an in-process interface and a better semantic fit |
| Maintain another mnemonic dictionary inside the custom mutator | Creates two sources of truth with `tatum.dict`; structure preservation already raises the retention rate significantly, and the drift is not worth it |

## 5. Consequences

**Benefits**: T-01's two "still missing" items become "completed"; a UB hit reports the source line directly, with no need to look it up through a symbolization toolchain; structured mutation moves fuzzing from "dies on the first line" to deep paths in the lexer/macros/expansion chain.

**Costs**: one more sanitizer build mode and validation tree; the handler set must be re-verified as clang versions upgrade (put into §6 revisit triggers); the fuzz harness gains one entry function and must prove it does not collapse coverage.

**Unchanged**: release artifacts, the default MSVC tree, the CTest case count, diagnostic codes, the CLI contract, and the two existing validation paths `undefined` and `address`.

## 6. Revisit triggers

1. LLVM upgrades a major version (the handler ABI and the library name requested by `.drectve` may both change).
2. clang's UBSan check set gains a new handler and linking fails—add it to `ubsan_report.c` per §2.3 and update the list in §8.
3. A `fuzz_short` round exceeds 50 ms (ADR-0105 §6), or coverage drops an order of magnitude from the §8 baseline—first check whether the mutator is trapping input in some structure.
4. Fuzzing is to be connected to ASan in the future (the leftover of ADR-0105 §7.2): this ADR's D4 entry can be reused directly, but the runtime mixing problem needs re-verification.
5. The official UBSan runtime becomes usable on Windows (the same trigger as ADR-0067 §6 item 5): revisit D1/D2, possibly removing the custom handlers.

## 7. References

- `docs/security-privacy.md` §2 T-01 / §8 / §9 item 6 (the revisit has been triggered).
- ADR-0067 §2.5 / D3 / D5 / §6 (UBSan premises and guards).
- ADR-0105 D2 / D7 / §7.1 / §7.3 (fuzz dispatch, gates and linking approach).
- Local probes of 2026-11-28 (§2's four items; artifacts under `temp/probe-ubsan*`).

## 8. Implementation conclusion (2026-11-28, partially landed)

### 8.1 UBSan line locations: landed and verified

- New mode `TATUM_SANITIZE=undefined-report`: `-fsanitize=undefined` (no trap) + link-time `/NODEFAULTLIB:clang_rt.ubsan_standalone-x86_64.lib` + custom handlers. **Note** that under clang-cl + Ninja, CMake calls lld-link directly, so the `-Wl,` prefix is ignored as an unknown argument and lld-link's native `/NODEFAULTLIB:` must be used.
- The handler list in `tests/ubsan/ubsan_report.c` (completed incrementally from link errors, 19 total): `add/sub/mul/divrem/negate_overflow`, `type_mismatch_v1`, `function_type_mismatch`, `out_of_bounds`, `shift_out_of_bounds`, `builtin_unreachable`, `load_invalid_value`, `invalid_builtin`, `nonnull_arg`, `nonnull_return_v1`, `pointer_overflow`, `vla_bound_not_positive`, `float_cast_overflow`, `float_divide_by_zero`.
- The probe `tests/ubsan/probe.c` measured output: `runtime error: signed integer overflow at <repo>/tests/ubsan/probe.c:12:11`, exit code `0xC0000409` (Fast Fail, still outside `{0,1,2}`).
- In `temp/build148-report`, 282 of the 283 full CTest items were functional/golden green with **zero UB triggers**; the only failure was `check_docs` (new cards/ADR not yet in the index), which went green after the docs were synced.
- The existing `undefined` (trap) and `address` paths are unchanged; the default MSVC tree is unchanged.

### 8.2 Structured mutation: linking and running restored (TC-149)

`tests/fuzz/fuzz_tatum.c` implements `LLVMFuzzerCustomMutator`: the first-byte selector unchanged, token splitting by line/whitespace, the four operations replace/delete/insert/swap, `seed`-driven, with its own byte-level fallback (not calling `LLVMFuzzerMutate`). TC-149 made it actually run; the numbers below are measured, no longer marked "unverified".

After starting work it was found that the `-DTATUM_FUZZ=ON` tree no longer links; the decisive experiment was to temporarily restore the harness to the `HEAD` version and rebuild—**it failed the same way**, proving this was not introduced by this round's changes but is the current toolchain state (MSVC 14.51 → 14.52; the `__coe_win` / `Sym*` / `QueryVirtualMemoryInformation` referenced by `clang_rt.ubsan_standalone` are no longer shipped with the package). The "only LNK4217 warnings" recorded in ADR-0105 §7.6 has become a hard failure on this machine.

Four paths tried and **all reverted**:

1. Excluding `clang_rt.ubsan_standalone` at link time (tried both `-Wl,` and `-Xlinker`): after exclusion, `__start___sancov_cntrs` / `__stop___sancov_pcs` are undefined—the sancov boundary symbols happen to be defined in that library, so its bad objects cannot simply be excluded.
2. Switching to `clang_rt.fuzzer_no_main` + a hand-written `main`: still needs the ubsan library for the sancov boundaries; the problem is unchanged.
3. Adding `-fno-sanitize=undefined` to the harness: ineffective; the references come from the core library's objects.
4. Linking the custom handlers into the fuzz tree too: ineffective; the bad objects are pulled in by libFuzzer's wholearchive and have nothing to do with the handler symbols.

The fuzz branch of the top-level `CMakeLists.txt` adds `tests/fuzz/win_sanitizer_shims.c` on Windows (a C source exporting the upstream C++ mangled names via GNU assembly aliases), links `dbghelp` / `ntdll`, and uses `/FORCE:MULTIPLE` so the stubs override the two release functions of the same name in the library; the default MSVC tree and the CI branch are completely unchanged. D5's "coverage recorded, no gate" criterion remains in force.

**TC-149 probes and fix (2026-11-28)**: localization in three steps.

1. **Linking**: besides `dbghelp.lib` / `ntdll.lib`, three symbol stubs are needed (`__coe_win::ContinueOnError`, `__coe_win::RawWrite`, `__imp_QueryVirtualMemoryInformation`). When forwarding `NtQueryVirtualMemory`, it must return as Win32 `BOOL`—returning NTSTATUS 0 directly is treated by the sanitizer as failure and triggers a CHECK. After the stubs, `-runs=0` works normally with `cov 179` / `ft 179`, confirming the custom mutator is recognized.
2. **`munmap` failure**: `-runs>=3` always produces `ERROR: Failed to munmap`. Overriding `ReportMunmapFailureAndDie` with a symbol of the same name printed an `addr` that is a valid `MEM_COMMIT` / `MEM_PRIVATE` region (32 KB, `VirtualQuery` fine), yet `VirtualFree` returns `ERROR_INVALID_HANDLE`. A control experiment proved: **overriding only `UnmapOrDie` is ineffective** (under `/FORCE:MULTIPLE` the linker still picks the library version); **overriding both `UnmapOrDie` and `ReportMunmapFailureAndDie`** is needed for a stable effect; the override logic matches upstream (`MEM_RELEASE` first, `MEM_DECOMMIT` on failure). The conclusion is that mixing libFuzzer with the ubsan runtime causes a false report in the library's release path, not a memory error in the harness or tatum code.
3. **Measurements**: `fuzz_short` 20,000 rounds all green (40.11 s); two runs with the same `-seed=42` gave exactly the same `cov 699` / `ft 1266` / `corp 203/1490b`; running 20,000 rounds with CTest parameters on the grown corpus (1614 seeds) gave `cov 3674` / `ft 14191` (ADR-0105 §7.1's original baseline 3452 / 13280, recorded only, no threshold); the default MSVC Debug/Release each 283/283, zero change.

`clang_rt.ubsan_standalone` is still kept (the sancov boundary symbols live in it), so linking prints two `duplicate symbol` warnings—expected behavior under `/FORCE:MULTIPLE`, not undefined symbols. The stubs are compiled only on Windows + `TATUM_FUZZ=ON` and never enter product artifacts.

### 8.3 Impact on ADR-0105

ADR-0105 §7.6's conclusion that "the ubsan library only produces warnings" no longer holds under the current local toolchain; this is not a design-decision change but a **validation-baseline failure**. TC-149 restored that baseline on Windows + clang-cl (§8.2); the Linux / macOS fuzz trees were not verified locally, so cross-platform usability is not claimed. ADR-0105 D5's "coverage recorded only, no hard threshold" remains unchanged.
