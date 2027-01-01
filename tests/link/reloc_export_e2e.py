#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""tatum-link PE ASLR / DLL exports and ELF64 PIE / -shared end-to-end test
(TC-464 / ADR-0280).

All expectations are derived by hand from ADR-0280 D1-D4 (PE/COFF spec
base-relocation and export-directory layouts, System V AMD64 ET_DYN rules)
and the section/symbol sizes of the assembled input objects; no external
linker is used as an oracle. Structural assertions run on every host; the
Windows DLL is additionally loaded with ctypes (LoadLibrary) and the Linux
static PIE is executed when the host allows it.
"""

import argparse
import ctypes
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

SKIP = 77
PT_LOAD = 1
PT_DYNAMIC = 2
PT_INTERP = 3
PT_GNU_STACK = 0x6474E551


def u16(b, off):
    return struct.unpack_from("<H", b, off)[0]


def u32(b, off):
    return struct.unpack_from("<I", b, off)[0]


def u64(b, off):
    return struct.unpack_from("<Q", b, off)[0]


def run(cmd, cwd=None):
    return subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)


# --------------------------------------------------------------------------
# ELF64 parsing helpers
# --------------------------------------------------------------------------
def parse_elf(data):
    assert data[:4] == b"\x7fELF", "missing ELF magic"
    assert data[4] == 2, "not ELF64"
    e_type = u16(data, 16)
    e_machine = u16(data, 18)
    e_entry = u64(data, 24)
    phoff = u64(data, 32)
    shoff = u64(data, 40)
    phentsize = u16(data, 54)
    phnum = u16(data, 56)
    shentsize = u16(data, 58)
    shnum = u16(data, 60)
    shstrndx = u16(data, 62)
    phdrs = []
    for i in range(phnum):
        base = phoff + i * phentsize
        phdrs.append({
            "type": u32(data, base), "flags": u32(data, base + 4),
            "offset": u64(data, base + 8), "vaddr": u64(data, base + 16),
            "paddr": u64(data, base + 24), "filesz": u64(data, base + 32),
            "memsz": u64(data, base + 40), "align": u64(data, base + 48),
        })
    raw_sh = []
    for i in range(shnum):
        base = shoff + i * shentsize
        raw_sh.append({
            "name_off": u32(data, base), "type": u32(data, base + 4),
            "flags": u64(data, base + 8), "addr": u64(data, base + 16),
            "offset": u64(data, base + 24), "size": u64(data, base + 32),
            "link": u32(data, base + 40), "info": u32(data, base + 44),
            "align": u64(data, base + 48), "entsize": u64(data, base + 56),
        })
    shstr = raw_sh[shstrndx]
    strtab = data[shstr["offset"]:shstr["offset"] + shstr["size"]]

    def cstr(off):
        end = strtab.index(b"\0", off)
        return strtab[off:end].decode("ascii", "replace")

    sections = []
    for sh in raw_sh:
        sh = dict(sh)
        sh["name"] = cstr(sh["name_off"]) if sh["name_off"] < len(strtab) else ""
        sections.append(sh)
    return {"type": e_type, "machine": e_machine, "entry": e_entry,
            "phdrs": phdrs, "sections": sections, "data": data}


def sec_by_name(elf, name):
    for sh in elf["sections"]:
        if sh["name"] == name:
            return sh
    return None


def dyn_entries(elf, data):
    sh = sec_by_name(elf, ".dynamic")
    assert sh is not None, "missing .dynamic"
    out = []
    for k in range(0, sh["size"], 16):
        tag, val = struct.unpack_from("<QQ", data, sh["offset"] + k)
        out.append((tag, val))
    return out


def dyn_by_tag(entries, tag):
    return [v for t, v in entries if t == tag]


def dynsym(elf, data):
    sh = sec_by_name(elf, ".dynsym")
    assert sh is not None, "missing .dynsym"
    strsh = elf["sections"][sh["link"]]
    strtab = data[strsh["offset"]:strsh["offset"] + strsh["size"]]
    out = []
    for k in range(0, sh["size"], 24):
        nm, info, other, shndx, val, sz = struct.unpack_from("<IBBHQQ", data, sh["offset"] + k)
        end = strtab.index(b"\0", nm)
        out.append({"name": strtab[nm:end].decode("ascii", "replace"),
                    "info": info, "shndx": shndx, "value": val})
    return out


def rela_dyn(elf, data):
    sh = sec_by_name(elf, ".rela.dyn")
    if sh is None:
        return []
    out = []
    for k in range(0, sh["size"], 24):
        off, info, add = struct.unpack_from("<QQq", data, sh["offset"] + k)
        out.append({"offset": off, "type": info & 0xFFFFFFFF, "sym": info >> 32,
                    "addend": add})
    return out


# --------------------------------------------------------------------------
# PE parsing helpers
# --------------------------------------------------------------------------
def parse_pe(data):
    assert data[:2] == b"MZ", "missing MZ"
    pe = u32(data, 0x3C)
    assert data[pe:pe + 4] == b"PE\0\0", "missing PE signature"
    machine = u16(data, pe + 4)
    nsec = u16(data, pe + 6)
    optsz = u16(data, pe + 20)
    chars = u16(data, pe + 22)
    opt = pe + 24
    magic = u16(data, opt)
    dd = opt + (96 if magic == 0x10B else 112)
    dirs = []
    for i in range(16):
        dirs.append((u32(data, dd + i * 8), u32(data, dd + i * 8 + 4)))
    sh = opt + optsz
    sections = []
    for i in range(nsec):
        base = sh + i * 40
        name = data[base:base + 8].rstrip(b"\0").decode("ascii", "replace")
        sections.append({
            "name": name, "vsize": u32(data, base + 8), "rva": u32(data, base + 12),
            "rawsize": u32(data, base + 16), "rawoff": u32(data, base + 20),
            "chars": u32(data, base + 36)})
    return {"machine": machine, "chars": chars, "magic": magic, "opt": opt,
            "entry": u32(data, opt + 16), "dirs": dirs, "sections": sections,
            "size_of_image": u32(data, opt + 56)}


def pe_section(pe, name):
    for s in pe["sections"]:
        if s["name"] == name:
            return s
    return None


def rva_to_off(pe, data, rva):
    for s in pe["sections"]:
        if s["rva"] <= rva < s["rva"] + max(s["vsize"], s["rawsize"], 1):
            return s["rawoff"] + (rva - s["rva"])
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--link", required=True)
    args = ap.parse_args()

    if not Path(args.tatum).is_file() or not Path(args.link).is_file():
        print("reloc_export_e2e: missing tatum or tatum-link, skipping")
        return SKIP

    with tempfile.TemporaryDirectory(prefix="tatum-link-reloc-export-") as tmp:
        tmp = Path(tmp)

        def asm(name, text, fmt="elf64"):
            src = tmp / (name + ".asm")
            src.write_text(text, encoding="utf-8")
            obj = tmp / (name + ".o")
            p = run([args.tatum, "-f", fmt, "-o", str(obj), str(src)])
            assert p.returncode == 0, "assemble %s failed\n%s\n%s" % (name, p.stdout, p.stderr)
            return obj

        def link(out, *extra, objs, expect_rc=0, expect_code=None):
            cmd = [args.link, "-o", str(out), *extra, *[str(o) for o in objs]]
            p = run(cmd)
            assert p.returncode == expect_rc, "link rc %d != %d: %s\n%s\n%s" % (
                p.returncode, expect_rc, " ".join(cmd), p.stdout, p.stderr)
            if expect_code:
                assert expect_code in p.stderr, "expected %s in: %s" % (expect_code, p.stderr)
            return p

        # ==================================================================
        # ELF64 -shared
        # ==================================================================
        elf_lib = asm("elf_lib", """bits 64
global g1
global ptr
section .text
g1:
    mov eax, 5
    ret
section .data
ptr:
    dq g1
""")
        obj_bytes = elf_lib.read_bytes()
        so_out = tmp / "libx.so"
        link(so_out, "-shared", objs=[elf_lib])
        data = so_out.read_bytes()
        img = parse_elf(data)
        text_rva = sec_by_name(img, ".text")["addr"]
        data_rva = sec_by_name(img, ".data")["addr"]
        assert text_rva != 0 and data_rva != 0, "sections must be mapped in the image"
        assert img["type"] == 3, "ET_DYN expected, got %d" % img["type"]
        assert img["machine"] == 62
        assert img["entry"] == 0, "e_entry must be 0 for -shared without -e"
        names = [s["name"] for s in img["sections"]]
        for need in (".dynsym", ".dynstr", ".rela.dyn", ".dynamic"):
            assert need in names, "missing %s" % need
        syms = dynsym(img, data)
        assert syms[0]["name"] == "", "first .dynsym entry must be the null symbol"
        sname = {s["name"]: s for s in syms if s["name"]}
        assert "g1" in sname and "ptr" in sname, "all global definitions must be exported"
        assert sname["g1"]["value"] == text_rva, "st_value is the base-relative VMA"
        g1_sh = img["sections"][sname["g1"]["shndx"]]
        assert g1_sh["name"] == ".text", "st_shndx must map to the output section"
        assert sname["ptr"]["value"] == data_rva
        assert (sname["g1"]["info"] >> 4) == 1, "STB_GLOBAL expected"
        dyn = dyn_entries(img, data)
        sonames = dyn_by_tag(dyn, 14)
        assert len(sonames) == 1, "DT_SONAME must default to the output basename"
        dstr = sec_by_name(img, ".dynstr")
        strtab = data[dstr["offset"]:dstr["offset"] + dstr["size"]]
        soff = sonames[0]
        assert strtab[soff:strtab.index(b"\0", soff)] == b"libx.so", \
            "DT_SONAME string must be the output basename"
        assert dyn_by_tag(dyn, 7), "DT_RELA expected"
        assert dyn_by_tag(dyn, 8) == [sec_by_name(img, ".rela.dyn")["size"]], "DT_RELASZ"
        assert dyn_by_tag(dyn, 9) == [24], "DT_RELAENT"
        relas = rela_dyn(img, data)
        assert len(relas) == 1, "one .rela.dyn entry for dq g1: %r" % relas
        r = relas[0]
        assert r["offset"] == data_rva, "r_offset is the field VA"
        assert r["type"] == 1, "exported global against R_X86_64_64 -> R_X86_64_64"
        assert syms[r["sym"]]["name"] == "g1", "symbol index points at the .dynsym entry"
        assert r["addend"] == 0
        alt = tmp / "r2"
        alt.mkdir()
        assert run([args.link, "-o", str(alt / "libx.so"), "-shared",
                    str(elf_lib)]).returncode == 0
        assert (alt / "libx.so").read_bytes() == data, "shared output is not reproducible"

        # --export restricts the exported set: ptr only -> g1 is local -> RELATIVE.
        so_exp = tmp / "liby.so"
        link(so_exp, "-shared", "--export", "ptr", objs=[elf_lib])
        adata = so_exp.read_bytes()
        aimg = parse_elf(adata)
        asyms = [s for s in dynsym(aimg, adata) if s["name"]]
        assert [s["name"] for s in asyms] == ["ptr"], "--export must restrict .dynsym"
        arelas = rela_dyn(aimg, adata)
        assert len(arelas) == 1
        assert arelas[0]["type"] == 8, "__shared local symbol -> R_X86_64_RELATIVE"
        assert arelas[0]["addend"] == text_rva, "R_X86_64_RELATIVE addend is S + A"
        assert arelas[0]["sym"] == 0, "RELATIVE has no symbol index"
        assert dyn_by_tag(dyn_entries(aimg, adata), 0x6FFFFFF9) == [1], "DT_RELACOUNT"

        # --soname overrides the DT_SONAME string.
        so_soname = tmp / "libz.so"
        link(so_soname, "-shared", "--soname", "libz.so.1", objs=[elf_lib])
        zdata = so_soname.read_bytes()
        zimg = parse_elf(zdata)
        zdyn = dyn_entries(zimg, zdata)
        zs = dyn_by_tag(zdyn, 14)
        assert len(zs) == 1, "explicit --soname"
        zstr = sec_by_name(zimg, ".dynstr")
        ztab = zdata[zstr["offset"]:zstr["offset"] + zstr["size"]]
        assert ztab[zs[0]:ztab.index(b"\0", zs[0])] == b"libz.so.1", "soname bytes"

        # ==================================================================
        # ELF64 -pie
        # ==================================================================
        pie_out = tmp / "pie.elf"
        link(pie_out, "-pie", "-e", "g1", objs=[elf_lib])
        pdata = pie_out.read_bytes()
        pimg = parse_elf(pdata)
        ptext_addr = sec_by_name(pimg, ".text")["addr"]
        pdata_addr = sec_by_name(pimg, ".data")["addr"]
        assert pimg["type"] == 3, "PIE must be ET_DYN"
        assert pimg["entry"] == ptext_addr, "e_entry is the base-relative entry"
        psyms = [s for s in dynsym(pimg, pdata) if s["name"]]
        assert psyms == [], "-pie .dynsym contains only imported symbols"
        prelas = rela_dyn(pimg, pdata)
        assert len(prelas) == 1
        assert prelas[0]["type"] == 8, "R_X86_64_64 against a defined symbol -> RELATIVE"
        assert prelas[0]["offset"] == pdata_addr
        assert prelas[0]["addend"] == ptext_addr
        pdyn = dyn_entries(pimg, pdata)
        assert 0x6FFFFFFB in [t for t, _ in pdyn], "DT_FLAGS_1 must be present for -pie"
        assert dyn_by_tag(pdyn, 0x6FFFFFFB) == [0x08000000], "DF_1_PIE"
        assert dyn_by_tag(pdyn, 14) == [], "-pie omits DT_SONAME unless --soname is given"
        assert all(p["type"] != PT_INTERP for p in pimg["phdrs"]), \
            "static PIE has no PT_INTERP without imports"
        assert any(p["type"] == PT_DYNAMIC for p in pimg["phdrs"])

        # -pie --soname keeps the given soname.
        pie_so = tmp / "pie2.elf"
        link(pie_so, "-pie", "-e", "g1", "--soname", "my.pie", objs=[elf_lib])
        pimg2 = parse_elf(pie_so.read_bytes())
        assert 14 in [t for t, _ in dyn_entries(pimg2, pie_so.read_bytes())]

        # -pie with -e on an undefined symbol -> LK010.
        bad = tmp / "bad.out"
        link(bad, "-pie", "-e", "no_such_entry", objs=[elf_lib], expect_rc=1,
             expect_code="LK010")

        # ==================================================================
        # ELF64 negative paths: LK035, LK009
        # ==================================================================
        abs32_obj = asm("abs32", """bits 64
global g1
section .text
g1:
    mov eax, [abs g1]
    ret
""")
        link(bad, "-shared", objs=[abs32_obj], expect_rc=1, expect_code="LK035")
        # ADR-0280 D4: R_X86_64_32S is fine in -pie (it becomes R_X86_64_RELATIVE).
        ok_pie = tmp / "abs32pie.elf"
        link(ok_pie, "-pie", "-e", "g1", objs=[abs32_obj])
        assert len(rela_dyn(parse_elf(ok_pie.read_bytes()), ok_pie.read_bytes())) >= 1

        elf32 = asm("elf32", "bits 32\nsection .text\nglobal _start\n_start:\n    ret\n",
                    fmt="elf32")
        link(bad, "-shared", objs=[elf32], expect_rc=2, expect_code="LK009")
        link(bad, "-shared", "-pie", "-e", "g1", objs=[elf_lib], expect_rc=2, expect_code="LK009")
        link(bad, "-pie", objs=[elf_lib], expect_rc=2, expect_code="LK009")
        link(bad, "--reloc", "-e", "g1", objs=[elf_lib], expect_rc=2, expect_code="LK009")
        link(bad, "--export", "g1", objs=[elf_lib], expect_rc=2, expect_code="LK009")
        link(bad, "--soname", "x.so", "-e", "g1", objs=[elf_lib], expect_rc=2,
             expect_code="LK009")
        link(bad, "-shared", "--lma-base", "0x1000", objs=[elf_lib], expect_rc=2,
             expect_code="LK009")
        script = tmp / "s.ld"
        script.write_text("ENTRY(g1)\nSECTIONS { .text 0x1000 : { *(.text) } }\n",
                          encoding="utf-8")
        link(bad, "-shared", "-T", str(script), objs=[elf_lib], expect_rc=2,
             expect_code="LK009")
        link(bad, "-shared", "--export", "no_such_export", objs=[elf_lib], expect_rc=1,
             expect_code="LK010")

        # ==================================================================
        # PE32+ -shared DLL with --def exports and .reloc
        # ==================================================================
        pe_obj = asm("pe_lib", """bits 64
global add1
section .text
add1:
    mov eax, ecx
    add eax, 1
    ret
section .data
global gptr
gptr:
    dq add1
""", fmt="win64")
        pe_def = tmp / "lib.def"
        pe_def.write_text(
            "; test exports\n"
            "LIBRARY testdll\n"
            "EXPORTS\n"
            "  add1\n"
            "  plus1=add1 @5\n", encoding="utf-8")
        dll_path = tmp / "testdll.dll"
        link(dll_path, "-shared", "--def", str(pe_def), objs=[pe_obj])
        ddata = dll_path.read_bytes()
        pe = parse_pe(ddata)
        assert pe["machine"] == 0x8664 and pe["magic"] == 0x20B
        assert pe["chars"] & 0x2000, "IMAGE_FILE_DLL must be set for -shared"
        assert not (pe["chars"] & 0x0001), "RELOCS_STRIPPED must be cleared when .reloc exists"
        assert pe["entry"] == 0, "DLL AddressOfEntryPoint is 0 without -e"
        ed_sec = pe_section(pe, ".edata")
        rl_sec = pe_section(pe, ".reloc")
        assert ed_sec is not None and rl_sec is not None
        assert pe["dirs"][0] == (ed_sec["rva"], ed_sec["vsize"]), \
            "data directory 0 must point at .edata: %r vs %r" % (pe["dirs"][0], ed_sec)
        assert pe["dirs"][5] == (rl_sec["rva"], rl_sec["vsize"]), "data directory 5 = .reloc"

        ed = rva_to_off(pe, ddata, ed_sec["rva"])
        assert ed is not None
        chars_, ts_, maj_, min_, name_rva, base, nfunc, nnames, aof, aon, aoo = \
            struct.unpack_from("<IIHHIIIIIII", ddata, ed)
        assert chars_ == 0 and ts_ == 0 and maj_ == 0 and min_ == 0
        assert base == 1, "Base is the lowest ordinal (1 here)"
        assert nfunc == 5, "NumberOfFunctions spans ordinals 1..5"
        assert nnames == 2, "NumberOfNames"
        name_off = rva_to_off(pe, ddata, name_rva)
        assert ddata[name_off:name_off + 12] == b"testdll.dll\0", "DLL name = output base + .dll"
        text_sec = pe_section(pe, ".text")
        data_sec = pe_section(pe, ".data")
        assert text_sec is not None and data_sec is not None
        enpt_off = rva_to_off(pe, ddata, aon)
        eordt_off = rva_to_off(pe, ddata, aoo)
        eat_off = rva_to_off(pe, ddata, aof)
        assert ddata[rva_to_off(pe, ddata, u32(ddata, enpt_off)):][:5] == b"add1\0", \
            "export names must be sorted ascending"
        assert ddata[rva_to_off(pe, ddata, u32(ddata, enpt_off + 4)):][:6] == b"plus1\0", \
            "export names must be sorted ascending"
        assert u16(ddata, eordt_off) == 0 and u16(ddata, eordt_off + 2) == 4, \
            "ordinal indices into the EAT (1->slot 0, 5->slot 4)"
        assert u32(ddata, eat_off + 0) == text_sec["rva"], "add1 -> .text rva"
        assert u32(ddata, eat_off + 4 * 4) == text_sec["rva"], "plus1=add1 -> same RVA"
        assert u32(ddata, eat_off + 1 * 4) == 0, "gap ordinal slot is zero"

        # .reloc: one DIR64 entry for the .data qword (ADDR64 relocation).
        rl = rva_to_off(pe, ddata, rl_sec["rva"])
        field_va = data_sec["rva"] + 0
        page = field_va & ~0xFFF
        assert u32(ddata, rl) == page, "reloc block Page RVA"
        bsize = u32(ddata, rl + 4)
        assert bsize == 12, "one entry + padding = 12 bytes"
        assert u16(ddata, rl + 8) == ((10 << 12) | (field_va & 0xFFF)), "DIR64 entry"
        assert u16(ddata, rl + 10) == 0, "odd entry count is padded with zero"

        # -shared --export without --def: only the named export is present.
        dll2 = tmp / "exponly.dll"
        link(dll2, "-shared", "--export", "add1", objs=[pe_obj])
        d2 = dll2.read_bytes()
        pe2 = parse_pe(d2)
        ed2 = pe_section(pe2, ".edata")
        o2 = rva_to_off(pe2, d2, ed2["rva"])
        _, _, _, _, _, base2, nfunc2, nnames2, _, _, _ = struct.unpack_from(
            "<IIHHIIIIIII", d2, o2)
        assert base2 == 1 and nfunc2 == 1 and nnames2 == 1, "--export add1 only"

        # Default DLL name without --soname: output basename + .dll
        # (dll2 -> "exponly.dll").
        name_rva2 = u32(d2, o2 + 12)
        no2 = rva_to_off(pe2, d2, name_rva2)
        assert d2[no2:no2 + 12] == b"exponly.dll\0"

        # Windows host: load the DLL and call the exported function.
        if sys.platform == "win32":
            lib = ctypes.WinDLL(str(dll_path))
            lib.add1.argtypes = [ctypes.c_int]
            lib.add1.restype = ctypes.c_int
            assert lib.add1(41) == 42, "DLL export add1(41) must return 42"
            assert lib.plus1(100) == 101, "alias export plus1 -> add1"
            # Release the loader handle so the temp directory can be removed.
            ctypes.windll.kernel32.FreeLibrary(ctypes.c_void_p(lib._handle))
            del lib

        # PE32: HIGHLOW base relocation (type 3) and 32-bit characteristics.
        pe32_obj = asm("pe32_lib", """bits 32
global f32
section .text
f32:
    ret
section .data
global p32
p32:
    dd f32
""", fmt="win32")
        def32 = tmp / "lib32.def"
        def32.write_text("EXPORTS\n  f32\n", encoding="utf-8")
        dll32 = tmp / "t32.dll"
        link(dll32, "-shared", "--def", str(def32), objs=[pe32_obj])
        d32 = dll32.read_bytes()
        pe32 = parse_pe(d32)
        assert pe32["machine"] == 0x14C and pe32["magic"] == 0x10B
        assert (pe32["chars"] & 0x2000) and (pe32["chars"] & 0x0100)
        assert not (pe32["chars"] & 0x0001)
        rl32 = pe_section(pe32, ".reloc")
        assert rl32 is not None and pe32["dirs"][5] == (rl32["rva"], rl32["vsize"])
        rlo = rva_to_off(pe32, d32, rl32["rva"])
        d32sec = pe_section(pe32, ".data")
        assert u16(d32, rlo + 8) == ((3 << 12) | (d32sec["rva"] & 0xFFF)), "HIGHLOW entry"

        # --reloc on a normal PE executable: characteristics lose RELOCS_STRIPPED.
        exe_obj = asm("pe_exe", """bits 64
global start
section .text
start:
    ret
section .data
vptr:
    dq start
""", fmt="win64")
        exe_r = tmp / "reloc.exe"
        link(exe_r, "--reloc", "-e", "start", objs=[exe_obj])
        er = parse_pe(exe_r.read_bytes())
        assert not (er["chars"] & 0x0001), "--reloc clears RELOCS_STRIPPED"
        assert not (er["chars"] & 0x2000), "plain --reloc is not a DLL"
        assert er["entry"] != 0

        # ==================================================================
        # PE negative paths: LK034, LK010, LK009
        # ==================================================================
        def_bad = tmp / "bad.def"
        for text, code in (
            ("EXPORTS\n  foo=other.dll.bar\n", "LK034"),   # forwarded export
            ("EXPORTS\n  a @0\n", "LK034"),                # ordinal 0
            ("EXPORTS\n  a @70000\n", "LK034"),            # ordinal too large
            ("EXPORTS\n  a\n  a @2\n", "LK034"),           # duplicate name
            ("EXPORTS\n  a @3\n  b @3\n", "LK034"),        # duplicate ordinal
            ("NONSENSE\n", "LK034"),                       # malformed file
        ):
            def_bad.write_text(text, encoding="utf-8")
            link(bad, "-shared", "--def", str(def_bad), objs=[pe_obj], expect_rc=1,
                 expect_code=code)
        link(bad, "-shared", "--export", "add1", "--export", "add1", objs=[pe_obj],
             expect_rc=1, expect_code="LK034")
        link(bad, "-shared", "--export", "no_such_symbol", objs=[pe_obj], expect_rc=1,
             expect_code="LK010")
        link(bad, "--def", str(pe_def), "-e", "add1", objs=[pe_obj], expect_rc=2,
             expect_code="LK009")
        link(bad, "--export", "add1", "-e", "add1", objs=[pe_obj], expect_rc=2,
             expect_code="LK009")
        link(bad, "-pie", "-e", "add1", objs=[pe_obj], expect_rc=2, expect_code="LK009")
        link(bad, "-shared", "--soname", "x", objs=[pe_obj], expect_rc=2,
             expect_code="LK009")

        # Linux host: execute a minimal static PIE (no relocations, exit syscall).
        if sys.platform == "linux":
            pie_src = tmp / "mini_pie.asm"
            pie_src.write_text(
                "bits 64\nglobal _start\nsection .text\n_start:\n"
                "    mov eax, 60\n    mov edi, 42\n    syscall\n", encoding="utf-8")
            pie_obj = tmp / "mini_pie.o"
            p = run([args.tatum, "-f", "elf64", "-o", str(pie_obj), str(pie_src)])
            assert p.returncode == 0, p.stderr
            pie_bin = tmp / "mini_pie"
            link(pie_bin, "-pie", "-e", "_start", objs=[pie_obj])
            pie_bin.chmod(0o755)
            p = run([str(pie_bin)])
            assert p.returncode == 42, "static PIE exit code %d != 42" % p.returncode

    print("reloc_export_e2e: all cases passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
