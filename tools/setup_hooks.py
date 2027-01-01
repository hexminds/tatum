#!/usr/bin/env python3

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""Configure local git hooks for tatum (Windows / Linux / macOS).

Uses only the Python 3 standard library (INV-05). Intended for contributors who
commit documentation or scripts before running CMake, or who want to verify
hook readiness. CMake also performs the same non-destructive configuration
automatically at configure time (TC-412).
"""

from __future__ import annotations

import argparse
import os
import shutil
import stat
import subprocess
import sys
from pathlib import Path

import env_config  # noqa: F401

EXPECTED_HOOKS_PATH = ".githooks"


def run_git(repo: Path, *args: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        ["git", *args],
        cwd=str(repo),
        text=True,
        capture_output=True,
        check=False,
    )


def find_repo_root(start: Path) -> Path | None:
    res = run_git(start, "rev-parse", "--show-toplevel")
    if res.returncode != 0:
        return None
    out = res.stdout.strip()
    return Path(out) if out else None


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Configure local git core.hooksPath to .githooks and verify hook prerequisites."
    )
    parser.add_argument(
        "--check",
        action="store_true",
        help="Check whether core.hooksPath is set to .githooks without modifying git config.",
    )
    parser.add_argument(
        "--force",
        action="store_true",
        help="Overwrite an existing non-default core.hooksPath setting.",
    )
    parser.add_argument(
        "--repo",
        type=Path,
        default=None,
        help="Target repository directory (default: git top-level of current directory).",
    )
    args = parser.parse_args(argv)

    if shutil.which("git") is None:
        print("setup_hooks: git not found on PATH", file=sys.stderr)
        return 1

    start = args.repo.resolve() if args.repo is not None else Path.cwd()
    repo = find_repo_root(start)
    if repo is None:
        print(f"setup_hooks: not a git repository: {start}", file=sys.stderr)
        return 1

    hook_file = repo / EXPECTED_HOOKS_PATH / "pre-commit"
    if not hook_file.is_file():
        print(f"setup_hooks: missing hook file: {hook_file}", file=sys.stderr)
        return 1

    cur = run_git(repo, "config", "--local", "--get", "core.hooksPath")
    current_val = cur.stdout.strip() if cur.returncode == 0 else ""

    if args.check:
        if current_val == EXPECTED_HOOKS_PATH:
            print(f"ok: core.hooksPath = {current_val}")
            return 0
        print(
            f"mismatch: core.hooksPath = {current_val!r} (expected {EXPECTED_HOOKS_PATH!r})",
            file=sys.stderr,
        )
        return 1

    if current_val == EXPECTED_HOOKS_PATH:
        print(f"ok: core.hooksPath is already '{EXPECTED_HOOKS_PATH}'")
    elif current_val == "" or args.force:
        res = run_git(repo, "config", "--local", "core.hooksPath", EXPECTED_HOOKS_PATH)
        if res.returncode != 0:
            print(f"setup_hooks: git config failed: {res.stderr.strip()}", file=sys.stderr)
            return 1
        if current_val and args.force:
            print(
                f"ok: updated core.hooksPath from '{current_val}' to '{EXPECTED_HOOKS_PATH}'"
            )
        else:
            print(f"ok: configured core.hooksPath = '{EXPECTED_HOOKS_PATH}'")
    else:
        print(
            f"warning: core.hooksPath is already set to '{current_val}'; "
            f"leaving unchanged (pass --force to set '{EXPECTED_HOOKS_PATH}')",
            file=sys.stderr,
        )
        return 2

    # Ensure executable bit on POSIX systems (no-op on Windows).
    if os.name != "nt":
        mode = hook_file.stat().st_mode
        if (mode & stat.S_IXUSR) == 0:
            hook_file.chmod(mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)
            print(f"ok: added executable bit to {hook_file}")

    # Advisory tool readiness check.
    clang_fmt = shutil.which("clang-format")
    if clang_fmt:
        print(f"info: clang-format found at {clang_fmt}")
    else:
        print(
            "info: clang-format not found on PATH "
            "(only required when committing staged C/H files)"
        )

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
