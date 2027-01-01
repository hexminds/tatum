#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""tatum-link Mach-O 32 端到端测试（TC-311 / ADR-0222）。

现代 macOS 不运行 i386 可执行文件，因此本用例在所有宿主只做结构
Golden：MH_MAGIC / CPU_TYPE_I386 / MH_EXECUTE、LC_SEGMENT 32 位布局、
LC_MAIN、绝对 __got 导入桩与 R_386 等价重定位结果。结构检查即本用例
的判定，不返回 SKIP。
"""

import argparse
import struct
import subprocess
import sys
import tempfile
from pathlib import Path


def u32(b, off):
    return struct.unpack_from("<I", b, off)[0]


def cstr(b, off, size=16):
    return b[off:off + size].split(b"\0")[0].decode("ascii", "replace")


def parse_macho32(data):
    assert u32(data, 0) == 0xFEEDFACE, "缺少 MH_MAGIC（32 位）"
    cputype = u32(data, 4)
    subtype = u32(data, 8)
    filetype = u32(data, 12)
    ncmds = u32(data, 16)
    sizeofcmds = u32(data, 20)
    assert cputype == 7, "CPU_TYPE 应为 I386"
    assert subtype == 3, "CPU_SUBTYPE 应为 I386_ALL"
    assert filetype == 2, "应为 MH_EXECUTE"
    assert 28 + sizeofcmds <= len(data), "加载命令越过文件尾"
    segs = {}
    entry = None
    off = 28
    for _ in range(ncmds):
        cmd = u32(data, off)
        size = u32(data, off + 4)
        assert size >= 8, "命令尺寸非法"
        if cmd == 1:  # LC_SEGMENT
            name = cstr(data, off + 8)
            segs[name] = {
                "vmaddr": u32(data, off + 24),
                "vmsize": u32(data, off + 28),
                "fileoff": u32(data, off + 32),
                "filesize": u32(data, off + 36),
                "nsects": u32(data, off + 48),
            }
            p = off + 56
            sections = []
            for _ in range(u32(data, off + 48)):
                sections.append({
                    "name": cstr(data, p),
                    "seg": cstr(data, p + 16),
                    "addr": u32(data, p + 32),
                    "size": u32(data, p + 36),
                    "offset": u32(data, p + 40),
                })
                p += 68
            segs[name]["sections"] = sections
        elif cmd == 0x80000028:  # LC_MAIN
            entry = u32(data, off + 8)
        off += size
    return {"segs": segs, "entryoff": entry}


def section(seg, name):
    for s in seg.get("sections", []):
        if s["name"] == name:
            return s
    return None


def run(cmd, cwd=None):
    return subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--link", required=True)
    args = ap.parse_args()

    if not Path(args.tatum).is_file() or not Path(args.link).is_file():
        print("macho32_e2e: 缺少 tatum 或 tatum-link")
        return 1

    here = Path(__file__).resolve().parent / "fixtures"
    static_asm = here / "macho32_static_exit.asm"
    system_asm = here / "macho32_system_exit.asm"
    if not static_asm.is_file() or not system_asm.is_file():
        print("macho32_e2e: 找不到夹具")
        return 1

    with tempfile.TemporaryDirectory(prefix="tatum-link-macho32-") as tmp:
        tmp = Path(tmp)
        obj = tmp / "app.o"
        exe = tmp / "app"
        p = run([args.tatum, "-f", "macho32", "-o", str(obj), str(static_asm)])
        if p.returncode != 0:
            print("macho32_e2e: 汇编失败\n%s\n%s" % (p.stdout, p.stderr))
            return 1
        p = run([args.link, "-o", str(exe), "-e", "_start", str(obj)])
        if p.returncode != 0:
            print("macho32_e2e: 链接失败\n%s\n%s" % (p.stdout, p.stderr))
            return 1
        data = exe.read_bytes()
        m = parse_macho32(data)
        for name in ("__PAGEZERO", "__TEXT", "__DATA", "__LINKEDIT"):
            assert name in m["segs"], "缺少段 %s" % name
        assert m["segs"]["__PAGEZERO"]["vmaddr"] == 0
        assert m["segs"]["__PAGEZERO"]["vmsize"] == 0x1000
        assert m["segs"]["__TEXT"]["vmaddr"] == 0x1000
        assert m["segs"]["__DATA"]["vmaddr"] == 0x2000
        text = section(m["segs"]["__TEXT"], "__text")
        dsec = section(m["segs"]["__DATA"], "__data")
        assert text and dsec, "缺少 __text/__data"
        tbytes = data[text["offset"]:text["offset"] + text["size"]]
        # push dword [value] → FF 34 25 + 绝对地址。
        assert tbytes[:3] == b"\xff\x34\x25", tbytes.hex()
        assert u32(tbytes, 3) == dsec["addr"], (hex(u32(tbytes, 3)),
                                                hex(dsec["addr"]))
        # call work → E8 + PC 相对。
        assert tbytes[8] == 0xE8, tbytes.hex()
        target = text["addr"] + 8 + 5 + struct.unpack_from("<i", tbytes, 9)[0]
        assert target == text["addr"] + text["size"] - 1, hex(target)
        assert m["entryoff"] is not None, "缺少 LC_MAIN"
        assert text["offset"] <= m["entryoff"] < text["offset"] + text["size"]

        # 可复现。
        exe2 = tmp / "app2"
        assert run([args.link, "-o", str(exe2), "-e", "_start",
                    str(obj)]).returncode == 0
        assert exe.read_bytes() == exe2.read_bytes(), "两次链接产物不一致"

        # 动态：现代宿主没有 32 位 libSystem，应报 LK019；老系统则做结构检查。
        sobj = tmp / "sys.o"
        sexe = tmp / "sys_app"
        assert run([args.tatum, "-f", "macho32", "-o", str(sobj),
                    str(system_asm)]).returncode == 0
        p = run([args.link, "-o", str(sexe), "-e", "_start", "-l", "system",
                 str(sobj)])
        if p.returncode == 0:
            sm = parse_macho32(sexe.read_bytes())
            stubs = section(sm["segs"].get("__TEXT", {}), "__stubs")
            assert stubs, "动态产物缺少 __stubs"
            assert "__got" in [s["name"] for s in
                               sm["segs"]["__DATA"]["sections"]], \
                "动态产物缺少 __got"
        else:
            assert p.returncode == 1 and "LK019" in p.stderr, (p.returncode,
                                                                p.stderr)

        # 负例：未定义符号。
        bad = tmp / "bad.asm"
        bad.write_text("bits 32\nglobal _start\nextern _Missing\n"
                       "section .text\n_start:\n    call _Missing\n    ret\n",
                       encoding="utf-8")
        badobj = tmp / "bad.o"
        assert run([args.tatum, "-f", "macho32", "-o", str(badobj),
                    str(bad)]).returncode == 0
        p = run([args.link, "-o", str(tmp / "bad"), "-e", "_start",
                 str(badobj)])
        assert p.returncode == 1 and "LK005" in p.stderr, (p.returncode,
                                                           p.stderr)

        # 负例：入口缺失。
        p = run([args.link, "-o", str(tmp / "noentry"), "-e", "nope",
                 str(obj)])
        assert p.returncode == 1 and "LK010" in p.stderr, (p.returncode,
                                                           p.stderr)

        # 负例：32/64 位混链 LK023。
        asm64 = tmp / "x64.asm"
        asm64.write_text("bits 64\nglobal _start\nsection .text\n_start:\n"
                         "    ret\n", encoding="utf-8")
        obj64 = tmp / "x64.o"
        assert run([args.tatum, "-f", "macho64", "-o", str(obj64),
                    str(asm64)]).returncode == 0
        p = run([args.link, "-o", str(tmp / "mix"), "-e", "_start", str(obj),
                 str(obj64)])
        assert p.returncode == 1 and "LK023" in p.stderr, (p.returncode,
                                                           p.stderr)

    print("macho32_e2e: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
