---
card_id: TC-427
title: Pin NASM 3.02 in Linux CI to match the differential baseline
level: L1
status: Done
owner: funnyddq
created: 2026-12-25
related_adr: []
related_task: [TC-425]
related_inv: [INV-08]
---

# TC-427 Pin NASM 3.02 in Linux CI

## Goal

The `ci` workflow's `build-test` job installs and builds NASM 3.02 instead of
Ubuntu's packaged NASM 3.01. After this batch, every push to master runs the
five NASM differential CTest cases at the documented baseline and the Linux
Debug and Release runs pass 329/329 with zero failures.

## Basis

- Specification clause: `docs/testing.md` §1.1 and `docs/operations.md` §1.2 step
  3: differential cases are judged by NASM 3.02 behavior; distro packages with
  another version are replaced from `https://www.nasm.us`.
- Precedent: `.github/workflows/ci.yml` already pins the format baseline
  (`clang-format==23.1.4`) so the gate cannot turn falsely red (ADR-0235).
- Evidence: Linux CI run 51693966417 at 57fb359a failed `nasm_syntax_matrix`,
  `nasm_macro_matrix`, `nasm_corpus_syntax`, `win64_coff_struct` and
  `obj32_struct` in both configurations with `/usr/bin/nasm` (3.01); the same
  tree on the Ubuntu host passed 329/329 in Debug and Release with 3.02 built
  from the official tarball (session 20261225-09).

## Change Level and Rationale

L1 — build/CI environment configuration. No product source, CLI contract, test
case, EXPECT label or verification-matrix row changes; the documented baseline
is restored instead of relaxing the matrix.

## Design Proposal

1. **Change points and files**
   - `.github/workflows/ci.yml`: split the old `Install external checkers` step
     into `Install iced-x86` and `Install NASM 3.02`; the latter downloads
     `nasm-3.02.tar.xz` from the official release directory, verifies its
     SHA-256, configures/builds/installs it under `$RUNNER_TEMP/nasm-3.02`,
     appends its `bin` to `$GITHUB_PATH`, and prints `nasm -v`. The `Test` step
     prints `nasm -v` before running CTest.
   - `docs/operations.md` §1.2 step 3 records that the CI job builds the pinned
     3.02 tarball the same way.
   - Status, log, this card, session record and generated indexes.
2. **Approach**: pin both the version (3.02) and the tarball SHA-256
   (`87336eba53b4acfe917424ab5d500d2b0054d9f5148d35c2273ccf2cfb712f0d`) in the
   workflow, build from source in the job (no third-party action, no new
   runtime dependency), and keep the `iced-x86` installation unchanged.
3. **Compatibility and impact**: CI only. Local builds and tests are unchanged;
   the five differential cases run instead of being skipped or relabeled; the
   Linux suite then matches Windows (same 329 cases; the remaining four skips
   are `lexer_dfa_diff` without Node and three platform-only e2e cases).
4. **Rejected alternatives**: keeping apt's 3.01 and adding SKIP 77 or relaxing
   the EXPECT labels for the five cases (hides real differential signal and
   weakens criteria); installing the Fedora 3.02 rpm on Ubuntu (cross-distro
   package risk); a third-party setup action (extra external dependency).
5. **Verification**: push to master triggers `ci.yml`; `format-check` succeeds
   and both `build-test` jobs report `100% tests passed, 0 tests failed out of
   329`. The remote Ubuntu host at 57fb359a already passes 329/329 in Debug and
   Release with the same source-built 3.02.

## Files allowed to change

- `.github/workflows/ci.yml`
- `docs/operations.md`
- `.ai/task-cards/TC-427-ci-nasm-3-02.md`, `.ai/task-cards/TC-425-static-kex-linker.md`,
  `.ai/task-cards/INDEX.md`, `.ai/sessions/SESSION-20261225-09.md`,
  `.ai/sessions/INDEX.md`
- `docs/development-status.md`, `docs/development-log.md`

## Explicitly forbidden

- Editing files under `tests/` (EXPECT labels or skip lists), changing the
  verification matrix, or hand-editing generated artifacts.

## Test plan

- Red evidence already recorded: run 51693966417 (57fb359a) failed the five
  NASM cases on Linux with NASM 3.01 in both configurations.
- Green: the new master run after this change; `format-check` and both
  `build-test` jobs succeed; both log `NASM version 3.02`.
- Host cross-check: remote Ubuntu 26.04.1 / GCC 15.2.0 tree at 57fb359a with
  source-built 3.02 passed 329/329 in Debug and Release.

## Acceptance

- [x] Owner confirms this card (session 20261225-09).
- [x] Design proposal filled before editing.
- [x] Workflow edited; documentation gates and format check pass locally.
- [x] Pushed to master; the CI run on the new commit passes `format-check` and
  both `build-test` jobs.

## Actual changes and deviations

`.github/workflows/ci.yml` now builds NASM 3.02 from the pinned tarball in each
`build-test` job; `docs/operations.md` §1.2 notes the pin. No test or matrix
change. CI run 51697442781 at 6fdcf080 succeeded: `format-check` and both
`build-test` jobs passed; both logs show `NASM version 3.02` and `100% tests
passed out of 329` (4 skips: `nasm_unimplemented_gen` without NASM source,
`link_pe64_e2e`, `macho64_e2e`, `link_pe32_e2e`).
