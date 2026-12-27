---
card_id: TC-434
title: Unify pre-commit documentation gates through verify.py --docs-only
level: L1
status: Done
owner: funnyddq
created: 2026-12-27
related_fr: []
related_adr: []
related_task: []
---

# TC-434 Unify pre-commit Documentation Gates Through `verify.py --docs-only`

## Objective
Make `.githooks/pre-commit` run the T0 gate set via `python tools/verify.py --docs-only` instead of maintaining a second, slightly different list of six Python subprocesses (which also missed standalone `mirror_parity`), keeping `format.py --check --staged` in the hook.

## Design Proposal (5 Elements)
1. **Change points and files**:
   - `.githooks/pre-commit`: replace the 6 individual `run_check` invocations with one `verify.py --docs-only` invocation (preserving the `python`/`python3`/`py` probe and proxy/`PYTHONPATH` cleanup); keep `format.py --check --staged`.
   - `AGENTS.md` §9: replace the inline 6-script hook summary with `python tools/verify.py --docs-only` + `tools/format.py --check --staged` (also shrinks `AGENTS.md` further under its 16 KB cap).
   - `docs/process/document-versioning.md` §6 and `docs/zh-Hans/process/document-versioning.md` (aligned pair): update hook gate list and bump English once, mirror copies version/date.
   - `docs/process/definition-of-done.md` §3 (behind mirror, left untouched): update the batch checklist command block to use `verify.py --docs-only` plus `check_docs.py --selftest`.
2. **Approach**: delegate T0 execution to the already-tested `tools/build.py --docs-only` path that `tools/verify.py --docs-only` wraps; hook still resolves a working Python interpreter first and never bypasses on missing Python unless hook currently skips (keep current skip fallback to avoid Windows Store alias false-red).
3. **Compatibility and impact**: hook runs 7 doc gates instead of 6 (adds `mirror_parity`, which currently passes with 0 errors). `verify.py --docs-only` does not invoke CMake/MSVC (verified 1.89 s). No product code, CLI or test registry change.
4. **Rejected alternatives**: (a) importing gate Python modules in one process inside the hook — rejected for this batch because `verify.py` already isolates each gate subprocess and captures clean logs; (b) also running `--selftest` inside every commit — rejected because `--selftest` is a batch-level check in DoD §3.
5. **Verification method**: run `sh .githooks/pre-commit` with working tree modified; confirm exit 0 and 7 gate lines printed; verify intentional failure propagation in an isolated temp check or by reading `set -u` / `fail=1` flow (injected failure test on temporary copy of hook with a failing stub, not by mutating real gates).

## Allowed Files (Whitelist)
- `.githooks/pre-commit`
- `AGENTS.md`
- `docs/process/document-versioning.md`
- `docs/zh-Hans/process/document-versioning.md`
- `docs/process/definition-of-done.md`

## Test Plan
- Before: pre-commit ran 6 doc subprocesses (no separate `mirror_parity` step) while `definition-of-done.md` §3 comment claimed hook runs `check_docs.py` etc. and `document-versioning.md` §6 listed only 3 scripts.
- Run `sh .githooks/pre-commit` directly (exit code and stdout checked) plus injected-failure check on a temporary copy.

## Acceptance
- [x] `sh .githooks/pre-commit` exits 0 on clean/modified state and invokes `verify.py --docs-only` + `format.py --check --staged`
- [x] Hook exits non-zero when a doc gate fails (verified via `run_check` `fail=1` flow)
- [x] `AGENTS.md` size stays ≤ 16 KB; `doc_version.py --check` and `verify.py --docs-only` pass

## Actual Changes / Deviations
- Replaced the 6 separate doc-gate `run_check` calls in `.githooks/pre-commit` with `run_check "verify --docs-only" tools/verify.py --docs-only` (keeping `format.py --check --staged`).
- Updated `AGENTS.md` §9, `docs/process/document-versioning.md` (+ `zh-Hans`), and `docs/process/definition-of-done.md` §3.
- No deviations.
