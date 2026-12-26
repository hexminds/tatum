---
id: TC-429
title: Unify developer environment sanitization, local config, and doctor.py
level: L1
status: Done
created: 2026-12-26
owner: funnyddq
source: user request (referring to matum tools/env_config.py, .matum.local.example.json, tools/doctor.py)
---

# TC-429: Unify developer environment sanitization, local config, and `doctor.py`

## Goal

Prevent cross-machine environment drift after distribution by adding `matum`-aligned Python 3 stdlib tooling: unified env sanitization/tool discovery (`tools/env_config.py`), optional per-machine override template (`.tatum.local.example.json`), read-only diagnostics (`tools/doctor.py`), `tools/build.py --doctor` integration, and a bilingual reference document recording the design and measured host output.

## Whitelist

- `.gitignore`
- `.tatum.local.example.json`
- `tools/env_config.py`
- `tools/doctor.py`
- `tools/build.py`
- `docs/reference/dev-environment.md`
- `docs/zh-Hans/reference/dev-environment.md`
- `docs/index.md`
- `docs/operations.md`
- `docs/process/dev-test-playbook.md`
- `docs/zh-Hans/process/dev-test-playbook.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-429-developer-env-doctor.md`
- `.ai/task-cards/INDEX.md`
- `.ai/sessions/SESSION-20261226-03.md`
- `.ai/sessions/INDEX.md`

## Design Proposal

1. **Files & changes**:
   - `.tatum.local.example.json` & `.gitignore`: add tracked template for optional per-machine tool overrides; ignore `.tatum.local.json`.
   - `tools/env_config.py`: single-source stdlib module providing `sanitized_env()`, `detect_duplicate_case_env()`, `load_local_config()`, `vs_install_path()`, and `resolve_tool()` (`CLI > ENV > .tatum.local.json > PATH > fallback`).
   - `tools/doctor.py`: read-only environment self-check (`--json`, `--strict`) verifying Python, local config, duplicate-case/poison env vars, `git` + `core.hooksPath`, `cmake`/`ctest`/`ninja`, C compiler, `nasm` (3.02 baseline), `iced-x86`, `node` (>= 22), and `clang-format` (23.1.4).
   - `tools/build.py`: reuse `env_config.py` instead of duplicated `PROXY_VARS`/`_clean_env`/`_vs_install_path` and add `--doctor`.
   - `docs/reference/dev-environment.md` & `docs/zh-Hans/reference/dev-environment.md`: record the architecture, precedence rules, remediation table, and measured `doctor.py` output on this machine; register in `docs/index.md` and link from `docs/operations.md` and `dev-test-playbook.md`.
2. **Approach**: pure Python 3 stdlib (`INV-05`, `INV-08`), zero side effects in `doctor.py`, reusing `env_config.py` in `build.py`.
3. **Compatibility & impact**: no C source, emitted bytes, CLI contract, or test assertion change. Existing `tools/build.py` flags remain identical.
4. **Rejected alternative**: copying `matum/setup_env.ps1` (`vcvars64.bat` + manual Windows Kits registry scanning) — unnecessary because `tools/build.py` already loads MSVC + SDK natively via `Launch-VsDevShell.ps1`.
5. **Verification**: `python tools/doctor.py`, `python tools/doctor.py --json`, `python tools/build.py --doctor`, `python tools/build.py --docs-only`, and `python tools/build.py --no-build -c release --fast`.

## Actual Changes / Deviations

- Added `.tatum.local.example.json` and ignored `.tatum.local.json` in `.gitignore`.
- Created `tools/env_config.py` (Python 3 stdlib: `sanitized_env`, `detect_duplicate_case_env`, `detect_poison_env`, `load_local_config`, `vs_install_path`, `resolve_tool`).
- Created `tools/doctor.py` (`--json`, `--strict`, 13 read-only checks; on Windows checks `cl`/VS before `PATH` `clang.exe` to match `tools/build.py`).
- Updated `tools/build.py` to reuse `env_config.py` and added `--doctor`.
- Added bilingual `docs/reference/dev-environment.md` & `docs/zh-Hans/reference/dev-environment.md` (0.1), registered in `docs/index.md` (0.75) and linked from `docs/operations.md` (0.62).
- **Verification**: `python tools/doctor.py` -> **13 OK, 0 WARN, 0 FAIL** (`rc=0`); `--json` valid; `python tools/build.py --doctor` -> OK; `python tools/build.py --no-build -c release --fast` -> **14.63s, 0 failed**.
- **Deviations**: none.
