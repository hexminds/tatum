#!/usr/bin/env python
"""tatum-link Linux ELF64 端到端测试（TC-309）。

静态路径：tatum -f elf64 → tatum-link → 直接运行，断言退出码 42。
动态路径：-l c 链接 glibc，断言 PT_INTERP/PT_DYNAMIC、.dynsym/.rela.plt
与 DT_NEEDED，运行后退出码 42。
非 Linux 宿主以 77 跳过；不把 SKIP 当通过。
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

INTERPS = [
    "/lib64/ld-linux-x86-64.so.2",
    "/lib/x86_64-linux-gnu/ld-linux-x86-64.so.2",
    "/usr/lib64/ld-linux-x86-64.so.2",
]


def u16(b, off):
    return struct.unpack_from("<H", b, off)[0]


def u32(b, off):
    return struct.unpack_from("<I", b, off)[0]


def u64(b, off):
    return struct.unpack_from("<Q", b, off)[0]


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
            "type": u32(data, base),
            "flags": u32(data, base + 4),
            "offset": u64(data, base + 8),
            "vaddr": u64(data, base + 16),
            "filesz": u64(data, base + 32),
            "memsz": u64(data, base + 40),
            "align": u64(data, base + 48),
        })

    raw_sh = []
    for i in range(shnum):
        base = shoff + i * shentsize
        raw_sh.append({
            "name_off": u32(data, base),
            "type": u32(data, base + 4),
            "flags": u64(data, base + 8),
            "addr": u64(data, base + 16),
            "offset": u64(data, base + 24),
            "size": u64(data, base + 32),
            "link": u32(data, base + 40),
            "info": u32(data, base + 44),
            "align": u64(data, base + 48),
            "entsize": u64(data, base + 56),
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


def dynamic_needed(data, elf):
    dyn = section_by_name(elf, ".dynamic")
    dynstr = section_by_name(elf, ".dynstr")
    if not dyn or not dynstr:
        return []
    strtab = data[dynstr["offset"]:dynstr["offset"] + dynstr["size"]]
    out = []
    off = dyn["offset"]
    end = off + dyn["size"]
    while off + 16 <= end:
        tag = u64(data, off)
        val = u64(data, off + 8)
        if tag == 0:
            break
        if tag == 1:
            stop = strtab.index(b"\0", val)
            out.append(strtab[val:stop].decode("ascii", "replace"))
        off += 16
    return out


def run(cmd, cwd=None):
    return subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)


def find_interp():
    for p in INTERPS:
        if os.path.exists(p):
            return p
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--link", required=True)
    args = ap.parse_args()

    if sys.platform != "linux":
        print("elf64_e2e: 非 Linux 宿主，跳过")
        return SKIP
    if not Path(args.tatum).is_file() or not Path(args.link).is_file():
        print("elf64_e2e: 缺少 tatum 或 tatum-link，跳过")
        return SKIP

    here = Path(__file__).resolve().parent / "fixtures"
    static_asm = here / "elf64_static_exit.asm"
    libc_asm = here / "elf64_libc_exit.asm"
    if not static_asm.is_file() or not libc_asm.is_file():
        print("elf64_e2e: 找不到夹具")
        return 1

    with tempfile.TemporaryDirectory(prefix="tatum-link-elf-") as tmp:
        tmp = Path(tmp)
        obj = tmp / "app.o"
        exe = tmp / "app"
        p = run([args.tatum, "-f", "elf64", "-o", str(obj), str(static_asm)])
        if p.returncode != 0:
            print("elf64_e2e: 汇编失败\n%s\n%s" % (p.stdout, p.stderr))
            return 1
        p = run([args.link, "-o", str(exe), "-e", "_start", str(obj)])
        if p.returncode != 0:
            print("elf64_e2e: 静态链接失败\n%s\n%s" % (p.stdout, p.stderr))
            return 1
        os.chmod(exe, 0o755)
        data = exe.read_bytes()
        elf = parse_elf(data)
        assert elf["type"] == 2, "静态产物应为 ET_EXEC"
        assert elf["machine"] == 62, "机器类型应为 x86-64"
        assert not any(ph["type"] == PT_INTERP for ph in elf["phdrs"]), \
            "静态产物不应有 PT_INTERP"
        assert section_by_name(elf, ".text") is not None
        p = run([str(exe)])
        if p.returncode != 42:
            print("elf64_e2e: 静态退出码 %d，期望 42" % p.returncode)
            return 1

        # 可复现：同一输入两次链接逐字节一致。
        exe2 = tmp / "app2"
        p = run([args.link, "-o", str(exe2), "-e", "_start", str(obj)])
        assert p.returncode == 0
        assert exe.read_bytes() == exe2.read_bytes(), "两次链接产物不一致"

        # 动态：glibc。
        dobj = tmp / "libc.o"
        dexe = tmp / "libc_app"
        assert run([args.tatum, "-f", "elf64", "-o", str(dobj),
                    str(libc_asm)]).returncode == 0
        cmd = [args.link, "-o", str(dexe), "-e", "_start", "-l", "c"]
        interp = find_interp()
        if interp:
            cmd += ["--dynamic-linker", interp]
        cmd.append(str(dobj))
        p = run(cmd)
        if p.returncode != 0:
            print("elf64_e2e: 动态链接失败\n%s\n%s" % (p.stdout, p.stderr))
            return 1
        os.chmod(dexe, 0o755)
        ddata = dexe.read_bytes()
        delf = parse_elf(ddata)
        assert any(ph["type"] == PT_INTERP for ph in delf["phdrs"]), \
            "缺少 PT_INTERP"
        assert any(ph["type"] == PT_DYNAMIC for ph in delf["phdrs"]), \
            "缺少 PT_DYNAMIC"
        for name in (".interp", ".plt", ".got.plt", ".dynsym", ".dynstr",
                     ".rela.plt", ".dynamic"):
            assert section_by_name(delf, name) is not None, "缺少 %s" % name
        needed = dynamic_needed(ddata, delf)
        assert any(n.startswith("libc.so") for n in needed), needed
        p = run([str(dexe)])
        if p.returncode != 42:
            print("elf64_e2e: 动态退出码 %d，期望 42" % p.returncode)
            return 1

        # 负例：未定义符号 LK005。
        bad = tmp / "bad.asm"
        bad.write_text(
            "bits 64\nglobal _start\nextern Missing\nsection .text\n"
            "_start:\n    call Missing\n    ret\n", encoding="utf-8")
        badobj = tmp / "bad.o"
        assert run([args.tatum, "-f", "elf64", "-o", str(badobj),
                    str(bad)]).returncode == 0
        p = run([args.link, "-o", str(tmp / "bad"), "-e", "_start", str(badobj)])
        assert p.returncode == 1 and "LK005" in p.stderr, (p.returncode, p.stderr)

        # 负例：入口缺失 LK010。
        p = run([args.link, "-o", str(tmp / "noentry"), "-e", "nope", str(obj)])
        assert p.returncode == 1 and "LK010" in p.stderr, (p.returncode, p.stderr)

        # 负例：--subsystem 只对 PE 有效 LK009。
        p = run([args.link, "-o", str(tmp / "x"), "-e", "_start",
                 "--subsystem", "console", str(obj)])
        assert p.returncode == 2 and "LK009" in p.stderr, (p.returncode, p.stderr)

        # 负例：混用 COFF 与 ELF LK013。
        junk = tmp / "junk.obj"
        junk.write_bytes(b"NOTELF\0\0")
        p = run([args.link, "-o", str(tmp / "mix"), "-e", "_start", str(obj),
                 str(junk)])
        assert p.returncode == 1 and "LK013" in p.stderr, (p.returncode, p.stderr)

        # 负例：ELF 头损坏 LK012。
        badelf = tmp / "badelf.o"
        hdr = bytearray(64)
        hdr[0:4] = b"\x7fELF"
        hdr[4] = 2
        hdr[5] = 1
        struct.pack_into("<H", hdr, 16, 2)  # ET_EXEC 不是 ET_REL
        struct.pack_into("<H", hdr, 18, 62)
        badelf.write_bytes(bytes(hdr))
        p = run([args.link, "-o", str(tmp / "badelf"), "-e", "_start",
                 str(badelf)])
        assert p.returncode == 1 and "LK012" in p.stderr, (p.returncode, p.stderr)

        # 负例：找不到动态库 LK014。
        p = run([args.link, "-o", str(tmp / "nolib"), "-e", "_start",
                 "-l", "tatum_no_such_lib", str(dobj)])
        assert p.returncode == 1 and "LK014" in p.stderr, (p.returncode, p.stderr)

    print("elf64_e2e: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
