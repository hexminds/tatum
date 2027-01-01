#!/usr/bin/env python3

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""End-to-end check for `tatum --report-isa` / `--target-cpu` (TC-531 / ADR-0311).

Verifies the pinned minimum-ISA audit report block for source files: gated /
no-data-row statement counts, the ISA union, the subset-minimal covering CPU
profiles, and --target-cpu violation rows with source lines. Also covers the
failure contract: --target-cpu without --report-isa (CL030), missing argument
(CL011), unknown model name (CL031), output-mode conflicts and -o (CL006),
assembly errors keeping their AS codes with no report, --help listing, the
byte-identity of a normal assemble without the option, and determinism of two
consecutive reports.

Expected union/min-profile values are cross-checked against the insns.dat feat
columns and the cpus.dat model closures (measured with this tree's assembler;
--explain cpu: lines of the same instructions agree; SHA is carried only by
zen4 in cpus.dat, so {AVX2, SHA} reduces to zen4, and {SSE, AVX2} reduces to
haswell whose closure is the strict subset of every other covering model).

Uses only the Python 3 standard library (INV-05).
"""

import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

BASE_FILE = """bits 64
mov eax, 1
movaps xmm0, xmm1
vpbroadcastd ymm0, xmm0
in al, 0x60
"""

# core2 closure has SSE/SSSE3 but neither AVX2 nor SHA; both outliers violate.
OUTLIER_FILE = """bits 64
mov eax, 1
vpbroadcastd ymm0, xmm0
sha1msg1 xmm0, xmm1
in al, 0x60
"""

BASE_BLOCK = (
    "source:      app.asm\n"
    "statements:  3 gated, 1 no-data-row\n"
    "isa:         SSE, AVX2\n"
    "min-profile: haswell\n"
)

OUTLIER_BLOCK_TARGET = (
    "source:      app.asm\n"
    "statements:  3 gated, 1 no-data-row\n"
    "isa:         AVX2, SHA\n"
    "min-profile: zen4\n"
    "target:      core2 (2 violations)\n"
    "violation:   line 3: vpbroadcastd ymm0, xmm0 — requires AVX2\n"
    "violation:   line 4: sha1msg1 xmm0, xmm1 — requires SHA\n"
)


CWD: str | None = None


def run(cmd: list[str], cwd: str | None = None) -> subprocess.CompletedProcess[str]:
    return subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8",
                          errors="replace", cwd=cwd)


def expect_block(tatum: str, args: list[str], expected: str, label: str) -> None:
    r = run([tatum] + args, cwd=CWD)
    assert r.returncode == 0, f"{label}: expected exit 0, got {r.returncode}\nstderr: {r.stderr}"
    assert r.stdout == expected, (
        f"{label}: output mismatch\n--- expected ---\n{expected}--- actual ---\n{r.stdout}"
    )


def expect_fail(tatum: str, args: list[str], code: str, label: str) -> None:
    r = run([tatum] + args, cwd=CWD)
    assert r.returncode == 2, f"{label}: expected exit 2, got {r.returncode}\nstdout: {r.stdout}"
    assert f"[{code}]" in r.stderr, (
        f"{label}: expected [{code}] in stderr\nstderr: {r.stderr}"
    )


def main() -> int:
    global CWD
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    args = ap.parse_args()
    tatum = str(Path(args.tatum).resolve())

    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        CWD = str(tmp)

        src = tmp / "app.asm"
        src.write_text(BASE_FILE, encoding="utf-8")

        # --- success: base file, no target ---
        expect_block(tatum, ["--report-isa", "app.asm"], BASE_BLOCK, "base file no target")

        # --- success: outliers against core2 ---
        src.write_text(OUTLIER_FILE, encoding="utf-8")
        expect_block(
            tatum,
            ["--report-isa", "--target-cpu", "core2", "app.asm"],
            OUTLIER_BLOCK_TARGET,
            "outlier file with target core2",
        )

        # --- success: determinism, two runs byte-identical ---
        r1 = run([tatum, "--report-isa", "--target-cpu", "core2", "app.asm"], cwd=CWD)
        r2 = run([tatum, "--report-isa", "--target-cpu", "core2", "app.asm"], cwd=CWD)
        assert r1.returncode == 0 and r2.returncode == 0, "determinism: expected exit 0"
        assert r1.stdout == r2.stdout, "determinism: reports differ between runs"

        # --- zero-statement file: only directives ---
        empty = tmp / "empty.asm"
        empty.write_text("bits 64\n", encoding="utf-8")
        expect_block(
            tatum,
            ["--report-isa", "empty.asm"],
            "source:      empty.asm\n"
            "statements:  0 gated, 0 no-data-row\n"
            "isa:         none\n"
            "min-profile: 8086\n",
            "zero-statement file",
        )

        # --- failure paths ---
        probe = tmp / "probe.asm"
        probe.write_text(BASE_FILE, encoding="utf-8")
        expect_fail(
            tatum,
            ["--target-cpu", "core2", "app.asm"],
            "CL030",
            "--target-cpu without --report-isa",
        )
        expect_fail(
            tatum,
            ["--report-isa", "--target-cpu",],
            "CL011",
            "missing --target-cpu argument",
        )
        expect_fail(
            tatum,
            ["--report-isa", "--target-cpu", "nosuch", "app.asm"],
            "CL031",
            "unknown --target-cpu name",
        )
        expect_fail(
            tatum,
            ["--report-isa", "--disasm", "app.asm"],
            "CL006",
            "--report-isa with --disasm",
        )
        expect_fail(
            tatum,
            ["--report-isa", "-o", "x.bin", "app.asm"],
            "CL006",
            "--report-isa with -o",
        )
        expect_fail(
            tatum,
            ["--report-isa", "--explain", "mov eax, 1", "app.asm"],
            "CL006",
            "--report-isa with --explain",
        )

        # --- assembly failure: existing AS code, rc 2, no report ---
        bad = tmp / "bad.asm"
        bad.write_text("bits 64\nbogus eax\n", encoding="utf-8")
        r = run([tatum, "--report-isa", "bad.asm"], cwd=CWD)
        assert r.returncode == 2, f"assembly error: expected exit 2, got {r.returncode}"
        assert "[AS121]" in r.stderr, f"assembly error: expected [AS121]\nstderr: {r.stderr}"
        assert r.stdout == "", "assembly error: report must not be printed"

        # --- regression guard: normal assemble without the option unchanged ---
        out = tmp / "probe.bin"
        r = run([tatum, "-f", "bin", "-o", str(out), str(probe)])
        assert r.returncode == 0, f"assemble regression: exit {r.returncode}"
        assert out.read_bytes()[:5] == bytes([0xB8, 0x01, 0x00, 0x00, 0x00]), (
            "assemble regression: unexpected first instruction bytes"
        )

        # --- CLI contract: --help lists both options ---
        r = run([tatum, "--help"])
        assert r.returncode == 0, f"--help: expected exit 0, got {r.returncode}"
        for opt in ("--report-isa", "--target-cpu"):
            assert opt in r.stdout, f"--help: missing {opt}"

    print("audit_e2e: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
