#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""tatum-link ELF64 local-exec TLS end-to-end test (TC-466 / ADR-0283 Slice B).

Covers assembler `.tdata`/`.tbss` marking (SHF_TLS, STT_TLS), `wrt ..tpoff`
(R_X86_64_TPOFF32), linker PT_TLS and TPOFF32 values, plus AS256/AS020/LK008/
LK035 negatives. Runs the linked executable on Linux when available.
"""

import argparse
import shutil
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


def run(cmd):
    return subprocess.run(cmd, capture_output=True, text=True)


def parse_elf64(data):
    assert data[:4] == b"\x7fELF" and data[4] == 2, "not ELF64"
    phoff = u64(data, 32)
    shoff = u64(data, 40)
    phentsize, phnum = u16(data, 54), u16(data, 56)
    shentsize, shnum, shstrndx = u16(data, 58), u16(data, 60), u16(data, 62)
    phdrs = []
    for i in range(phnum):
        b = phoff + i * phentsize
        phdrs.append({
            "type": u32(data, b), "flags": u32(data, b + 4),
            "offset": u64(data, b + 8), "vaddr": u64(data, b + 16),
            "paddr": u64(data, b + 24), "filesz": u64(data, b + 32),
            "memsz": u64(data, b + 40), "align": u64(data, b + 48),
        })
    raw = []
    for i in range(shnum):
        b = shoff + i * shentsize
        raw.append({
            "name_off": u32(data, b), "type": u32(data, b + 4),
            "flags": u64(data, b + 8), "addr": u64(data, b + 16),
            "offset": u64(data, b + 24), "size": u64(data, b + 32),
            "link": u32(data, b + 40), "info": u32(data, b + 44),
            "align": u64(data, b + 48), "entsize": u64(data, b + 56),
        })
    shstr = raw[shstrndx]
    st = data[shstr["offset"]:shstr["offset"] + shstr["size"]]

    def cstr(off):
        return st[off:st.index(b"\0", off)].decode("ascii", "replace")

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


def elf_syms(elf, data, secname=".symtab"):
    sh = elf_sec(elf, secname)
    assert sh is not None, "missing %s" % secname
    strsh = elf["sections"][sh["link"]]
    strtab = data[strsh["offset"]:strsh["offset"] + strsh["size"]]
    out = []
    ent = sh["entsize"] or 24
    for k in range(0, sh["size"], ent):
        nm, info, _other, shndx, val, sz = struct.unpack_from("<IBBHQQ", data, sh["offset"] + k)
        out.append({
            "name": strtab[nm:strtab.index(b"\0", nm)].decode("ascii", "replace"),
            "info": info, "shndx": shndx, "value": val, "size": sz,
        })
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--link", required=True)
    args = ap.parse_args()
    if not Path(args.tatum).is_file() or not Path(args.link).is_file():
        print("tls_local_exec_e2e: missing tatum or tatum-link, skipping")
        return SKIP

    with tempfile.TemporaryDirectory(prefix="tatum-tls-") as tmp:
        tmp = Path(tmp)

        def asm(name, text, fmt="elf64", expect_rc=0, code=None):
            src = tmp / (name + ".asm")
            src.write_text(text, encoding="utf-8")
            obj = tmp / (name + ".o")
            p = run([args.tatum, "--syntax", "nasm", "-f", fmt, "-o", str(obj), str(src)])
            assert p.returncode == expect_rc, "assemble %s rc=%d\n%s\n%s" % (
                name, p.returncode, p.stdout, p.stderr)
            if code:
                assert code in p.stderr, "expected %s in: %s" % (code, p.stderr)
            return obj

        def link(out, *extra, expect_rc=0, code=None):
            cmd = [args.link, "-o", str(out), *[str(e) for e in extra]]
            p = run(cmd)
            assert p.returncode == expect_rc, "link rc=%d\n%s\n%s\n%s" % (
                p.returncode, " ".join(cmd), p.stdout, p.stderr)
            if code:
                assert code in p.stderr, "expected %s in: %s" % (code, p.stderr)
            return p

        src = """bits 64
global _start
global tls_a
global tls_b
section .tdata
tls_a:
    dq 0x1122334455667788
section .tbss
tls_b:
    resq 2
section .data
tlsbuf:
    dq 42
    dq 7
    dq 0
section .text
_start:
    lea rsi, [rel tlsbuf + 24]
    mov eax, 158
    mov edi, 0x1002
    syscall
    mov eax, [fs:tls_a wrt ..tpoff]
    mov ebx, [fs:tls_b wrt ..tpoff]
    add eax, ebx
    mov edi, eax
    mov eax, 60
    syscall
"""
        obj = asm("tls", src)

        # ---- object contract: SHF_TLS, STT_TLS, R_X86_64_TPOFF32 ----
        odata = obj.read_bytes()
        oelf = parse_elf64(odata)
        tdata = elf_sec(oelf, ".tdata")
        tbss = elf_sec(oelf, ".tbss")
        assert tdata and tbss, "missing .tdata/.tbss sections"
        assert tdata["flags"] == 0x403, "tdata flags 0x%x" % tdata["flags"]
        assert tbss["flags"] == 0x403, "tbss flags 0x%x" % tbss["flags"]
        assert tdata["type"] == 1 and tbss["type"] == 8, "progbits/nobits types"
        assert tdata["size"] == 8 and tbss["size"] == 16
        osyms = {s["name"]: s for s in elf_syms(oelf, odata)}
        for nm in ("tls_a", "tls_b"):
            assert (osyms[nm]["info"] & 0xF) == 6, "%s must be STT_TLS" % nm
            assert (osyms[nm]["info"] >> 4) == 1, "%s must be STB_GLOBAL" % nm
        rela = elf_sec(oelf, ".rela.text")
        assert rela and rela["size"] >= 48, ".rela.text must hold the TPOFF32 entries"
        types = []
        for k in range(0, rela["size"], 24):
            r_info = u64(odata, rela["offset"] + k + 8)
            types.append(r_info & 0xFFFFFFFF)
        assert types.count(23) == 2, "expected two R_X86_64_TPOFF32(23): %r" % types

        # ---- linked ELF64: PT_TLS + TPOFF32 bytes ----
        exe = tmp / "tls_app"
        link(exe, "-e", "_start", obj)
        edata = exe.read_bytes()
        eelf = parse_elf64(edata)
        tls = [p for p in eelf["phdrs"] if p["type"] == 7]
        assert len(tls) == 1, "expected one PT_TLS, got %r" % [p["type"] for p in eelf["phdrs"]]
        p = tls[0]
        tsec = elf_sec(eelf, ".tdata")
        assert p["filesz"] == 8 and p["memsz"] == 24 and p["align"] == 8, \
            "PT_TLS filesz=%d memsz=%d align=%d" % (p["filesz"], p["memsz"], p["align"])
        assert p["vaddr"] == tsec["addr"], "PT_TLS p_vaddr must be .tdata VMA"
        text = elf_sec(eelf, ".text")
        tbytes = edata[text["offset"]:text["offset"] + text["size"]]

        def fs_abs_disps(buf):
            out = []
            k = 0
            while k + 7 <= len(buf):
                if (buf[k] == 0x64 and buf[k + 1] == 0x8B and
                        (buf[k + 2] & 0xC7) == 0x04 and buf[k + 3] == 0x25):
                    out.append(struct.unpack_from("<i", buf, k + 4)[0])
                    k += 7
                else:
                    k += 1
            return out

        disps = fs_abs_disps(tbytes)
        assert disps == [-24, -16], "TPOFF32 values %r != [-24, -16]" % disps

        if sys.platform == "linux":
            pr = run([str(exe)])
            assert pr.returncode == 49, "TLS runtime rc=%d (want 49)" % pr.returncode
            # Cross-check against GNU ld when present.
            ld = shutil.which("ld")
            if ld:
                ld_out = tmp / "ld_out"
                pl = run([ld, "-o", str(ld_out), "-e", "_start", str(obj)])
                if pl.returncode == 0:
                    ldata = ld_out.read_bytes()
                    lelf = parse_elf64(ldata)
                    ltls = [q for q in lelf["phdrs"] if q["type"] == 7][0]
                    assert (ltls["filesz"], ltls["memsz"], ltls["align"]) == (8, 24, 8)
                    ltext = elf_sec(lelf, ".text")
                    lb = ldata[ltext["offset"]:ltext["offset"] + ltext["size"]]
                    ld_disps = fs_abs_disps(lb)
                    assert ld_disps == disps, "GNU ld TPOFF32 %r != %r" % (ld_disps, disps)
            else:
                print("tls_local_exec_e2e: GNU ld not found, cross-check skipped")

        # ---- AS256: 64-bit field ----
        asm("tls64", """bits 64
extern tls_a
section .text
dq tls_a wrt ..tpoff
""", expect_rc=1, code="AS256")
        # ---- AS256: PC-relative field ----
        asm("tls_pc", """bits 64
extern tls_a
section .text
mov eax, [rel tls_a wrt ..tpoff]
""", expect_rc=1, code="AS256")

        # ---- AS020: non-ELF64 formats ----
        for fmt, bits in (("elf32", 32), ("win64", 64), ("macho64", 64), ("omf", 32)):
            asm("tls_" + fmt, """bits %d
extern sym
section .text
dd sym wrt ..tpoff
""" % bits, fmt=fmt, expect_rc=1, code="AS020")

        # ---- LK008: non-TLS target ----
        bad_obj = asm("nontls", """bits 64
global _start
section .data
normal:
    dq 1
section .text
_start:
    mov eax, [fs:normal wrt ..tpoff]
    ret
""")
        link(tmp / "nontls.elf", "-e", "_start", bad_obj, expect_rc=1, code="LK008")

        # ---- LK035: -shared ----
        link(tmp / "tls.so", "-shared", obj, expect_rc=1, code="LK035")

    print("tls_local_exec_e2e: all cases passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
