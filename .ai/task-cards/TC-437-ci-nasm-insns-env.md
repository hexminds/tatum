---
card_id: TC-437
title: Point TATUM_NASM_INSNS at CI NASM 3.02 source so nasm_unimplemented_gen does not skip
level: L1
status: Done
owner: funnyddq
created: 2026-12-27
related_fr: [FR-20]
related_adr: []
related_task: []
---

# TC-437 CI `TATUM_NASM_INSNS` Wiring for `nasm_unimplemented_gen`

## Objective
Fix the silent `SKIP 77` of CTest `nasm_unimplemented_gen` in GitHub Actions Linux CI by exporting `TATUM_NASM_INSNS` pointing at `x86/insns.dat` inside the SHA-256-pinned NASM 3.02 source tree that `ci.yml` already downloads and builds.

## Basis
- `tests/CMakeLists.txt:60-64` registers `gen_nasm_unimplemented.py --check` with `SKIP_RETURN_CODE 77`.
- `tools/gen_nasm_unimplemented.py:158` defaults `--nasm-insns` to `os.environ.get("TATUM_NASM_INSNS", ~/github/netwide-assembler/nasm/x86/insns.dat)`. CI extracts `nasm-3.02.tar.xz` into `$GITHUB_WORKSPACE/nasm-3.02/`, so without `TATUM_NASM_INSNS` the path does not exist and the check silently skips.
- `docs/adr/README.md` §1 skip-semantics policy: the rule "missing external NASM source → SKIP 77" is unchanged; CI simply supplies the file it already downloads so the check actually runs.

## Design Proposal (5 Elements)
1. **Change points and files**:
   - `.github/workflows/ci.yml`: add job-level `env: TATUM_NASM_INSNS: ${{ github.workspace }}/nasm-3.02/x86/insns.dat` on `build-test` (only consumed by `gen_nasm_unimplemented.py`).
   - `docs/operations.md` §1.2 item 3 (`nasm_unimplemented_gen` paragraph): note that CI sets `TATUM_NASM_INSNS` to the tarball's `x86/insns.dat` so `nasm_unimplemented_gen` runs (not skips) in Linux CI, and document `TATUM_NASM_INSNS` env var alongside `--nasm-insns`. Bump `operations.md` once.
2. **Approach**: use the official NASM 3.02 release tarball's own `x86/insns.dat` (exact version match with the built `nasm` 3.02 binary, avoiding git-repo vs release-tarball `insns.dat` differences).
3. **Compatibility and impact**: CI-only environment variable and doc wording; local default lookup and SKIP 77 semantics when the file is absent are unchanged. No product code, CLI or local verification matrix change.
4. **Rejected alternatives**: (a) changing `tests/CMakeLists.txt` to hardcode `--nasm-insns` to a workspace path — rejected because local CMake builds would then hardcode a nonexistent path and still skip, and CMakeLists changes trigger test-registry doc churn; (b) removing SKIP 77 semantics — rejected as a gate-policy L2 change not needed here.
5. **Verification method**: verified locally that NASM 3.02 release tarball SHA-256 is `87336eba53b4acfe917424ab5d500d2b0054d9f5148d35c2273ccf2cfb712f0d` (matches `ci.yml`) and `python tools/gen_nasm_unimplemented.py --check --nasm-insns <tarball>/x86/insns.dat` returns `OK (459 missing)` rc=0; additionally run CTest `nasm_unimplemented_gen` with `TATUM_NASM_INSNS` set to the extracted `temp/nasm-src/nasm-3.02/x86/insns.dat` and assert `ctest` reports **Passed (not Skipped)**.

## Allowed Files (Whitelist)
- `.github/workflows/ci.yml`
- `docs/operations.md`

## Test Plan
- Negative control: run `ctest -R '^nasm_unimplemented_gen$'` without `TATUM_NASM_INSNS` in clean temp HOME or verify script exit 77 when pointing `TATUM_NASM_INSNS` to nonexistent path (expect `***Skipped`).
- Positive control: run same CTest case with `TATUM_NASM_INSNS=<extracted 3.02 tarball insns.dat>` -> expect Passed (exit 0, no skip).

## Acceptance
- [x] CTest `nasm_unimplemented_gen` passes (not skipped) with `TATUM_NASM_INSNS` pointing to extracted NASM 3.02 tarball `insns.dat`
- [x] CTest `nasm_unimplemented_gen` still skips 77 when `TATUM_NASM_INSNS` points to missing path (SKIP semantics unchanged)
- [x] `.github/workflows/ci.yml` updated cleanly and `python tools/verify.py --docs-only` passes

## Actual Changes / Deviations
- Added `env: TATUM_NASM_INSNS: ${{ github.workspace }}/nasm-3.02/x86/insns.dat` to `.github/workflows/ci.yml` `build-test` job and documented `TATUM_NASM_INSNS` in `docs/operations.md` §1.2.
- Verified negative control (`***Skipped` with nonexistent path) and positive control (`Passed` 0.05s against `temp/nasm-src/nasm-3.02/x86/insns.dat`).
- No deviations.
