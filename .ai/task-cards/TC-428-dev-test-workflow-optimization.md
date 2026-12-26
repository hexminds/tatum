---
id: TC-428
title: Optimize dev/test workflow, doc_version.py, and parallel NASM matrices
level: L1
status: Done
created: 2026-12-26
owner: funnyddq
source: user request (referring to matum commits d93594e, 90a5852, 83b2d25, d083d5c)
---

# TC-428: Optimize dev/test workflow, `doc_version.py`, and parallel NASM matrices

## Goal

Optimize `tatum`'s development and testing feedback loop based on measured bottlenecks in this repository and applicable practices from `matum` (`d93594e`, `90a5852`, `d083d5c`).

## Whitelist

- `tests/doc_version.py`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `tests/compare_nasm/nasm_macro_matrix.py`
- `tools/build.py`
- `docs/process/dev-test-playbook.md`
- `docs/index.md`
- `docs/operations.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-428-dev-test-workflow-optimization.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/SESSION-20261226-01.md`
- `.ai/sessions/INDEX.md`

## Design Proposal

1. **Files & changes**:
   - `tests/doc_version.py`: filter controlled files with one `git diff --name-only -z HEAD -- AGENTS.md docs` call before calling `git show HEAD:<rel>`.
   - `tests/compare_nasm/nasm_syntax_matrix.py`: parallelize `CASES` with `ThreadPoolExecutor` (`-j`/`--jobs`, default `min(8, os.cpu_count() or 4)`), isolate each case in `f"{idx:04d}-{name}"` to prevent duplicate-name collisions, preserve output order, and add `try/finally` temp-dir cleanup.
   - `tests/compare_nasm/nasm_macro_matrix.py`: parallelize `CASES` with `ThreadPoolExecutor` (`-j`/`--jobs`), isolate each case in `f"{idx:04d}-{name}"`, preserve output order and section stats.
   - `tools/build.py`: add `--fast` (exclude 5 heaviest suites), `-R`/`--test-filter`, `--no-build`, `--docs-only` (all 7 doc/mirror/index/budget gates without CMake), and `--test-jobs`.
   - `docs/process/dev-test-playbook.md`: new operational guide (`source_of_truth: false`) registered in `docs/index.md` (0.72 -> 0.73) and linked from `docs/operations.md` (0.60 -> 0.61).
2. **Approach**: keep a single cross-platform Python 3 stdlib entry (`tools/build.py`, `INV-05`/`INV-08`) and fix the two measured serial bottlenecks directly.
3. **Compatibility & impact**: zero changes to C sources, emitted bytes, CLI contracts, CTest registrations, or `EXPECT` labels.
4. **Rejected alternatives**:
   - Adding a separate `tools/test.py` duplicating CTest orchestration — redundant because CTest already isolates and parallelizes all 329 tests.
   - Copying `matum`'s PS 5.1 fixes or `SkipCompiler` markers — not applicable to `tatum`.
5. **Verification**: before/after measured timings for `doc_version.py --check`, `nasm_syntax_matrix.py`, `nasm_macro_matrix.py`, `tools/build.py --docs-only`, `tools/build.py --fast`, and full `tools/build.py --no-build -c release --test` (329/329).

## Actual Changes / Deviations

- Caught and fixed a duplicate-name race condition (`avx10-mask` in `nasm_syntax_matrix.py`, `stdmac-file`/`stdmac-output-format` in `nasm_macro_matrix.py`) by using index-prefixed isolated case directories `f"{idx:04d}-{name}"`.
- **Deviations**: none.
