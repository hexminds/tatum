#!/usr/bin/env python3

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""End-to-end check for `tatum --explain` / `--explain-bytes` (TC-527 / ADR-0310).

Verifies the pinned encoding-anatomy report block for text mode (inline one-
instruction assembly through the in-memory pipeline) and bytes mode (hex tokens
decoded with --disasm-bits): legacy opcode+imm, REX reg,reg, VEX, EVEX with
{k1}{z}/SIB/disp8xN and the CPU gate line, XOP, and the bytes-mode round trip of
the same encodings. Also covers the failure contract: usage conflicts (CL006),
missing argument (CL011), invalid hex / trailing bytes (CL026/CL027), not
exactly one instruction (CL028), unknown form (CL029), text-mode assembly
diagnostics keeping their AS codes, and --help listing.

All expected byte strings and `cpu:` lines were measured with this tree's
assembler (`-f bin` probes) and the `insns.dat`/`cpus.dat` data rows
(`mov gpr32,imm B8/o+id` feat `-`, `vmovaps` VEX row feat `avx`,
`$fma231ps` EVEX rows feat `avx512f`, `vprotb` XOP row feat `xop`).

Uses only the Python 3 standard library (INV-05).
"""

import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

EVEX_INSN = "vfmadd231ps zmm2 {k1}{z}, zmm1, [rax+rcx*4+64]{1to16}"
EVEX_BYTES = "62 F2 75 D9 B8 54 88 10"

EVEX_BLOCK_TEXT_MODE = (
    "text:     vfmadd231ps zmm2{k1}{z}, zmm1, dword [rax+rcx*4+0x40]{1to16}\n"
    "bits:     64\n"
    "length:   8 bytes (62 F2 75 D9 B8 54 88 10)\n"
    "fields:\n"
    "  evex    @0..3   62 F2 75 D9"
    "   P0=F2(R=0 X=0 B=0 R4=0 m=2) P1=75(W=0 v=1 pp=66) P2=D9(z=1 LL=2 b=1 v3=0 k=1)\n"
    "  opcode  @4      B8            vfmadd231ps, map 0F38, W0\n"
    "  modrm   @5      54            mod=01 reg=010 rm=100(SIB)\n"
    "  sib     @6      88            scale=10 index=001 base=000\n"
    "  disp8   @7      10            0x10 x4 = +0x40\n"
    "cpu:      AVX-512F, FMA\n"
)

EVEX_BLOCK_BYTES_MODE = EVEX_BLOCK_TEXT_MODE.split("\n", 1)[1].lstrip("\n")


def run(cmd: list[str]) -> subprocess.CompletedProcess[str]:
    return subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")


def expect_block(tatum: str, args: list[str], expected: str, label: str) -> None:
    r = run([tatum] + args)
    assert r.returncode == 0, f"{label}: expected exit 0, got {r.returncode}\nstderr: {r.stderr}"
    assert r.stdout == expected, (
        f"{label}: output mismatch\n--- expected ---\n{expected}--- actual ---\n{r.stdout}"
    )


def expect_fail(tatum: str, args: list[str], code: str, label: str) -> None:
    r = run([tatum] + args)
    assert r.returncode == 2, f"{label}: expected exit 2, got {r.returncode}\nstdout: {r.stdout}"
    assert f"[{code}]" in r.stderr, (
        f"{label}: expected [{code}] in stderr\nstderr: {r.stderr}"
    )


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    args = ap.parse_args()
    tatum = args.tatum

    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)

        # --- text mode: default bits (tatum dialect defaults to 64) ---
        expect_block(
            tatum,
            ["--explain", "mov eax, 1"],
            "text:     mov eax, 0x1\n"
            "bits:     64\n"
            "length:   5 bytes (B8 01 00 00 00)\n"
            "fields:\n"
            "  opcode  @0      B8            mov\n"
            "  imm32   @1..4   01 00 00 00   0x00000001\n"
            "cpu:      none\n",
            "text mode legacy opcode+imm32",
        )

        # --- text mode: bits directive + REX reg,reg ---
        expect_block(
            tatum,
            ["--explain", "bits 64\nmov rax, rbx"],
            "text:     mov rax, rbx\n"
            "bits:     64\n"
            "length:   3 bytes (48 89 D8)\n"
            "fields:\n"
            "  rex     @0      48            W=1 R=0 X=0 B=0\n"
            "  opcode  @1      89            mov\n"
            "  modrm   @2      D8            mod=11 reg=011 rm=000\n"
            "cpu:      none\n",
            "text mode REX reg,reg",
        )

        # --- text mode: VEX ---
        expect_block(
            tatum,
            ["--explain", "bits 64\nvmovaps xmm0, xmm1"],
            "text:     vmovaps xmm0, xmm1\n"
            "bits:     64\n"
            "length:   4 bytes (C5 F8 28 C1)\n"
            "fields:\n"
            "  vex     @0..1   C5 F8         R=0 v=0 L=0 pp=none\n"
            "  opcode  @2      28            vmovaps, map 0F, W0\n"
            "  modrm   @3      C1            mod=11 reg=000 rm=001\n"
            "cpu:      AVX\n",
            "text mode VEX",
        )

        # --- text mode: EVEX with {k1}{z}, SIB, disp8xN, CPU gate ---
        expect_block(
            tatum,
            ["--explain", "bits 64\n" + EVEX_INSN],
            EVEX_BLOCK_TEXT_MODE,
            "text mode EVEX anatomy",
        )

        # --- text mode: XOP ---
        expect_block(
            tatum,
            ["--explain", "bits 64\nvprotb xmm0, xmm1, 2"],
            "text:     vprotb xmm0, xmm1, 0x2\n"
            "bits:     64\n"
            "length:   6 bytes (8F E8 78 C0 C1 02)\n"
            "fields:\n"
            "  xop     @0..2   8F E8 78      R=0 X=0 B=0 m=8 W=0 v=0 L=0 pp=none\n"
            "  opcode  @3      C0            vprotb, map XOP8, W0\n"
            "  modrm   @4      C1            mod=11 reg=000 rm=001\n"
            "  imm8    @5      02            0x02\n"
            "cpu:      XOP\n",
            "text mode XOP anatomy",
        )

        # --- bytes mode: EVEX round trip, --disasm-bits 64 ---
        expect_block(
            tatum,
            ["--disasm-bits", "64", "--explain-bytes", EVEX_BYTES],
            EVEX_BLOCK_BYTES_MODE,
            "bytes mode EVEX round trip",
        )

        # --- bytes mode: 16-bit default, opcode+imm16 ---
        expect_block(
            tatum,
            ["--explain-bytes", "b8 01 00"],
            "bits:     16\n"
            "length:   3 bytes (B8 01 00)\n"
            "fields:\n"
            "  opcode  @0      B8            mov\n"
            "  imm16   @1..2   01 00         0x0001\n"
            "cpu:      none\n",
            "bytes mode 16-bit opcode+imm16",
        )

        # --- bytes mode: REX reg,reg with --disasm-bits 64 ---
        expect_block(
            tatum,
            ["--disasm-bits", "64", "--explain-bytes", "48 89 d8"],
            "bits:     64\n"
            "length:   3 bytes (48 89 D8)\n"
            "fields:\n"
            "  rex     @0      48            W=1 R=0 X=0 B=0\n"
            "  opcode  @1      89            mov\n"
            "  modrm   @2      D8            mod=11 reg=011 rm=000\n"
            "cpu:      none\n",
            "bytes mode REX reg,reg",
        )

        # --- failure paths ---
        expect_fail(tatum, ["--explain"], "CL011", "missing --explain argument")
        expect_fail(
            tatum,
            ["--explain", "mov eax, 1", "--explain-bytes", "b8"],
            "CL006",
            "both explain modes",
        )
        probe = tmp / "probe.bin"
        probe.write_bytes(bytes([0xB8, 0x01, 0x00]))
        expect_fail(
            tatum,
            ["--explain", "mov eax, 1", "--disasm", str(probe)],
            "CL006",
            "explain with --disasm",
        )
        expect_fail(
            tatum,
            ["--explain", "mov eax, 1", str(probe)],
            "CL006",
            "explain with positional operand",
        )
        expect_fail(tatum, ["--explain", "mov eax, 1", "-o", str(tmp / "x.bin")],
                    "CL006", "explain with -o")
        expect_fail(tatum, ["--explain-bytes", "b8 zz"], "CL026", "invalid hex token")
        expect_fail(tatum, ["--explain-bytes", ""], "CL026", "empty hex string")
        expect_fail(
            tatum,
            ["--explain-bytes", "b8 01 00 00 00 c3"],
            "CL027",
            "trailing bytes after one instruction",
        )
        expect_fail(
            tatum,
            ["--explain", "mov eax, 1\nmov ebx, 2"],
            "CL028",
            "two instructions in text",
        )
        expect_fail(tatum, ["--explain", ""], "CL028", "empty text")
        r = run([tatum, "--explain", "bogus"])
        assert r.returncode == 2, f"assembly error: expected exit 2, got {r.returncode}"
        assert "[AS121]" in r.stderr, f"assembly error: expected [AS121]\nstderr: {r.stderr}"
        expect_fail(tatum, ["--explain-bytes", "82"], "CL029", "bytes match no form")

        # --- CLI contract: --help lists both options ---
        r = run([tatum, "--help"])
        assert r.returncode == 0, f"--help: expected exit 0, got {r.returncode}"
        for opt in ("--explain", "--explain-bytes"):
            assert opt in r.stdout, f"--help: missing {opt}"

        # --- regression guard: --disasm default output unchanged ---
        r = run([tatum, "--disasm", "--disasm-flat", str(probe)])
        assert r.returncode == 0, f"--disasm regression: exit {r.returncode}"
        assert "mov eax, 0x1" in r.stdout or "B8 01 00" in r.stdout, (
            f"--disasm regression: unexpected output\n{r.stdout}"
        )

    print("explain_e2e: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
