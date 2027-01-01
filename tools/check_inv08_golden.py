#!/usr/bin/env python3

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""Verify INV-08 cross-platform byte-for-byte determinism across object formats.

Pure Python 3 standard library (INV-05). Assembles fixed fixtures across
bin, elf64, win64, macho64, and omf formats and asserts exact SHA-256 digests
so Windows, Linux, and macOS CI legs prove identical emitted bytes (ADR-0268).

Usage:
    python tools/check_inv08_golden.py [--tatum PATH]
    python tools/check_inv08_golden.py --print-hashes [--tatum PATH]
"""

from __future__ import annotations

import argparse
import hashlib
import subprocess
import sys
import tempfile
from pathlib import Path

import env_config  # noqa: F401

ROOT = Path(__file__).resolve().parent.parent

FIXTURES: list[tuple[str, list[str], str]] = [
    (
        "bin64",
        ["-f", "bin"],
        (
            "bits 64\n"
            "#const DELTA = 0x1234\n"
            "start:\n"
            "  mov rax, DELTA\n"
            "  add rax, rbx\n"
            "  vaddps ymm0, ymm1, ymm2\n"
            "  ret\n"
        ),
    ),
    (
        "elf64",
        ["-f", "elf64"],
        (
            "bits 64\n"
            "section .text\n"
            "global _start\n"
            "extern ext_fn\n"
            "_start:\n"
            "  lea rax, [rel msg]\n"
            "  call ext_fn\n"
            "  ret\n"
            "section .data\n"
            "msg: db \"tatum-inv08\", 0\n"
        ),
    ),
    (
        "win64",
        ["--syntax=masm", "-f", "win64"],
        (
            ".code\n"
            "PUBLIC main_fn\n"
            "main_fn PROC\n"
            "  mov rax, rcx\n"
            "  call rax\n"
            "  ret\n"
            "main_fn ENDP\n"
            "END\n"
        ),
    ),
    (
        "macho64",
        ["-f", "macho64"],
        (
            "bits 64\n"
            "section .text\n"
            "global _entry\n"
            "_entry:\n"
            "  xor eax, eax\n"
            "  inc rax\n"
            "  ret\n"
        ),
    ),
    (
        "omf16",
        ["-f", "omf"],
        (
            "bits 16\n"
            "section .text\n"
            "global entry16\n"
            "entry16:\n"
            "  mov ax, 0x1234\n"
            "  int 0x20\n"
        ),
    ),
    (
        # ADR-0278 D1: binary64 float constant expressions must produce the
        # same bytes on every host (llvm/clang, MSVC and Apple libm all agree
        # because the arithmetic uses stored doubles and integer bit widening).
        "float_expr",
        ["-f", "elf64"],
        (
            "bits 64\n"
            "#const PI = 1.5\n"
            "section .data\n"
            "f32: dd 2 * PI\n"
            "f32b: dd 1.0 / 3.0\n"
            "f64: dq 1.0 / 3.0\n"
            "f80: dt 1.5 * 2.0\n"
            "f128: do 1.5 * 2.0\n"
            "neg: dq -0.5 - 1.0\n"
        ),
    ),
]

# SHA-256 digests verified identically across Windows / Linux / macOS (INV-08).
GOLDEN_SHA256: dict[str, str] = {
    "bin64": "2cd8aa49b1414691abb5913be7447adb169ba3f079beb4e4b682677fd8ea4f15",
    "elf64": "86672ef1feff020d94060498364b57547836f29c6b03255a24099bb637963535",
    "win64": "92186eb47275be18ffa2c615c624ca0285c46c65b1414df7a4bb71921956ca3f",
    "macho64": "26d634d099a96a6d4427e7ce71ebe4b1bf36e1728772818200fcf153c5964bb3",
    "omf16": "f33a4ea539bb9035252c08e344cbd4299aa1d8f6012ec435f1a9e30ab56ee323",
    "float_expr": "1911e3e3773bff1d23498676918a8519ee96bc37a186e80bd2ae05e3edb23702",
}


def find_tatum() -> Path | None:
    ext = ".exe" if sys.platform == "win32" else ""
    for cfg in ("debug", "release"):
        cand = ROOT / "build" / cfg / "bin" / f"tatum{ext}"
        if cand.is_file():
            return cand
    return None


def compute_hashes(tatum_bin: Path) -> dict[str, str]:
    results: dict[str, str] = {}
    with tempfile.TemporaryDirectory(prefix="tatum-inv08-") as tmp:
        tmp_dir = Path(tmp)
        for name, flags, src in FIXTURES:
            in_path = tmp_dir / f"{name}.asm"
            out_path = tmp_dir / f"{name}.out"
            in_path.write_bytes((src).encode("utf-8"))
            cmd = [str(tatum_bin), "--no-config", *flags, "-o", str(out_path), str(in_path)]
            proc = subprocess.run(cmd, capture_output=True, text=True)
            if proc.returncode != 0:
                raise RuntimeError(
                    f"fixture {name} failed (rc={proc.returncode}): {proc.stderr.strip()}"
                )
            digest = hashlib.sha256(out_path.read_bytes()).hexdigest()
            results[name] = digest
    return results


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Verify INV-08 cross-platform byte determinism")
    parser.add_argument("--tatum", type=Path, default=None, help="Path to tatum executable")
    parser.add_argument(
        "--print-hashes", action="store_true", help="Print computed SHA-256 digests and exit 0"
    )
    args = parser.parse_args(argv)

    tatum_bin = args.tatum or find_tatum()
    if not tatum_bin or not tatum_bin.is_file():
        print("inv08: tatum binary not found (pass --tatum PATH)", file=sys.stderr)
        return 2

    actual = compute_hashes(tatum_bin)
    if args.print_hashes:
        for name, digest in actual.items():
            print(f'    "{name}": "{digest}",')
        return 0

    failed = 0
    for name, digest in actual.items():
        expected = GOLDEN_SHA256.get(name)
        if expected != digest:
            print(f"FAIL {name}: got {digest}, expected {expected}", file=sys.stderr)
            failed += 1
        else:
            print(f"OK   {name}: {digest[:16]}...")

    if failed:
        print(f"inv08: {failed}/{len(actual)} fixtures mismatched", file=sys.stderr)
        return 1
    print(f"inv08: OK ({len(actual)}/{len(actual)} fixtures byte-identical)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
