---
title: "Multi-platform CI matrix (Windows/macOS/Linux) and scheduled sanitizer jobs (L2)"
adr_id: ADR-0268
version: 0.1
status: Proposed
owner: funnyddq
last_reviewed: 2026-12-27
category: decision
source_of_truth: false
---

# ADR-0268 Multi-Platform CI Matrix (Windows / macOS / Linux) and Scheduled Sanitizer Jobs (L2)

- **Status**: Proposed (2026-12-27)
- **Date**: 2026-12-27
- **Scope**: GitHub Actions workflows (`.github/workflows/ci.yml`, optional `.github/workflows/sanitizers.yml`), `docs/testing.md`, `docs/operations.md`, `docs/technology-selection.md`.
- **Related**: INV-08 (identical emitted bytes across Windows / Linux / macOS), TC-415 (Ninja `CMakePresets.json`), TC-427 (NASM 3.02 pin), TC-437 (`TATUM_NASM_INSNS` CI wiring), ADR-0105 (fuzzing/sanitizers).

## 1. Background and problem

1. `INV-08` commits that identical source produces identical bytes on Windows, Linux, and macOS, yet `.github/workflows/ci.yml` currently runs `build-test` only on `ubuntu-latest` (using default Makefiles rather than the repo's Ninja `CMakePresets.json`). Windows relies on manual local runs, and macOS has zero recorded CI or local test runs.
2. Local ASan, UBSan, and libFuzzer build trees exist and pass manually (`docs/security-privacy.md` §2), but no CI job runs them, so ordinary merges receive no automated memory-safety regression coverage.

## 2. Decision (Proposed)

1. **Expand `ci.yml` `build-test` matrix to three OSes** (`ubuntu-latest`, `windows-latest`, `macos-latest`) × `{debug, release}` using `CMakePresets.json` (`Ninja`) or `python tools/build.py -c <preset> --test`, unifying CI with the local build contract (TC-415).
2. **Add an INV-08 cross-platform byte-identity check**: each OS job emits a small deterministic fixture bundle (flat binary, ELF64, COFF win64, Mach-O 64, OMF) and verifies SHA-256 hashes against a tracked manifest (or compares artifacts across matrix legs) so any host-dependent byte drift fails CI immediately.
3. **Add a scheduled + `workflow_dispatch` sanitizer/fuzz workflow** (e.g. weekly on `ubuntu-latest` with Clang): builds with `-fsanitize=address,undefined`, replays the checked-in `tests/fuzz/corpus/` and runs a short bounded libFuzzer smoke run (e.g. 60 seconds) without slowing down per-PR CI.

## 3. Alternatives and rejection reasons

- **Alternative A: Keep relying on private remote Linux hosts and manual local Windows runs**. Rejected because private hosts are unavailable to other contributors, macOS remains permanently untested, and CI cannot enforce INV-08 automatically.
- **Alternative B: Run ASan/UBSan/fuzz on every push/PR**. Rejected because sanitizer + fuzz runs increase CI latency and runner minutes disproportionately for routine doc/minor PRs; a scheduled + manual job gives steady regression coverage at low cost.

## 4. Negative consequences

- GitHub Actions runner minute consumption increases (Windows and macOS runners carry higher minute multipliers than Linux); keeping `paths:` filters on `ci.yml` and running sanitizers on a weekly schedule bounds the cost.
- Platform-specific skips (e.g. `elf32_e2e` / `macho64_e2e` on Windows, `link_pe64_e2e` on Linux/macOS) must remain explicitly audited so new skips do not hide regressions.

## 5. Review triggers

- Promote to `Accepted` when owner approves enabling Windows/macOS runners and weekly sanitizer jobs in GitHub Actions.
- Revisit if GitHub Actions runner quotas require narrowing the PR matrix to Release on Windows/macOS while keeping Debug+Release on Linux and nightly full matrices.
