#!/usr/bin/env python3

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""End-to-end check for opt-in --disasm-symbols label rows (TC-520 / ADR-0305).

Assembles a multi-symbol Mach-O 64 / ELF64 / win64 COFF object, verifies that
label rows appear before the instructions at symbol addresses, that data symbols
are excluded, that default output is byte-for-byte unchanged with labels removed,
and that flat / CLI / malformed-symbol-table paths behave safely. PE images are
additionally exercised through `tatum-link -shared --export/--def`: named exports
of the export directory become label rows (ADR-0308), aliased exports share one
address, data exports are filtered, and a corrupt export directory is ignored
without labels. PE32+ images linked with `tatum-link -g` additionally expose
`S_LABEL32` records from the CodeView `.debug$S` section as label rows (ADR-0309),
corrupt `.debug$S` data is ignored without labels, and a two-object `-g` link shows
every object's labels at the merged `.text` VA (TC-525 / BUG-091). When a real symbol-bearing
Mach-O executable and `otool` are supplied, also compares the label rows with
`otool -tV`.

Uses only the Python 3 standard library (INV-05).
"""

import argparse
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

SOURCE = """bits 64
section .text
global _start
global helper
_start:
    call helper
    ret
helper:
    nop
    ret
section .data
global gval
gval:
    dd 1
"""

LABEL_RE = re.compile(r"^[A-Za-z_.$][A-Za-z0-9_.$]*:$")
BYTES_RE = re.compile(r"^[0-9A-F]{2}( [0-9A-F]{2})*$")


def run(cmd: list[str]) -> subprocess.CompletedProcess[str]:
    return subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")


def parse_lines(stdout: str) -> list[tuple[str, str, str]]:
    """Return (kind, addr, detail) triples: kind is 'label' or 'insn'."""
    out: list[tuple[str, str, str]] = []
    for line in stdout.splitlines():
        if not line.strip():
            continue
        parts = line.split("  ", 1)
        if len(parts) != 2 or not re.fullmatch(r"[0-9a-f]+", parts[0]):
            raise AssertionError(f"unexpected disassembly row: {line!r}")
        addr, rest = parts
        if LABEL_RE.fullmatch(rest):
            out.append(("label", addr, rest[:-1]))
            continue
        cols = rest.split("  ", 1)
        if len(cols) == 2 and BYTES_RE.fullmatch(cols[0]):
            out.append(("insn", addr, cols[1].strip()))
        else:
            raise AssertionError(f"unexpected disassembly row: {line!r}")
    return out


def strip_labels(stdout: str) -> str:
    return "".join(line + "\n" for line in stdout.splitlines()
                   if not (len(line.split("  ", 1)) == 2 and LABEL_RE.fullmatch(line.split("  ", 1)[1])))


def check_cli(exe: Path, tmp: Path) -> None:
    p = run([str(exe), "--help"])
    assert p.returncode == 0, f"--help failed: {p.stderr}"
    assert "--disasm-symbols" in p.stdout, "--help does not document --disasm-symbols"

    q = run([str(exe), "--no-config", "--disasm-symbols", str(tmp)])
    assert q.returncode == 2, f"--disasm-symbols without --disasm should exit 2: {q.returncode}"
    assert "CL006" in q.stderr, f"missing CL006 diagnostic: {q.stderr[:200]}"


def check_symbols(exe: Path, path: Path, fmt: str, expect_symbols: bool) -> None:
    base = run([str(exe), "--no-config", "--disasm", "--color=never", str(path)])
    assert base.returncode == 0, f"default disasm {fmt} failed: {base.stderr}"
    sym = run([str(exe), "--no-config", "--disasm", "--disasm-symbols", "--color=never", str(path)])
    assert sym.returncode == 0, f"symbol disasm {fmt} failed: {sym.stderr}"

    # Default output is byte-for-byte identical once labels are removed.
    assert strip_labels(sym.stdout) == base.stdout, f"--disasm-symbols altered {fmt} instruction rows"

    rows = parse_lines(sym.stdout)
    labels = [(addr, name) for kind, addr, name in rows if kind == "label"]
    if not expect_symbols:
        assert not labels, f"{fmt} has no symbol table but emitted labels: {labels}"
        return

    names = [name for _, name in labels]
    assert "_start" in names and "helper" in names, f"missing expected labels in {fmt}: {names}"
    assert "gval" not in names, f"data symbol leaked into {fmt} label rows: {names}"

    # Each label must immediately precede the instruction at the same address.
    for idx, (kind, addr, detail) in enumerate(rows):
        if kind != "label":
            continue
        assert idx + 1 < len(rows) and rows[idx + 1][0] == "insn", (
            f"label {detail} in {fmt} not followed by an instruction"
        )
        assert rows[idx + 1][1] == addr, (
            f"label {detail} at {addr} in {fmt} mismatches next instruction {rows[idx + 1][1]}"
        )

    # Labels sorted by (va, name).
    assert labels == sorted(labels, key=lambda x: (int(x[0], 16), x[1])), (
        f"labels in {fmt} not sorted by address: {labels}"
    )


def check_corrupt_symtab(exe: Path, tmp: Path) -> None:
    src = tmp / "p_macho64.o"
    bad = bytearray(src.read_bytes())
    # Find LC_SYMTAB (0x2) and point symoff outside the file.
    ncmds, = struct.unpack_from("<I", bad, 16)
    off = 32
    found = False
    for _ in range(ncmds):
        cmd, cmdsize = struct.unpack_from("<II", bad, off)
        if cmd == 0x2:
            struct.pack_into("<I", bad, off + 8, 0xFFFFFFFF)
            found = True
            break
        off += cmdsize
    assert found, "fixture macho64 object has no LC_SYMTAB"
    bad_path = tmp / "bad_symtab.o"
    bad_path.write_bytes(bytes(bad))

    base = run([str(exe), "--no-config", "--disasm", "--color=never", str(bad_path)])
    sym = run([str(exe), "--no-config", "--disasm", "--disasm-symbols", "--color=never", str(bad_path)])
    assert base.returncode == 0 and sym.returncode == 0, (
        f"corrupt symbol table crashed: base={base.returncode} sym={sym.returncode} {sym.stderr}"
    )
    assert base.stdout == sym.stdout, "corrupt symbol table changed instruction output"
    assert not [r for r in parse_lines(sym.stdout) if r[0] == "label"], (
        "corrupt symbol table emitted labels"
    )


def export_dir_offset(data: bytes) -> int:
    """PE data directory 0 (export) offset: optional header + 96 (PE32) / 112 (PE32+)."""
    pe, = struct.unpack_from("<I", data, 0x3C)
    opt = pe + 24
    magic, = struct.unpack_from("<H", data, opt)
    return opt + (112 if magic == 0x20B else 96)


def pe_section(data: bytes, name: bytes) -> tuple[int, int, int, int]:
    """Return (vaddr, vsize, rawptr, rawsize) of the PE section called `name`."""
    pe, = struct.unpack_from("<I", data, 0x3C)
    nsec, = struct.unpack_from("<H", data, pe + 6)
    optsz, = struct.unpack_from("<H", data, pe + 20)
    secoff = pe + 24 + optsz
    for i in range(nsec):
        off = secoff + i * 40
        if data[off:off + 8].rstrip(b"\0") == name:
            vsize, vaddr, rawsize, rawptr = struct.unpack_from("<IIII", data, off + 8)
            return vaddr, vsize, rawptr, rawsize
    raise AssertionError(f"no PE section {name!r}")


def codeview_symbols_offset(data: bytes, rawptr: int, length: int) -> int:
    """Offset of the first CodeView 8 SYMBOLS (0xf1) subsection payload."""
    end = rawptr + length
    pos = rawptr + 4
    while pos + 8 <= end:
        kind, size = struct.unpack_from("<II", data, pos)
        if kind == 0xF1:
            return pos + 8
        pos = (pos + 8 + size + 3) & ~3
    raise AssertionError("no CodeView SYMBOLS subsection in .debug$S")


def check_pe_codeview_labels(exe: Path, link_exe: Path, tmp: Path) -> None:
    """ADR-0309: S_LABEL32 records in a -g PE image's .debug$S are label sources."""
    src = tmp / "cv.asm"
    src.write_text(SOURCE, encoding="utf-8")
    obj = tmp / "cv.obj"
    p = run([str(exe), "--no-config", "-f", "win64", "-g", "-o", str(obj), str(src)])
    assert p.returncode == 0, f"assemble -g obj failed: {p.stdout}\n{p.stderr}"
    image = tmp / "cv.exe"
    q = run([str(link_exe), "-g", "-e", "_start", "-o", str(image), str(obj)])
    assert q.returncode == 0, f"link -g exe failed: {q.stdout}\n{q.stderr}"

    raw = image.read_bytes()
    pe, = struct.unpack_from("<I", raw, 0x3C)
    sym_ptr, nsyms = struct.unpack_from("<II", raw, pe + 4 + 8)
    assert sym_ptr == 0 and nsyms == 0, (
        f"fixture unexpectedly has a COFF symbol table (ptr={sym_ptr}, nsyms={nsyms})"
    )
    exp_rva, = struct.unpack_from("<I", raw, export_dir_offset(raw))
    assert exp_rva == 0, f"fixture unexpectedly has an export directory (rva=0x{exp_rva:x})"
    vaddr, vsize, rawptr, rawsize = pe_section(raw, b".debug$S")
    assert rawptr != 0 and vsize != 0, "linked -g image has no .debug$S data"

    # Only CodeView can supply labels here; _start/helper must appear, gval must not.
    check_symbols(exe, image, "win64 -g executable", expect_symbols=True)

    # Control: the same link without -g carries no .debug$S and stays label-free.
    plain = tmp / "cv_plain.exe"
    q = run([str(link_exe), "-e", "_start", "-o", str(plain), str(obj)])
    assert q.returncode == 0, f"link plain exe failed: {q.stdout}\n{q.stderr}"
    check_symbols(exe, plain, "win64 executable without .debug$S", expect_symbols=False)

    sec_len = min(vsize, rawsize)

    # Corrupt signature: fail soft, no labels, exit 0, unchanged instruction rows.
    bad = bytearray(raw)
    struct.pack_into("<I", bad, rawptr, 0)
    bad_sig = tmp / "cv_bad_sig.exe"
    bad_sig.write_bytes(bytes(bad))
    bbase = run([str(exe), "--no-config", "--disasm", "--color=never", str(bad_sig)])
    bsym = run([str(exe), "--no-config", "--disasm", "--disasm-symbols", "--color=never",
                str(bad_sig)])
    assert bbase.returncode == 0 and bsym.returncode == 0, (
        f"bad .debug$S signature crashed: {bsym.stderr}"
    )
    assert strip_labels(bsym.stdout) == bbase.stdout, "bad .debug$S signature changed rows"
    assert not [r for r in parse_lines(bsym.stdout) if r[0] == "label"], (
        "bad .debug$S signature emitted labels"
    )

    # Truncated record length: the SYMBOLS scan stops, no labels, exit 0.
    bad = bytearray(raw)
    syms = codeview_symbols_offset(raw, rawptr, sec_len)
    struct.pack_into("<H", bad, syms, 0xFFFF)
    bad_rec = tmp / "cv_bad_rec.exe"
    bad_rec.write_bytes(bytes(bad))
    rbase = run([str(exe), "--no-config", "--disasm", "--color=never", str(bad_rec)])
    rsym = run([str(exe), "--no-config", "--disasm", "--disasm-symbols", "--color=never",
                str(bad_rec)])
    assert rbase.returncode == 0 and rsym.returncode == 0, (
        f"bad .debug$S record crashed: {rsym.stderr}"
    )
    assert strip_labels(rsym.stdout) == rbase.stdout, "bad .debug$S record changed rows"
    assert not [r for r in parse_lines(rsym.stdout) if r[0] == "label"], (
        "bad .debug$S record emitted labels"
    )

    # Multi-object -g link (TC-525 / BUG-091): a second -g object's labels are
    # merged into the same .debug$S stream and land at their merged .text VA.
    src2 = tmp / "cv2.asm"
    src2.write_text(
        "bits 64\nsection .text\nglobal third\nthird:\n    mov eax, 3\n    ret\n",
        encoding="utf-8",
    )
    obj2 = tmp / "cv2.obj"
    p = run([str(exe), "--no-config", "-f", "win64", "-g", "-o", str(obj2), str(src2)])
    assert p.returncode == 0, f"assemble second -g obj failed: {p.stdout}\n{p.stderr}"
    multi = tmp / "cv_multi.exe"
    q = run([str(link_exe), "-g", "-e", "_start", "-o", str(multi), str(obj), str(obj2)])
    assert q.returncode == 0, f"multi -g link failed: {q.stdout}\n{q.stderr}"
    mraw = multi.read_bytes()
    mbase = run([str(exe), "--no-config", "--disasm", "--color=never", str(multi)])
    msym = run([str(exe), "--no-config", "--disasm", "--disasm-symbols", "--color=never",
                str(multi)])
    assert mbase.returncode == 0 and msym.returncode == 0, f"multi disasm failed: {msym.stderr}"
    assert strip_labels(msym.stdout) == mbase.stdout, "multi -g labels changed instruction rows"
    mrows = parse_lines(msym.stdout)
    mlabels = {name: int(addr, 16) for kind, addr, name in mrows if kind == "label"}
    assert {"_start", "helper", "third"} <= set(mlabels), mlabels
    mpe, = struct.unpack_from("<I", mraw, 0x3C)
    mopt = mpe + 24
    mmagic, = struct.unpack_from("<H", mraw, mopt)
    mbase_va = (struct.unpack_from("<Q", mraw, mopt + 24)[0] if mmagic == 0x20B
                else struct.unpack_from("<I", mraw, mopt + 28)[0])
    text_va, _, _, _ = pe_section(mraw, b".text")
    assert mlabels["_start"] == mbase_va + text_va, mlabels
    assert mlabels["helper"] == mbase_va + text_va + 6, mlabels
    assert mlabels["third"] == mbase_va + text_va + 0x10, mlabels
    for idx, (kind, addr, detail) in enumerate(mrows):
        if kind != "label":
            continue
        assert idx + 1 < len(mrows) and mrows[idx + 1][0] == "insn", (
            f"label {detail} not followed by an instruction"
        )
        assert mrows[idx + 1][1] == addr, (
            f"label {detail} at {addr} mismatches next instruction {mrows[idx + 1][1]}"
        )


def check_pe_dll_exports(exe: Path, link_exe: Path, tmp: Path) -> None:
    """ADR-0308: named PE export-directory entries are label sources."""
    src = tmp / "dll.asm"
    src.write_text(SOURCE, encoding="utf-8")
    obj = tmp / "dll.obj"
    p = run([str(exe), "--no-config", "-f", "win64", "-o", str(obj), str(src)])
    assert p.returncode == 0, f"assemble DLL obj failed: {p.stdout}\n{p.stderr}"

    dll = tmp / "dll.dll"
    q = run([str(link_exe), "-shared", "--export", "_start", "--export", "helper",
             "--export", "gval", "-o", str(dll), str(obj)])
    assert q.returncode == 0, f"link DLL failed: {q.stdout}\n{q.stderr}"
    # `gval` is a data export (RVA in .data); check_symbols also asserts it is
    # absent from the label rows while `_start` and `helper` are present.
    check_symbols(exe, dll, "win64 DLL exports", expect_symbols=True)

    # Aliased exports: two names map to one function RVA; both become labels
    # at the shared address, ordered by name.
    asrc = tmp / "alias.asm"
    asrc.write_text("bits 64\nsection .text\nglobal helper\nhelper:\n    nop\n    ret\n",
                    encoding="utf-8")
    aobj = tmp / "alias.obj"
    p = run([str(exe), "--no-config", "-f", "win64", "-o", str(aobj), str(asrc)])
    assert p.returncode == 0, f"assemble alias obj failed: {p.stdout}\n{p.stderr}"
    dfile = tmp / "alias.def"
    dfile.write_text("LIBRARY alias\nEXPORTS\n  helper\n  helper_alias=helper\n",
                     encoding="utf-8")
    adll = tmp / "alias.dll"
    q = run([str(link_exe), "-shared", "--def", str(dfile), "-o", str(adll), str(aobj)])
    assert q.returncode == 0, f"link alias DLL failed: {q.stdout}\n{q.stderr}"
    base = run([str(exe), "--no-config", "--disasm", "--color=never", str(adll)])
    sym = run([str(exe), "--no-config", "--disasm", "--disasm-symbols", "--color=never", str(adll)])
    assert base.returncode == 0 and sym.returncode == 0, f"alias DLL disasm failed: {sym.stderr}"
    assert strip_labels(sym.stdout) == base.stdout, "alias DLL labels altered instruction rows"
    rows = parse_lines(sym.stdout)
    labels = [(addr, name) for kind, addr, name in rows if kind == "label"]
    assert labels and [name for _, name in labels] == ["helper", "helper_alias"], (
        f"alias DLL labels: {labels}"
    )
    assert labels[0][0] == labels[1][0], f"alias DLL labels not at one address: {labels}"
    for idx, (kind, addr, detail) in enumerate(rows):
        if kind != "label":
            continue
        # Aliased names form a contiguous label run at one address, then the
        # instruction at that address.
        j = idx + 1
        while j < len(rows) and rows[j][0] == "label":
            assert rows[j][1] == addr, f"alias label {detail} run splits addresses"
            j += 1
        assert j < len(rows) and rows[j][0] == "insn" and rows[j][1] == addr, (
            f"alias label {detail} not followed by an instruction at {addr}"
        )

    # PE32 (win32) DLL exercises the magic 0x10b optional-header layout
    # (data directory at 96, image base 4 bytes).
    wsrc = tmp / "dll32.asm"
    wsrc.write_text("bits 32\nsection .text\nglobal addone\naddone:\n    mov eax, 1\n    ret\n",
                    encoding="utf-8")
    wobj = tmp / "dll32.obj"
    p = run([str(exe), "--no-config", "-f", "win32", "-o", str(wobj), str(wsrc)])
    assert p.returncode == 0, f"assemble win32 DLL obj failed: {p.stdout}\n{p.stderr}"
    wdll = tmp / "dll32.dll"
    q = run([str(link_exe), "-shared", "--export", "addone", "-o", str(wdll), str(wobj)])
    assert q.returncode == 0, f"link win32 DLL failed: {q.stdout}\n{q.stderr}"
    wbase = run([str(exe), "--no-config", "--disasm", "--color=never", str(wdll)])
    wsym = run([str(exe), "--no-config", "--disasm", "--disasm-symbols", "--color=never", str(wdll)])
    assert wbase.returncode == 0 and wsym.returncode == 0, f"win32 DLL disasm failed: {wsym.stderr}"
    assert strip_labels(wsym.stdout) == wbase.stdout, "win32 DLL labels altered instruction rows"
    wrows = parse_lines(wsym.stdout)
    wlabels = [(addr, name) for kind, addr, name in wrows if kind == "label"]
    assert [name for _, name in wlabels] == ["addone"], f"win32 DLL labels: {wlabels}"
    widx = next(i for i, r in enumerate(wrows) if r[0] == "label")
    assert wrows[widx + 1][0] == "insn" and wrows[widx + 1][1] == wlabels[0][0], (
        "win32 DLL label not followed by its instruction"
    )

    # Corrupt export directory (RVA beyond EOF): fail soft, no labels, exit 0.
    raw = bytearray(dll.read_bytes())
    struct.pack_into("<II", raw, export_dir_offset(raw), 0xFFFFFFFF, 0x1000)
    bad = tmp / "bad_edata.dll"
    bad.write_bytes(bytes(raw))
    bbase = run([str(exe), "--no-config", "--disasm", "--color=never", str(bad)])
    bsym = run([str(exe), "--no-config", "--disasm", "--disasm-symbols", "--color=never", str(bad)])
    assert bbase.returncode == 0 and bsym.returncode == 0, (
        f"corrupt export dir crashed: base={bbase.returncode} sym={bsym.returncode} {bsym.stderr}"
    )
    assert bbase.stdout == bsym.stdout, "corrupt export directory changed instruction output"
    assert not [r for r in parse_lines(bsym.stdout) if r[0] == "label"], (
        "corrupt export directory emitted labels"
    )


def check_real_macho(exe: Path, real: Path) -> None:
    otool = shutil.which("otool")
    if otool is None:
        return
    ref = run([otool, "-tV", str(real)])
    if ref.returncode != 0:
        return
    # Find the first `name:` label followed by an address row in otool output.
    lines = ref.stdout.splitlines()
    want_name = None
    want_addr = None
    for i, line in enumerate(lines[:-1]):
        m = re.fullmatch(r"([A-Za-z_.$][A-Za-z0-9_.$]*):", line.strip())
        if m and re.fullmatch(r"[0-9a-f]{16}", lines[i + 1].strip().split()[0]):
            want_name = m.group(1)
            want_addr = lines[i + 1].strip().split()[0]
            break
    if want_name is None:
        return

    sym = run([str(exe), "--no-config", "--disasm", "--disasm-symbols", "--color=never", str(real)])
    assert sym.returncode == 0, f"real Mach-O symbol disasm failed: {sym.stderr}"
    rows = parse_lines(sym.stdout)
    labels = [(addr, name) for kind, addr, name in rows if kind == "label"]
    assert (want_addr, want_name) in labels, (
        f"otool -tV label {(want_addr, want_name)} missing from --disasm-symbols "
        f"(first labels: {labels[:5]})"
    )
    print(f"symbol_labels: otool -tV matched {want_name} at {want_addr}")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--tatum-link", default=None)
    ap.add_argument("--real-macho", default=None)
    args = ap.parse_args()
    exe = Path(args.tatum).resolve()
    if not exe.is_file():
        print("symbol_labels: missing tatum, skipping", file=sys.stderr)
        return 77
    link_exe = Path(args.tatum_link).resolve() if args.tatum_link else None
    if link_exe is not None and not link_exe.is_file():
        link_exe = None

    with tempfile.TemporaryDirectory(prefix="tatum-disasm-symbols-") as td:
        tmp = Path(td)
        check_cli(exe, tmp)
        src = tmp / "p.asm"
        src.write_text(SOURCE, encoding="utf-8")
        for fmt in ("macho64", "elf64", "win64"):
            obj = tmp / f"p_{fmt}.o"
            p = run([str(exe), "--no-config", "-f", fmt, "-o", str(obj), str(src)])
            assert p.returncode == 0, f"assemble {fmt} failed: {p.stdout}\n{p.stderr}"
            check_symbols(exe, obj, f"{fmt} object", expect_symbols=True)

            # Flat override disables container symbol parsing.
            flat = run([str(exe), "--no-config", "--disasm", "--disasm-flat", "--disasm-symbols",
                        "--color=never", str(obj)])
            assert flat.returncode == 0, f"flat symbol disasm {fmt} failed: {flat.stderr}"
            assert not [r for r in parse_lines(flat.stdout) if r[0] == "label"], (
                f"flat mode emitted labels for {fmt}"
            )

            # tatum-link executables currently carry no symbol table; must stay clean.
            if link_exe is not None:
                image = tmp / f"p_{fmt}.exe"
                q = run([str(link_exe), "-o", str(image), "-e", "_start", str(obj)])
                assert q.returncode == 0, f"link {fmt} failed: {q.stdout}\n{q.stderr}"
                check_symbols(exe, image, f"{fmt} executable", expect_symbols=False)

        check_corrupt_symtab(exe, tmp)
        if link_exe is not None:
            check_pe_dll_exports(exe, link_exe, tmp)
            check_pe_codeview_labels(exe, link_exe, tmp)
        if args.real_macho:
            real = Path(args.real_macho).resolve()
            if real.is_file():
                check_real_macho(exe, real)

    print("symbol_labels: all cases passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
