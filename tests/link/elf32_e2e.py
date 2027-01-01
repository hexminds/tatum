#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""tatum-link Linux ELF32 端到端测试（TC-311 / ADR-0222）。

所有宿主做结构检查：ELFCLASS32 / EM_386 / ET_EXEC、32 位程序头/节头、
R_386_32 与 R_386_PC32 回填结果、可复现。
Linux 宿主追加静态运行（退出码 42）；动态路径仅在找到 i386 glibc 与
解释器时运行。非 Linux 或缺少运行环境返回 77；不把 SKIP 当通过。
"""

import argparse
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

SKIP = 77
PT_LOAD = 1
PT_DYNAMIC = 2
PT_INTERP = 3

LIBC32 = [
    "/lib/i386-linux-gnu/libc.so.6",
    "/lib32/libc.so.6",
    "/usr/lib32/libc.so.6",
]
INTERP32 = [
    "/lib/ld-linux.so.2",
    "/lib/i386-linux-gnu/ld-linux.so.2",
]


def u16(b, off):
    return struct.unpack_from("<H", b, off)[0]


def u32(b, off):
    return struct.unpack_from("<I", b, off)[0]


def parse_elf32(data):
    assert data[:4] == b"\x7fELF", "缺少 ELF 魔数"
    assert data[4] == 1, "不是 ELF32"
    assert data[5] == 1, "不是小端"
    e_type = u16(data, 16)
    e_machine = u16(data, 18)
    e_entry = u32(data, 24)
    phoff = u32(data, 28)
    shoff = u32(data, 32)
    phentsize = u16(data, 42)
    phnum = u16(data, 44)
    shentsize = u16(data, 46)
    shnum = u16(data, 48)
    shstrndx = u16(data, 50)

    phdrs = []
    for i in range(phnum):
        base = phoff + i * phentsize
        phdrs.append({
            "type": u32(data, base),
            "offset": u32(data, base + 4),
            "vaddr": u32(data, base + 8),
            "filesz": u32(data, base + 16),
            "memsz": u32(data, base + 20),
            "flags": u32(data, base + 24),
            "align": u32(data, base + 28),
        })

    raw_sh = []
    for i in range(shnum):
        base = shoff + i * shentsize
        raw_sh.append({
            "name_off": u32(data, base),
            "type": u32(data, base + 4),
            "addr": u32(data, base + 12),
            "offset": u32(data, base + 16),
            "size": u32(data, base + 20),
            "entsize": u32(data, base + 36),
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
    return {
        "type": e_type,
        "machine": e_machine,
        "entry": e_entry,
        "phdrs": phdrs,
        "sections": sections,
    }


def section_by_name(elf, name):
    for sh in elf["sections"]:
        if sh["name"] == name:
            return sh
    return None


def dynamic_tags(data, elf):
    dyn = section_by_name(elf, ".dynamic")
    out = {}
    if not dyn:
        return out
    off = dyn["offset"]
    end = off + dyn["size"]
    while off + 8 <= end:
        tag = u32(data, off)
        val = u32(data, off + 4)
        if tag == 0:
            break
        out.setdefault(tag, val)
        off += 8
    return out


def run(cmd, cwd=None):
    return subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)


def is_elf32(path):
    try:
        with open(path, "rb") as f:
            head = f.read(5)
    except OSError:
        return False
    return head[:4] == b"\x7fELF" and head[4] == 1


def find_first(paths):
    for p in paths:
        if os.path.exists(p) and is_elf32(p):
            return p
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--link", required=True)
    args = ap.parse_args()

    if not Path(args.tatum).is_file() or not Path(args.link).is_file():
        print("elf32_e2e: 缺少 tatum 或 tatum-link，跳过")
        return SKIP

    here = Path(__file__).resolve().parent / "fixtures"
    static_asm = here / "elf32_static_exit.asm"
    libc_asm = here / "elf32_libc_exit.asm"
    if not static_asm.is_file() or not libc_asm.is_file():
        print("elf32_e2e: 找不到夹具")
        return 1

    with tempfile.TemporaryDirectory(prefix="tatum-link-elf32-") as tmp:
        tmp = Path(tmp)
        obj = tmp / "app.o"
        exe = tmp / "app"
        p = run([args.tatum, "-f", "elf32", "-o", str(obj), str(static_asm)])
        if p.returncode != 0:
            print("elf32_e2e: 汇编失败\n%s\n%s" % (p.stdout, p.stderr))
            return 1
        p = run([args.link, "-o", str(exe), "-e", "_start", str(obj)])
        if p.returncode != 0:
            print("elf32_e2e: 静态链接失败\n%s\n%s" % (p.stdout, p.stderr))
            return 1
        data = exe.read_bytes()
        elf = parse_elf32(data)
        assert elf["type"] == 2, "静态产物应为 ET_EXEC"
        assert elf["machine"] == 3, "机器类型应为 i386"
        assert elf["entry"] >= 0x08048000, hex(elf["entry"])
        assert not any(ph["type"] == PT_INTERP for ph in elf["phdrs"]), \
            "静态产物不应有 PT_INTERP"
        rload = [ph for ph in elf["phdrs"] if ph["type"] == PT_LOAD]
        assert rload, "缺少 PT_LOAD"
        assert rload[0]["flags"] & 1 and rload[0]["flags"] & 4, \
            "首个 PT_LOAD 应可读可执行"
        text = section_by_name(elf, ".text")
        rodata = section_by_name(elf, ".rodata")
        assert text and rodata, "缺少 .text/.rodata"
        tbytes = data[text["offset"]:text["offset"] + text["size"]]
        # mov eax, msg → B8 + R_386_32（绝对地址）。
        assert tbytes[0] == 0xB8, tbytes.hex()
        assert u32(tbytes, 1) == rodata["addr"], (hex(u32(tbytes, 1)),
                                                  hex(rodata["addr"]))
        # call work → E8 + R_386_PC32。
        assert tbytes[5] == 0xE8, tbytes.hex()
        call_at = text["addr"] + 5
        target = call_at + 5 + struct.unpack_from("<i", tbytes, 6)[0]
        assert target == text["addr"] + text["size"] - 1, hex(target)

        # 可复现。
        exe2 = tmp / "app2"
        assert run([args.link, "-o", str(exe2), "-e", "_start",
                    str(obj)]).returncode == 0
        assert exe.read_bytes() == exe2.read_bytes(), "两次链接产物不一致"

        # 动态：仅在宿主有 i386 glibc 与解释器时。
        dobj = tmp / "libc.o"
        dexe = tmp / "libc_app"
        assert run([args.tatum, "-f", "elf32", "-o", str(dobj),
                    str(libc_asm)]).returncode == 0
        libc = find_first(LIBC32)
        interp = find_first(INTERP32)
        if sys.platform == "linux" and libc and interp:
            p = run([args.link, "-o", str(dexe), "-e", "_start", "-l", "c",
                     "--dynamic-linker", interp, str(dobj)])
            if p.returncode != 0:
                print("elf32_e2e: 动态链接失败\n%s\n%s" % (p.stdout,
                                                           p.stderr))
                return 1
            os.chmod(dexe, 0o755)
            ddata = dexe.read_bytes()
            delf = parse_elf32(ddata)
            assert any(ph["type"] == PT_INTERP for ph in delf["phdrs"]), \
                "缺少 PT_INTERP"
            assert any(ph["type"] == PT_DYNAMIC for ph in delf["phdrs"]), \
                "缺少 PT_DYNAMIC"
            for name in (".interp", ".plt", ".got.plt", ".dynsym", ".dynstr",
                         ".rel.plt", ".dynamic"):
                assert section_by_name(delf, name) is not None, "缺少 %s" % name
            assert section_by_name(delf, ".rela.plt") is None, \
                "ELF32 不应使用 .rela.plt"
            tags = dynamic_tags(ddata, delf)
            assert tags.get(20) == 17, "DT_PLTREL 应为 DT_REL(17)"
            assert 1 in tags, "缺少 DT_NEEDED"
            p = run([str(dexe)])
            if p.returncode != 42:
                print("elf32_e2e: 动态退出码 %d，期望 42" % p.returncode)
                return 1
        else:
            print("elf32_e2e: 未找到 i386 glibc/解释器，跳过动态运行")

        # 负例：未定义符号。
        bad = tmp / "bad.asm"
        bad.write_text("bits 32\nglobal _start\nextern Missing\n"
                       "section .text\n_start:\n    call Missing\n    ret\n",
                       encoding="utf-8")
        badobj = tmp / "bad.o"
        assert run([args.tatum, "-f", "elf32", "-o", str(badobj),
                    str(bad)]).returncode == 0
        p = run([args.link, "-o", str(tmp / "bad"), "-e", "_start",
                 str(badobj)])
        assert p.returncode == 1 and "LK005" in p.stderr, (p.returncode,
                                                           p.stderr)

        # 负例：入口缺失。
        p = run([args.link, "-o", str(tmp / "noentry"), "-e", "nope", str(obj)])
        assert p.returncode == 1 and "LK010" in p.stderr, (p.returncode,
                                                           p.stderr)

        # 负例：32/64 位混链 LK023。
        asm64 = tmp / "x64.asm"
        asm64.write_text("bits 64\nglobal _start\nsection .text\n_start:\n"
                         "    ret\n", encoding="utf-8")
        obj64 = tmp / "x64.o"
        assert run([args.tatum, "-f", "elf64", "-o", str(obj64),
                    str(asm64)]).returncode == 0
        p = run([args.link, "-o", str(tmp / "mix"), "-e", "_start", str(obj),
                 str(obj64)])
        assert p.returncode == 1 and "LK023" in p.stderr, (p.returncode,
                                                           p.stderr)

        # 负例：ELF 头损坏（ET_EXEC 而非 ET_REL）。
        badelf = tmp / "badelf.o"
        hdr = bytearray(64)
        hdr[0:4] = b"\x7fELF"
        hdr[4] = 1
        hdr[5] = 1
        struct.pack_into("<H", hdr, 16, 2)
        struct.pack_into("<H", hdr, 18, 3)
        badelf.write_bytes(bytes(hdr))
        p = run([args.link, "-o", str(tmp / "badelf"), "-e", "_start",
                 str(badelf)])
        assert p.returncode == 1 and "LK012" in p.stderr, (p.returncode,
                                                           p.stderr)

        # 负例：找不到动态库。
        p = run([args.link, "-o", str(tmp / "nolib"), "-e", "_start",
                 "-l", "tatum_no_such_lib", str(dobj)])
        assert p.returncode == 1 and "LK014" in p.stderr, (p.returncode,
                                                           p.stderr)

        if sys.platform != "linux":
            print("elf32_e2e: 结构检查通过；非 Linux 宿主跳过运行")
            return SKIP
        os.chmod(exe, 0o755)
        p = run([str(exe)])
        if p.returncode != 42:
            print("elf32_e2e: 静态退出码 %d，期望 42" % p.returncode)
            return 1

    print("elf32_e2e: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
