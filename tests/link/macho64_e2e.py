#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""tatum-link Mach-O 64 端到端（TC-310）。

所有宿主都做结构检查：用 ``tatum -f macho64`` 汇编夹具，``tatum-link``
链接为 MH_EXECUTE，解析头、段、LC_MAIN/LC_BUILD_VERSION/LC_LOAD_DYLINKER/
LC_CODE_SIGNATURE，校验 ad-hoc 签名的 SuperBlob、CodeDirectory 与首页
SHA-256。macOS 上额外检查 libSystem 动态产物的 __stubs/__got、
LC_LOAD_DYLIB 与 LC_DYLD_INFO_ONLY bind opcodes，并运行静态与动态产物
断言退出码 42。

非 macOS 只跳过运行断言，结构检查仍然执行；整体以 77 退出（CTest 记为
SKIP），SKIP 不计通过。
"""

from __future__ import annotations

import argparse
import hashlib
import os
import struct
import subprocess
import sys
import tempfile

MAGIC = 0xFEEDFACF
CPU_TYPE_X86_64 = 0x01000007
MH_EXECUTE = 2
MH_NOUNDEFS = 0x1

LC_SEGMENT_64 = 0x19
LC_LOAD_DYLINKER = 0x0E
LC_LOAD_DYLIB = 0x0C
LC_MAIN = 0x80000028
LC_BUILD_VERSION = 0x32
LC_DYLD_INFO_ONLY = 0x80000022
LC_SYMTAB = 0x02
LC_DYSYMTAB = 0x0B
LC_CODE_SIGNATURE = 0x1D

BASE = 0x100000000


class Fail(Exception):
    pass


def need(cond: bool, msg: str) -> None:
    if not cond:
        raise Fail(msg)


def u32(data: bytes, off: int) -> int:
    return struct.unpack_from("<I", data, off)[0]


def u64(data: bytes, off: int) -> int:
    return struct.unpack_from("<Q", data, off)[0]


def cstr(data: bytes, off: int) -> str:
    end = data.find(b"\0", off)
    need(end >= 0, "unterminated load command string")
    return data[off:end].decode("utf-8", "replace")


class MachO:
    def __init__(self, path: str):
        with open(path, "rb") as f:
            self.data = f.read()
        d = self.data
        need(len(d) >= 32, "file shorter than mach_header_64")
        (magic, cputype, cpusubtype, filetype, ncmds, sizeofcmds, flags,
         _reserved) = struct.unpack_from("<IiiIIIII", d, 0)
        need(magic == MAGIC, f"bad magic 0x{magic:08x}")
        need(cputype == CPU_TYPE_X86_64, f"bad cputype 0x{cputype:08x}")
        need(filetype == MH_EXECUTE, f"bad filetype {filetype}")
        need(sizeofcmds <= len(d) - 32, "load commands past EOF")
        self.filetype = filetype
        self.flags = flags
        self.cmds: list[tuple[int, int]] = []
        self.segments: list[dict] = []
        self.sections: list[dict] = []
        self.main = None
        self.build_version = None
        self.dylinker = None
        self.dylibs: list[str] = []
        self.dyld_info = None
        self.symtab = None
        self.dysymtab = None
        self.code_signature = None
        off = 32
        for _ in range(ncmds):
            need(off + 8 <= 32 + sizeofcmds, "truncated load command")
            cmd, cmdsize = struct.unpack_from("<II", d, off)
            need(cmdsize >= 8 and off + cmdsize <= 32 + sizeofcmds,
                 f"bad cmdsize {cmdsize} for cmd 0x{cmd:x}")
            self.cmds.append((cmd, off))
            if cmd == LC_SEGMENT_64:
                need(cmdsize >= 72, "short LC_SEGMENT_64")
                (segname, vmaddr, vmsize, fileoff, filesize, maxprot,
                 initprot, nsects, sflags) = struct.unpack_from(
                    "<16sQQQQiiII", d, off + 8)
                seg = {
                    "name": segname.rstrip(b"\0").decode("utf-8", "replace"),
                    "vmaddr": vmaddr, "vmsize": vmsize,
                    "fileoff": fileoff, "filesize": filesize,
                    "maxprot": maxprot, "initprot": initprot,
                    "flags": sflags,
                }
                self.segments.append(seg)
                sh = off + 72
                need(72 + nsects * 80 <= cmdsize, "section table past cmd")
                for s in range(nsects):
                    (sectname, _seg, addr, size, offset, align, reloff,
                     nreloc, sflags2, r1, r2, r3) = struct.unpack_from(
                        "<16s16sQQIIIIIIII", d, sh + s * 80)
                    self.sections.append({
                        "name": sectname.rstrip(b"\0").decode("utf-8",
                                                               "replace"),
                        "seg": seg["name"], "addr": addr, "size": size,
                        "offset": offset, "align": align,
                        "reloff": reloff, "nreloc": nreloc,
                        "flags": sflags2, "reserved1": r1,
                        "reserved2": r2, "reserved3": r3,
                    })
            elif cmd == LC_MAIN:
                need(cmdsize >= 24, "short LC_MAIN")
                self.main = {"entryoff": u64(d, off + 8),
                             "stacksize": u64(d, off + 16)}
            elif cmd == LC_BUILD_VERSION:
                need(cmdsize >= 24, "short LC_BUILD_VERSION")
                self.build_version = {
                    "platform": u32(d, off + 8),
                    "minos": u32(d, off + 12),
                    "sdk": u32(d, off + 16),
                    "ntools": u32(d, off + 20),
                }
            elif cmd == LC_LOAD_DYLINKER:
                self.dylinker = cstr(d, off + u32(d, off + 8))
            elif cmd == LC_LOAD_DYLIB:
                self.dylibs.append(cstr(d, off + u32(d, off + 8)))
            elif cmd == LC_DYLD_INFO_ONLY:
                need(cmdsize >= 48, "short LC_DYLD_INFO_ONLY")
                vals = struct.unpack_from("<10I", d, off + 8)
                self.dyld_info = dict(zip(
                    ("rebase_off", "rebase_size", "bind_off", "bind_size",
                     "weak_off", "weak_size", "lazy_off", "lazy_size",
                     "export_off", "export_size"), vals))
            elif cmd == LC_SYMTAB:
                need(cmdsize >= 24, "short LC_SYMTAB")
                self.symtab = struct.unpack_from("<4I", d, off + 8)
            elif cmd == LC_DYSYMTAB:
                need(cmdsize >= 80, "short LC_DYSYMTAB")
                self.dysymtab = struct.unpack_from("<18I", d, off + 8)
            elif cmd == LC_CODE_SIGNATURE:
                need(cmdsize >= 16, "short LC_CODE_SIGNATURE")
                self.code_signature = {"dataoff": u32(d, off + 8),
                                       "datasize": u32(d, off + 12)}
            off += cmdsize
        need(off == 32 + sizeofcmds, "load command size mismatch")

    def seg(self, name: str) -> dict:
        for s in self.segments:
            if s["name"] == name:
                return s
        raise Fail(f"missing segment {name}")

    def sect(self, seg: str, name: str) -> dict:
        for s in self.sections:
            if s["seg"] == seg and s["name"] == name:
                return s
        raise Fail(f"missing section {seg},{name}")

    def has_sect(self, seg: str, name: str) -> bool:
        return any(s["seg"] == seg and s["name"] == name
                   for s in self.sections)


def check_signature(m: MachO) -> None:
    need(m.code_signature is not None, "missing LC_CODE_SIGNATURE")
    off = m.code_signature["dataoff"]
    size = m.code_signature["datasize"]
    d = m.data
    need(off + size <= len(d), "signature past EOF")
    need(off % 16 == 0, "signature not 16-byte aligned")
    need(u32(d, off) == 0xFADE0CC0, "bad SuperBlob magic")
    total = u32(d, off + 4)
    count = u32(d, off + 8)
    need(total == size, "SuperBlob length mismatch")
    need(count >= 1, "empty SuperBlob")
    blobs = {}
    for i in range(count):
        btype, boff = struct.unpack_from("<II", d, off + 12 + i * 8)
        need(boff < size, "blob offset past signature")
        blobs[btype] = off + boff
    need(0 in blobs, "missing CodeDirectory")
    need(2 in blobs, "missing empty Requirements blob")
    need(5 in blobs, "missing empty Entitlements blob")

    cd = blobs[0]
    need(u32(d, cd) == 0xFADE0C02, "bad CodeDirectory magic")
    cd_len = u32(d, cd + 4)
    need(cd_len >= 48, "short CodeDirectory")
    (version, _flags, hash_off, ident_off, nspecial, ncode,
     code_limit) = struct.unpack_from("<IIIIIII", d, cd + 8)
    hash_size = d[cd + 36]
    hash_type = d[cd + 37]
    page_size = d[cd + 39]
    need(code_limit == off, "codeLimit does not point at signature start")
    need(hash_type == 2 and hash_size == 32, "not SHA-256 CodeDirectory")
    need(page_size == 12, "page size is not 4 KiB")
    need(version >= 0x20100, "CodeDirectory version too old")
    need(ident_off < cd_len, "identifier offset past CodeDirectory")
    ident = cstr(d, cd + ident_off)
    need(ident == "tatum-link", f"unexpected identifier {ident!r}")
    need(nspecial == 5, "expected 5 special slots")
    need(hash_off + ncode * 32 <= cd_len, "code slots past CodeDirectory")
    pages = (code_limit + 0xFFF) // 0x1000
    need(ncode == pages, "nCodeSlots mismatch")
    first = hashlib.sha256(d[:min(0x1000, code_limit)]).digest()
    need(d[cd + hash_off:cd + hash_off + 32] == first,
         "first page hash mismatch")
    start = (pages - 1) * 0x1000
    last = hashlib.sha256(d[start:code_limit]).digest()
    slot = cd + hash_off + (pages - 1) * 32
    need(d[slot:slot + 32] == last, "last page hash mismatch")


def check_common(m: MachO) -> None:
    need(m.dylinker == "/usr/lib/dyld", "bad LC_LOAD_DYLINKER path")
    need(m.main is not None, "missing LC_MAIN")
    need(m.build_version is not None, "missing LC_BUILD_VERSION")
    need(m.build_version["platform"] == 1, "platform is not macOS")
    need(m.flags & MH_NOUNDEFS, "MH_NOUNDEFS not set")
    pz = m.seg("__PAGEZERO")
    need(pz["vmaddr"] == 0 and pz["vmsize"] == BASE
         and pz["filesize"] == 0, "bad __PAGEZERO")
    text = m.seg("__TEXT")
    need(text["vmaddr"] == BASE and text["fileoff"] == 0,
         "bad __TEXT")
    need(text["maxprot"] & 4 and text["initprot"] & 4,
         "__TEXT is not executable")
    link = m.seg("__LINKEDIT")
    need(link["fileoff"] % 0x1000 == 0, "__LINKEDIT not page aligned")
    need(link["vmaddr"] % 0x1000 == 0, "__LINKEDIT vmaddr not page aligned")
    need(link["vmaddr"] >= text["vmaddr"] + text["vmsize"],
         "__LINKEDIT vmaddr overlaps __TEXT")
    if any(s["name"] == "__DATA" for s in m.segments):
        data = m.seg("__DATA")
        # Zerofill (__bss) makes vmsize exceed filesize: the virtual address
        # must advance by vmsize while the file offset advances by filesize.
        need(link["vmaddr"] >= data["vmaddr"] + data["vmsize"],
             "__LINKEDIT vmaddr overlaps __DATA")
        need(link["fileoff"] == data["fileoff"] + data["filesize"],
             "__LINKEDIT fileoff does not follow __DATA filesize")
    ts = m.sect("__TEXT", "__text")
    need(m.main["entryoff"] >= ts["offset"] + text["fileoff"],
         "entry before __text")
    need(m.main["entryoff"] < ts["offset"] + text["fileoff"] + ts["size"],
         "entry past __text")
    check_signature(m)


def check_static(m: MachO) -> None:
    check_common(m)
    # ADR-0272: dyld needs the libSystem runtime support for LC_MAIN, and
    # all-zero LC_DYLD_INFO_ONLY / LC_SYMTAB / LC_DYSYMTAB load commands.
    need(m.dylibs == ["/usr/lib/libSystem.B.dylib"],
         f"unexpected static image dylibs: {m.dylibs}")
    need(m.dyld_info is not None, "static image lacks LC_DYLD_INFO_ONLY")
    need(all(v == 0 for v in m.dyld_info.values()),
         "static image LC_DYLD_INFO_ONLY is not all zero")
    need(m.symtab is not None, "static image lacks LC_SYMTAB")
    need(all(v == 0 for v in m.symtab),
         "static image LC_SYMTAB is not all zero")
    need(m.dysymtab is not None, "static image lacks LC_DYSYMTAB")
    need(all(v == 0 for v in m.dysymtab),
         "static image LC_DYSYMTAB is not all zero")


def check_dynamic(m: MachO) -> None:
    need(m.dylibs and "libSystem" in m.dylibs[0],
         "dynamic image does not load libSystem")
    need(m.dyld_info is not None, "missing LC_DYLD_INFO_ONLY")
    info = m.dyld_info
    need(info["bind_size"] > 0, "empty bind opcodes")
    need(info["bind_off"] + info["bind_size"] <= len(m.data),
         "bind opcodes past EOF")
    binds = m.data[info["bind_off"]:info["bind_off"] + info["bind_size"]]
    need(b"_exit\0" in binds, "bind opcodes do not mention _exit")
    need(0x90 in binds and binds[-1] == 0, "bind opcodes lack DO_BIND/DONE")
    stubs = m.sect("__TEXT", "__stubs")
    got = m.sect("__DATA", "__got")
    need(stubs["size"] == 6, f"__stubs size {stubs['size']} != 6")
    need(got["size"] == 8, f"__got size {got['size']} != 8")
    code = m.data[stubs["offset"]:stubs["offset"] + 6]
    need(code[:2] == b"\xff\x25", "stub is not FF 25")
    need((code[2] | code[3] << 8) != 0, "stub displacement is zero")
    check_signature(m)


def run(exe: str) -> None:
    proc = subprocess.run([exe], stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE)
    need(proc.returncode == 42,
         f"{os.path.basename(exe)} exited {proc.returncode}, want 42")


def build(tatum: str, link: str, work: str, fixture: str, out: str,
          extra: list[str]) -> str:
    src = os.path.join(os.path.dirname(__file__), "fixtures", fixture)
    obj = os.path.join(work, fixture.replace(".asm", ".o"))
    exe = os.path.join(work, out)
    subprocess.run([tatum, "-f", "macho64", "-o", obj, src], check=True)
    subprocess.run([link, "-o", exe, "-e", "_start", *extra, obj],
                   check=True)
    return exe


def check_pc32_tail_obj(obj: str, want: int) -> None:
    """BUG-075: PC32 relocation field in a Mach-O object encodes field - tail."""
    with open(obj, "rb") as f:
        d = f.read()
    need(u32(d, 0) == MAGIC, "bad object magic")
    ncmds = u32(d, 16)
    off = 32
    text = None
    for _ in range(ncmds):
        cmd, cmdsize = struct.unpack_from("<II", d, off)
        need(cmdsize >= 8 and off + cmdsize <= len(d), "truncated object cmd")
        if cmd == LC_SEGMENT_64:
            nsects = u32(d, off + 64)
            sh = off + 72
            need(72 + nsects * 80 <= cmdsize, "object section table past cmd")
            for s in range(nsects):
                (sectname, _seg, _addr, _size, sect_off, _align, reloff,
                 nreloc, _flags, _r1, _r2, _r3) = struct.unpack_from(
                    "<16s16sQQIIIIIIII", d, sh + s * 80)
                if sectname.rstrip(b"\0") == b"__text":
                    text = (sect_off, reloff, nreloc)
        off += cmdsize
    need(text is not None, "object lacks __text section")
    sect_off, reloff, nreloc = text
    need(nreloc >= 1, "object lacks PC32 relocation")
    raddr = struct.unpack_from("<i", d, reloff)[0]
    info = u32(d, reloff + 4)
    need(((info >> 24) & 1) == 1 and ((info >> 25) & 3) == 2,
         "first __text relocation is not PC32")
    field = struct.unpack_from("<i", d, sect_off + raddr)[0]
    need(field == want,
         f"{os.path.basename(obj)}: PC32 field {field}, want {want}")


def run_exit(exe: str, want: int) -> None:
    proc = subprocess.run([exe], stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE)
    need(proc.returncode == want,
         f"{os.path.basename(exe)} exited {proc.returncode}, want {want}")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--link", required=True)
    args = ap.parse_args()
    macos = sys.platform == "darwin"
    try:
        with tempfile.TemporaryDirectory(prefix="macho64_e2e_") as work:
            static = build(args.tatum, args.link, work,
                           "macho64_static_exit.asm", "static", [])
            sm = MachO(static)
            check_static(sm)
            print("static structure: ok")
            bss_exes = []
            for fixture, out in (("macho64_static_bss.asm", "static_bss"),
                                 ("macho64_static_data_bss.asm",
                                  "static_data_bss")):
                exe = build(args.tatum, args.link, work, fixture, out, [])
                check_static(MachO(exe))
                bss_exes.append((fixture, exe))
                print(f"{fixture} structure: ok")
            if macos:
                run(static)
                print("static run: exit 42")
                for fixture, exe in bss_exes:
                    run(exe)
                    print(f"{fixture} run: exit 42")

                dyn = build(args.tatum, args.link, work,
                            "macho64_system_exit.asm", "dynamic",
                            ["-l", "system"])
                dm = MachO(dyn)
                check_common(dm)
                check_dynamic(dm)
                print("dynamic structure: ok")
                run(dyn)
                print("dynamic run: exit 42")

            # BUG-075 / matum TC-0189: PC32 addend writeback for trailing imm.
            tail_cases = (
                ("macho64_pc32_tail1.asm", "pc32_tail1", -1, 211),
                ("macho64_pc32_tail4_add.asm", "pc32_tail4_add", -4, 114),
                ("macho64_pc32_tail4_mov.asm", "pc32_tail4_mov", -4, 7),
                ("macho64_pc32_notail.asm", "pc32_notail", 0, 210),
            )
            tail_exes = []
            for fixture, out, want_field, want_exit in tail_cases:
                obj = os.path.join(work, fixture.replace(".asm", ".o"))
                subprocess.run([args.tatum, "-f", "macho64", "-o", obj,
                                os.path.join(os.path.dirname(__file__),
                                             "fixtures", fixture)], check=True)
                check_pc32_tail_obj(obj, want_field)
                exe = build(args.tatum, args.link, work, fixture, out, [])
                check_static(MachO(exe))
                tail_exes.append((fixture, exe, want_exit))
                print(f"{fixture} structure: ok")
            if macos:
                for fixture, exe, want_exit in tail_exes:
                    run_exit(exe, want_exit)
                    print(f"{fixture} run: exit {want_exit}")
            else:
                print("runtime checks skipped (non-macOS)")
                return 77
    except Fail as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        return 1
    except subprocess.CalledProcessError as exc:
        print(f"FAIL: command failed: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
