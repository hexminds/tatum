---
card_id: TC-412
title: Auto-configure cross-platform git hooks via CMake, bootstrap script, and CI parity
level: L1
status: Done
owner: funnyddq
created: 2026-12-23
related_adr: []
related_task: []
related_inv: [INV-05, INV-08]
---

# TC-412 Auto-configure cross-platform git hooks via CMake, bootstrap script, and CI parity

## Goal
Ensure that contributors cloning `tatum` on Windows, Linux, or macOS automatically get local `core.hooksPath = .githooks` configured during `cmake` configure (without clobbering custom settings or adding external dependencies), provide a zero-dependency Python bootstrap script for doc-only contributors, and align `docs-ci.yml` with `.githooks/pre-commit`.

## Basis
- Specification clause: `docs/charter.md` §5 (`INV-05`, `INV-08`)
- Design section: `docs/operations.md` §1–§2, `docs/c-coding-style.md` §9.5
- ADR: N/A (L1 build/dev-tooling improvement; no CLI, API, language, or dependency contract change)
- Upstream plan item: ad-hoc developer-experience improvement requested by user

## Change Level and Rationale
L1 per `docs/process/change-control.md` §1: modifies build configuration (`CMakeLists.txt`), adds a Python 3 stdlib helper script (`tools/setup_hooks.py`), adds one parity step to `.github/workflows/docs-ci.yml`, and updates operational documentation. Does not change language behavior, public C API, CLI contracts, generated artifacts, or runtime dependencies.

## Design Proposal (mandatory before coding)
1. **Change points and files**:
   - `CMakeLists.txt`: Add `TATUM_INSTALL_GIT_HOOKS` cache option (default `ON`) that sets `git config --local core.hooksPath .githooks` during configure when `.git` exists, `ENV{CI}` is unset, `Git` is available, and `core.hooksPath` is currently unset.
   - `tools/setup_hooks.py`: Add a Python 3 stdlib script for doc-only / non-CMake contributors that configures `core.hooksPath = .githooks` (non-destructively unless `--force`), ensures POSIX executable mode on `.githooks/pre-commit`, and checks `python` and `clang-format` readiness.
   - `.github/workflows/docs-ci.yml`: Add `python3 tools/check_context_budget.py --boot` step to match `.githooks/pre-commit`.
   - `docs/operations.md` & `docs/zh-Hans/operations.md`: Document cross-platform Git hook activation (`git clone -c core.hooksPath=.githooks`, automatic CMake setup, `tools/setup_hooks.py`, and `-DTATUM_INSTALL_GIT_HOOKS=OFF`).
   - `README.md` & `README.zh-Hans.md`: Mention automatic hook configuration and `git clone -c core.hooksPath=.githooks` in Quick start.
2. **Approach**:
   - Use `EXISTS "${PROJECT_SOURCE_DIR}/.git"` in CMake (not `IS_DIRECTORY`) so both regular clones and `git worktree` checkouts (where `.git` is a file) are handled cleanly.
   - Query `git config --local --get core.hooksPath` before writing: if empty, set `.githooks`; if already `.githooks`, stay silent; if set to another value, emit a `STATUS` notice and leave it unchanged.
   - Keep `tools/setup_hooks.py` strictly on Python 3 standard library (`os`, `pathlib`, `shutil`, `stat`, `subprocess`, `sys`, `argparse`) to uphold `INV-05`.
3. **Compatibility and impact**:
   - No change to assembler/linker/archiver/debugger binaries, public headers, CLI flags, or Golden outputs.
   - Existing developer clones with `core.hooksPath` already set (either `.githooks` or custom) are untouched.
   - Source tarballs without `.git` and CI environments (`CI` env var set) skip hook configuration automatically.
4. **Rejected alternatives and why**:
   - *Third-party hook managers (`pre-commit`, `husky`, `lefthook`)*: Still require a post-clone install step and introduce external tool/runtime dependencies prohibited by `INV-05` and `docs/technology-selection.md`.
   - *Unconditionally overwriting `core.hooksPath` in `CMakeLists.txt`*: Would clobber developers' intentional custom hook configurations on every reconfigure.
   - *Documentation-only (`git clone -c core.hooksPath=.githooks`)*: Relies on contributors remembering a non-default clone flag every time.
5. **Verification method**:
   - Isolated temporary Git repo + `git worktree` tests running `cmake` configure (via `cmake -P` / real configure) and `tools/setup_hooks.py` to verify: unset → `.githooks`, custom path preserved, `-DTATUM_INSTALL_GIT_HOOKS=OFF` skipped, `CI=1` skipped, `--force` overrides custom path.
   - Full Debug and Release `cmake --build` + `ctest` runs to verify zero regressions and zero new warnings.
   - Full pre-commit doc/index/budget/format gate run (`check_docs.py`, `gen_test_docs.py --check`, `doc_version.py --check`, `gen_ai_index.py --check`, `check_context_budget.py`, `check_context_budget.py --boot`, `format.py --check`).

## Files Allowed to Change (whitelist)
- `CMakeLists.txt`
- `tools/setup_hooks.py` (new)
- `.github/workflows/docs-ci.yml`
- `docs/operations.md`
- `docs/zh-Hans/operations.md`
- `README.md`
- `README.zh-Hans.md`
- `docs/development-status.md`
- `docs/zh-Hans/development-status.md`
- `docs/development-log.md`
- `docs/zh-Hans/development-log.md`
- `.ai/task-cards/TC-412-auto-configure-git-hooks.md`
- `.ai/task-cards/INDEX.md` (generated)
- `.ai/sessions/SESSION-20261223-02.md`
- `.ai/sessions/INDEX.md` (generated)
- `.ai/handoff-practices.md` (only if a reusable practice is added)

## Explicitly Forbidden
- Touching `src/`, `include/`, or existing C/Python test logic unrelated to hooks
- Overwriting unrelated working-tree changes (`docs/zh-Hans/keywords.md`)
- Introducing any non-stdlib Python or third-party build dependency (`INV-05`)
- Hand-editing generated artifacts (`.ai/task-cards/INDEX.md`, `.ai/sessions/INDEX.md`)
- Committing or pushing without explicit authorization (`AGENTS.md` §8, §9)

## Test Plan (fill in before implementation)
- Verification checks:
  1. Temporary git repo with unset `core.hooksPath`: CMake hook setup sets `.githooks`.
  2. Temporary git repo with custom `core.hooksPath = .myhooks`: CMake hook setup leaves `.myhooks` unchanged.
  3. `-DTATUM_INSTALL_GIT_HOOKS=OFF` and `CI=1`: CMake hook setup does not write `core.hooksPath`.
  4. `tools/setup_hooks.py` on temporary git repo: sets `.githooks`, preserves custom path without `--force`, overrides with `--force`, and reports environment checks cleanly.
  5. Debug & Release full build + `ctest` on main repo.
  6. All `.githooks/pre-commit` checks pass.

## Acceptance
- [x] Isolated git repo & worktree behavior checks pass (unset, custom preserved, opt-out, CI skip, `setup_hooks.py`)
- [x] Full Debug & Release `cmake --build` and `ctest` pass with zero new warnings
- [x] Generated artifacts (`.ai/task-cards/INDEX.md`, `.ai/sessions/INDEX.md`) regenerated and pass `--check`
- [x] Controlled documents bumped (`+0.1` once) and `doc_version.py --check` / `check_docs.py` pass
- [x] `check_context_budget.py` and `check_context_budget.py --boot` pass
- [x] No unrelated files modified (`docs/zh-Hans/keywords.md` untouched)

## Documents to Sync
- [x] `docs/operations.md` (+ `docs/zh-Hans/operations.md` header/content)
- [x] `README.md` / `README.zh-Hans.md`
- [x] `docs/development-status.md` (+ `docs/zh-Hans/development-status.md` header)
- [x] `docs/development-log.md` (+ `docs/zh-Hans/development-log.md` header)

## Actual Changes / Deviations (fill in when done)
- **Changes**:
  - `CMakeLists.txt`: added `TATUM_INSTALL_GIT_HOOKS` (default `ON`) non-destructive `core.hooksPath = .githooks` auto-configuration supporting standard clones and `git worktree`, skipping `CI` and non-git trees.
  - `tools/setup_hooks.py`: added stdlib-only Python 3 bootstrap and verification script (`--check`, `--force`, `--repo`).
  - `.github/workflows/docs-ci.yml`: added `python3 tools/check_context_budget.py --boot` step.
  - `docs/operations.md` (0.55 → 0.56), `docs/zh-Hans/operations.md` (0.56), `README.md`, `README.zh-Hans.md`: documented cross-platform hook setup.
  - `docs/development-status.md` (2.299 → 2.300), `docs/development-log.md` (0.484 → 0.485), zh-Hans headers, `.ai/sessions/SESSION-20261223-02.md`, regenerated `.ai/` indexes.
- **Verification**:
  - Isolated temp git repo + worktree: 6/6 cases passed (unset → `.githooks`, custom preserved, `OFF` opt-out, `CI=true` skip, worktree `.git` file, `setup_hooks.py` `--check`/unset/warning/`--force`).
  - Main repo Debug & Release `cmake --build` + `ctest -j 8`: 324/324 passed in each config (2 expected Windows platform skips: `macho64_e2e`, `elf32_e2e`).
  - Pre-commit gates (`check_docs.py`, `gen_test_docs.py --check`, `doc_version.py --check`, `gen_ai_index.py --check`, `check_context_budget.py`, `check_context_budget.py --boot`, `format.py --check`): all passed.
- **Deviations**: none.
