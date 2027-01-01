#!/usr/bin/env python3

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""Read-only environment diagnostics for tatum (`python tools/doctor.py`).

Uses only the Python 3 standard library (INV-05, INV-08). Checks required and
optional developer tools, flags known environment hazards (proxy/PYTHONPATH
poison variables, duplicate-case env keys, NASM 3.01 vs 3.02 baseline drift,
clang-format version drift, missing git hooks), and prints exact remediation
commands.

Examples:
    python tools/doctor.py
    python tools/doctor.py --json
    python tools/doctor.py --strict
"""

from __future__ import annotations

import argparse
import json
import os
import platform
import re
import subprocess
import sys
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import env_config as ec  # noqa: E402

REQUIRED_NASM_VER = "3.02"
PINNED_CLANG_FORMAT_VER = "23.1.4"
MIN_NODE_MAJOR = 22
MIN_PYTHON = (3, 10)


def _run_first_line(
    cmd: list[str], env: dict[str, str] | None = None
) -> tuple[int, str]:
    try:
        proc = subprocess.run(
            cmd,
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            env=env,
            stdin=subprocess.DEVNULL,
            timeout=10,
            check=False,
        )
        lines = ((proc.stdout or "") + "\n" + (proc.stderr or "")).strip().splitlines()
        return proc.returncode, (lines[0].strip() if lines else "")
    except Exception as exc:
        return -1, str(exc)


def _extract_version(text: str) -> str:
    m = re.search(r"(\d+\.\d+(?:\.\d+)?)", text)
    return m.group(1) if m else ""


def collect_checks(repo_root: Path = ec.REPO_ROOT) -> list[dict]:
    checks: list[dict] = []

    def add(
        name: str, status: str, required: bool, detail: str, fix: str = ""
    ) -> None:
        checks.append(
            {
                "name": name,
                "status": status,  # OK | WARN | FAIL
                "required": required,
                "detail": detail,
                "fix": fix,
            }
        )

    # 1. Python
    py_ver = platform.python_version()
    py_ok = sys.version_info >= MIN_PYTHON
    add(
        "python",
        "OK" if py_ok else "FAIL",
        True,
        f"{py_ver} ({sys.executable})",
        "" if py_ok else f"Install Python {MIN_PYTHON[0]}.{MIN_PYTHON[1]}+",
    )

    # 2. Optional local config (.tatum.local.json)
    local_cfg, cfg_err = ec.load_local_config(repo_root)
    if cfg_err:
        add(
            "local_config",
            "WARN",
            False,
            cfg_err,
            f"Fix JSON syntax in {ec.LOCAL_CONFIG_NAME}",
        )
    elif local_cfg:
        add("local_config", "OK", False, f"{ec.LOCAL_CONFIG_NAME} loaded")
    else:
        add(
            "local_config",
            "OK",
            False,
            f"not set (optional; copy .tatum.local.example.json to {ec.LOCAL_CONFIG_NAME})",
        )

    # 3. Environment hazards (poison vars & duplicate-case keys)
    poison = ec.detect_poison_env()
    if poison:
        add(
            "env_poison_vars",
            "WARN",
            False,
            f"present in shell: {', '.join(poison)} (tools/build.py auto-clears them)",
            "Unset proxy/PYTHONPATH vars or always run via `python tools/build.py`",
        )
    else:
        add("env_poison_vars", "OK", False, "clean")

    dup_keys = ec.detect_duplicate_case_env()
    if dup_keys:
        desc = "; ".join("/".join(group) for group in dup_keys)
        add(
            "env_duplicate_case",
            "WARN",
            False,
            f"case-colliding keys: {desc}",
            "Remove duplicate-case env vars in your shell/profile",
        )
    else:
        add("env_duplicate_case", "OK", False, "none")

    clean_env = ec.sanitized_env()

    # 4. Git and core.hooksPath
    git_bin, git_src = ec.resolve_tool("git", "", ("git",), local_cfg=local_cfg, env=clean_env)
    if not git_bin:
        add("git", "WARN", False, "not found", "Install Git")
    else:
        rc, ver = _run_first_line([git_bin, "--version"], env=clean_env)
        hooks_rc, hooks_val = _run_first_line(
            [git_bin, "-C", str(repo_root), "config", "--local", "--get", "core.hooksPath"],
            env=clean_env,
        )
        if hooks_rc == 0 and hooks_val == ".githooks":
            add("git_hooks", "OK", False, f"{ver} ({git_src}); core.hooksPath=.githooks")
        else:
            add(
                "git_hooks",
                "WARN",
                False,
                f"{ver}; core.hooksPath={hooks_val or '<unset>'}",
                "Run `python tools/setup_hooks.py`",
            )

    # 5. Core build tools (cmake, ctest, ninja)
    for key, env_var, exe, fix in (
        ("cmake", "TATUM_CMAKE", "cmake", "Install CMake >= 3.21 or VS C++ CMake tools"),
        ("ctest", "TATUM_CTEST", "ctest", "Install CMake >= 3.21 (bundles ctest)"),
        ("ninja", "TATUM_NINJA", "ninja", "Install ninja-build / brew install ninja / VS C++ CMake tools"),
    ):
        path, src = ec.resolve_tool(
            key,
            env_var,
            (exe,),
            ec.vs_tool_candidates(exe),
            local_cfg=local_cfg,
            env=clean_env,
        )
        if not path:
            add(key, "FAIL", True, f"not found ({src})", fix)
        else:
            rc, ver = _run_first_line([path, "--version"], env=clean_env)
            add(key, "OK" if rc == 0 else "WARN", True, f"{ver} ({src}: {path})")

    # 6. C compiler (on Windows tools/build.py prefers MSVC via Launch-VsDevShell.ps1
    #    over clang on PATH so `if(MSVC)` branches stay active)
    if sys.platform == "win32":
        cl_path, cl_src = ec.resolve_tool("cc", "CC", ("cl",), local_cfg=local_cfg, env=clean_env)
        vs_root = ec.vs_install_path()
        if cl_path:
            add("c_compiler", "OK", True, f"{cl_path} ({cl_src})")
        elif vs_root is not None:
            add(
                "c_compiler",
                "OK",
                True,
                f"MSVC via Launch-VsDevShell.ps1 ({vs_root}; auto-loaded by tools/build.py)",
            )
        else:
            add(
                "c_compiler",
                "FAIL",
                True,
                "not found (MSVC)",
                "Install Visual Studio 2019+ with 'Desktop development with C++'",
            )
    else:
        cc_path, cc_src = ec.resolve_tool(
            "cc", "CC", ("gcc", "clang"), local_cfg=local_cfg, env=clean_env
        )
        if cc_path:
            add("c_compiler", "OK", True, f"{cc_path} ({cc_src})")
        else:
            add(
                "c_compiler",
                "FAIL",
                True,
                "not found (gcc/clang)",
                "Install GCC 9+ or Clang 10+",
            )

    # 7. Optional NASM (3.02 baseline; TC-427 proved 3.01 fails 5 diff cases)
    nasm_path, nasm_src = ec.resolve_tool(
        "nasm", "TATUM_NASM", ("nasm",), local_cfg=local_cfg, env=clean_env
    )
    if not nasm_path:
        add(
            "nasm",
            "WARN",
            False,
            "not found (differential cases will SKIP 77)",
            f"Install NASM {REQUIRED_NASM_VER} (see docs/operations.md §1)",
        )
    else:
        _, out = _run_first_line([nasm_path, "-v"], env=clean_env)
        ver = _extract_version(out)
        if ver == REQUIRED_NASM_VER:
            add("nasm", "OK", False, f"{out} ({nasm_src})")
        else:
            add(
                "nasm",
                "WARN",
                False,
                f"{out} (baseline is {REQUIRED_NASM_VER}; version drift can fail diff tests)",
                f"Install NASM {REQUIRED_NASM_VER} (see TC-427 / docs/operations.md §1.2)",
            )

    # 8. Optional iced-x86 (import must succeed, not just metadata presence)
    rc, iced_out = _run_first_line(
        [sys.executable, "-c",
         "import importlib.metadata as m, iced_x86; print(m.version('iced-x86'))"],
        env=clean_env,
    )
    if rc == 0 and iced_out:
        add("iced_x86", "OK", False, f"iced-x86 {iced_out}")
    else:
        add(
            "iced_x86",
            "WARN",
            False,
            "not importable (iced_check_8086 will SKIP 77)",
            "Install via `python -m pip install --user iced-x86==1.22.0`; "
            "on macOS x86_64, 1.22.0's universal2 wheel is arm64-only (BUG-090)",
        )

    # 9. Optional Node.js (>= 22 for web_demo_smoke)
    node_path, node_src = ec.resolve_tool(
        "node", "TATUM_NODE", ("node",), local_cfg=local_cfg, env=clean_env
    )
    if not node_path:
        add(
            "node",
            "WARN",
            False,
            "not found (lexer_dfa_diff and web_demo_smoke will SKIP 77)",
            f"Install Node.js >= {MIN_NODE_MAJOR}",
        )
    else:
        _, out = _run_first_line([node_path, "--version"], env=clean_env)
        ver = _extract_version(out)
        major = int(ver.split(".")[0]) if ver else 0
        if major >= MIN_NODE_MAJOR:
            add("node", "OK", False, f"{out} ({node_src})")
        else:
            add(
                "node",
                "WARN",
                False,
                f"{out} (web_demo_smoke expects >= {MIN_NODE_MAJOR})",
                f"Upgrade Node.js to >= {MIN_NODE_MAJOR}",
            )

    # 10. Optional clang-format (pinned 23.1.4)
    cf_path, cf_src = ec.resolve_tool(
        "clang_format",
        "CLANG_FORMAT",
        ("clang-format",),
        local_cfg=local_cfg,
        env=clean_env,
    )
    if not cf_path:
        add(
            "clang_format",
            "WARN",
            False,
            "not found (pre-commit blocks staged C/H edits without it)",
            f"Install via `python -m pip install clang-format=={PINNED_CLANG_FORMAT_VER}`",
        )
    else:
        _, out = _run_first_line([cf_path, "--version"], env=clean_env)
        ver = _extract_version(out)
        if ver == PINNED_CLANG_FORMAT_VER:
            add("clang_format", "OK", False, f"{out} ({cf_src})")
        else:
            add(
                "clang_format",
                "WARN",
                False,
                f"{out} (CI pins {PINNED_CLANG_FORMAT_VER}; drift causes format diffs)",
                f"Install pinned version: `python -m pip install clang-format=={PINNED_CLANG_FORMAT_VER}`",
            )

    return checks


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Diagnose tatum developer environment (read-only)."
    )
    parser.add_argument("--json", action="store_true", help="Emit machine-readable JSON.")
    parser.add_argument(
        "--strict",
        action="store_true",
        help="Exit non-zero on WARN as well as FAIL.",
    )
    args = parser.parse_args(argv)

    checks = collect_checks()
    fails = [c for c in checks if c["status"] == "FAIL"]
    warns = [c for c in checks if c["status"] == "WARN"]

    if args.json:
        print(
            json.dumps(
                {
                    "ok": not fails and (not args.strict or not warns),
                    "fail_count": len(fails),
                    "warn_count": len(warns),
                    "checks": checks,
                },
                indent=2,
                ensure_ascii=False,
            )
        )
    else:
        print("tatum environment doctor")
        print("-" * 64)
        for item in checks:
            tag = f"[{item['status']:4s}]"
            print(f"{tag} {item['name']:<18} {item['detail']}")
            if item["status"] != "OK" and item["fix"]:
                print(f"       fix: {item['fix']}")
        print("-" * 64)
        print(f"Summary: {len(checks) - len(fails) - len(warns)} OK, {len(warns)} WARN, {len(fails)} FAIL")

    if fails:
        return 1
    if args.strict and warns:
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
