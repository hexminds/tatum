#!/usr/bin/env python3

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""End-to-end check for the toolchain version identity (TC-532 / ADR-0312).

Every user-facing binary (tatum, tatum-dbg, tatum-link, tatum-ar, tatum-nm,
tatum-objdump, tatum-objcopy)
must print exactly one identity line `<tool> <X.Y.Z>[+g<rev12>][.dirty]` on
stdout for `--version` (and `-V` where supported), exit 0 with empty stderr,
and start `--help` with the same identity line. The declared version comes
from CMakeLists.txt and CHANGELOG.md at runtime (never hardcoded here).

Also covers `tools/version.py`: `--check`, `--print` equality with every
binary's identity, and `--header` write-only-if-changed plus macro alignment.

Uses only the Python 3 standard library (INV-05).
"""

import argparse
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "tools"

TOOLS_WITH_SHORT_V = ("tatum", "tatum-dbg")
ALL_TOOLS = (
    "tatum",
    "tatum-dbg",
    "tatum-link",
    "tatum-ar",
    "tatum-nm",
    "tatum-objdump",
    "tatum-objcopy",
)


def run(cmd, cwd=None):
    return subprocess.run(cmd, cwd=cwd or ROOT, capture_output=True, text=True)


def read_declared_versions():
    cmake_text = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    m = re.search(
        r"^\s*project\s*\(\s*tatum\s+VERSION\s+(\S+)\s+LANGUAGES\s+C\s*\)",
        cmake_text,
        re.M,
    )
    cmake_v = m.group(1) if m else "<missing>"
    changelog_v = "<missing>"
    for line in (ROOT / "CHANGELOG.md").read_text(encoding="utf-8").splitlines():
        cm = re.match(r"^##\s+\[([^\]]+)\]", line)
        if not cm:
            continue
        name = cm.group(1).strip()
        if name.lower() == "unreleased":
            continue
        changelog_v = name
        break
    return cmake_v, changelog_v


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    args = ap.parse_args()

    tatum = Path(args.tatum).resolve()
    bindir = tatum.parent
    suffix = tatum.suffix
    cmake_ver, changelog_ver = read_declared_versions()
    assert cmake_ver == changelog_ver, (
        f"declared versions disagree: CMakeLists={cmake_ver} CHANGELOG={changelog_ver}"
    )

    identity_lines = {}

    for tool in ALL_TOOLS:
        exe = bindir / f"{tool}{suffix}"
        assert exe.is_file(), f"missing tool binary: {exe}"
        ident_re = re.compile(
            rf"^{re.escape(tool)} (\d+\.\d+\.\d+)(\+g([0-9a-f]{{12}})(\.dirty)?)?$"
        )

        def probe(flag):
            p = run([str(exe), flag])
            lines = p.stdout.splitlines()
            ok = (
                p.returncode == 0
                and p.stderr == ""
                and len(lines) == 1
                and p.stdout.endswith("\n")
                and ident_re.match(lines[0]) is not None
                and ident_re.match(lines[0]).group(1) == cmake_ver
            )
            assert ok, (
                f"{tool} {flag}: rc={p.returncode} stdout={p.stdout!r} stderr={p.stderr!r}"
            )
            return lines[0]

        line_ver = probe("--version")
        identity_lines[tool] = line_ver
        if tool in TOOLS_WITH_SHORT_V:
            line_v = probe("-V")
            assert line_v == line_ver, f"{tool}: -V {line_v!r} != --version {line_ver!r}"

        if tool == "tatum":
            # tatum's CLI contract: -V/--version return immediately, later
            # invalid options are not parsed (existing golden_cli_version).
            for flag in ("-V", "--version"):
                p = run([str(exe), flag, "--bogus-option"])
                assert p.returncode == 0, (
                    f"{tool} {flag} must return immediately: rc={p.returncode}"
                )

        hp = run([str(exe), "--help"])
        hlines = hp.stdout.splitlines()
        assert hp.returncode == 0, f"{tool} --help: rc={hp.returncode}"
        assert hlines and hlines[0] == line_ver, (
            f"{tool} --help first line {hlines[:1]!r} != identity {line_ver!r}"
        )
        assert any(("usage:" in ln or "Usage:" in ln) for ln in hlines), (
            f"{tool} --help carries no usage line"
        )

    # tools/version.py --check
    check = run([sys.executable, str(TOOLS / "version.py"), "--check"])
    assert check.returncode == 0 and "OK version" in check.stdout and check.stderr == "", (
        f"version.py --check failed: rc={check.returncode} out={check.stdout!r} "
        f"err={check.stderr!r}"
    )

    # tools/version.py --print equals every tool identity
    pr = run([sys.executable, str(TOOLS / "version.py"), "--print"])
    print_line = pr.stdout.strip()
    assert pr.returncode == 0 and pr.stderr == "", f"version.py --print failed: {pr.stderr!r}"
    assert print_line.startswith("tatum "), f"unexpected --print line: {print_line!r}"
    identity = print_line[len("tatum ") :]
    for tool, line in identity_lines.items():
        assert line == f"{tool} {identity}", (
            f"identity mismatch for {tool}: {line!r} vs '{tool} {identity}'"
        )

    # tools/version.py --header: write-only-if-changed + macro alignment
    with tempfile.TemporaryDirectory() as tmp:
        header = Path(tmp) / "generated" / "tatum_version.h"
        cmd = [sys.executable, str(TOOLS / "version.py"), "--header", str(header)]
        r1 = run(cmd)
        assert r1.returncode == 0 and header.is_file(), f"--header failed: {r1.stderr!r}"
        content = header.read_text(encoding="utf-8")

        old_time = 1_000_000_000
        os.utime(header, (old_time, old_time))
        r2 = run(cmd)
        assert r2.returncode == 0
        assert header.stat().st_mtime == old_time, "unchanged header must not be rewritten"
        assert header.read_text(encoding="utf-8") == content

        header.write_text("stale\n", encoding="utf-8")
        r3 = run(cmd)
        assert r3.returncode == 0 and header.read_text(encoding="utf-8") == content, (
            "stale header must be rewritten"
        )

        m = re.match(
            r"^tatum (\d+\.\d+\.\d+)(\+g([0-9a-f]{12})(\.dirty)?)?$", print_line
        )
        assert m, f"unexpected identity: {print_line!r}"
        rev = m.group(3) or ""
        dirty = "1" if m.group(4) else "0"
        want = (
            f'#define TATUM_VERSION "{cmake_ver}"\n'
            f'#define TATUM_REVISION "{rev}"\n'
            f'#define TATUM_DIRTY "{dirty}"\n'
        )
        assert want in content, f"header macros mismatch:\n{content}"

    print("version_e2e: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
