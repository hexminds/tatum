#!/usr/bin/env python3

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""Shared environment sanitization, local config, and tool discovery for tatum.

Uses only the Python 3 standard library (INV-05, INV-08).

Resolution precedence (deterministic across machines and shells):
    1. Explicit CLI argument (when provided by caller)
    2. Explicit environment variable (TATUM_CMAKE, TATUM_NASM, ...)
    3. Repository-local `.tatum.local.json` (gitignored; see `.tatum.local.example.json`)
    4. System PATH
    5. Platform standard locations (e.g., Visual Studio install via vswhere on Windows)
"""

from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent

# Single source of truth: docs/process/environment-reproducibility.md.
PYTHON_MIN = (3, 10)
if sys.version_info < PYTHON_MIN:
    print(
        f"[FATAL] Python {'.'.join(map(str, PYTHON_MIN))}+ required to run tatum tools; "
        f"current is {'.'.join(map(str, sys.version_info[:3]))} at {sys.executable}.",
        file=sys.stderr,
    )
    print(
        "Install a 3.10+ interpreter and ensure `python`/`python3` resolves to it: "
        "docs/process/environment-reproducibility.md.",
        file=sys.stderr,
    )
    sys.exit(1)

LOCAL_CONFIG_NAME = ".tatum.local.json"
VSWHERE = Path(
    r"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe"
)
POISON_VARS = (
    "http_proxy",
    "https_proxy",
    "HTTP_PROXY",
    "HTTPS_PROXY",
    "PYTHONPATH",
    "PYTHONHOME",
)
POISON_VARS_LOWER = frozenset(v.lower() for v in POISON_VARS)


def load_local_config(repo_root: Path = REPO_ROOT) -> tuple[dict, str | None]:
    """Load optional `.tatum.local.json`. Returns `(config_dict, error_message)`."""
    cfg_path = repo_root / LOCAL_CONFIG_NAME
    if not cfg_path.is_file():
        return {}, None
    try:
        data = json.loads(cfg_path.read_text(encoding="utf-8"))
        if not isinstance(data, dict):
            return {}, f"{LOCAL_CONFIG_NAME} must be a JSON object"
        return data, None
    except Exception as exc:
        return {}, f"failed to parse {LOCAL_CONFIG_NAME}: {exc}"


def detect_duplicate_case_env(env: dict[str, str] | None = None) -> list[list[str]]:
    """Detect environment variable names that differ only by letter case."""
    src = env if env is not None else os.environ
    buckets: dict[str, list[str]] = {}
    for key in src.keys():
        buckets.setdefault(key.lower(), []).append(key)
    return [sorted(keys) for keys in buckets.values() if len(keys) > 1]


def detect_poison_env(env: dict[str, str] | None = None) -> list[str]:
    """Return any known proxy/Python-shim variables currently present."""
    src = env if env is not None else os.environ
    return sorted(k for k in src.keys() if k.lower() in POISON_VARS_LOWER)


def sanitized_env(base_env: dict[str, str] | None = None) -> dict[str, str]:
    """Return a clean copy of the environment with known poison vars removed."""
    env = dict(base_env if base_env is not None else os.environ)
    for key in list(env.keys()):
        if key.lower() in POISON_VARS_LOWER:
            env.pop(key, None)
    env["PYTHONIOENCODING"] = "utf-8"
    return env


def get_path_key(env: dict[str, str]) -> str:
    if sys.platform == "win32":
        for key in env.keys():
            if key.lower() == "path":
                return key
    return "PATH"


def get_path(env: dict[str, str]) -> str:
    return env.get(get_path_key(env), "")


def set_path(env: dict[str, str], value: str) -> None:
    if sys.platform == "win32":
        for key in list(env.keys()):
            if key.lower() == "path" and key != "PATH":
                del env[key]
    env["PATH"] = value


def prepend_path(env: dict[str, str], directory: str) -> None:
    if not directory:
        return
    sep = os.pathsep
    parts = [p for p in get_path(env).split(sep) if p]
    norm = os.path.normcase(os.path.normpath(directory))
    if not any(os.path.normcase(os.path.normpath(p)) == norm for p in parts):
        parts.insert(0, directory)
    set_path(env, sep.join(parts))


def vs_install_path() -> Path | None:
    """Locate the latest Visual Studio installation via vswhere on Windows."""
    if sys.platform != "win32" or not VSWHERE.is_file():
        return None
    queries = (
        [
            str(VSWHERE),
            "-latest",
            "-products",
            "*",
            "-requires",
            "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
            "-property",
            "installationPath",
        ],
        [
            str(VSWHERE),
            "-latest",
            "-products",
            "*",
            "-property",
            "installationPath",
        ],
    )
    for cmd in queries:
        try:
            proc = subprocess.run(
                cmd,
                capture_output=True,
                text=True,
                stdin=subprocess.DEVNULL,
                check=False,
            )
        except OSError:
            continue
        out = proc.stdout.strip()
        if out:
            return Path(out.splitlines()[0].strip())
    return None


def vs_tool_candidates(name: str) -> list[Path]:
    """Return known Visual Studio bundled paths for cmake/ctest/ninja."""
    root = vs_install_path()
    if root is None:
        return []
    if name == "ninja":
        return [
            root
            / "Common7"
            / "IDE"
            / "CommonExtensions"
            / "Microsoft"
            / "CMake"
            / "Ninja"
            / "ninja.exe"
        ]
    return [
        root
        / "Common7"
        / "IDE"
        / "CommonExtensions"
        / "Microsoft"
        / "CMake"
        / "CMake"
        / "bin"
        / f"{name}.exe"
    ]


def resolve_tool(
    config_key: str,
    env_var: str,
    exe_names: tuple[str, ...],
    fallback_candidates: list[Path] | None = None,
    *,
    explicit: str = "",
    local_cfg: dict | None = None,
    env: dict[str, str] | None = None,
) -> tuple[str | None, str]:
    """Resolve an external tool path using the deterministic precedence order.

    Returns `(resolved_path_or_none, source_label)`.
    """
    src_env = env if env is not None else os.environ
    path_val = get_path(src_env)

    if explicit:
        p = Path(explicit)
        if p.is_file():
            return str(p.resolve()), "cli"
        found = shutil.which(explicit, path=path_val)
        if found:
            return found, "cli"
        return None, "cli (not found)"

    if env_var:
        ev = src_env.get(env_var, "").strip()
        if ev:
            p = Path(ev)
            if p.is_file():
                return str(p.resolve()), f"env:{env_var}"
            found = shutil.which(ev, path=path_val)
            if found:
                return found, f"env:{env_var}"
            return None, f"env:{env_var} (not found)"

    if local_cfg and config_key:
        val = str(local_cfg.get(config_key, "") or "").strip()
        if val:
            p = Path(val)
            if p.is_file():
                return str(p.resolve()), f"{LOCAL_CONFIG_NAME}:{config_key}"
            found = shutil.which(val, path=path_val)
            if found:
                return found, f"{LOCAL_CONFIG_NAME}:{config_key}"
            return None, f"{LOCAL_CONFIG_NAME}:{config_key} (not found)"

    for name in exe_names:
        found = shutil.which(name, path=path_val)
        if found:
            return found, "PATH"

    for cand in fallback_candidates or ():
        if cand.is_file():
            return str(cand), "fallback"

    return None, "missing"
