#!/usr/bin/env python3
# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0
"""Verify two-line English SPDX copyright headers on tracked source files.

Uses only the Python 3 standard library (INV-05).
Third-party components and generated C/H files (INV-02) are explicitly excluded.

Usage:
    python tools/check_copyright.py
"""

from __future__ import annotations

from pathlib import Path
import subprocess
import sys

REPO_ROOT = Path(__file__).resolve().parent.parent

C_HEADER = (
    "/*\n"
    " * Copyright (c) 2026 Hexminds Technology Co., Ltd.\n"
    " * SPDX-License-Identifier: Apache-2.0\n"
    " */\n"
)

HASH_HEADER = (
    "# Copyright (c) 2026 Hexminds Technology Co., Ltd.\n"
    "# SPDX-License-Identifier: Apache-2.0\n"
)

C_SUFFIXES = (".c", ".h", ".cpp", ".hpp")
HASH_SUFFIXES = (".py", ".sh")
HASH_NAMES = ("CMakeLists.txt",)

# Third-party files whose upstream copyright/license headers must stay intact.
EXCLUDED_PREFIXES = (
    "tests/corpus/libjpeg-turbo-simd/",
)

EXCLUDED_EXACT = frozenset(
    {
        # Third-party (BSD-2-Clause, The NASM Authors)
        "src/nasm_use_pkgs.h",
        # Generated C/H files (INV-02: regenerate from source, do not hand-edit)
        "src/diag_codes_table.h",
        "src/lang_asm_reserved.h",
        "src/lang_cpu_tables.c",
        "src/lang_cpu_tables.h",
        "src/lang_insn_tables.c",
        "src/lang_insn_tables.h",
    }
)


def _tracked_files() -> list[str]:
    proc = subprocess.run(
        [
            "git",
            "ls-files",
            "*.c",
            "*.h",
            "*.cpp",
            "*.hpp",
            "*.py",
            "*.sh",
            "CMakeLists.txt",
            "**/CMakeLists.txt",
        ],
        cwd=str(REPO_ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=True,
    )
    return [line.strip().replace("\\", "/") for line in proc.stdout.splitlines() if line.strip()]


def _is_excluded(rel: str) -> bool:
    if rel in EXCLUDED_EXACT:
        return True
    return any(rel.startswith(prefix) for prefix in EXCLUDED_PREFIXES)


def _check_file(rel: str) -> str | None:
    path = REPO_ROOT / rel
    if not path.is_file():
        return None
    text = path.read_text(encoding="utf-8", errors="replace").replace("\r\n", "\n")

    if rel.endswith(C_SUFFIXES):
        if not text.startswith(C_HEADER):
            return f"{rel}: missing or invalid C/C++ SPDX header"
        return None

    name = Path(rel).name
    if rel.endswith(HASH_SUFFIXES) or name in HASH_NAMES:
        body = text
        if body.startswith("#!"):
            nl = body.find("\n")
            body = body[nl + 1 :] if nl != -1 else ""
        if not body.startswith(HASH_HEADER):
            return f"{rel}: missing or invalid SPDX header"
        return None

    return None


def main() -> int:
    files = _tracked_files()
    checked = 0
    errors: list[str] = []
    for rel in files:
        if _is_excluded(rel):
            continue
        checked += 1
        err = _check_file(rel)
        if err is not None:
            errors.append(err)

    if errors:
        for err in errors:
            print(f"ERROR: {err}", file=sys.stderr)
        print(
            f"check_copyright: {len(errors)} error(s) in {checked} checked file(s).",
            file=sys.stderr,
        )
        return 1

    print(f"check_copyright: OK ({checked} files checked, 0 errors).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
