#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""tatum-link data import end-to-end test (TC-466 / ADR-0283 Slice A).

Covers PE __imp_<name> IAT slots (no .text thunk), ELF64 STT_OBJECT imports
through .got + R_X86_64_GLOB_DAT, and Mach-O OBJECT imports through __got
non-lazy pointers. Structural assertions run on every host; the PE executable
runs on Windows and the ELF64 executable on Linux.
"""

import argparse
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

SKIP = 77


def u16(b, off):
    return struct.unpack_from("<H", b, off)[0]


def u32(b, off):
    return struct.unpack_from("<I", b, off)[0]


def u64(b, off):
    return struct.unpack_from("<Q", b, off)[0]


def run(cmd, env=None):
    return subprocess.run(cmd, capture_output=True, text=True, env=env)


# ---------------------------------------------------------------- ELF helpers
def parse_elf(data):
    assert data[:4] == b"\x7fELF", "missing ELF magic"
    assert data[4] == 2, "not ELF64"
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
            "type": u32(data, base), "offset": u64(data, base + 8),
            "vaddr": u64(data, base + 16), "filesz": u64(data, base + 32),
            "memsz": u64(data, base + 40), "align": u64(data, base + 48),
        })
    raw = []
    for i in range(shnum):
        base = shoff + i * shentsize
        raw.append({
            "name_off": u32(data, base), "type": u32(data, base + 4),
            "flags": u64(data, base + 8), "addr": u64(data, base + 16),
            "offset": u64(data, base + 24), "size": u64(data, base + 32),
            "link": u32(data, base + 40), "info": u32(data, base + 44),
            "align": u64(data, base + 48), "entsize": u64(data, base + 56),
        })
    shstr = raw[shstrndx]
    st = data[shstr["offset"]:shstr["offset"] + shstr["size"]]

    def cstr(off):
        end = st.index(b"\0", off)
        return st[off:end].decode("ascii", "replace")

    secs = []
    for sh in raw:
        sh = dict(sh)
        sh["name"] = cstr(sh["name_off"]) if sh["name_off"] < len(st) else ""
        secs.append(sh)
    return {"phdrs": phdrs, "sections": secs}


def elf_sec(elf, name):
    for sh in elf["sections"]:
        if sh["name"] == name:
            return sh
    return None


def elf_dynsym(elf, data):
    sh = elf_sec(elf, ".dynsym")
    assert sh is not None, "missing .dynsym"
    strsh = elf["sections"][sh["link"]]
    strtab = data[strsh["offset"]:strsh["offset"] + strsh["size"]]
    out = []
    for k in range(0, sh["size"], 24):
        nm, info, _other, shndx, val, sz = struct.unpack_from("<IBBHQQ", data, sh["offset"] + k)
        end = strtab.index(b"\0", nm)
        out.append({"name": strtab[nm:end].decode("ascii", "replace"),
                    "info": info, "shndx": shndx, "value": val})
    return out


def build_fake_etdyn64(syms):
    """Minimal ELF64 ET_DYN with only .dynsym/.dynstr/.shstrtab."""
    nsym = len(syms) + 1
    dynsym_off = 64
    dynsym_size = nsym * 24
    dynstr_off = dynsym_off + dynsym_size
    names = [""]
    cur = 1
    for name, _typ in syms:
        names.append(name)
        cur += len(name) + 1
    dynstr_size = cur
    shstr_off = dynstr_off + dynstr_size
    n_dynsym = 1
    n_dynstr = n_dynsym + 8
    n_shstr = n_dynstr + 8
    shstr_size = n_shstr + 10
    shoff = (shstr_off + shstr_size + 7) & ~7
    total = shoff + 4 * 64
    buf = bytearray(total)
    buf[0:4] = b"\x7fELF"
    buf[4] = 2
    buf[5] = 1
    buf[6] = 1
    struct.pack_into("<HHI", buf, 16, 3, 62, 1)
    struct.pack_into("<Q", buf, 40, shoff)
    struct.pack_into("<HHHHHH", buf, 52, 64, 0, 0, 64, 4, 3)
    noff = 1
    for i, (name, typ) in enumerate(syms):
        e = dynsym_off + (i + 1) * 24
        struct.pack_into("<I", buf, e, noff)
        buf[e + 4] = 0x10 | typ
        struct.pack_into("<H", buf, e + 6, 1)
        noff += len(name) + 1
    for i, (name, _typ) in enumerate(syms):
        off = dynstr_off + 1 + sum(len(n) + 1 for n, _ in syms[:i])
        buf[off:off + len(name)] = name.encode("ascii")
    ss = shstr_off
    for off, name in ((n_dynsym, b".dynsym\0"), (n_dynstr, b".dynstr\0"),
                      (n_shstr, b".shstrtab\0")):
        buf[ss + off:ss + off + len(name)] = name
    sh = shoff
    struct.pack_into("<IIQQQQIIQQ", buf, sh + 64, n_dynsym, 11, 0, 0, dynsym_off,
                     dynsym_size, 2, 1, 8, 24)
    struct.pack_into("<IIQQQQIIQQ", buf, sh + 128, n_dynstr, 3, 0, 0, dynstr_off,
                     dynstr_size, 0, 0, 1, 0)
    struct.pack_into("<IIQQQQIIQQ", buf, sh + 192, n_shstr, 3, 0, 0, shstr_off,
                     shstr_size, 0, 0, 1, 0)
    return bytes(buf)


def build_fake_etdyn32(syms):
    """Minimal ELF32 ET_DYN with only .dynsym/.dynstr/.shstrtab."""
    nsym = len(syms) + 1
    dynsym_off = 52
    dynsym_size = nsym * 16
    dynstr_off = dynsym_off + dynsym_size
    cur = 1
    for name, _typ in syms:
        cur += len(name) + 1
    dynstr_size = cur
    shstr_off = dynstr_off + dynstr_size
    n_dynsym = 1
    n_dynstr = n_dynsym + 8
    n_shstr = n_dynstr + 8
    shstr_size = n_shstr + 10
    shoff = (shstr_off + shstr_size + 3) & ~3
    buf = bytearray(shoff + 4 * 40)
    buf[0:4] = b"\x7fELF"
    buf[4] = 1
    buf[5] = 1
    buf[6] = 1
    struct.pack_into("<HHI", buf, 16, 3, 3, 1)
    struct.pack_into("<I", buf, 32, shoff)
    struct.pack_into("<HHHHHH", buf, 40, 52, 0, 0, 40, 4, 3)
    noff = 1
    for i, (name, typ) in enumerate(syms):
        e = dynsym_off + (i + 1) * 16
        struct.pack_into("<I", buf, e, noff)
        buf[e + 12] = 0x10 | typ
        struct.pack_into("<H", buf, e + 14, 1)
        noff += len(name) + 1
    for i, (name, _typ) in enumerate(syms):
        off = dynstr_off + 1 + sum(len(n) + 1 for n, _ in syms[:i])
        buf[off:off + len(name)] = name.encode("ascii")
    for off, name in ((n_dynsym, b".dynsym\0"), (n_dynstr, b".dynstr\0"),
                      (n_shstr, b".shstrtab\0")):
        buf[shstr_off + off:shstr_off + off + len(name)] = name
    sh = shoff
    struct.pack_into("<IIIIIIIIII", buf, sh + 40, n_dynsym, 11, 0, 0, dynsym_off,
                     dynsym_size, 2, 1, 4, 16)
    struct.pack_into("<IIIIIIIIII", buf, sh + 80, n_dynstr, 3, 0, 0, dynstr_off,
                     dynstr_size, 0, 0, 1, 0)
    struct.pack_into("<IIIIIIIIII", buf, sh + 120, n_shstr, 3, 0, 0, shstr_off,
                     shstr_size, 0, 0, 1, 0)
    return bytes(buf)


# ---------------------------------------------------------------- PE helpers
def parse_pe(data):
    assert data[:2] == b"MZ", "missing MZ"
    pe = u32(data, 0x3C)
    assert data[pe:pe + 4] == b"PE\0\0"
    nsec = u16(data, pe + 6)
    optsz = u16(data, pe + 20)
    opt = pe + 24
    magic = u16(data, opt)
    dd = opt + (96 if magic == 0x10B else 112)
    sh = opt + optsz
    secs = []
    for i in range(nsec):
        base = sh + i * 40
        secs.append({
            "name": data[base:base + 8].rstrip(b"\0").decode("ascii", "replace"),
            "vsize": u32(data, base + 8), "rva": u32(data, base + 12),
            "rawsize": u32(data, base + 16), "raw": u32(data, base + 20),
            "chars": u32(data, base + 36)})
    return {"opt": opt, "image_base": u64(data, opt + 24),
            "dirs": [(u32(data, dd + i * 8), u32(data, dd + i * 8 + 4)) for i in range(16)],
            "sections": secs}


def pe_sec(pe, name):
    for s in pe["sections"]:
        if s["name"] == name:
            return s
    return None


def rva_off(pe, rva):
    for s in pe["sections"]:
        if s["rva"] <= rva < s["rva"] + max(s["vsize"], s["rawsize"], 1):
            return s["raw"] + (rva - s["rva"])
    raise AssertionError("RVA 0x%x outside sections" % rva)


def pe_cstr(data, off):
    end = data.index(b"\0", off)
    return data[off:end].decode("ascii", "replace")


def pe_imports(pe, data):
    imp_rva, imp_size = pe["dirs"][1]
    assert imp_rva and imp_size, "missing import directory"
    pos = rva_off(pe, imp_rva)
    out = []
    while True:
        desc = data[pos:pos + 20]
        if desc == b"\0" * 20:
            break
        ilt, _ts, _fwd, name_rva, iat = struct.unpack("<IIIII", desc)
        dll = pe_cstr(data, rva_off(pe, name_rva))
        names = []
        toff = rva_off(pe, ilt if ilt else iat)
        while True:
            ent = u64(data, toff)
            if ent == 0:
                break
            if ent & (1 << 63):
                names.append("#%d" % (ent & 0xFFFF))
            else:
                names.append(pe_cstr(data, rva_off(pe, ent & 0x7FFFFFFFFFFFFFFF) + 2))
            toff += 8
        out.append({"dll": dll, "ilt": ilt, "iat": iat, "names": names})
        pos += 20
    return out


# ------------------------------------------------------------- Mach-O helpers
def parse_macho64(data):
    assert u32(data, 0) == 0xFEEDFACF, "not Mach-O 64"
    ncmds = u32(data, 16)
    off = 32
    segs = []
    dyld = None
    for _ in range(ncmds):
        cmd = u32(data, off)
        size = u32(data, off + 4)
        if cmd == 0x19:
            name = data[off + 8:off + 24].rstrip(b"\0").decode("ascii", "replace")
            vmaddr = u64(data, off + 24)
            nsects = u32(data, off + 64)
            secs = []
            base = off + 72
            for i in range(nsects):
                s = base + i * 80
                secs.append({
                    "sect": data[s:s + 16].rstrip(b"\0").decode("ascii", "replace"),
                    "seg": data[s + 16:s + 32].rstrip(b"\0").decode("ascii", "replace"),
                    "addr": u64(data, s + 32), "size": u64(data, s + 40),
                    "offset": u32(data, s + 48), "flags": u32(data, s + 64)})
            segs.append({"name": name, "vmaddr": vmaddr, "sections": secs})
        elif cmd == 0x80000022:
            dyld = {"bind_off": u32(data, off + 16), "bind_size": u32(data, off + 20)}
        off += size
    return {"segments": segs, "dyld": dyld}


def macho_sec(img, seg, sect):
    for s in img["segments"]:
        if s["name"] == seg:
            for sc in s["sections"]:
                if sc["sect"] == sect:
                    return sc
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--link", required=True)
    args = ap.parse_args()
    if not Path(args.tatum).is_file() or not Path(args.link).is_file():
        print("data_import_e2e: missing tatum or tatum-link, skipping")
        return SKIP

    with tempfile.TemporaryDirectory(prefix="tatum-data-import-") as tmp:
        tmp = Path(tmp)

        def asm(name, text, fmt, syntax=None):
            src = tmp / (name + ".asm")
            src.write_text(text, encoding="utf-8")
            obj = tmp / (name + ".o")
            cmd = [args.tatum, "-f", fmt, "-o", str(obj), str(src)]
            if syntax:
                cmd += ["--syntax", syntax]
            p = run(cmd)
            assert p.returncode == 0, "assemble %s failed\n%s\n%s" % (name, p.stdout, p.stderr)
            return obj

        def link(out, *extra, expect_rc=0, code=None):
            cmd = [args.link, "-o", str(out), *[str(e) for e in extra]]
            p = run(cmd)
            assert p.returncode == expect_rc, "link rc %d != %d: %s\n%s\n%s" % (
                p.returncode, expect_rc, " ".join(cmd), p.stdout, p.stderr)
            if code:
                assert code in p.stderr, "expected %s in: %s" % (code, p.stderr)
            return p

        # ==============================================================
        # ELF64: STT_OBJECT import through .got + GLOB_DAT
        # ==============================================================
        lib_obj = asm("elf_lib", """bits 64
global gvar
global gfunc
type gvar object
type gfunc function
section .text
gfunc:
    mov eax, 7
    ret
section .data
gvar:
    dq 42
""", "elf64")
        lib_so = tmp / "libdata.so"
        link(lib_so, "-shared", lib_obj)
        lib_data = lib_so.read_bytes()
        lib_img = parse_elf(lib_data)
        hash_sec = elf_sec(lib_img, ".hash")
        assert hash_sec is not None, "libdata.so missing .hash section (BUG-096)"
        assert hash_sec["type"] == 5, ".hash must be SHT_HASH (5), got %d" % hash_sec["type"]
        nbucket, nchain = struct.unpack_from("<II", lib_data, hash_sec["offset"])
        assert nbucket >= 1 and nchain >= 3, "unexpected .hash dimensions %d/%d" % (nbucket, nchain)
        dyn_sec = elf_sec(lib_img, ".dynamic")
        assert dyn_sec is not None, "libdata.so missing .dynamic"
        dt_tags = {}
        for off in range(dyn_sec["offset"], dyn_sec["offset"] + dyn_sec["size"], 16):
            tag, val = struct.unpack_from("<QQ", lib_data, off)
            if tag == 0:
                break
            dt_tags[tag] = val
        assert dt_tags.get(4) == hash_sec["addr"], "DT_HASH must point to .hash VA"
        def sysv_hash(name):
            h = 0
            for ch in name.encode("ascii"):
                h = ((h << 4) + ch) & 0xFFFFFFFF
                g = h & 0xF0000000
                if g:
                    h ^= g >> 24
                h &= ~g & 0xFFFFFFFF
            return h
        lib_dynsym = elf_dynsym(lib_img, lib_data)
        buckets = struct.unpack_from("<" + "I" * nbucket, lib_data, hash_sec["offset"] + 8)
        chains = struct.unpack_from("<" + "I" * nchain, lib_data, hash_sec["offset"] + 8 + nbucket * 4)
        for target in ("gvar", "gfunc"):
            idx = buckets[sysv_hash(target) % nbucket]
            found = False
            while idx != 0:
                if lib_dynsym[idx]["name"] == target:
                    found = True
                    break
                idx = chains[idx]
            assert found, "SysV .hash lookup failed for %s" % target

        app_obj = asm("elf_app", """bits 64
global _start
extern gvar
section .text
_start:
    mov rax, [rel gvar wrt ..got]
    mov eax, [rax]
    mov edi, eax
    mov eax, 60
    syscall
""", "elf64", syntax="nasm")
        app_bin = tmp / "elf_app"
        link(app_bin, "-e", "_start", "-l", lib_so, app_obj)
        data = app_bin.read_bytes()
        img = parse_elf(data)
        got = elf_sec(img, ".got")
        rela = elf_sec(img, ".rela.dyn")
        dynsym = elf_dynsym(img, data)
        assert got is not None and rela is not None, "missing .got/.rela.dyn"
        assert rela["size"] == 24, ".rela.dyn must hold one GLOB_DAT entry"
        assert got["size"] >= 8
        r_off, r_info, r_add = struct.unpack_from("<QQq", data, rela["offset"])
        assert (r_info & 0xFFFFFFFF) == 6, "expected R_X86_64_GLOB_DAT, got %d" % (r_info & 0xFFFFFFFF)
        assert r_off == got["addr"], "r_offset must be the .got slot VA"
        sym = dynsym[r_info >> 32]
        assert sym["name"] == "gvar", "GLOB_DAT symbol index must name gvar"
        assert (sym["info"] & 0xF) == 1 and (sym["info"] >> 4) == 1, "STT_OBJECT/STB_GLOBAL"
        assert r_add == 0
        slot_off = r_off - got["addr"]
        assert data[got["offset"] + slot_off:got["offset"] + slot_off + 8] == b"\0" * 8, \
            ".got slot must stay zero in the file"
        text = elf_sec(img, ".text")
        disp = struct.unpack_from("<i", data, text["offset"] + 3)[0]
        assert text["addr"] + 3 + 4 + disp == r_off, "GOTPCREL must resolve to the slot VA"
        assert any(p["type"] == 3 for p in img["phdrs"]), "PT_INTERP expected"
        if sys.platform == "linux":
            env = dict(os.environ, LD_LIBRARY_PATH=str(tmp))
            p = run([str(app_bin)], env=env)
            assert p.returncode == 42, "ELF64 data import run rc=%d stderr=%r" % (
                p.returncode, p.stderr)

        # Negative: direct PC32 reference to an imported data symbol -> LK017.
        direct_obj = asm("elf_direct", """bits 64
global _start
extern gvar
section .text
_start:
    mov rax, [rel gvar]
    ret
""", "elf64", syntax="nasm")
        link(tmp / "direct.elf", "-e", "_start", "-l", lib_so, direct_obj,
             expect_rc=1, code="LK017")

        # Negative: TLS import -> LK017 (fake ET_DYN with STT_TLS export).
        tls_so = tmp / "libtlsfake.so"
        tls_so.write_bytes(build_fake_etdyn64([("tls_sym", 6)]))
        tls_obj = asm("elf_tls", """bits 64
global _start
extern tls_sym
section .text
_start:
    mov rax, [rel tls_sym wrt ..got]
    ret
""", "elf64", syntax="nasm")
        link(tmp / "tls.elf", "-e", "_start", "-l", tls_so, tls_obj,
             expect_rc=1, code="LK017")

        # Negative: ELF32 data import -> LK017.
        so32 = tmp / "libdata32.so"
        so32.write_bytes(build_fake_etdyn32([("data_sym", 1)]))
        app32 = asm("elf32_app", """bits 32
global _start
extern data_sym
section .text
_start:
    call data_sym
    ret
""", "elf32", syntax="nasm")
        link(tmp / "app32.elf", "-e", "_start", "-l", so32, app32,
             expect_rc=1, code="LK017")

        # ==============================================================
        # PE: __imp_<name> resolves to the .idata IAT slot
        # ==============================================================
        dll_obj = asm("pe_lib", """bits 64
global fn
global dval
section .text
fn:
    mov eax, 42
    ret
section .data
dval:
    dq 42
""", "win64")
        def_file = tmp / "tdata.def"
        def_file.write_text("LIBRARY tdata\nEXPORTS\n  fn\n  dval\n", encoding="utf-8")
        dll = tmp / "tdata.dll"
        # Distinct preferred base so the DLL does not collide with the exe.
        link(dll, "-shared", "--image-base", "0x180000000", "--def", def_file, dll_obj)
        if sys.platform != "win32":
            # resolve_dll() falls back to SystemRoot/System32, which is absent on
            # macOS/Linux. Synthesize a minimal kernel32.dll for structural checks;
            # the PE executable is only run on Windows further below.
            stub_obj = asm("k32_stub", """bits 64
global stub
section .text
stub:
    ret
""", "win64")
            k32_def = tmp / "kernel32.def"
            k32_def.write_text("LIBRARY kernel32\nEXPORTS\n  ExitProcess=stub\n", encoding="utf-8")
            link(tmp / "kernel32.dll", "-shared", "--image-base", "0x190000000",
                 "--def", k32_def, stub_obj)

        pe_app_obj = asm("pe_app", """bits 64
global start
extern __imp_dval
extern __imp_fn
extern ExitProcess
section .text
start:
    mov rax, [rel __imp_dval]
    mov eax, [rax]
    mov ecx, eax
    sub rsp, 40
    call ExitProcess
    add rsp, 40
    ret
section .data
ptrs:
    dq __imp_dval
    dq __imp_fn
""", "win64")
        pe_exe = tmp / "pe_app.exe"
        link(pe_exe, "-e", "start", "-L", tmp, "-l", "tdata.dll", "-l", "kernel32", pe_app_obj)
        pdata = pe_exe.read_bytes()
        pe = parse_pe(pdata)
        text = pe_sec(pe, ".text")
        data_sec = pe_sec(pe, ".data")
        idata_sec = pe_sec(pe, ".idata")
        assert text and data_sec and idata_sec, "missing .text/.data/.idata"
        obj_bytes = pe_app_obj.read_bytes()
        assert obj_bytes[:2] != b"MZ"
        obj_nsec = u16(obj_bytes, 2)
        obj_optsz = u16(obj_bytes, 16)
        obj_text_vsize = None
        for i in range(obj_nsec):
            base = 20 + obj_optsz + i * 40
            nm = obj_bytes[base:base + 8].rstrip(b"\0").decode("ascii", "replace")
            if nm == ".text":
                obj_text_vsize = u32(obj_bytes, base + 16)  # SizeOfRawData
        assert obj_text_vsize is not None, "input object has no .text"
        # Only the plain ExitProcess import gets one FF 25 thunk; the two
        # __imp_ data imports must not append any.
        text_bytes = pdata[text["raw"]:text["raw"] + text["vsize"]]
        assert text_bytes.count(b"\xff\x25") == 1, \
            "__imp_ data imports must not append .text thunks (vsize %d, thunks %d)" % (
                text["vsize"], text_bytes.count(b"\xff\x25"))
        padded = (obj_text_vsize + 15) & ~15
        assert text["vsize"] == padded + 6, \
            "unexpected .text size %d (input %d)" % (text["vsize"], obj_text_vsize)
        imps = pe_imports(pe, pdata)
        td = [d for d in imps if d["dll"].lower() == "tdata.dll"]
        assert len(td) == 1, "tdata.dll import descriptor expected: %r" % imps
        names = td[0]["names"]
        assert sorted(names) == ["dval", "fn"], names
        assert td[0]["ilt"] != 0, "ILT must be present"
        # .data qwords point at the IAT slots for dval and fn.
        dval_idx = names.index("dval")
        fn_idx = names.index("fn")
        iat_va = pe["image_base"] + td[0]["iat"]
        q0, q1 = u64(pdata, data_sec["raw"]), u64(pdata, data_sec["raw"] + 8)
        got_slots = {q0, q1}
        assert got_slots == {iat_va + dval_idx * 8, iat_va + fn_idx * 8}, \
            "IAT slot VAs mismatch: %r vs %r" % (got_slots, (iat_va, names))
        assert all(iat_va + i * 8 != pe["image_base"] + text["rva"] for i in range(len(names)))
        if sys.platform == "win32":
            p = run([str(pe_exe)])
            assert p.returncode == 42, "PE data import run rc=%d" % p.returncode

        # Negative: __imp_ with no matching export -> LK005.
        pe_bad = asm("pe_bad", """bits 64
global start
extern __imp_missing
section .text
start:
    ret
section .data
    dq __imp_missing
""", "win64")
        link(tmp / "bad.exe", "-e", "start", "-L", tmp, "-l", "tdata.dll", pe_bad,
             expect_rc=1, code="LK005")

        # ==============================================================
        # Mach-O: OBJECT export through __DATA,__got pointer slot
        # ==============================================================
        tbd = tmp / "libdata.tbd"
        tbd.write_text(
            "--- !tapi-tbd\n"
            "tbd-version: 4\n"
            "targets: [ x86_64-macos ]\n"
            "install-name: '/usr/lib/libdata.dylib'\n"
            "exports:\n"
            "  - targets: [ x86_64-macos ]\n"
            "    symbols: [ _gfunc ]\n"
            "    data: [ _gdata ]\n"
            "    thread-local: [ _gtls ]\n", encoding="utf-8")
        mo_obj = asm("macho_app", """bits 64
global _start
extern _gdata
section .text
_start:
    lea rax, [rel _gdata]
    ret
""", "macho64")
        mo_out = tmp / "macho_app"
        link(mo_out, "-e", "_start", "-l", tbd, mo_obj)
        mdata = mo_out.read_bytes()
        mimg = parse_macho64(mdata)
        got = macho_sec(mimg, "__DATA", "__got")
        text = macho_sec(mimg, "__TEXT", "__text")
        assert got is not None, "missing __DATA,__got"
        assert got["size"] == 8, "__got slot must be 8 bytes"
        assert macho_sec(mimg, "__TEXT", "__stubs") is None, "data import must not create __stubs"
        assert mimg["dyld"] and mimg["dyld"]["bind_size"] > 0
        boff = mimg["dyld"]["bind_off"]
        bind = mdata[boff:boff + mimg["dyld"]["bind_size"]]
        assert b"_gdata\0" in bind, "bind stream must name _gdata"
        assert bind[0] == 0x11, "dylib ordinal 1"
        disp = struct.unpack_from("<i", mdata, text["offset"] + 3)[0]
        assert text["addr"] + 3 + 4 + disp == got["addr"], \
            "PC32 reference must resolve to the __got slot VA"

        # Negative: TLS export -> LK017.
        mtls_obj = asm("macho_tls", """bits 64
global _start
extern _gtls
section .text
_start:
    lea rax, [rel _gtls]
    ret
""", "macho64")
        link(tmp / "macho_tls", "-e", "_start", "-l", tbd, mtls_obj,
             expect_rc=1, code="LK017")

    print("data_import_e2e: all cases passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
