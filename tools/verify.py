#!/usr/bin/env python3

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""Cross-repo unified verification entry point for tatum (T0-T3).

Delegates build and CTest execution to `tools/build.py` so both scripts share
the same environment sanitization, Ninja presets, and Visual Studio discovery
(INV-05, INV-08).

Tiers:
    T0 (--docs-only):  8 doc, mirror, test-doc, version, index, budget, and architecture gates
    T0+ (--gates-only): same 8 fast gates for post-Handoff closeout on mixed code+doc workspaces
    T1 (--only REGEX): targeted CTest run matching REGEX
    T2 (--fast):       Debug build + CTest excluding the 5 heaviest suites
    T3 (default):      8 doc gates + full Debug build & CTest (stamps .verify_stamp.json; pass -c both for Debug+Release)

Examples:
    python tools/verify.py --docs-only
    python tools/verify.py --gates-only
    python tools/verify.py --only test_lang_asm
    python tools/verify.py --fast
    python tools/verify.py
    python tools/verify.py --force
"""

from __future__ import annotations

import argparse
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import subprocess
import sys

import env_config  # noqa: F401

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import build as _build  # noqa: E402

REPO_ROOT = TOOLS_DIR.parent
STAMP_FILE = REPO_ROOT / ".verify_stamp.json"
TIER_RANK = {"t3": 1}


def _git_stdout(args: list[str]) -> str:
    p = subprocess.run(
        ["git", *args],
        cwd=str(REPO_ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=False,
    )
    return p.stdout or ""


def _is_doc_only_path(rel: str) -> bool:
    norm = rel.replace("\\", "/").removeprefix("./")
    return (
        norm == ".verify_stamp.json"
        or norm.startswith(".ai/")
        or norm.startswith("docs/site/")
        or norm.endswith(".md")
    )


def _compute_code_fingerprint(base_ref: str = "HEAD") -> tuple[str, str]:
    """Compute a deterministic SHA-256 over all non-doc workspace changes vs base_ref."""
    head = _git_stdout(["rev-parse", "HEAD"]).strip() or "UNKNOWN"
    h = hashlib.sha256()
    h.update(f"platform={sys.platform}\n".encode("utf-8"))

    changed: set[str] = set()
    for cmd in (["diff", "--name-only", base_ref], ["ls-files", "--others", "--exclude-standard"]):
        for line in _git_stdout(cmd).splitlines():
            s = line.strip()
            if s:
                changed.add(s)

    for rel in sorted(changed):
        if _is_doc_only_path(rel):
            continue
        p = REPO_ROOT / rel
        if p.is_file():
            fh = hashlib.sha256(p.read_bytes()).hexdigest()
            h.update(f"file:{rel}:{fh}\n".encode("utf-8"))
        else:
            h.update(f"deleted:{rel}\n".encode("utf-8"))

    return h.hexdigest(), head


def _stamp_is_valid(stamp: dict, requested_tier: str) -> tuple[bool, str]:
    if TIER_RANK.get(str(stamp.get("tier", "")), 0) < TIER_RANK[requested_tier]:
        return False, ""
    stamped_head = str(stamp.get("head", "")).strip()
    if not stamped_head or stamped_head == "UNKNOWN":
        return False, ""
    chk = subprocess.run(
        ["git", "cat-file", "-e", f"{stamped_head}^{{commit}}"],
        cwd=str(REPO_ROOT),
        capture_output=True,
        check=False,
    )
    if chk.returncode != 0:
        return False, ""
    fp_vs_stamped, _ = _compute_code_fingerprint(base_ref=stamped_head)
    return fp_vs_stamped == stamp.get("fingerprint"), fp_vs_stamped


def _load_stamp() -> dict | None:
    if not STAMP_FILE.is_file():
        return None
    try:
        data = json.loads(STAMP_FILE.read_text(encoding="utf-8"))
        if isinstance(data, dict) and data.get("version") == 1:
            return data
    except Exception:
        return None
    return None


def _check_clang_format() -> int:
    changed: set[str] = set()
    for cmd in (["diff", "--name-only", "HEAD"], ["ls-files", "--others", "--exclude-standard"]):
        for line in _git_stdout(cmd).splitlines():
            s = line.strip()
            if s:
                changed.add(s)
    c_changed = sorted(
        f
        for f in changed
        if (f.replace("\\", "/").startswith("src/") or f.replace("\\", "/").startswith("include/tatum/"))
        and f.endswith((".c", ".h"))
        and (REPO_ROOT / f).is_file()
    )
    if not c_changed:
        return 0
    print("\n=== C 源码格式检查 clang-format ===", flush=True)
    proc = subprocess.run(
        [sys.executable, str(TOOLS_DIR / "format.py"), "--check", *c_changed],
        cwd=str(REPO_ROOT),
        check=False,
    )
    return proc.returncode


def _save_stamp(tier: str, fingerprint: str, head: str) -> None:
    payload = {
        "version": 1,
        "tier": tier,
        "fingerprint": fingerprint,
        "head": head,
        "platform": sys.platform,
        "timestamp": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
    }
    STAMP_FILE.write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")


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
        "--gates-only",
        action="store_true",
        help="Run all 8 fast doc/mirror/index/budget/architecture gates only (for post-Handoff closeout).",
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
        help="Override configuration preset (default: debug; pass -c release or -c both for Release).",
    )
    parser.add_argument(
        "--force",
        action="store_true",
        help="Ignore .verify_stamp.json and force full build/CTest re-run.",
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

    if args.docs_only or args.gates_only:
        rc_gates = _build.main(["--docs-only"])
        if rc_gates != 0 or args.docs_only:
            return rc_gates
        return _check_clang_format()

    is_full_t3 = (not args.only) and (not args.fast) and (not args.no_build) and (args.config in ("", "debug", "both"))
    fp = ""
    head = ""
    if is_full_t3:
        rc_gates = _build.main(["--docs-only"])
        if rc_gates != 0:
            return rc_gates
        rc_fmt = _check_clang_format()
        if rc_fmt != 0:
            return rc_fmt
        fp, head = _compute_code_fingerprint()
        if not args.force:
            stamp = _load_stamp()
            if stamp is not None:
                ok_stamp, matched_fp = _stamp_is_valid(stamp, "t3")
                if ok_stamp:
                    print(
                        f"[SKIP] Code/test contents unchanged since last {stamp['tier']} pass "
                        f"({stamp.get('timestamp', 'unknown')}, sha256={matched_fp[:12]}); "
                        "reusing verification result (pass --force to re-run)."
                    )
                    return 0

    build_argv: list[str] = []
    if args.only:
        cfg = args.config or "debug"
        build_argv.extend(["-c", cfg, "-R", args.only])
    elif args.fast:
        cfg = args.config or "debug"
        build_argv.extend(["-c", cfg, "--fast"])
    else:
        cfg = args.config or "debug"
        build_argv.extend(["-c", cfg, "--test"])

    if args.no_build:
        build_argv.append("--no-build")
    if args.jobs > 0:
        build_argv.extend(["-j", str(args.jobs)])
    if args.test_jobs:
        build_argv.extend(["--test-jobs", str(args.test_jobs)])

    rc = _build.main(build_argv)
    if rc == 0 and is_full_t3 and fp:
        _save_stamp("t3", fp, head)
    return rc


if __name__ == "__main__":
    raise SystemExit(main())
