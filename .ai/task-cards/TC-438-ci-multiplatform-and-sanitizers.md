---
card_id: TC-438
title: Multi-platform CI matrix (Windows/macOS/Linux) and scheduled sanitizer/fuzz workflow
level: L2
status: Done
owner: funnyddq
created: 2026-12-27
related_fr: [FR-20]
related_adr: [ADR-0268]
related_task: []
---

# TC-438 Multi-Platform CI Matrix and Scheduled Sanitizer Workflow (ADR-0268)

## Objective
Implement Accepted `ADR-0268`: expand `.github/workflows/ci.yml` `build-test` to `ubuntu-latest`, `windows-latest`, and `macos-latest` using `CMakePresets.json` (`Ninja`) with an INV-08 deterministic byte-hash fixture check, and add `.github/workflows/sanitizers.yml` for weekly + manual ASan/UBSan/libFuzzer smoke runs.

## Design Proposal (5 Elements)
1. **Change points and files**:
   - `.github/workflows/ci.yml`: replace Ubuntu-only Makefile build with a 3-OS (`ubuntu-latest`, `windows-latest`, `macos-latest`) × `{debug, release}` Ninja preset matrix (`cmake --preset <cfg> && cmake --build --preset <cfg>` + `ctest`), install NASM 3.02 / iced-x86 where supported, and run a deterministic INV-08 cross-platform byte-hash verification script (`tools/check_inv08_golden.py`) across all 3 OSes.
   - `tools/check_inv08_golden.py` (new, Python 3 stdlib): assembles fixed deterministic fixtures (`bin`, `elf64`, `win64`, `macho64`, `omf`) with the built `tatum` binary and asserts exact SHA-256 hashes (verifying INV-08 on every CI leg and locally).
   - `.github/workflows/sanitizers.yml` (new): weekly (`cron`) + `workflow_dispatch` job on `ubuntu-latest` with Clang `-fsanitize=address,undefined`, building unit tests and replaying `tests/fuzz/corpus/` plus a 30s libFuzzer smoke run.
   - `docs/operations.md`, `docs/technology-selection.md`, `docs/zh-Hans/technology-selection.md`: update CI & sanitizer status to reflect the landed workflows.
2. **Approach**: keep `tools/check_inv08_golden.py` pure Python 3 stdlib (INV-05); on Windows CI use `ilammy/msvc-dev-cmd@v1` + Ninja so `cmake --preset` works identically to local `tools/build.py`.
3. **Compatibility and impact**: zero product C source, CLI, or emitted-byte changes (`INV-07`, `INV-08`). Existing `docs-ci.yml` and `format-check` untouched.
4. **Rejected alternatives**: (a) running ASan/UBSan on every push — rejected due to runner latency and cost (ADR-0268 §3); (b) uploading artifacts across matrix jobs to compare hashes — rejected because a tracked SHA-256 manifest in `tools/check_inv08_golden.py` is self-contained, runnable locally, and catches regressions on any single OS immediately.
5. **Verification method**: run `python tools/check_inv08_golden.py` locally against both `build/debug/bin/tatum.exe` and `build/release/bin/tatum.exe`; validate `.github/workflows/ci.yml` and `.github/workflows/sanitizers.yml` YAML syntax via Python; run `python tools/verify.py --docs-only`.

## Allowed Files (Whitelist)
- `.github/workflows/ci.yml`
- `.github/workflows/sanitizers.yml`
- `tools/check_inv08_golden.py`
- `docs/operations.md`
- `docs/technology-selection.md`
- `docs/zh-Hans/technology-selection.md`

## Acceptance
- [x] `tools/check_inv08_golden.py` passes on both Debug and Release `tatum` binaries (5/5 fixtures byte-identical)
- [x] `.github/workflows/ci.yml` covers `ubuntu-latest`, `windows-latest`, `macos-latest` × `debug`/`release` with Ninja presets and INV-08 check
- [x] `.github/workflows/sanitizers.yml` configures weekly + manual ASan/UBSan + corpus replay
- [x] Docs updated and `python tools/verify.py --docs-only` passes

## Actual Changes / Deviations
- Expanded `.github/workflows/ci.yml` `build-test` to 3 OSes (`ubuntu-latest`, `windows-latest`, `macos-latest`) × `{debug, release}` with Ninja presets + INV-08 check.
- Added `tools/check_inv08_golden.py` (5-format SHA-256 manifest, pure stdlib) and `.github/workflows/sanitizers.yml`.
- Updated `docs/technology-selection.md` (+ `zh-Hans`).
- No deviations.
