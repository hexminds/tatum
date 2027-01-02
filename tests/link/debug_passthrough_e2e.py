#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""tatum-link `-g` debug passthrough end-to-end test (TC-465 / ADR-0282 Slice B).

Covers the widened `-g` contract decided by ADR-0282 D6/D7/D9:

- static ELF32 `-g`: `.symtab`/`.strtab` with ELF32 symbol encoding and the
  merged `.debug_*` sections, with the final entry VMA patched in;
- PE (PE32+ and PE32) `-g`: `.debug$S`/`.debug$T` kept as read-only info
  sections with `SECREL`/`SECTION` relocations applied, CodeView subsection
  headers well formed;
- PE multi-object `-g` (TC-525 / BUG-091): `.debug$S`/`.debug$T` from several
  objects merge into one conforming CodeView stream (one signature, merged
  STRTAB/FILECHKMS/LINES/SYMBOLS, rebased SECREL values and line offsets,
  deduplicated type records);
- negative paths: `-g` stays rejected (`LK009`) for OMF input, binary output,
  dynamic ELF `-l` links and `--target=kex`, with the message "only valid for
  ELF, PE or Mach-O output" for the format gate (ADR-0306 widened static
  Mach-O `-g`; ADR-0307 accepts dynamic Mach-O `-g`, covered by
  `macho_symtab_e2e`);
- without `-g` the same inputs produce no debug sections.

All assertions are structural; no host executable is required.
"""

import argparse
import os
import struct
import subprocess
import tempfile
from pathlib import Path

SKIP = 77

SECT_CNT_INITIALIZED_DATA = 0x00000040
SECT_LNK_INFO = 0x00000200
SECT_MEM_READ = 0x40000000
DEBUG_CHARS = SECT_CNT_INITIALIZED_DATA | SECT_LNK_INFO | SECT_MEM_READ

S_LABEL32 = 0x1105
LF_ARGLIST = 0x1201
LF_PROCEDURE = 0x1008

ELF32_SRC = """\
bits 32
section .text
global _start
_start:
    mov eax, 1
    ret
"""

PE64_SRC = """\
bits 64
section .text
global _start
global helper
_start:
    nop
helper:
    ret
"""

PE32_SRC = """\
bits 32
section .text
global _start
global helper
_start:
    nop
helper:
    ret
"""

MULTI_A_SRC = """\
bits 64
section .text
global _start
global helper
_start:
    nop
helper:
    ret
"""

MULTI_B_SRC = """\
bits 64
section .text
global third
third:
    mov eax, 3
    ret
"""

def u16(b, off):
    return struct.unpack_from("<H", b, off)[0]


def u32(b, off):
    return struct.unpack_from("<I", b, off)[0]


def run(cmd):
    return subprocess.run(cmd, capture_output=True, text=True)


def assemble(tatum, src, path, fmt, debug=False):
    path.write_text(src, encoding="utf-8")
    obj = path.with_suffix(".o")
    cmd = [tatum]
    if debug:
        cmd.append("-g")
    cmd += ["-f", fmt, "-o", str(obj), str(path)]
    p = run(cmd)
    assert p.returncode == 0, "assemble failed: %s\n%s\n%s" % (cmd, p.stdout, p.stderr)
    return obj


# ---------------------------------------------------------------- ELF parsing


def parse_elf32(data):
    assert data[:4] == b"\x7fELF", "missing ELF magic"
    assert data[4] == 1, "expected ELFCLASS32, got %d" % data[4]
    e_type = u16(data, 16)
    e_machine = u16(data, 18)
    entry = u32(data, 24)
    shoff = u32(data, 32)
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", data, 46)
    raw = [struct.unpack_from("<IIIIIIIIII", data, shoff + i * shentsize) for i in range(shnum)]
    strtab = data[raw[shstrndx][4]:raw[shstrndx][4] + raw[shstrndx][5]]

    def cstr(off):
        return strtab[off:strtab.index(b"\0", off)].decode("ascii", "replace")

    secs = [{"name": cstr(v[0]), "type": v[1], "flags": v[2], "addr": v[3], "offset": v[4],
             "size": v[5], "link": v[6], "info": v[7], "align": v[8], "entsize": v[9]}
            for v in raw]
    return {"type": e_type, "machine": e_machine, "entry": entry, "sections": secs}


def elf_sec(elf, name):
    for i, sh in enumerate(elf["sections"]):
        if sh["name"] == name:
            return i, sh
    return -1, None


def elf32_symtab(data, elf):
    idx, sym = elf_sec(elf, ".symtab")
    assert idx >= 0, "missing .symtab"
    assert sym["entsize"] == 16, "ELF32 .symtab entsize %d" % sym["entsize"]
    _, strt = elf_sec(elf, ".strtab")
    assert strt is not None, "missing .strtab"
    assert sym["link"] == elf["sections"].index(strt), "symtab sh_link mismatch"
    strtab = data[strt["offset"]:strt["offset"] + strt["size"]]
    out = {}
    for i in range(sym["size"] // 16):
        name, value, size, info, _other, shndx = struct.unpack_from(
            "<IIIBBH", data, sym["offset"] + i * 16)
        if not name:
            continue
        end = strtab.index(b"\0", name)
        out[strtab[name:end].decode("ascii", "replace")] = {
            "value": value, "size": size, "bind": info >> 4, "type": info & 0xF,
            "shndx": shndx,
        }
    return out


# ---------------------------------------------------------------- PE parsing


def parse_pe(data):
    assert data[:2] == b"MZ", "missing MZ magic"
    pe = u32(data, 0x3C)
    assert data[pe:pe + 4] == b"PE\0\0", "missing PE signature"
    coff = pe + 4
    nsec = u16(data, coff + 2)
    optsz = u16(data, coff + 16)
    opt = coff + 20
    magic = u16(data, opt)
    sh = opt + optsz
    secs = []
    for i in range(nsec):
        base = sh + i * 40
        name = data[base:base + 8].rstrip(b"\0").decode("ascii", "replace")
        vsz, va, rsz, ro = struct.unpack_from("<IIII", data, base + 8)
        chars = u32(data, base + 36)
        secs.append({"name": name, "vsize": vsz, "va": va, "rsize": rsz, "raw": ro,
                     "chars": chars, "number": i + 1})
    return {"magic": magic, "sections": secs}


def pe_sec(pe, name):
    for sh in pe["sections"]:
        if sh["name"] == name:
            return sh
    return None


def pe_section_data(data, sh):
    return data[sh["raw"]:sh["raw"] + sh["vsize"]]


def cv_subsections(blob):
    """Walk CodeView debug-subsections (kind u32, length u32, 4-byte aligned)."""
    assert u32(blob, 0) == 4, "missing CodeView signature"
    out = []
    p = 4
    while p + 8 <= len(blob):
        kind, ln = struct.unpack_from("<II", blob, p)
        assert ln <= len(blob) - p - 8, "subsection 0x%x length out of range" % kind
        out.append((kind, blob[p + 8:p + 8 + ln]))
        p = (p + 8 + ln + 3) & ~3
    assert p >= len(blob) - 3, "subsection walk left %d trailing bytes" % (len(blob) - p)
    return out


def cv_symbols(payload):
    out = []
    p = 0
    while p + 2 <= len(payload):
        rl = u16(payload, p)
        assert rl >= 2 and p + 2 + rl <= len(payload), "symbol record out of range"
        kind = u16(payload, p + 2)
        out.append((kind, payload[p + 4:p + 2 + rl]))
        p += 2 + rl
    return out


def cv_labels(section_data):
    labels = {}
    for kind, payload in cv_subsections(section_data):
        if kind != 0xF1:
            continue
        for rk, body in cv_symbols(payload):
            if rk != S_LABEL32:
                continue
            # BUG-092 canonical layout: offset u32 @0, segment u16 @4, flags u8 @6, name @7.
            secrel, seg = struct.unpack_from("<IH", body, 0)
            flags = body[6]
            name = body[7:body.index(b"\0", 7)].decode("ascii", "replace")
            labels[name] = (flags, secrel, seg)
    return labels


# ---------------------------------------------------------------- checks


def check_elf32(tatum, link, tmp):
    src = tmp / "dbg32.asm"
    obj = assemble(tatum, ELF32_SRC, src, "elf32", debug=True)
    out = tmp / "dbg32.elf"
    p = run([link, "-g", "-o", str(out), "-e", "_start", str(obj)])
    assert p.returncode == 0, "ELF32 -g link failed\n%s\n%s" % (p.stdout, p.stderr)
    data = out.read_bytes()
    elf = parse_elf32(data)
    assert elf["type"] == 2 and elf["machine"] == 3, "not ELF32 i386 ET_EXEC"

    syms = elf32_symtab(data, elf)
    assert "_start" in syms, "missing _start in ELF32 .symtab"
    s = syms["_start"]
    assert s["bind"] == 1, "start bind %d" % s["bind"]
    assert s["value"] == elf["entry"], "start value 0x%x != entry 0x%x" % (
        s["value"], elf["entry"])
    text_idx, text = elf_sec(elf, ".text")
    assert s["shndx"] == text_idx, "start shndx %d != .text %d" % (s["shndx"], text_idx)

    for name in (".debug_abbrev", ".debug_info", ".debug_line", ".debug_aranges"):
        idx, sh = elf_sec(elf, name)
        assert sh is not None, "missing %s" % name
        assert sh["flags"] == 0 and sh["addr"] == 0, "%s must be non-alloc" % name
        assert sh["size"] > 0, "%s is empty" % name
        assert idx > text_idx, "%s must follow alloc sections" % name

    entry_le = struct.pack("<I", elf["entry"])
    for name in (".debug_info", ".debug_line", ".debug_aranges"):
        _, sh = elf_sec(elf, name)
        blob = data[sh["offset"]:sh["offset"] + sh["size"]]
        assert blob.find(entry_le) >= 0, "%s does not carry entry VMA" % name

    # Repeat link must be byte-identical.
    out2 = tmp / "dbg32_again.elf"
    p = run([link, "-g", "-o", str(out2), "-e", "_start", str(obj)])
    assert p.returncode == 0 and out2.read_bytes() == data, "ELF32 -g not reproducible"

    # Without -g: no .symtab and no .debug_* sections in the image.
    plain = tmp / "plain32.elf"
    p = run([link, "-o", str(plain), "-e", "_start", str(obj)])
    assert p.returncode == 0, p.stderr
    plain_elf = parse_elf32(plain.read_bytes())
    names = [sh["name"] for sh in plain_elf["sections"]]
    assert ".symtab" not in names and ".strtab" not in names, names
    assert not any(n.startswith(".debug_") for n in names), names


def check_pe(tatum, link, tmp, tag, fmt, bits, expect_magic, helper_off):
    src = tmp / ("dbg_%s.asm" % tag)
    obj = assemble(tatum, PE64_SRC if bits == 64 else PE32_SRC, src, fmt, debug=True)
    out = tmp / ("dbg_%s.exe" % tag)
    p = run([link, "-g", "-o", str(out), "-e", "_start", str(obj)])
    assert p.returncode == 0, "%s -g link failed\n%s\n%s" % (tag, p.stdout, p.stderr)
    data = out.read_bytes()
    pe = parse_pe(data)
    assert pe["magic"] == expect_magic, "%s magic 0x%x" % (tag, pe["magic"])

    names = [sh["name"] for sh in pe["sections"]]
    assert ".debug$S" in names and ".debug$T" in names, names
    ds = pe_sec(pe, ".debug$S")
    dt = pe_sec(pe, ".debug$T")
    for sh in (ds, dt):
        assert sh["chars"] == DEBUG_CHARS, "%s %s chars 0x%x" % (tag, sh["name"], sh["chars"])
        assert sh["vsize"] > 0 and sh["rsize"] > 0, "%s empty" % sh["name"]
        assert sh["va"] > 0, "%s has no RVA" % sh["name"]
    assert names.index(".debug$S") < names.index(".debug$T"), names
    assert names.index(".debug$S") > names.index(".text"), names

    # CodeView data: signature + subsections walk cleanly; S_LABEL32 records
    # carry the final SECREL (offset inside .text) and SECTION (1-based .text).
    labels = cv_labels(pe_section_data(data, ds))
    assert "_start" in labels and "helper" in labels, labels
    assert labels["_start"] == (0, 0, 1), labels["_start"]
    assert labels["helper"] == (0, helper_off, 1), labels["helper"]

    # .debug$T: signature + LF_ARGLIST + LF_PROCEDURE type records.
    tdata = pe_section_data(data, dt)
    assert u32(tdata, 0) == 4, "missing CodeView signature in .debug$T"
    kinds = []
    p2 = 4
    while p2 + 4 <= len(tdata):
        ln = u16(tdata, p2)
        if ln < 2:
            break
        kinds.append(u16(tdata, p2 + 2))
        p2 += 2 + ln
    assert LF_ARGLIST in kinds and LF_PROCEDURE in kinds, kinds

    # Repeat link must be byte-identical.
    out2 = tmp / ("dbg_%s_again.exe" % tag)
    p = run([link, "-g", "-o", str(out2), "-e", "_start", str(obj)])
    assert p.returncode == 0 and out2.read_bytes() == data, "%s -g not reproducible" % tag

    # Without -g: CodeView sections are dropped.
    plain = tmp / ("plain_%s.exe" % tag)
    p = run([link, "-o", str(plain), "-e", "_start", str(obj)])
    assert p.returncode == 0, p.stderr
    plain_pe = parse_pe(plain.read_bytes())
    pnames = [sh["name"] for sh in plain_pe["sections"]]
    assert ".debug$S" not in pnames and ".debug$T" not in pnames, pnames


def check_pe_multi(tatum, link, tmp):
    """TC-525 / BUG-091: multiple -g objects merge into one CodeView stream."""
    src_a = tmp / "multi_a.asm"
    src_b = tmp / "multi_b.asm"
    obj_a = assemble(tatum, MULTI_A_SRC, src_a, "win64", debug=True)
    obj_b = assemble(tatum, MULTI_B_SRC, src_b, "win64", debug=True)
    out = tmp / "multi.exe"
    p = run([link, "-g", "-o", str(out), "-e", "_start", str(obj_a), str(obj_b)])
    assert p.returncode == 0, "multi -g link failed\n%s\n%s" % (p.stdout, p.stderr)
    data = out.read_bytes()
    pe = parse_pe(data)
    names = [sh["name"] for sh in pe["sections"]]
    assert ".debug$S" in names and ".debug$T" in names, names
    ds = pe_sec(pe, ".debug$S")
    dt = pe_sec(pe, ".debug$T")
    text = pe_sec(pe, ".text")

    # One signature, exactly one subsection of each kind, canonical order.
    blob = pe_section_data(data, ds)
    subs = cv_subsections(blob)
    kinds = [kind for kind, _ in subs]
    assert kinds == [0xF3, 0xF4, 0xF2, 0xF1], kinds
    by_kind = dict(subs)

    # STRTAB: 00 + both source names, each NUL terminated.
    strtab = by_kind[0xF3]
    assert strtab[:1] == b"\0", "STRTAB must start with NUL"
    name_a = str(src_a).encode()
    name_b = str(src_b).encode()
    assert name_a in strtab and name_b in strtab, strtab
    off_a = strtab.index(name_a)
    off_b = strtab.index(name_b)
    file_names = [x for x in strtab[1:].split(b"\0") if x]
    assert sorted(file_names) == sorted([name_a, name_b]), file_names

    # FILECHKMS: two 24-byte entries whose NameIndex is the merged STRTAB offset.
    chk = by_kind[0xF4]
    assert len(chk) == 48, "merged FILECHKMS length %d" % len(chk)
    assert u16(chk, 4) == 0x0110 and u16(chk, 28) == 0x0110, "bad checksum kind"
    assert u32(chk, 0) == off_a and u32(chk, 24) == off_b, "NameIndex not remapped"

    # LINES: one source file block per input, second block rebased by its
    # .text chunk base (16-byte aligned after the 2-byte first .text).
    lines = by_kind[0xF2]
    off_field, seg_field, code_size = struct.unpack_from("<III", lines, 0)
    assert off_field == 0, "LINES header offset 0x%x" % off_field
    assert seg_field & 0xFFFF == 1, "LINES header section %d" % (seg_field & 0xFFFF)
    assert code_size == text["vsize"], "LINES code size 0x%x != .text 0x%x" % (
        code_size, text["vsize"])
    blocks = []
    pos = 12
    while pos < len(lines):
        f4_off, num_lines, bsize = struct.unpack_from("<III", lines, pos)
        assert bsize >= 12 and (bsize - 12) % 8 == 0, "bad line block size %d" % bsize
        assert pos + bsize <= len(lines), "line block out of range"
        pairs = []
        for k in range((bsize - 12) // 8):
            poff = pos + 12 + k * 8
            pairs.append((u32(lines, poff), u32(lines, poff + 4)))
        blocks.append((f4_off, num_lines, pairs))
        pos += bsize
    assert len(blocks) == 2, "expected 2 line blocks, got %d" % len(blocks)
    assert [b[0] for b in blocks] == [0, 24], (
        "line block file refs %s" % [b[0] for b in blocks])
    assert blocks[0][2] == [(0, 0x80000006), (1, 0x80000008)], blocks[0][2]
    assert blocks[1][2] == [(16, 0x80000005), (21, 0x80000006)], blocks[1][2]

    # SYMBOLS: every object's S_LABEL32 survives with merged .text offsets.
    labels = cv_labels(blob)
    assert labels.get("_start") == (0, 0, 1), labels.get("_start")
    assert labels.get("helper") == (0, 1, 1), labels.get("helper")
    assert labels.get("third") == (0, 16, 1), labels.get("third")

    # .debug$T: one signature, duplicate LF_ARGLIST/LF_PROCEDURE records dropped.
    tdata = pe_section_data(data, dt)
    assert u32(tdata, 0) == 4, "missing CodeView signature in merged .debug$T"
    recs = []
    p2 = 4
    while p2 < len(tdata):
        ln = u16(tdata, p2)
        assert ln >= 2 and p2 + 2 + ln <= len(tdata), "type record out of range"
        recs.append(tdata[p2:p2 + 2 + ln])
        p2 += 2 + ln
    assert [u16(r, 2) for r in recs] == [LF_ARGLIST, LF_PROCEDURE], (
        [u16(r, 2) for r in recs])

    # The merged .debug$T equals the single-object stream, and a single-object
    # -g link keeps only its own labels.
    single = tmp / "multi_single.exe"
    p = run([link, "-g", "-o", str(single), "-e", "_start", str(obj_a)])
    assert p.returncode == 0, "single -g link failed\n%s\n%s" % (p.stdout, p.stderr)
    single_data = single.read_bytes()
    single_pe = parse_pe(single_data)
    st = pe_sec(single_pe, ".debug$T")
    assert pe_section_data(single_data, st) == tdata, "merged .debug$T differs from single"
    single_labels = cv_labels(pe_section_data(single_data, pe_sec(single_pe, ".debug$S")))
    assert sorted(single_labels) == ["_start", "helper"], single_labels

    # Repeat link must be byte-identical.
    out2 = tmp / "multi_again.exe"
    p = run([link, "-g", "-o", str(out2), "-e", "_start", str(obj_a), str(obj_b)])
    assert p.returncode == 0 and out2.read_bytes() == data, "multi -g not reproducible"


def check_pe_dyn(tatum, link, tmp):
    """ADR-0315: PE32+ -g with -l kernel32 keeps CodeView .debug$S/.debug$T and .idata."""
    src = """\
bits 64
extern ExitProcess
section .text
global _start
_start:
    sub rsp, 40
    mov ecx, 42
    call ExitProcess
"""
    obj = assemble(tatum, src, tmp / "pedyn.asm", "win64", debug=True)
    extra = []
    if os.name != "nt":
        stub_obj = assemble(
            tatum,
            "bits 64\nsection .text\nglobal stub\nstub:\n    ret\n",
            tmp / "k32_stub.asm",
            "win64",
        )
        k32_def = tmp / "kernel32.def"
        k32_def.write_text("LIBRARY kernel32\nEXPORTS\n  ExitProcess=stub\n", encoding="utf-8")
        k32_dll = tmp / "kernel32.dll"
        p = run([link, "-shared", "--image-base", "0x190000000", "--def", str(k32_def),
                 "-o", str(k32_dll), str(stub_obj)])
        assert p.returncode == 0, "synth kernel32.dll failed\n%s\n%s" % (p.stdout, p.stderr)
        extra = ["-L", str(tmp)]

    out_g = tmp / "pedyn_g.exe"
    p = run([link, "-g", "--image-base", "0x400000", "--subsystem", "console",
             "-o", str(out_g), "-e", "_start", *extra, "-l", "kernel32", str(obj)])
    assert p.returncode == 0, "PE -g -l kernel32 link failed\n%s\n%s" % (p.stdout, p.stderr)
    data = out_g.read_bytes()
    pe = parse_pe(data)
    names = [sh["name"] for sh in pe["sections"]]
    assert ".idata" in names, names
    assert ".debug$S" in names and ".debug$T" in names, names
    ds = pe_sec(pe, ".debug$S")
    blob = pe_section_data(data, ds)
    assert u32(blob, 0) == 4, "missing CodeView signature in PE -g -l .debug$S"
    labels = cv_labels(blob)
    assert "_start" in labels, labels

    # Without -g: .idata present, no CodeView sections emitted.
    out_plain = tmp / "pedyn_plain.exe"
    p = run([link, "--image-base", "0x400000", "--subsystem", "console",
             "-o", str(out_plain), "-e", "_start", *extra, "-l", "kernel32", str(obj)])
    assert p.returncode == 0, "PE plain -l kernel32 link failed\n%s\n%s" % (p.stdout, p.stderr)
    plain_names = [sh["name"] for sh in parse_pe(out_plain.read_bytes())["sections"]]
    assert ".idata" in plain_names, plain_names
    assert ".debug$S" not in plain_names and ".debug$T" not in plain_names, plain_names

    if os.name == "nt":
        p = run([str(out_g)])
        assert p.returncode == 42, "PE -g -l kernel32 exited %d, expected 42" % p.returncode


def check_negatives(tatum, link, tmp):
    e64 = assemble(tatum, "bits 64\nsection .text\nglobal _start\n_start:\n    ret\n",
                   tmp / "neg64.asm", "elf64")
    w64 = assemble(tatum, PE64_SRC, tmp / "negw64.asm", "win64")
    omf = assemble(tatum, "bits 16\nsection .text\n_start:\n    ret\n",
                   tmp / "negomf.asm", "omf")

    # OMF input: format gate rejects -g with the widened message (ADR-0306 D1).
    p = run([link, "-g", "-o", str(tmp / "gomf.out"), "-e", "_start", str(omf)])
    assert p.returncode == 2 and "LK009" in p.stderr, (p.returncode, p.stderr)
    assert "only valid for ELF, PE or Mach-O output" in p.stderr, p.stderr

    # Binary output.
    p = run([link, "-g", "--oformat=binary", "-o", str(tmp / "gbin"), "-e", "_start",
             str(e64)])
    assert p.returncode == 2 and "LK009" in p.stderr, (p.returncode, p.stderr)

    # Dynamic ELF link: static-only for ELF (ADR-0315 D1).
    p = run([link, "-g", "-l", "c", "-o", str(tmp / "gdyn.elf"), "-e", "_start", str(e64)])
    assert p.returncode == 2 and "LK009" in p.stderr, (p.returncode, p.stderr)
    assert "only valid for static ELF output" in p.stderr, p.stderr

    # --target=kex.
    p = run([link, "--target=kex", "--image-base=0x400000", "-g", "-o", str(tmp / "gkex"),
             "-e", "_start", str(w64)])
    assert p.returncode == 2 and "LK009" in p.stderr, (p.returncode, p.stderr)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--link", required=True)
    ap.add_argument("--tmp", default=None)
    args = ap.parse_args()

    if not os.path.isfile(args.tatum) or not os.path.isfile(args.link):
        print("debug_passthrough_e2e: missing tatum or tatum-link, skipping")
        return SKIP

    tmp = Path(args.tmp) if args.tmp else Path(tempfile.mkdtemp(prefix="tatum_dbg_pass_"))
    tmp.mkdir(parents=True, exist_ok=True)
    try:
        check_elf32(args.tatum, args.link, tmp)
        check_pe(args.tatum, args.link, tmp, "pe64", "win64", 64, 0x20B, 1)
        check_pe(args.tatum, args.link, tmp, "pe32", "win32", 32, 0x10B, 1)
        check_pe_multi(args.tatum, args.link, tmp)
        check_pe_dyn(args.tatum, args.link, tmp)
        check_negatives(args.tatum, args.link, tmp)
    except AssertionError as e:
        print("debug_passthrough_e2e: FAIL: %s" % e)
        return 1
    print("debug_passthrough_e2e: PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
