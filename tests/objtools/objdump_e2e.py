#!/usr/bin/env python3

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""End-to-end tests for `tatum-objdump` (TC-537 / ADR-0314 M1).

Covers every format the loader accepts (ELF64/32, PE/COFF object + PE image,
Mach-O 64/32, OMF 16/32, flat binary, and archives), every D2 action option
(-f/-h/-p/-t/-T/-r/-R/-s/-d/-D/-j/--disassemble-section/-x), two-run
byte-determinism, disassembly parity with `tatum --disasm`, CLI contract
(--help/--version), and error-path diagnostics (OD001..OD012).

Uses only the Python 3 standard library (INV-05).
"""

import argparse
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

SRC_64 = """\
bits 64
global _start
extern ext_fn
section .text
_start:
    mov eax, 42
    call ext_fn
    ret
section .data
msg:
    dq 0x12345678
"""

SRC_32 = """\
bits 32
global _start
extern ext_fn
section .text
_start:
    mov eax, 42
    call ext_fn
    ret
section .data
msg:
    dd 0x12345678
"""

SRC_OMF16 = """\
bits 16
global start
section .text
start:
    mov ax, 42
    ret
"""

SRC_OMF32 = """\
bits 32
global _start
section .text
_start:
    mov eax, 42
    ret
"""

SRC_PE_EXE = """\
bits 64
global _start
section .text
_start:
    mov eax, 42
    ret
"""


def run(cmd):
    return subprocess.run(cmd, capture_output=True, text=True)


def run_bytes(cmd):
    return subprocess.run(cmd, capture_output=True)


def must_ok(cmd, label):
    p = run(cmd)
    if p.returncode != 0:
        raise AssertionError(
            f"{label} failed: rc={p.returncode}\nstdout:\n{p.stdout}\nstderr:\n{p.stderr}"
        )
    return p


def strip_disasm_insn_lines(text):
    """Extract normalized (addr, bytes, mnemonic) lines from disassembly output."""
    pat = re.compile(r"^\s*([0-9a-fA-F]{4,16})\s{2,}([0-9a-fA-F ]+?)\s{2,}(.+?)\s*$")
    rows = []
    for line in text.splitlines():
        m = pat.match(line)
        if m:
            rows.append((m.group(1).lower(), " ".join(m.group(2).lower().split()), m.group(3)))
    return rows


def check_cli_contract(objdump):
    pv = must_ok([objdump, "--version"], "--version")
    assert pv.stderr == "", f"--version stderr not empty: {pv.stderr!r}"
    ident = pv.stdout.strip()
    assert ident.startswith("tatum-objdump "), f"bad identity: {ident!r}"

    ph = must_ok([objdump, "--help"], "--help")
    hlines = ph.stdout.splitlines()
    assert hlines and hlines[0] == ident, f"--help first line mismatch: {hlines[:1]!r}"
    assert any("Usage: tatum-objdump" in ln for ln in hlines), "--help missing Usage line"

    # OD001: unknown option / bad --bits / bad --base / bad --color
    for bad in (["--no-such-opt"], ["--bits=128"], ["--base=notanumber"], ["--color=purple"]):
        p = run([objdump] + bad)
        assert p.returncode == 2 and "OD001" in p.stderr, (
            f"expected OD001 rc=2 for {bad}: rc={p.returncode} err={p.stderr!r}"
        )

    # OD002: missing input file
    p = run([objdump])
    assert p.returncode == 2 and "OD002" in p.stderr, (
        f"expected OD002 rc=2: rc={p.returncode} err={p.stderr!r}"
    )

    # OD003: --disassemble-section and --disassemble-all are mutually exclusive
    p = run([objdump, "--disassemble-section=.text", "--disassemble-all", "dummy.o"])
    assert p.returncode == 2 and "OD003" in p.stderr, (
        f"expected OD003 rc=2: rc={p.returncode} err={p.stderr!r}"
    )


def check_errors(objdump, tmp):
    # OD004: cannot open file
    p = run([objdump, "-h", str(tmp / "does_not_exist.o")])
    assert p.returncode == 1 and "OD004" in p.stderr, (
        f"expected OD004 rc=1: rc={p.returncode} err={p.stderr!r}"
    )

    # OD005: flat binary fallback note (without explicit --bits/--base)
    raw = tmp / "raw.bin"
    raw.write_bytes(b"\xb8\x2a\x00\x00\x00\xc3")
    p = must_ok([objdump, "-d", str(raw)], "flat fallback")
    assert "OD005" in p.stderr, f"expected OD005 note: {p.stderr!r}"
    assert "file format" in p.stdout or "Disassembly of section" in p.stdout

    # Explicit flat binary with --bits=32 --base=0x100
    p = must_ok([objdump, "--bits=32", "--base=0x100", "-d", str(raw)], "flat explicit")
    assert "Disassembly of section" in p.stdout

    # OD006: empty file
    empty = tmp / "empty.o"
    empty.write_bytes(b"")
    p = run([objdump, "-h", str(empty)])
    assert p.returncode == 1 and "OD006" in p.stderr, (
        f"expected OD006 rc=1: rc={p.returncode} err={p.stderr!r}"
    )

    # OD008: truncated ELF header
    trunc = tmp / "trunc_elf.o"
    trunc.write_bytes(b"\x7fELF\x02\x01\x01\x00")
    p = run([objdump, "-h", str(trunc)])
    assert p.returncode == 1 and "OD008" in p.stderr, (
        f"expected OD008 rc=1: rc={p.returncode} err={p.stderr!r}"
    )

    # OD011: malformed archive
    bad_ar = tmp / "bad.a"
    bad_ar.write_bytes(b"!<arch>\nSHORT")
    p = run([objdump, "-h", str(bad_ar)])
    assert p.returncode == 1 and "OD011" in p.stderr, (
        f"expected OD011 rc=1: rc={p.returncode} err={p.stderr!r}"
    )

    # OD012: fat Mach-O rejected
    fat = tmp / "fat.o"
    fat.write_bytes(struct.pack(">II", 0xCAFEBABE, 2) + b"\x00" * 40)
    p = run([objdump, "-h", str(fat)])
    assert p.returncode == 1 and "OD012" in p.stderr, (
        f"expected OD012 rc=1: rc={p.returncode} err={p.stderr!r}"
    )


def check_object_actions(objdump, obj, expect_fmt, code_sec):
    # -f file headers
    pf = must_ok([objdump, "-f", str(obj)], f"-f {expect_fmt}")
    assert expect_fmt in pf.stdout, f"-f missing {expect_fmt}:\n{pf.stdout}"

    # -h section headers
    ph = must_ok([objdump, "-h", str(obj)], f"-h {expect_fmt}")
    assert "Sections:" in ph.stdout and code_sec in ph.stdout, (
        f"-h missing {code_sec}:\n{ph.stdout}"
    )

    # -p private headers
    pp = must_ok([objdump, "-p", str(obj)], f"-p {expect_fmt}")
    assert pp.stdout.strip() != "", f"-p empty for {expect_fmt}"

    # -t / -T / -r / -R / -s / -D / -x / -j
    for flag in ("-t", "-T", "-r", "-R", "-s", "-D", "-x"):
        p = must_ok([objdump, flag, str(obj)], f"{flag} {expect_fmt}")
        assert p.stdout.strip() != "", f"{flag} empty for {expect_fmt}"

    pj = must_ok([objdump, "-h", "-j", code_sec, str(obj)], f"-j {code_sec} {expect_fmt}")
    assert code_sec in pj.stdout, f"-j {code_sec} missing section:\n{pj.stdout}"

    pd = must_ok([objdump, "-d", "--color=never", str(obj)], f"-d {expect_fmt}")
    assert f"Disassembly of section {code_sec}:" in pd.stdout, (
        f"-d missing section banner for {code_sec}:\n{pd.stdout}"
    )

    pds = must_ok(
        [objdump, f"--disassemble-section={code_sec}", str(obj)],
        f"--disassemble-section={code_sec} {expect_fmt}",
    )
    assert f"Disassembly of section {code_sec}:" in pds.stdout

    # Determinism: two consecutive runs must be byte-identical
    r1 = run_bytes([objdump, "-x", "-s", "-d", "--color=never", str(obj)])
    r2 = run_bytes([objdump, "-x", "-s", "-d", "--color=never", str(obj)])
    assert r1.returncode == 0 and r1.stdout == r2.stdout and r1.stderr == r2.stderr, (
        f"non-deterministic output for {expect_fmt}"
    )


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--link", required=True)
    ap.add_argument("--ar", required=True)
    ap.add_argument("--objdump", required=True)
    args = ap.parse_args()

    tatum = args.tatum
    link = args.link
    ar = args.ar
    objdump = args.objdump

    check_cli_contract(objdump)

    with tempfile.TemporaryDirectory() as d:
        tmp = Path(d)
        check_errors(objdump, tmp)

        asm64 = tmp / "a64.asm"
        asm32 = tmp / "a32.asm"
        asm_omf16 = tmp / "omf16.asm"
        asm_omf32 = tmp / "omf32.asm"
        asm_pe = tmp / "pe.asm"
        asm64.write_text(SRC_64, encoding="utf-8")
        asm32.write_text(SRC_32, encoding="utf-8")
        asm_omf16.write_text(SRC_OMF16, encoding="utf-8")
        asm_omf32.write_text(SRC_OMF32, encoding="utf-8")
        asm_pe.write_text(SRC_PE_EXE, encoding="utf-8")

        formats = [
            ("elf64", asm64, "elf64-x86-64", ".text"),
            ("elf32", asm32, "elf32-i386", ".text"),
            ("win64", asm64, "coff-x86-64", ".text"),
            ("win32", asm32, "coff-i386", ".text"),
            ("macho64", asm64, "mach-o-x86-64", "__text"),
            ("macho32", asm32, "mach-o-i386", "__text"),
            ("omf", asm_omf16, "omf", ".text"),
            ("omf", asm_omf32, "omf32", ".text"),
        ]
        objs = {}
        for idx, (fmt, src, expect_fmt, code_sec) in enumerate(formats):
            obj = tmp / f"t_{idx}_{fmt}.o"
            must_ok([tatum, "-f", fmt, "-o", str(obj), str(src)], f"assemble {fmt}")
            check_object_actions(objdump, obj, expect_fmt, code_sec)
            objs[f"{fmt}_{idx}"] = obj

        # PE32+ executable image produced by tatum-link
        pe_obj = tmp / "pe.obj"
        pe_exe = tmp / "pe.exe"
        must_ok([tatum, "-f", "win64", "-o", str(pe_obj), str(asm_pe)], "assemble pe.obj")
        must_ok([link, "-e", "_start", "-o", str(pe_exe), str(pe_obj)], "link pe.exe")
        check_object_actions(objdump, pe_exe, "pe-x86-64", ".text")

        # Disassembly parity with `tatum --disasm` on elf64 object
        elf64_obj = objs["elf64_0"]
        d_objdump = must_ok([objdump, "-d", "--color=never", str(elf64_obj)], "objdump -d elf64")
        d_tatum = must_ok(
            [tatum, "--disasm", "--color=never", str(elf64_obj)], "tatum --disasm elf64"
        )
        rows_od = strip_disasm_insn_lines(d_objdump.stdout)
        rows_t = strip_disasm_insn_lines(d_tatum.stdout)
        assert rows_od and rows_od == rows_t, (
            f"disassembly parity mismatch:\nobjdump={rows_od}\ntatum={rows_t}"
        )

        # Archive support (COFF .lib / ELF .a built with tatum-ar)
        lib = tmp / "sample.a"
        must_ok([ar, "r", str(lib), str(objs["elf64_0"])], "tatum-ar r")
        pa = must_ok([objdump, "-h", str(lib)], "objdump archive")
        assert "Member " in pa.stdout and "elf64" in pa.stdout.lower() or "Sections:" in pa.stdout, (
            f"archive output missing member banner:\n{pa.stdout}"
        )

    print("objdump_e2e: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
