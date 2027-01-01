#!/usr/bin/env python3

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""Verify architecture documentation stays synchronized with src/ and src/CMakeLists.txt.

Pure Python 3 standard library (INV-05). Checks:
1. Every src/**/*.c file is referenced in src/CMakeLists.txt (no orphan translation units).
2. Every src/**/*.c file (by filename or stem) is documented in docs/high-level-design.md.
3. Every add_executable() target in src/CMakeLists.txt is documented in docs/high-level-design.md
   and uses the unified flat ${CMAKE_BINARY_DIR}/bin output directory (TC-415).
4. docs/high-level-design.md does not regress to stale build/bin/<Config>/ paths.

Usage:
    python tools/check_arch_docs.py
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

import env_config  # noqa: F401

ROOT = Path(__file__).resolve().parent.parent
SRC_DIR = ROOT / "src"
CMAKE_FILE = SRC_DIR / "CMakeLists.txt"
HLD_FILE = ROOT / "docs" / "high-level-design.md"


def main() -> int:
    errors: list[str] = []

    cmake_text = CMAKE_FILE.read_text(encoding="utf-8")
    hld_text = HLD_FILE.read_text(encoding="utf-8")

    c_files = sorted(p.relative_to(SRC_DIR).as_posix() for p in SRC_DIR.rglob("*.c"))

    # 1. Every src/**/*.c must appear in src/CMakeLists.txt
    for rel in c_files:
        if rel not in cmake_text:
            errors.append(f"src/{rel} is not listed in src/CMakeLists.txt")

    # 2. Every src/**/*.c must be referenced by filename or stem in docs/high-level-design.md
    for rel in c_files:
        p = Path(rel)
        if p.name not in hld_text and p.stem not in hld_text:
            errors.append(f"src/{rel} is not documented in docs/high-level-design.md")

    # 3. Every executable in src/CMakeLists.txt must be documented in HLD and use flat bin/
    exes = re.findall(r"add_executable\(\s*([A-Za-z0-9_-]+)", cmake_text)
    for exe in exes:
        if exe not in hld_text:
            errors.append(f"executable '{exe}' from src/CMakeLists.txt is missing in HLD")
        prop_re = re.compile(
            rf"set_target_properties\(\s*{re.escape(exe)}\s+PROPERTIES[^)]*"
            r'RUNTIME_OUTPUT_DIRECTORY\s+"\$\{CMAKE_BINARY_DIR\}/bin"',
            re.S,
        )
        if not prop_re.search(cmake_text):
            errors.append(
                f"executable '{exe}' does not set RUNTIME_OUTPUT_DIRECTORY to ${{CMAKE_BINARY_DIR}}/bin"
            )

    # 4. Guard against stale output-dir regression
    if "build/bin/<Config>/" in hld_text:
        errors.append("docs/high-level-design.md still references stale 'build/bin/<Config>/'")

    if errors:
        for e in errors:
            print(f"FAIL: {e}", file=sys.stderr)
        print(f"check_arch_docs: FAIL ({len(errors)} issue(s))", file=sys.stderr)
        return 1

    print(
        f"check_arch_docs: OK ({len(c_files)} C files in CMake & HLD, "
        f"{len(exes)} executables verified)"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
