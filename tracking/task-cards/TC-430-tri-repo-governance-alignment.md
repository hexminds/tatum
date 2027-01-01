---
id: TC-430
title: Align tri-repo governance tooling (verify.py, notify.py, tools/*.py gates)
level: L1
status: Done
created: 2026-12-26
owner: funnyddq
source: .ai/inbox/MATUM-TRI-REPO-GOVERNANCE-20261226.md
---

# TC-430: Align tri-repo governance tooling (`verify.py`, `notify.py`, `tools/*.py` gates)

## Goal

Process the cross-repo handoff `MATUM-TRI-REPO-GOVERNANCE-20261226.md` so `tatum` aligns with the shared three-repo (`tatum` / `matum` / `atalanta`) governance baseline: unified `tools/*.py` gate scripts, `tools/verify.py` (T0–T3), `tools/notify.py`, and a freshly rebuilt `build/release/bin/tatum.exe` including `BUG-064` (`6522c142`).

## Whitelist

- `tools/check_docs.py` (moved from `tests/check_docs.py`)
- `tools/doc_version.py` (moved from `tests/doc_version.py`)
- `tools/gen_test_docs.py` (moved from `tests/gen_test_docs.py`)
- `tools/verify.py` (new)
- `tools/notify.py` (new)
- `tools/build.py`
- `.githooks/pre-commit`
- `.github/workflows/docs-ci.yml`
- `tests/CMakeLists.txt`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-430-tri-repo-governance-alignment.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/SESSION-20261226-04.md`
- `.ai/sessions/INDEX.md`
- `.ai/inbox/MATUM-TRI-REPO-GOVERNANCE-20261226.md` (delete after verification)
- `../matum/.ai/inbox/2026-12-26-tatum-tri-repo-governance-receipt.md` (new receipt)

## Design Proposal

1. **Files & changes**:
   - Move `tests/{check_docs,doc_version,gen_test_docs}.py` to `tools/`; update callers in `.githooks/pre-commit`, `.github/workflows/docs-ci.yml`, `tests/CMakeLists.txt`, and `tools/build.py`.
   - Add `tools/verify.py` wrapping `tools/build.py` with the tri-repo contract: `--docs-only` (T0), `--only <regex>` (T1), `--fast` (T2), default full Debug+Release build & CTest (T3).
   - Add `tools/notify.py` (`--type done|attention|fail`, `--dry-run`, `--strict`), pure Python 3 stdlib matching `matum/tools/notify.py`.
2. **Approach**: keep `tools/build.py` as the build/CTest implementation engine and let `tools/verify.py` be a thin, uniform orchestration entry point (`INV-05`, `INV-08`).
3. **Compatibility & impact**: no C source, emitted bytes, `tatum` CLI contract, or test assertion change. Existing `tools/build.py` flags continue to work identically.
4. **Rejected alternative**: leaving `check_docs.py`/`doc_version.py`/`gen_test_docs.py` in `tests/` and adding wrapper shims — rejected because the tri-repo baseline standardizes gate scripts directly under `tools/`.
5. **Verification**: `python tools/verify.py --docs-only`, `python tools/verify.py --fast`, `python tools/verify.py` (rebuilding `debug` and `release` with `BUG-064`), `python tools/notify.py --type done --dry-run`.

## Actual Changes / Deviations

- Moved `tests/{check_docs,doc_version,gen_test_docs}.py` to `tools/`; updated `.githooks/pre-commit`, `.github/workflows/docs-ci.yml`, `tests/CMakeLists.txt`, `tools/build.py`, and `tests/gen_test_report.py` (`sys.path` to `tools/`).
- Added `tools/verify.py` (T0 `--docs-only`, T1 `--only <regex>`, T2 `--fast`, T3 default full Debug+Release) delegating to `tools/build.py`.
- Added `tools/notify.py` (`--type done|attention|fail`, `--dry-run`, `--strict`), Python 3 stdlib.
- Rebuilt both `build/debug/bin/tatum.exe` and `build/release/bin/tatum.exe` (includes `BUG-064` COFF64 long-name fix `6522c142`).
- Deleted processed inbox handoff `.ai/inbox/MATUM-TRI-REPO-GOVERNANCE-20261226.md` and wrote receipt to `matum/.ai/inbox/2026-12-26-tatum-tri-repo-governance-receipt.md`.
- **Verification**: `python tools/verify.py` Debug **329/329 (18.1s)**, Release **329/329 (20.3s)** (2 expected Windows skips); `python tools/verify.py --docs-only` 7/7 OK; `python tools/notify.py --type done --dry-run` rc=0.
- **Deviations**: `tests/gen_test_report.py` also needed `sys.path` updated to `tools/` (caught by `unit_python` during T3). Transient `LNK1104` on `build/release/bin/tatum.exe` cleared on immediate retry.
