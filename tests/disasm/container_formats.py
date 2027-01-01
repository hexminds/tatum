#!/usr/bin/env python3

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""End-to-end check for container-format auto-detection in `tatum --disasm` (TC-517 / ADR-0304).

Assembles minimal Mach-O 64, ELF64, and PE/COFF (win64) objects, links them with
`tatum-link` when available, and verifies that `tatum --disasm` decodes their
executable code section at 64-bit width (and linked virtual addresses) instead of
decoding the container header magic as 16-bit instructions. Also checks the
flat-binary escape hatch (`--disasm-flat`), the explicit `--disasm-bits` /
`--base` flat override, the `--disasm-flat` CLI contract, and safe fallback on
malformed containers.

Uses only the Python 3 standard library (INV-05).
"""

import argparse
import re
import subprocess
import sys
import tempfile
from pathlib import Path

SOURCE = """bits 64
section .text
global _start
_start:
    nop
    mov eax, 42
    ret
"""

EXPECTED = ["nop", "mov eax, 0x2a", "ret"]

ROW_RE = re.compile(r"^([0-9a-f]+)  (\S.*?)?\s{2,}(\S.*?)(  ; rip-rel)?$")


def run(cmd: list[str]) -> subprocess.CompletedProcess[str]:
    return subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")


def rows(stdout: str) -> list[tuple[str, str]]:
    """Return (address, text) pairs from `ADDR  BYTES  TEXT` rows."""
    out: list[tuple[str, str]] = []
    for line in stdout.splitlines():
        if not line.strip():
            continue
        m = ROW_RE.match(line)
        if not m:
            raise AssertionError(f"unexpected disassembly row: {line!r}")
        out.append((m.group(1), m.group(3)))
    return out


def check_cli(exe: Path, tmp: Path) -> None:
    p = run([str(exe), "--help"])
    assert p.returncode == 0, f"--help failed: {p.stderr}"
    assert "--disasm-flat" in p.stdout, "--help does not document --disasm-flat"

    # --disasm-flat requires --disasm (CL006, exit 2).
    q = run([str(exe), "--no-config", "--disasm-flat", str(tmp)])
    assert q.returncode == 2, f"--disasm-flat without --disasm should exit 2: {q.returncode}"
    assert "CL006" in q.stderr and "--disasm-flat requires --disasm" in q.stderr, (
        f"missing CL006 diagnostic: {q.stderr[:200]}"
    )


def check_disasm(exe: Path, path: Path, fmt: str, want_linked: bool) -> None:
    p = run([str(exe), "--no-config", "--disasm", "--color=never", str(path)])
    assert p.returncode == 0, f"disasm {fmt} failed: {p.stderr}"
    got = rows(p.stdout)
    assert len(got) == 3, f"disasm {fmt} expected 3 instructions, got {got}"
    assert all(len(addr) == 16 for addr, _ in got), (
        f"disasm {fmt} did not use 64-bit address width: {got}"
    )
    texts = [text for _, text in got]
    assert texts == EXPECTED, f"disasm {fmt} decoded wrong code section: {texts}"
    assert "iret" not in texts and "cli" not in texts, (
        f"disasm {fmt} decoded container header magic as 16-bit instructions: {texts}"
    )
    assert "DS001" not in p.stderr and "DS002" not in p.stderr, (
        f"disasm {fmt} emitted data diagnostics for header bytes: {p.stderr}"
    )
    # Rows are contiguous from the first instruction address.
    addrs = [int(addr, 16) for addr, _ in got]
    assert addrs == [addrs[0], addrs[0] + 1, addrs[0] + 6], f"disasm {fmt} non-contiguous rows: {got}"
    if want_linked:
        assert addrs[0] != 0, f"linked {fmt} image did not use virtual addresses: {got}"


def check_container(exe: Path, link_exe: Path | None, fmt: str, tmp: Path) -> None:
    src = tmp / f"p_{fmt}.asm"
    obj = tmp / f"p_{fmt}.o"
    src.write_text(SOURCE, encoding="utf-8")
    p = run([str(exe), "--no-config", "-f", fmt, "-o", str(obj), str(src)])
    assert p.returncode == 0, f"assemble {fmt} failed: {p.stdout}\n{p.stderr}"

    # Relocatable object: code section decoded at 64-bit width.
    check_disasm(exe, obj, f"{fmt} object", want_linked=False)

    # Linked executable: code section decoded at its virtual address.
    if link_exe is not None:
        image = tmp / f"p_{fmt}.exe"
        q = run([str(link_exe), "-o", str(image), "-e", "_start", str(obj)])
        assert q.returncode == 0, f"link {fmt} failed: {q.stdout}\n{q.stderr}"
        check_disasm(exe, image, f"{fmt} executable", want_linked=True)

    # Explicit --disasm-bits keeps the flat-binary contract.
    q = run([str(exe), "--no-config", "--disasm", "--color=never", "--disasm-bits", "32", str(obj)])
    assert q.returncode == 0, f"flat --disasm-bits override on {fmt} failed: {q.stderr}"
    qrows = rows(q.stdout)
    assert qrows and all(len(addr) == 8 for addr, _ in qrows), (
        f"explicit --disasm-bits 32 did not force 32-bit flat mode: {qrows[:3]}"
    )

    # Explicit --base also selects flat mode (default 16-bit) per ADR-0304.
    r = run([str(exe), "--no-config", "--disasm", "--color=never", "--base", "0x100", str(obj)])
    assert r.returncode == 0, f"flat --base override on {fmt} failed: {r.stderr}"
    rrows = rows(r.stdout)
    assert rrows and rrows[0][0] == "0100" and all(len(addr) == 4 for addr, _ in rrows), (
        f"explicit --base 0x100 did not force 16-bit flat mode: {rrows[:3]}"
    )


def check_flat_escape(exe: Path, tmp: Path) -> None:
    # A flat blob that begins with a Mach-O 64 magic prefix.
    blob = tmp / "magic_prefix.bin"
    blob.write_bytes(bytes([0xCF, 0xFA, 0xED, 0xFE, 0x90, 0xC3]))

    p = run([str(exe), "--no-config", "--disasm", "--color=never", "--disasm-flat", "--disasm-bits", "32", str(blob)])
    assert p.returncode == 0, f"--disasm-flat failed: {p.stderr}"
    flat_rows = rows(p.stdout)
    texts = [text for _, text in flat_rows]
    assert flat_rows and all(len(addr) == 8 for addr, _ in flat_rows), (
        f"--disasm-flat did not use 32-bit flat mode: {flat_rows[:4]}"
    )
    assert "nop" in texts, f"--disasm-flat did not decode trailing bytes: {texts}"

    # Without --disasm-flat, a malformed container falls back safely (no crash).
    q = run([str(exe), "--no-config", "--disasm", "--color=never", str(blob)])
    assert q.returncode == 0, f"malformed container did not fall back cleanly: {q.stderr}"

    # A plain flat blob without container magic keeps the legacy 16-bit default.
    plain = tmp / "plain.bin"
    plain.write_bytes(bytes([0x90, 0xC3]))
    r = run([str(exe), "--no-config", "--disasm", "--color=never", str(plain)])
    assert r.returncode == 0, f"plain flat disasm failed: {r.stderr}"
    prows = rows(r.stdout)
    assert [t for _, t in prows] == ["nop", "ret"] and all(len(a) == 4 for a, _ in prows), (
        f"plain flat blob no longer decodes at 16-bit default: {prows}"
    )


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--tatum-link", default=None)
    args = ap.parse_args()
    exe = Path(args.tatum).resolve()
    if not exe.is_file():
        print("container_formats: missing tatum, skipping", file=sys.stderr)
        return 77
    link_exe = Path(args.tatum_link).resolve() if args.tatum_link else None
    if link_exe is not None and not link_exe.is_file():
        link_exe = None

    with tempfile.TemporaryDirectory(prefix="tatum-disasm-container-") as td:
        tmp = Path(td)
        check_cli(exe, tmp)
        for fmt in ("macho64", "elf64", "win64"):
            check_container(exe, link_exe, fmt, tmp)
        check_flat_escape(exe, tmp)
    print("container_formats: all cases passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
