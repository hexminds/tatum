#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""tatum-link Windows PE32 端到端测试（TC-311 / ADR-0222）。

流程：tatum -f win32 生成 COFF → tatum-link 链接 → 断言 PE32 头、4 字节
导入槽与绝对桩 → 在 Windows 上运行并断言退出码 42。
非 Windows 宿主做结构检查后以 77 跳过；不把 SKIP 当通过。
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


def rva_to_off(data, opt, optsz, rva):
    nsec = u16(data, opt - 20 + 2)
    sh = opt + optsz
    for i in range(nsec):
        base = sh + i * 40
        va = u32(data, base + 12)
        vs = u32(data, base + 8)
        raw = u32(data, base + 20)
        rawsz = u32(data, base + 16)
        span = max(vs, rawsz)
        if va <= rva < va + span:
            return raw + (rva - va)
    raise AssertionError("RVA 0x%x 不在任何节内" % rva)


def cstr(data, off):
    end = data.index(b"\0", off)
    return data[off:end].decode("ascii", "replace")


def parse_pe32(data):
    assert data[:2] == b"MZ", "缺少 MZ"
    pe = u32(data, 0x3C)
    assert data[pe:pe + 4] == b"PE\0\0"
    coff = pe + 4
    machine = u16(data, coff)
    nsec = u16(data, coff + 2)
    optsz = u16(data, coff + 16)
    chars = u16(data, coff + 18)
    opt = coff + 20
    magic = u16(data, opt)
    assert magic == 0x10B, "期望 PE32，实际 0x%x" % magic
    assert machine == 0x14C, "机器应为 i386，实际 0x%x" % machine
    assert optsz == 0xE0, "PE32 可选头应为 0xE0，实际 0x%x" % optsz
    assert chars & 0x0100, "缺少 32BIT_MACHINE"
    assert chars & 0x0001, "缺少 RELOCS_STRIPPED"
    base = u32(data, opt + 28)
    base_data = u32(data, opt + 24)
    entry = u32(data, opt + 16)
    dd = opt + 96
    imp_rva = u32(data, dd + 8)
    imp_size = u32(data, dd + 12)
    iat_rva = u32(data, dd + 12 * 8)
    iat_size = u32(data, dd + 12 * 8 + 4)
    return {
        "nsec": nsec,
        "image_base": base,
        "base_of_data": base_data,
        "entry": entry,
        "imp_rva": imp_rva,
        "imp_size": imp_size,
        "iat_rva": iat_rva,
        "iat_size": iat_size,
        "opt": opt,
        "optsz": optsz,
    }


def parse_imports(data, pe):
    opt = pe["opt"]
    dlls = []
    names = []
    pos = rva_to_off(data, opt, pe["optsz"], pe["imp_rva"])
    while True:
        desc = data[pos:pos + 20]
        if desc == b"\0" * 20:
            break
        name_rva = u32(desc, 12)
        ilt_rva = u32(desc, 0)
        dlls.append(cstr(data, rva_to_off(data, opt, pe["optsz"], name_rva)))
        toff = rva_to_off(data, opt, pe["optsz"], ilt_rva)
        while True:
            ent = u32(data, toff)
            if ent == 0:
                break
            assert not (ent & (1 << 31)), "PE32 ILT 不应带序号标志"
            hn = rva_to_off(data, opt, pe["optsz"], ent)
            names.append(cstr(data, hn + 2))
            toff += 4
        pos += 20
    return dlls, names


def build_kernel32_dll():
    """Build a minimal PE32 DLL exporting `ExitProcess` (DLL name kernel32.dll).

    Non-Windows hosts have no system kernel32.dll, but the structural check needs
    a real PE import library to read the export table. This mirrors
    tests/unit/test_link_pe.c `build_dll(is32)` byte-for-byte, so the test no
    longer depends on Windows System32.
    """
    def p16(buf, off, v):
        struct.pack_into("<H", buf, off, v)

    def p32(buf, off, v):
        struct.pack_into("<I", buf, off, v)

    buf = bytearray(0x600)
    buf[0:2] = b"MZ"
    p32(buf, 0x3C, 0x40)
    buf[0x40:0x44] = b"PE\0\0"
    coff = 0x44
    p16(buf, coff + 0, 0x014C)    # Machine i386
    p16(buf, coff + 2, 1)         # NumberOfSections
    p16(buf, coff + 16, 0xE0)     # SizeOfOptionalHeader
    p16(buf, coff + 18, 0x2022)   # EXECUTABLE | LARGE_ADDRESS_AWARE | DLL
    opt = 0x58
    p16(buf, opt + 0, 0x10B)      # PE32 magic
    p32(buf, opt + 32, 0x1000)    # SectionAlignment
    p32(buf, opt + 36, 0x200)     # FileAlignment
    p32(buf, opt + 56, 0x2000)    # SizeOfImage
    p32(buf, opt + 60, 0x200)     # SizeOfHeaders
    p16(buf, opt + 68, 3)         # Subsystem console
    dd = 96
    p32(buf, opt + dd - 4, 16)    # NumberOfRvaAndSizes
    p32(buf, opt + dd, 0x1000)    # Export RVA
    p32(buf, opt + dd + 4, 0x40)  # Export size
    sh = 0x58 + 0xE0              # Section table
    buf[sh:sh + 8] = b".edata\0\0"
    p32(buf, sh + 8, 0x200)       # VirtualSize
    p32(buf, sh + 12, 0x1000)     # VirtualAddress
    p32(buf, sh + 16, 0x200)      # SizeOfRawData
    p32(buf, sh + 20, 0x400)      # PointerToRawData
    p32(buf, sh + 36, 0x40000040) # INITIALIZED_DATA | READ
    ed = 0x400                    # RVA 0x1000
    p32(buf, ed + 12, 0x1080)     # Name RVA -> "kernel32.dll"
    p32(buf, ed + 20, 1)          # NumberOfFunctions
    p32(buf, ed + 24, 1)          # NumberOfNames
    p32(buf, ed + 28, 0x1040)     # AddressOfFunctions
    p32(buf, ed + 32, 0x1048)     # AddressOfNames
    p32(buf, ed + 36, 0x1050)     # AddressOfNameOrdinals
    p32(buf, 0x440, 0x1100)       # Function RVA (outside export dir: not a forwarder)
    p32(buf, 0x448, 0x1060)       # Name RVA -> "ExitProcess"
    p16(buf, 0x450, 0)            # Ordinal
    buf[0x460:0x460 + 12] = b"ExitProcess\0"
    buf[0x480:0x480 + 13] = b"kernel32.dll\0"
    return bytes(buf)


def run(cmd, cwd=None):
    return subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--link", required=True)
    args = ap.parse_args()

    if not Path(args.tatum).is_file() or not Path(args.link).is_file():
        print("link_pe32_e2e: 缺少 tatum 或 tatum-link，跳过")
        return SKIP

    fixture = (Path(__file__).resolve().parent / "fixtures" / "pe32_exit.asm")
    if not fixture.is_file():
        print("link_pe32_e2e: 找不到夹具 %s" % fixture)
        return 1

    with tempfile.TemporaryDirectory(prefix="tatum-link-pe32-") as tmp:
        tmp = Path(tmp)
        obj = tmp / "app.obj"
        exe = tmp / "app.exe"
        # Non-Windows hosts have no system kernel32.dll; provide a minimal PE32 DLL
        # fixture for `-l kernel32` export resolution. Windows keeps linking the
        # real system kernel32.dll to cover its actual export table.
        dll_extra = []
        if os.name != "nt":
            (tmp / "kernel32.dll").write_bytes(build_kernel32_dll())
            dll_extra = ["-L", str(tmp)]
        p = run([args.tatum, "-f", "win32", "-o", str(obj), str(fixture)])
        if p.returncode != 0:
            print("link_pe32_e2e: 汇编失败\n%s\n%s" % (p.stdout, p.stderr))
            return 1
        p = run([args.link, "-o", str(exe), "-e", "start", "-l", "kernel32",
                 *dll_extra, str(obj)])
        if p.returncode != 0:
            print("link_pe32_e2e: 链接失败\n%s\n%s" % (p.stdout, p.stderr))
            return 1
        data = exe.read_bytes()
        pe = parse_pe32(data)
        assert pe["image_base"] == 0x400000, hex(pe["image_base"])
        assert pe["base_of_data"] != 0, "缺少 BaseOfData"
        assert pe["iat_size"] == 8, "IAT 应为 1 槽 + 4 字节终止项"
        dlls, names = parse_imports(data, pe)
        assert "kernel32.dll" in [d.lower() for d in dlls], dlls
        assert "ExitProcess" in names, names

        # 桩必须是 FF 25 + IAT 绝对 VA（6 字节）。
        stub = b"\xff\x25" + struct.pack(
            "<I", pe["image_base"] + pe["iat_rva"])
        assert stub in data, "缺少 PE32 绝对导入桩"

        # 可复现。
        exe2 = tmp / "app2.exe"
        assert run([args.link, "-o", str(exe2), "-e", "start", "-l",
                    "kernel32", *dll_extra, str(obj)]).returncode == 0
        assert exe.read_bytes() == exe2.read_bytes()

        # 负例：未定义符号。
        bad = tmp / "bad.asm"
        bad.write_text("bits 32\nglobal start\nextern Missing\n"
                       "section .text\nstart:\n    call Missing\n    ret\n",
                       encoding="utf-8")
        badobj = tmp / "bad.obj"
        assert run([args.tatum, "-f", "win32", "-o", str(badobj),
                    str(bad)]).returncode == 0
        p = run([args.link, "-o", str(tmp / "bad.exe"), "-e", "start",
                 "-l", "kernel32", *dll_extra, str(badobj)])
        assert p.returncode == 1 and "LK005" in p.stderr, (p.returncode,
                                                           p.stderr)

        # 负例：入口缺失（用无导入的对象，避免先报 LK005）。
        plain = tmp / "plain.asm"
        plain.write_text("bits 32\nglobal start\nsection .text\nstart:\n"
                         "    ret\n", encoding="utf-8")
        plainobj = tmp / "plain.obj"
        assert run([args.tatum, "-f", "win32", "-o", str(plainobj),
                    str(plain)]).returncode == 0
        p = run([args.link, "-o", str(tmp / "noentry.exe"), "-e", "nope",
                 str(plainobj)])
        assert p.returncode == 1 and "LK010" in p.stderr, (p.returncode,
                                                           p.stderr)

        # 负例：PE32 基址超过 32 位。
        p = run([args.link, "-o", str(tmp / "big.exe"), "-e", "start",
                 "--image-base", "0x140000000", "-l", "kernel32", *dll_extra,
                 str(obj)])
        assert p.returncode == 2 and "LK009" in p.stderr, (p.returncode,
                                                           p.stderr)

        # 负例：32/64 位混链 LK023。
        obj64 = tmp / "x64.obj"
        asm64 = tmp / "x64.asm"
        asm64.write_text("bits 64\nglobal start\nsection .text\nstart:\n"
                         "    ret\n", encoding="utf-8")
        assert run([args.tatum, "-f", "win64", "-o", str(obj64),
                    str(asm64)]).returncode == 0
        p = run([args.link, "-o", str(tmp / "mix.exe"), "-e", "start",
                 "-l", "kernel32", *dll_extra, str(obj), str(obj64)])
        assert p.returncode == 1 and "LK023" in p.stderr, (p.returncode,
                                                           p.stderr)

        if os.name != "nt":
            print("link_pe32_e2e: 结构检查通过；非 Windows 宿主跳过运行")
            return SKIP
        p = run([str(exe)])
        if p.returncode != 42:
            print("link_pe32_e2e: 退出码 %d，期望 42" % p.returncode)
            return 1

    print("link_pe32_e2e: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
