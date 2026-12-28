---
title: Developer Environment Isolation and Diagnostics
doc_id: REF-DEV-ENV
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-28
category: process
source_of_truth: false
---

# Developer Environment Isolation and Diagnostics

> Explains how `tatum` prevents cross-machine environment drift after distribution (aligned with `matum`'s `env_config.py` / `.matum.local.example.json` / `doctor.py` architecture, using only the Python 3 standard library per `INV-05` and `INV-08`). Authoritative platform requirements and troubleshooting live in [`operations.md`](../operations.md).

## 1. Design Principle

Do **not** rely on every developer configuring their shell environment identically. Instead, centralize three responsibilities inside repository tools:

1. **Sanitize**: strip known poison variables (`http_proxy`, `https_proxy`, `PYTHONPATH`, `PYTHONHOME` — case-insensitive) and force `PYTHONIOENCODING=utf-8` inside `tools/env_config.py:sanitized_env()`.
2. **Discover deterministically**: resolve external tools through a single precedence chain rather than ad-hoc `os.environ.get(...)` calls.
3. **Diagnose read-only**: let any developer run `python tools/doctor.py` (or `python tools/build.py --doctor`) to verify required and optional dependencies with exact fix commands.

## 2. Three-Component Architecture

| Component | Purpose | Tracked in Git |
| --- | --- | --- |
| [`tools/env_config.py`](../../tools/env_config.py) | Shared `sanitized_env()`, `detect_duplicate_case_env()`, `detect_poison_env()`, `load_local_config()`, `vs_install_path()`, and `resolve_tool()` | Yes |
| [`.tatum.local.example.json`](../../.tatum.local.example.json) | Optional per-machine override template; developers copy it to `.tatum.local.json` | Example yes; `.tatum.local.json` ignored via `.gitignore` |
| [`tools/doctor.py`](../../tools/doctor.py) | Read-only environment check (`--json`, `--strict`), also callable via `python tools/build.py --doctor` | Yes |

### Tool Resolution Precedence

```text
1. Explicit CLI flag (when supported by caller)
2. Explicit environment variable (TATUM_CMAKE, TATUM_CTEST, TATUM_NINJA, TATUM_NASM, TATUM_NODE, CLANG_FORMAT, CC)
3. Repository-local .tatum.local.json (gitignored)
4. System PATH
5. Platform standard locations (e.g., Visual Studio install via vswhere.exe on Windows)
```

> **Note**: Unlike `matum/setup_env.ps1`, `tatum` does **not** need a separate `vcvars64.bat` + Windows Kits registry-scanner script. `tools/build.py` already loads MSVC + Windows SDK natively via `Launch-VsDevShell.ps1`, and `doctor.py` checks `cl` / Visual Studio on Windows before considering `PATH` `clang.exe` so `if(MSVC)` stays active.

## 3. Checks Performed by `tools/doctor.py`

| Check | Level | What it protects against |
| --- | --- | --- |
| `python` | Required (`FAIL`) | Missing or `< 3.10` interpreter; Windows Store `python3.exe` alias |
| `local_config` | Optional (`WARN`) | Invalid JSON in `.tatum.local.json` |
| `env_poison_vars` | Optional (`WARN`) | Proxy or `PYTHONPATH`/`PYTHONHOME` shims breaking CMake or `unit_python` |
| `env_duplicate_case` | Optional (`WARN`) | Case-colliding env keys (e.g. `HTTP_PROXY` + `http_proxy`) |
| `git_hooks` | Optional (`WARN`) | Local `core.hooksPath` not set to `.githooks` |
| `cmake` / `ctest` / `ninja` | Required (`FAIL`) | Cold terminal missing build tools from `PATH` |
| `c_compiler` | Required (`FAIL`) | Missing MSVC (Windows) or GCC/Clang (Linux/macOS) |
| `nasm` | Optional (`WARN`) | Version drift from `3.02` (`TC-427`: Ubuntu apt `3.01` fails 5 diff cases) |
| `iced_x86` | Optional (`WARN`) | Missing `iced-x86` causing `iced_check_8086` to `SKIP 77` |
| `node` | Optional (`WARN`) | Missing or `< 22` Node causing `lexer_dfa_diff` / `web_demo_smoke` to `SKIP 77` |
| `clang_format` | Optional (`WARN`) | Version drift from pinned `23.1.4` causing pre-commit vs. CI format diffs |

Exit codes: `0` when no `FAIL` (or no `WARN` under `--strict`), `1` otherwise.

## 4. Quick Onboarding Commands

```sh
python tools/doctor.py                  # inspect host environment
python tools/doctor.py --json           # machine-readable report
python tools/build.py --doctor          # same check via build entry
python tools/build.py -c both --test    # build Debug/Release + full CTest
```

If tools live in non-standard paths, copy `.tatum.local.example.json` to `.tatum.local.json` and fill in only the overrides you need.

## 5. Measured Baseline on Current Host (2026-12-26, Windows 11)

```text
tatum environment doctor
----------------------------------------------------------------
[OK  ] python             3.15.2
[OK  ] local_config       not set (optional; copy .tatum.local.example.json to .tatum.local.json)
[OK  ] env_poison_vars    clean
[OK  ] env_duplicate_case none
[OK  ] git_hooks          git version 2.56.1.windows.1 (PATH); core.hooksPath=.githooks
[OK  ] cmake              cmake version 4.3.1-msvc1 (fallback: VS 18 Enterprise)
[OK  ] ctest              ctest version 4.3.1-msvc1 (fallback: VS 18 Enterprise)
[OK  ] ninja              1.13.2 (fallback: VS 18 Enterprise)
[OK  ] c_compiler         MSVC via Launch-VsDevShell.ps1 (VS 18 Enterprise; auto-loaded by tools/build.py)
[OK  ] nasm               NASM version 3.02 compiled on Jun 28 2026 (PATH)
[OK  ] iced_x86           iced-x86 1.22.0
[OK  ] node               v26.13.1 (PATH)
[OK  ] clang_format       clang-format version 23.1.4 (PATH)
----------------------------------------------------------------
Summary: 13 OK, 0 WARN, 0 FAIL
```

## 6. Difference from `matum`

| Aspect | `matum` | `tatum` |
| --- | --- | --- |
| Env sanitization & resolver | `tools/env_config.py` | `tools/env_config.py` (same precedence pattern) |
| Local override file | `.matum.local.example.json` | `.tatum.local.example.json` |
| Doctor command | `python tools/doctor.py` | `python tools/doctor.py` / `python tools/build.py --doctor` |
| MSVC environment setup | Built into `tools/build.py` via `Launch-VsDevShell.ps1` | Built into `tools/build.py` via `Launch-VsDevShell.ps1` |
| Compiler/emulator checks | `matumc`, `tatum`, `bochs`, `MATUM_LIB_PATH` | `cmake`, `ctest`, `ninja`, `nasm` (3.02), `iced-x86`, `node` (>= 22), `clang-format` (23.1.4) |

## 7. Cross-Repo Upstream Probes and `.ai/inbox/` Naming

1. **Upstream fix -> downstream probe**: whenever `tatum` fixes an ABI, encoding, or CLI defect that previously blocked downstream repos (`matum` / `atalanta`), downstream `tools/doctor.py` keeps a fast (<1s) capability probe (e.g. COFF64 long-symbol offset probe) so stale binaries are caught immediately.
2. **Unified `.ai/inbox/` naming**: cross-repo handoffs and receipts across `tatum` / `matum` / `atalanta` use `YYYYMMDD-<from>-<topic>.md`, keep `.ai/inbox/.gitkeep`, and delete processed messages to preserve "empty inbox = no pending handoffs".
