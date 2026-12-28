#!/usr/bin/env python3
"""Cross-repo unified verification entry point for tatum (T0-T3).

Delegates build and CTest execution to `tools/build.py` so both scripts share
the same environment sanitization, Ninja presets, and Visual Studio discovery
(INV-05, INV-08).

Tiers:
    T0 (--docs-only):  8 doc, mirror, test-doc, version, index, budget, and architecture gates
    T1 (--only REGEX): targeted CTest run matching REGEX
    T2 (--fast):       Debug build + CTest excluding the 5 heaviest suites
    T3 (default):      Full Debug + Release build & CTest (includes NASM/iced checks)

Examples:
    python tools/verify.py --docs-only
    python tools/verify.py --only test_lang_asm
    python tools/verify.py --fast
    python tools/verify.py
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

import env_config  # noqa: F401

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import build as _build  # noqa: E402


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Unified T0-T3 verification entry point for tatum."
    )
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument(
        "--docs-only",
        action="store_true",
        help="T0: run all 8 doc, mirror, index, context-budget, and architecture gates (no CMake).",
    )
    mode.add_argument(
        "--only",
        default="",
        metavar="REGEX",
        help="T1: run CTest entries matching REGEX.",
    )
    mode.add_argument(
        "--fast",
        action="store_true",
        help="T2: build and run CTest excluding the 5 heaviest suites.",
    )
    parser.add_argument(
        "-c",
        "--config",
        choices=("debug", "release", "both"),
        default="",
        help="Override configuration preset (default: debug for T1/T2, both for T3).",
    )
    parser.add_argument(
        "--no-build",
        action="store_true",
        help="Skip CMake configure/build and run tests directly.",
    )
    parser.add_argument(
        "-j",
        "--jobs",
        type=int,
        default=0,
        help="CMake build parallelism override.",
    )
    parser.add_argument(
        "--test-jobs",
        default="",
        help="CTest parallelism override.",
    )
    args = parser.parse_args(argv)

    build_argv: list[str] = []
    if args.docs_only:
        build_argv.append("--docs-only")
    elif args.only:
        cfg = args.config or "debug"
        build_argv.extend(["-c", cfg, "-R", args.only])
    elif args.fast:
        cfg = args.config or "debug"
        build_argv.extend(["-c", cfg, "--fast"])
    else:
        cfg = args.config or "both"
        build_argv.extend(["-c", cfg, "--test"])

    if args.no_build and not args.docs_only:
        build_argv.append("--no-build")
    if args.jobs > 0:
        build_argv.extend(["-j", str(args.jobs)])
    if args.test_jobs:
        build_argv.extend(["--test-jobs", str(args.test_jobs)])

    return _build.main(build_argv)


if __name__ == "__main__":
    raise SystemExit(main())
