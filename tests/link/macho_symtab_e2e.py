#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""tatum-link -g native Mach-O symbol table end-to-end test (TC-521 / ADR-0306, TC-522 / ADR-0307).

All hosts check structure: assemble Mach-O 64 objects with `tatum -f macho64`,
link with `tatum-link -g`, and verify LC_SYMTAB (nlist_64), the string table,
LC_DYSYMTAB local/external/undefined ranges, __LINKEDIT bounds, and the
recomputed ad-hoc LC_CODE_SIGNATURE. The static case asserts N_SECT entries;
the dynamic case (`-l system`) also asserts the trailing N_UNDF|N_EXT import
entry for `_exit` with n_desc = library ordinal << 8. Negative cases assert
LK009 for binary -g, and the default (no -g) static and dynamic images keep the
all-zero LC_SYMTAB/LC_DYSYMTAB from ADR-0272.

On macOS the -g executables are also run (exit 42), their otool -tV labels are
compared with `tatum --disasm --disasm-symbols --color=never` output, and the
dynamic image is checked with otool -l and nm -u.
"""

from __future__ import annotations

import argparse
import hashlib
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

MAGIC_64 = 0xFEEDFACF
MH_EXECUTE = 2
LC_SEGMENT_64 = 0x19
LC_SYMTAB = 0x02
LC_DYLD_INFO_ONLY = 0x80000022
LC_DYSYMTAB = 0x0B
LC_CODE_SIGNATURE = 0x1D
N_STAB = 0xE0
N_TYPE = 0x0E
N_UNDF = 0x00
N_SECT = 0x0E
N_EXT = 0x01
NLIST64_LEN = 16

BASE = 0x100000000

SRC = """\
bits 64
global _start
global helper
global gval

section .text
_start:
    call helper
    mov eax, 0x2000001
    mov edi, 42
    syscall
helper:
    nop
    ret

section .data
gval:
    dd 1
"""

DYN_SRC = """\
bits 64
global _start
global helper
global gval
extern _exit

section .text
_start:
    call helper
    mov edi, 42
    call _exit
helper:
    nop
    ret

section .data
gval:
    dd 1
"""

# Non-macOS hosts have no /usr/lib/libSystem or SDK TAPI stub; synthesize a
# minimal libSystem.B.tbd (TC-530) and pass its directory via -L. On macOS the
# real dylib / SDK stub is searched before -L, so this changes nothing there.
SYSTEM_TBD = """\
--- !tapi-tbd
tbd-version: 4
targets: [ x86_64-macos ]
install-name: '/usr/lib/libSystem.B.dylib'
exports:
  - targets: [ x86_64-macos ]
    symbols: [ _exit ]
"""


class Fail(Exception):
    pass


def need(cond: bool, msg: str) -> None:
    if not cond:
        raise Fail(msg)


def u32(data: bytes, off: int) -> int:
    return struct.unpack_from("<I", data, off)[0]


def u64(data: bytes, off: int) -> int:
    return struct.unpack_from("<Q", data, off)[0]


def run(cmd: list[str]) -> subprocess.CompletedProcess[str]:
    return subprocess.run(cmd, capture_output=True, text=True)


class MachO:
    def __init__(self, data: bytes):
        self.data = data
        need(len(data) >= 32, "file shorter than mach_header_64")
        (magic, _cpu, _sub, filetype, ncmds, sizeofcmds, _flags,
         _reserved) = struct.unpack_from("<IiiIIIII", data, 0)
        need(magic == MAGIC_64, f"bad magic 0x{magic:08x}")
        need(filetype in (1, MH_EXECUTE), f"bad filetype {filetype}")
        need(sizeofcmds <= len(data) - 32, "load commands past EOF")
        self.segments: list[dict] = []
        self.sections: list[dict] = []
        self.symtab: tuple[int, int, int, int] | None = None
        self.dysymtab: tuple[int, ...] | None = None
        self.dyld_info: tuple[int, int] | None = None
        self.code_signature: tuple[int, int] | None = None
        off = 32
        for _ in range(ncmds):
            need(off + 8 <= 32 + sizeofcmds, "truncated load command")
            cmd, cmdsize = struct.unpack_from("<II", data, off)
            need(cmdsize >= 8 and off + cmdsize <= 32 + sizeofcmds,
                 f"bad cmdsize {cmdsize} for cmd 0x{cmd:x}")
            if cmd == LC_SEGMENT_64:
                need(cmdsize >= 72, "short LC_SEGMENT_64")
                (segname, vmaddr, vmsize, fileoff, filesize, _maxprot,
                 _initprot, nsects, _sflags) = struct.unpack_from(
                    "<16sQQQQiiII", data, off + 8)
                seg = {
                    "name": segname.rstrip(b"\0").decode("utf-8", "replace"),
                    "vmaddr": vmaddr, "vmsize": vmsize,
                    "fileoff": fileoff, "filesize": filesize,
                }
                self.segments.append(seg)
                sh = off + 72
                need(72 + nsects * 80 <= cmdsize, "section table past cmd")
                for s in range(nsects):
                    (sectname, segname2, addr, size, offset, _align,
                     _reloff, _nreloc, _sflags2, _r1, _r2, _r3) = struct.unpack_from(
                        "<16s16sQQIIIIIIII", data, sh + s * 80)
                    self.sections.append({
                        "sect": sectname.rstrip(b"\0").decode("utf-8", "replace"),
                        "seg": segname2.rstrip(b"\0").decode("utf-8", "replace"),
                        "addr": addr, "size": size, "offset": offset,
                    })
            elif cmd == LC_SYMTAB:
                need(cmdsize == 24, "bad LC_SYMTAB size")
                self.symtab = struct.unpack_from("<IIII", data, off + 8)
            elif cmd == LC_DYSYMTAB:
                need(cmdsize == 80, "bad LC_DYSYMTAB size")
                self.dysymtab = struct.unpack_from("<18I", data, off + 8)
            elif cmd == LC_DYLD_INFO_ONLY:
                need(cmdsize == 48, "bad LC_DYLD_INFO_ONLY size")
                (_ro, _rs, bind_off, bind_size, _wo, _ws, _lo, _ls,
                 _eo, _es) = struct.unpack_from("<10I", data, off + 8)
                self.dyld_info = (bind_off, bind_size)
            elif cmd == LC_CODE_SIGNATURE:
                need(cmdsize == 16, "bad LC_CODE_SIGNATURE size")
                self.code_signature = struct.unpack_from("<II", data, off + 8)
            off += cmdsize

    def seg(self, name: str) -> dict:
        for s in self.segments:
            if s["name"] == name:
                return s
        raise Fail(f"missing segment {name}")

    def sect(self, seg: str, sect: str) -> dict:
        for s in self.sections:
            if s["seg"] == seg and s["sect"] == sect:
                return s
        raise Fail(f"missing section {seg},{sect}")

    def nlist(self) -> list[tuple[str, int, int, int, int]]:
        need(self.symtab is not None, "missing LC_SYMTAB")
        symoff, nsyms, stroff, strsize = self.symtab
        data = self.data
        need(stroff + strsize <= len(data), "string table past EOF")
        need(symoff + nsyms * NLIST64_LEN <= len(data), "nlist array past EOF")
        need(strsize > 0 and data[stroff] == 0, "string table must start with NUL")
        out = []
        for i in range(nsyms):
            strx, ntype, nsect, ndesc, nval = struct.unpack_from(
                "<IBBHQ", data, symoff + i * NLIST64_LEN)
            need(strx < strsize, f"symbol {i} strx past string table")
            end = data.find(b"\0", stroff + strx)
            need(end >= 0 and end < stroff + strsize,
                 f"unterminated symbol {i} name")
            name = data[stroff + strx:end].decode("utf-8", "replace")
            out.append((name, ntype, nsect, ndesc, nval))
        return out


def check_signature(m: MachO) -> None:
    need(m.code_signature is not None, "missing LC_CODE_SIGNATURE")
    sig_off, sig_size = m.code_signature
    data = m.data
    need(sig_off + sig_size <= len(data), "signature past EOF")
    need(sig_off % 16 == 0, "signature not 16-byte aligned")
    need(u32(data, sig_off) == 0xFADE0CC0, "bad SuperBlob magic")
    need(u32(data, sig_off + 4) == sig_size, "SuperBlob length mismatch")
    count = u32(data, sig_off + 8)
    need(count >= 3, "bad SuperBlob count")
    cd_off = None
    for i in range(count):
        btype, boff = struct.unpack_from("<II", data, sig_off + 12 + i * 8)
        if btype == 0:
            cd_off = sig_off + boff
            break
    need(cd_off is not None, "missing CodeDirectory blob")
    need(u32(data, cd_off) == 0xFADE0C02, "bad CodeDirectory magic")
    need(u32(data, cd_off + 32) == sig_off, "CodeDirectory codeLimit != sig_off")
    hash_off = u32(data, cd_off + 16)
    pages = (sig_off + 0xFFF) // 0x1000
    need(u32(data, cd_off + 28) == pages, "nCodeSlots mismatch")
    first = hashlib.sha256(data[:min(0x1000, sig_off)]).digest()
    need(data[cd_off + hash_off:cd_off + hash_off + 32] == first,
         "first page hash mismatch")
    start = (pages - 1) * 0x1000
    last = hashlib.sha256(data[start:sig_off]).digest()
    slot = cd_off + hash_off + (pages - 1) * 32
    need(data[slot:slot + 32] == last, "last page hash mismatch")


def check_linkedit(m: MachO) -> None:
    link = m.seg("__LINKEDIT")
    need(m.symtab is not None, "missing LC_SYMTAB")
    symoff, nsyms, stroff, strsize = m.symtab
    need(link["fileoff"] <= symoff, "symoff before __LINKEDIT")
    need(symoff + nsyms * NLIST64_LEN <= stroff, "nlist array overlaps string table")
    need(stroff + strsize <= link["fileoff"] + link["filesize"],
         "string table past __LINKEDIT")
    need(m.code_signature is not None, "missing LC_CODE_SIGNATURE")
    sig_off, _sig_size = m.code_signature
    need(sig_off >= stroff + strsize, "signature overlaps symbol table")
    check_signature(m)


def check_default_all_zero(m: MachO) -> None:
    need(m.symtab is not None and all(v == 0 for v in m.symtab),
         "default image LC_SYMTAB is not all zero (ADR-0272)")
    need(m.dysymtab is not None and all(v == 0 for v in m.dysymtab),
         "default image LC_DYSYMTAB is not all zero (ADR-0272)")


def check_symbols(obj: MachO, exe: MachO, expected: list[str]) -> None:
    check_linkedit(exe)
    obj_syms = {}
    for name, ntype, nsect, _ndesc, nval in obj.nlist():
        if name in expected and (ntype & N_TYPE) == N_SECT and not (ntype & N_STAB):
            obj_syms[name] = (nsect, nval)
    for name in expected:
        need(name in obj_syms, f"object missing expected symbol {name}")

    # Section numbers follow the writer's emission order: __text, __const,
    # __stubs, __data, __bss, __got (absent sections skipped).
    out_sections = []
    for seg, sect in (("__TEXT", "__text"), ("__TEXT", "__const"),
                      ("__TEXT", "__stubs"), ("__DATA", "__data"),
                      ("__DATA", "__bss"), ("__DATA", "__got")):
        try:
            out_sections.append(exe.sect(seg, sect))
        except Fail:
            continue
    obj_sections = [s for s in obj.sections if s["seg"] and s["sect"]]

    entries = exe.nlist()
    need(len(entries) >= len(expected), "too few linked symbols")
    need(exe.dysymtab is not None, "missing LC_DYSYMTAB")
    dysym = exe.dysymtab
    ilocalsym, nlocalsym, iextdefsym, nextdefsym = dysym[:4]
    need(ilocalsym == 0 and iextdefsym == nlocalsym, "bad local/external split")
    need(nlocalsym + nextdefsym == len(entries),
         "LC_DYSYMTAB counts do not match LC_SYMTAB")
    need(all(v == 0 for v in dysym[4:]), "unexpected non-zero LC_DYSYMTAB field")

    seen = {}
    for idx, (name, ntype, nsect, ndesc, nval) in enumerate(entries):
        need((ntype & N_STAB) == 0, f"STAB entry leaked: {name}")
        need((ntype & N_TYPE) == N_SECT, f"non-N_SECT entry: {name}")
        need(ndesc == 0, f"non-zero n_desc for {name}")
        need(1 <= nsect <= len(out_sections), f"bad n_sect {nsect} for {name}")
        is_ext = (ntype & N_EXT) != 0
        need(is_ext == (idx >= nlocalsym), f"symbol {name} in wrong local/external group")
        if name not in expected:
            continue
        obj_nsect, obj_nval = obj_syms[name]
        obj_sect = obj_sections[obj_nsect - 1]
        obj_off = obj_nval - obj_sect["addr"]
        want_sect = out_sections[nsect - 1]["seg"] + "," + out_sections[nsect - 1]["sect"]
        want_sect_name = obj_sect["seg"] + "," + obj_sect["sect"]
        need(want_sect == want_sect_name,
             f"{name}: n_sect {want_sect}, want {want_sect_name}")
        want_val = out_sections[nsect - 1]["addr"] + obj_off
        need(nval == want_val, f"{name}: n_value 0x{nval:x}, want 0x{want_val:x}")
        need(nval >= BASE, f"{name}: n_value below image base")
        seen[name] = nval
    for name in expected:
        need(name in seen, f"linked image missing symbol {name}")
    return seen


def check_dynamic_symbols(obj: MachO, exe: MachO,
                          expected: list[str]) -> dict[str, int]:
    """ADR-0307: defined N_SECT symbols plus trailing N_UNDF|N_EXT imports."""
    check_linkedit(exe)
    need(exe.dyld_info is not None, "missing LC_DYLD_INFO_ONLY")
    bind_off, bind_size = exe.dyld_info
    need(bind_size > 0, "empty bind opcodes")
    need(bind_off + bind_size <= len(exe.data), "bind opcodes past EOF")
    binds = exe.data[bind_off:bind_off + bind_size]
    need(b"_exit\0" in binds and binds[-1] == 0,
         "bind opcodes lack _exit/DONE")

    obj_syms = {}
    for name, ntype, nsect, _ndesc, nval in obj.nlist():
        if name in expected and (ntype & N_TYPE) == N_SECT and not (ntype & N_STAB):
            obj_syms[name] = (nsect, nval)
    for name in expected:
        need(name in obj_syms, f"object missing expected symbol {name}")

    out_sections = []
    for seg, sect in (("__TEXT", "__text"), ("__TEXT", "__const"),
                      ("__TEXT", "__stubs"), ("__DATA", "__data"),
                      ("__DATA", "__bss"), ("__DATA", "__got")):
        try:
            out_sections.append(exe.sect(seg, sect))
        except Fail:
            continue
    obj_sections = [s for s in obj.sections if s["seg"] and s["sect"]]

    entries = exe.nlist()
    dysym = exe.dysymtab
    need(dysym is not None, "missing LC_DYSYMTAB")
    (ilocalsym, nlocalsym, iextdefsym, nextdefsym,
     iundefsym, nundefsym) = dysym[:6]
    need(ilocalsym == 0 and iextdefsym == nlocalsym, "bad local/external split")
    need(iundefsym == nlocalsym + nextdefsym, "bad undefined range start")
    need(nlocalsym + nextdefsym + nundefsym == len(entries),
         "LC_DYSYMTAB counts do not match LC_SYMTAB")
    need(all(v == 0 for v in dysym[6:]), "unexpected non-zero LC_DYSYMTAB field")
    need(nundefsym >= 1, "dynamic image has no undefined symbol entry")

    seen = {}
    undef = {}
    for idx, (name, ntype, nsect, ndesc, nval) in enumerate(entries):
        need((ntype & N_STAB) == 0, f"STAB entry leaked: {name}")
        if idx < iundefsym:
            need((ntype & N_TYPE) == N_SECT, f"non-N_SECT entry: {name}")
            need(ndesc == 0, f"non-zero n_desc for {name}")
            need(1 <= nsect <= len(out_sections), f"bad n_sect {nsect} for {name}")
            is_ext = (ntype & N_EXT) != 0
            need(is_ext == (idx >= nlocalsym),
                 f"symbol {name} in wrong local/external group")
            if name not in expected:
                continue
            obj_nsect, obj_nval = obj_syms[name]
            obj_sect = obj_sections[obj_nsect - 1]
            obj_off = obj_nval - obj_sect["addr"]
            want_sect = (out_sections[nsect - 1]["seg"] + "," +
                         out_sections[nsect - 1]["sect"])
            want_sect_name = obj_sect["seg"] + "," + obj_sect["sect"]
            need(want_sect == want_sect_name,
                 f"{name}: n_sect {want_sect}, want {want_sect_name}")
            want_val = out_sections[nsect - 1]["addr"] + obj_off
            need(nval == want_val, f"{name}: n_value 0x{nval:x}, want 0x{want_val:x}")
            seen[name] = nval
        else:
            need((ntype & N_TYPE) == N_UNDF and (ntype & N_EXT) != 0,
                 f"undefined entry {name} is not N_UNDF|N_EXT")
            need(nsect == 0, f"undefined {name} has n_sect {nsect}")
            need(ndesc == 0x0100,
                 f"undefined {name} n_desc 0x{ndesc:04x}, want 0x0100 (ordinal 1)")
            need(nval == 0, f"undefined {name} has n_value 0x{nval:x}")
            undef[name] = ndesc
    for name in expected:
        need(name in seen, f"linked image missing symbol {name}")
    need("_exit" in undef, "missing undefined _exit symbol")
    return seen


def check_macos_dynamic_runtime(tatum: str, exe: str,
                                seen: dict[str, int], m: MachO) -> None:
    check_macos_runtime(tatum, exe, seen, m)
    otool_l = run(["otool", "-l", exe])
    need(otool_l.returncode == 0, f"otool -l failed: {otool_l.stderr}")
    need("LC_SYMTAB" in otool_l.stdout and "LC_DYSYMTAB" in otool_l.stdout,
         "otool -l lacks LC_SYMTAB/LC_DYSYMTAB")
    nm = run(["nm", "-u", exe])
    need(nm.returncode == 0 and "_exit" in nm.stdout,
         f"nm -u lacks _exit: {nm.stdout}{nm.stderr}")


def check_negatives(tatum: str, link: str, work: str) -> None:
    src = work / "neg.asm"
    src.write_text(SRC, encoding="utf-8")
    obj = work / "neg.o"
    p = run([tatum, "-g", "-f", "macho64", "-o", str(obj), str(src)])
    need(p.returncode == 0, f"assemble failed: {p.stderr}")

    # Binary output -g remains rejected (LK009).
    p = run([link, "-g", "--oformat=binary", "-o", str(work / "bin_g"), "-e", "_start",
             str(obj)])
    need(p.returncode == 2 and "LK009" in p.stderr, (p.returncode, p.stderr))


def check_macos_runtime(tatum: str, exe: str, seen: dict[str, int],
                        m: MachO) -> None:
    p = subprocess.run([exe], capture_output=True)
    need(p.returncode == 42, f"-g executable exited {p.returncode}, want 42")
    otool_l = run(["otool", "-l", exe])
    need(otool_l.returncode == 0, f"otool -l failed: {otool_l.stderr}")
    otool = run(["otool", "-tV", exe])
    need(otool.returncode == 0, f"otool -tV failed: {otool.stderr}")
    disasm = run([tatum, "--no-config", "--disasm", "--disasm-symbols",
                  "--color=never", exe])
    need(disasm.returncode == 0, f"tatum --disasm-symbols failed: {disasm.stderr}")
    text = m.sect("__TEXT", "__text")
    lo, hi = text["addr"], text["addr"] + text["size"]
    for name, addr in seen.items():
        if not (lo <= addr < hi):
            continue  # otool -tV and --disasm-symbols only label code sections
        label = f"{name}:"
        need(label in otool.stdout, f"otool -tV lacks label {label}")
        want_addr = f"{addr:016x}"
        need(want_addr in disasm.stdout and label in disasm.stdout,
             f"--disasm-symbols lacks {want_addr} {label}")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--link", required=True)
    args = ap.parse_args()
    try:
        with tempfile.TemporaryDirectory(prefix="macho_symtab_e2e_") as workdir:
            work = Path(workdir)
            src = work / "sym.asm"
            src.write_text(SRC, encoding="utf-8")
            obj = work / "sym.o"
            p = run([args.tatum, "-g", "-f", "macho64", "-o", str(obj), str(src)])
            need(p.returncode == 0, f"assemble -g failed: {p.stderr}")
            exe = work / "sym_g"
            p = run([args.link, "-g", "-o", str(exe), "-e", "_start", str(obj)])
            need(p.returncode == 0, f"link -g failed: {p.stderr}")
            exe_macho = MachO(exe.read_bytes())
            seen = check_symbols(MachO(obj.read_bytes()), exe_macho,
                                 ["_start", "helper", "gval"])
            print("Mach-O -g symbol table: ok")

            exe_default = work / "sym_default"
            p = run([args.link, "-o", str(exe_default), "-e", "_start", str(obj)])
            need(p.returncode == 0, f"default link failed: {p.stderr}")
            check_default_all_zero(MachO(exe_default.read_bytes()))
            print("default all-zero LC_SYMTAB: ok")

            check_negatives(args.tatum, args.link, work)
            print("LK009 negative paths: ok")

            # ADR-0307: dynamic Mach-O (-l system) carries defined N_SECT
            # entries plus the N_UNDF|N_EXT import entry.
            syslibs = work / "syslibs"
            syslibs.mkdir()
            (syslibs / "libSystem.B.tbd").write_text(SYSTEM_TBD, encoding="utf-8")
            dyn_src = work / "dyn.asm"
            dyn_src.write_text(DYN_SRC, encoding="utf-8")
            dyn_obj = work / "dyn.o"
            p = run([args.tatum, "-f", "macho64", "-o", str(dyn_obj), str(dyn_src)])
            need(p.returncode == 0, f"dynamic assemble failed: {p.stderr}")
            dyn_exe = work / "dyn_g"
            p = run([args.link, "-g", "-l", "system", "-L", str(syslibs), "-o",
                     str(dyn_exe), "-e", "_start", str(dyn_obj)])
            need(p.returncode == 0, f"dynamic link -g failed: {p.stderr}")
            dyn_macho = MachO(dyn_exe.read_bytes())
            dyn_seen = check_dynamic_symbols(MachO(dyn_obj.read_bytes()), dyn_macho,
                                             ["_start", "helper", "gval"])
            print("Mach-O -g dynamic symbol table: ok")

            dyn_default = work / "dyn_default"
            p = run([args.link, "-l", "system", "-L", str(syslibs), "-o",
                     str(dyn_default), "-e", "_start", str(dyn_obj)])
            need(p.returncode == 0, f"dynamic default link failed: {p.stderr}")
            check_default_all_zero(MachO(dyn_default.read_bytes()))
            print("dynamic default all-zero LC_SYMTAB: ok")

            if sys.platform == "darwin":
                check_macos_runtime(args.tatum, str(exe), seen, exe_macho)
                print("macOS runtime + otool -tV: ok")
                check_macos_dynamic_runtime(args.tatum, str(dyn_exe), dyn_seen,
                                            dyn_macho)
                print("macOS dynamic runtime + otool -l/-tV + nm -u: ok")
            else:
                print("macOS runtime checks skipped (non-macOS)")
    except Fail as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
