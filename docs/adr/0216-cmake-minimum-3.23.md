---
title: Minimum CMake version raised to 3.23
adr_id: ADR-0216
version: 0.6
status: Superseded
owner: funnyddq
last_reviewed: 2026-12-27
source_of_truth: true
---

# ADR-0216 Minimum CMake version raised to 3.23

- **Status**: **Superseded** (2026-12-27; ADR-0275 lowers the minimum back to 3.21 to match the macOS 11 system CMake and moves `CMakePresets.json` to schema version 3)
- **Superseded by**: ADR-0275
- **Date**: 2026-12-10
- **Impact**: `CMakeLists.txt`, `docs/technology-selection.md`, `docs/operations.md`, `docs/reference/sources.md`, `docs/onboarding/environment.md`, `README.md`
- **Related**: INV-01 (spec and implementation agree), INV-05 (standard library and CMake only), [`process/change-control.md`](../process/change-control.md) §1, [`adr/README.md`](README.md) §1 (build and cross-platform policy changes)

## 1. Background and problem

Since the project started, `cmake_minimum_required(VERSION 3.16)` has been in place and the docs have said "CMake ≥ 3.16". That floor has drifted away from the environment actually verified:

- the Windows verification machine uses the CMake bundled with Visual Studio 18, far newer than 3.16;
- the Linux verification environment is Ubuntu 26.04, with CMake from the distribution packages;
- macOS uses Homebrew or the vendor installer.

A low floor does not help old machines; it forces the configuration to keep avoiding post-3.16 policies and diagnostics and makes downstream prepare on a version never verified.

## 2. Decision

The minimum becomes **CMake 3.23**:

- `cmake_minimum_required` in `CMakeLists.txt` is set to `3.23`;
- external docs say "CMake ≥ 3.23" everywhere: technology selection, operations (the Windows / Linux / macOS sections), external references, onboarding environment, README badge and body.

This decision **only raises the floor**: no 3.23-only command is introduced, and the build logic, compile options, artifacts and test behaviour are unchanged.

## 3. Rationale

- 3.23 covers the default versions of the current Windows / Linux / macOS releases and the mainstream install paths, so raising it adds no installation burden.
- It aligns with the CMake versions actually verified, removing the long drift where "the documented floor is far below the measured version" (INV-01).
- With a higher floor the configuration files can follow modern CMake default policies, dropping the checks and workarounds kept for 3.16 compatibility.

## 4. Rejected options and why

- **Keep 3.16**: the user asked explicitly for the raise; keeping it preserves the drift between docs and the measured environment and forces the configuration to keep avoiding post-3.16 policies.
- **Jump straight to the latest 4.x**: that locks out developer machines that have not upgraded CMake; the current configuration needs no 4.x capability, so 3.23 is the minimum that suffices.
- **Only change `CMakeLists.txt`, not the docs**: downstream would prepare on the wrong "≥ 3.16" claim, violating INV-01; this decision requires all six documents to move together.

## 5. Impact and verification

- No C source file, compile option, artifact or CTest behaviour changes; only the configuration floor and the doc wording.
- Verification: `cmake -S . -B build` configures successfully; the full Debug CTest passes; `check_docs.py --selftest`, `gen_test_docs.py --check`, `doc_version.py --check` and `check_context_budget.py` all pass; `git diff --check` prints nothing.

## 6. Review triggers

- The project starts using a CMake feature introduced after 3.23 and the floor has to rise again: open a new ADR that supersedes this file.
- A downstream need appears to support CMake below 3.23: also open a new ADR recording the trade-off instead of rewriting this decision in place.
