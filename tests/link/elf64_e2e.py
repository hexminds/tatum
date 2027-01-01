#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""tatum-link Linux ELF64 端到端测试（TC-309 / TC-382）。

静态路径：tatum -f elf64 → tatum-link → 直接运行，断言退出码 42。
动态路径：-l c 链接 glibc，断言 PT_INTERP/PT_DYNAMIC、.dynsym/.rela.plt
与 DT_NEEDED，运行后退出码 42。
结构断言（ELF 头字段、负例诊断、高半核基址与 --lma-base 的 p_paddr，
ADR-0240）在所有宿主运行；执行产物与 glibc 动态链接仅在 Linux 宿主运行。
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
            "paddr": u64(data, base + 24),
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
        "shoff": shoff,
        "shentsize": shentsize,
        "shnum": shnum,
    }


def section_by_name(elf, name):
    for sh in elf["sections"]:
        if sh["name"] == name:
            return sh
    return None


def assert_section_table_sane(data, elf):
    """节头表与各节内容都落在文件内：非 NOBITS 节不越界、互不重叠（BUG-093）。"""
    assert elf["shoff"] % 8 == 0, hex(elf["shoff"])
    end = elf["shoff"] + elf["shnum"] * elf["shentsize"]
    assert end <= len(data), (end, len(data))
    spans = []
    for idx, sh in enumerate(elf["sections"]):
        if idx > 0:
            assert sh["name"], idx
        if sh["type"] == 8:  # SHT_NOBITS：不占文件字节
            continue
        assert sh["offset"] + sh["size"] <= elf["shoff"], (sh["name"], sh["offset"],
                                                           sh["size"])
        spans.append((sh["offset"], sh["offset"] + sh["size"], sh["name"]))
    spans.sort()
    for (a0, a1, an), (b0, b1, bn) in zip(spans, spans[1:]):
        assert a1 <= b0, ("overlap", an, bn)


def fake_dso_bytes():
    """最小 ELF64 ET_DYN：只有 .dynsym（导出 foo）与 .dynstr 两个节，
    用于在无 glibc 的宿主上触发动态 ELF 链接路径（TC-402）。"""

    def shdr(typ, off, size, link=0, info=0, entsize=0, align=1):
        return struct.pack("<IIQQQQIIQQ", 0, typ, 0, 0, off, size, link, info, align, entsize)

    dynsym = (struct.pack("<IBBHQQ", 0, 0, 0, 0, 0, 0)
              + struct.pack("<IBBHQQ", 1, 0x12, 0, 1, 0, 0))
    dynstr = b"\0foo\0"
    shoff = 256
    hdr = struct.pack("<4sBBBBB7sHHIQQQIHHHHHH", b"\x7fELF", 2, 1, 1, 0, 0,
                      b"\0" * 7, 3, 62, 1, 0, 0, shoff, 0, 64, 0, 0, 64, 3, 0)
    data = bytearray(hdr)
    data += dynsym
    data += dynstr
    data += b"\0" * (shoff - len(data))
    data += shdr(0, 0, 0)
    data += shdr(11, 64, 48, link=2, info=1, entsize=24, align=8)
    data += shdr(3, 112, 8, align=1)
    return bytes(data)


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


def symtab_entries(data, elf):
    """解析 .symtab/.strtab，返回每个符号的 name/bind/type/shndx/value/size。"""
    sym = section_by_name(elf, ".symtab")
    strt = section_by_name(elf, ".strtab")
    if not sym or not strt:
        return []
    strtab = data[strt["offset"]:strt["offset"] + strt["size"]]
    entsize = sym["entsize"]
    out = []
    for i in range(sym["size"] // entsize):
        base = sym["offset"] + i * entsize
        name_off = u32(data, base)
        end = strtab.index(b"\0", name_off)
        info = data[base + 4]
        out.append({
            "name": strtab[name_off:end].decode("ascii", "replace"),
            "bind": info >> 4,
            "type": info & 0xF,
            "shndx": u16(data, base + 6),
            "value": u64(data, base + 8),
            "size": u64(data, base + 16),
        })
    return out


def run(cmd, cwd=None):
    return subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)


def find_interp():
    for p in INTERPS:
        if os.path.exists(p):
            return p
    return None


def loads_of(elf):
    return [ph for ph in elf["phdrs"] if ph["type"] == PT_LOAD]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--link", required=True)
    args = ap.parse_args()

    if not Path(args.tatum).is_file() or not Path(args.link).is_file():
        print("elf64_e2e: 缺少 tatum 或 tatum-link，跳过")
        return SKIP
    linux = sys.platform == "linux"

    here = Path(__file__).resolve().parent / "fixtures"
    static_asm = here / "elf64_static_exit.asm"
    libc_asm = here / "elf64_libc_exit.asm"
    pe_asm = here / "pe64_exit.asm"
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
        if linux:
            p = run([str(exe)])
            if p.returncode != 42:
                print("elf64_e2e: 静态退出码 %d，期望 42" % p.returncode)
                return 1

        # 可复现：同一输入两次链接逐字节一致。
        exe2 = tmp / "app2"
        p = run([args.link, "-o", str(exe2), "-e", "_start", str(obj)])
        assert p.returncode == 0
        assert exe.read_bytes() == exe2.read_bytes(), "两次链接产物不一致"

        # TC-393 / ADR-0247：-g/--emit-symtab 结构用例。
        dbg_obj = tmp / "dbg.o"
        assert run([args.tatum, "-g", "-f", "elf64", "-o", str(dbg_obj),
                    str(static_asm)]).returncode == 0
        dbg_exe = tmp / "dbg.elf"
        p = run([args.link, "-g", "-o", str(dbg_exe), "-e", "_start",
                 str(dbg_obj)])
        assert p.returncode == 0, p.stderr
        dbg_data = dbg_exe.read_bytes()
        dbg_elf = parse_elf(dbg_data)
        assert section_by_name(dbg_elf, ".symtab") is not None
        assert section_by_name(dbg_elf, ".strtab") is not None
        for name in (".debug_abbrev", ".debug_info", ".debug_line",
                     ".debug_aranges"):
            sh = section_by_name(dbg_elf, name)
            assert sh is not None, "缺少 %s" % name
            assert sh["flags"] == 0 and sh["addr"] == 0, name
            assert sh["size"] > 0, name
        sym = section_by_name(dbg_elf, ".symtab")
        strt = section_by_name(dbg_elf, ".strtab")
        assert sym["link"] == dbg_elf["sections"].index(strt), sym["link"]
        assert sym["entsize"] == 24, sym["entsize"]
        entries = symtab_entries(dbg_data, dbg_elf)
        by_name = {e["name"]: e for e in entries}
        assert "_start" in by_name, "缺少 _start 符号"
        assert by_name["_start"]["value"] == dbg_elf["entry"], \
            (by_name["_start"]["value"], dbg_elf["entry"])
        assert by_name["_start"]["bind"] == 1, by_name["_start"]["bind"]
        text_idx = dbg_elf["sections"].index(section_by_name(dbg_elf, ".text"))
        assert by_name["_start"]["shndx"] == text_idx, by_name["_start"]["shndx"]
        # 重定位回填：入口 VMA 应落入 DW_AT_low_pc / DW_LNE_set_address / aranges。
        entry_le = struct.pack("<Q", dbg_elf["entry"])
        for name in (".debug_info", ".debug_line", ".debug_aranges"):
            sh = section_by_name(dbg_elf, name)
            blob = dbg_data[sh["offset"]:sh["offset"] + sh["size"]]
            assert blob.find(entry_le) >= 0, "%s 未回填入口 VMA" % name

        # TC-528 / BUG-093：NOBITS .bss 不占文件字节。未对齐的 .data 末尾接
        # 8 字节对齐的 .bss 时，对齐填充不得写进文件流：默认与 -g 产物都必须
        # 链接成功且节头表/节内容自洽（修复前默认产物节头整体错位、-g 报 LK011）。
        bss_asm = tmp / "bss_layout.asm"
        bss_asm.write_text(
            "bits 64\nglobal main\nsection .text\nmain:\n    mov eax, 42\n"
            "    ret\nsection .data\n    db 1,2,3\nsection .bss\n    resb 16\n",
            encoding="utf-8")
        bss_obj = tmp / "bss_layout.o"
        assert run([args.tatum, "-f", "elf64", "-o", str(bss_obj),
                    str(bss_asm)]).returncode == 0
        bss_exe = tmp / "bss_layout.elf"
        p = run([args.link, "-o", str(bss_exe), "-e", "main", str(bss_obj)])
        assert p.returncode == 0, p.stderr
        bss_data = bss_exe.read_bytes()
        bss_elf = parse_elf(bss_data)
        assert_section_table_sane(bss_data, bss_elf)
        bss_data_sh = section_by_name(bss_elf, ".data")
        bss_sec = section_by_name(bss_elf, ".bss")
        assert bss_data_sh is not None and bss_data_sh["size"] == 3
        assert bss_sec is not None and bss_sec["type"] == 8 and bss_sec["size"] == 16
        shstrt = section_by_name(bss_elf, ".shstrtab")
        assert bss_elf["sections"][-1]["name"] == ".shstrtab", bss_elf["sections"][-1]
        assert shstrt["offset"] + shstrt["size"] <= bss_elf["shoff"]

        bss_gobj = tmp / "bss_layout_g.o"
        assert run([args.tatum, "-g", "-f", "elf64", "-o", str(bss_gobj),
                    str(bss_asm)]).returncode == 0
        bss_gexe = tmp / "bss_layout_g.elf"
        p = run([args.link, "-g", "-o", str(bss_gexe), "-e", "main", str(bss_gobj)])
        assert p.returncode == 0, p.stderr
        bss_gdata = bss_gexe.read_bytes()
        bss_gelf = parse_elf(bss_gdata)
        assert_section_table_sane(bss_gdata, bss_gelf)
        for name in (".debug_abbrev", ".debug_info", ".debug_line",
                     ".debug_aranges"):
            sh = section_by_name(bss_gelf, name)
            assert sh is not None and sh["size"] > 0, name
        assert section_by_name(bss_gelf, ".symtab") is not None
        assert section_by_name(bss_gelf, ".strtab") is not None

        # 负例：-g 与动态 ELF（-l）→ LK009。
        # （-g 对 ELF32 与 PE 的正例见 TC-465 / ADR-0282 D6/D7 的
        # debug_passthrough_e2e.py；此处不再断言两者被拒绝。）
        p = run([args.link, "-g", "-o", str(tmp / "gdyn.elf"), "-e", "_start",
                 "-l", "c", str(obj)])
        assert p.returncode == 2 and "LK009" in p.stderr, (p.returncode, p.stderr)

        # 负例：-g 与 --oformat=binary → LK009。
        p = run([args.link, "-g", "--oformat=binary", "-o", str(tmp / "gbin"),
                 "-e", "_start", str(obj)])
        assert p.returncode == 2 and "LK009" in p.stderr, (p.returncode, p.stderr)

        # 裸机/高半核：默认 p_paddr == p_vaddr。
        bm_src = tmp / "bare.asm"
        bm_src.write_text(
            "bits 64\nglobal _start\nsection .text\n_start:\n    ret\n"
            "section .data\nval: dq 7\n", encoding="utf-8")
        bm_obj = tmp / "bare.o"
        assert run([args.tatum, "-f", "elf64", "-o", str(bm_obj),
                    str(bm_src)]).returncode == 0
        hi = "0xFFFFFFFF80100000"
        bm_def = tmp / "bare_default.elf"
        p = run([args.link, "-o", str(bm_def), "-e", "_start",
                 "--image-base", hi, str(bm_obj)])
        assert p.returncode == 0, p.stderr
        def_elf = parse_elf(bm_def.read_bytes())
        def_loads = loads_of(def_elf)
        assert len(def_loads) == 2, def_loads
        assert def_elf["entry"] >> 32 == 0xFFFFFFFF, hex(def_elf["entry"])
        for ph in def_loads:
            assert ph["vaddr"] == ph["paddr"], ph
        assert def_loads[0]["vaddr"] == 0xFFFFFFFF80100000, hex(def_loads[0]["vaddr"])

        # --lma-base：p_paddr 走物理基址，p_vaddr 保持高半核。
        bm_elf = tmp / "bare_lma.elf"
        p = run([args.link, "-o", str(bm_elf), "-e", "_start",
                 "--image-base", hi, "--lma-base", "0x100000", str(bm_obj)])
        assert p.returncode == 0, p.stderr
        belf = parse_elf(bm_elf.read_bytes())
        loads = loads_of(belf)
        assert len(loads) == 2, loads
        assert loads[0]["vaddr"] == 0xFFFFFFFF80100000, hex(loads[0]["vaddr"])
        assert loads[0]["paddr"] == 0x100000, hex(loads[0]["paddr"])
        assert loads[1]["vaddr"] == 0xFFFFFFFF80101000, hex(loads[1]["vaddr"])
        assert loads[1]["paddr"] == 0x101000, hex(loads[1]["paddr"])
        for ph in belf["phdrs"]:
            if ph["type"] != PT_LOAD:
                assert ph["paddr"] == ph["vaddr"], ph

        # 负例：--image-base 越过 64 位回绕 → LK008。
        p = run([args.link, "-o", str(tmp / "ovf.elf"), "-e", "_start",
                 "--image-base", "0xFFFFFFFFFFFFF000", str(bm_obj)])
        assert p.returncode == 1 and "LK008" in p.stderr, (p.returncode, p.stderr)

        # 负例：--lma-base 越过 64 位 → LK008。
        p = run([args.link, "-o", str(tmp / "ovf2.elf"), "-e", "_start",
                 "--image-base", hi, "--lma-base", "0xFFFFFFFFFFFFF000",
                 str(bm_obj)])
        assert p.returncode == 1 and "LK008" in p.stderr, (p.returncode, p.stderr)

        # 负例：--lma-base 非法数值 → LK009。
        p = run([args.link, "-o", str(tmp / "badlma.elf"), "-e", "_start",
                 "--lma-base", "notanumber", str(bm_obj)])
        assert p.returncode == 2 and "LK009" in p.stderr, (p.returncode, p.stderr)

        # 负例：--lma-base 用于动态 ELF（带 -l）→ LK009。
        p = run([args.link, "-o", str(tmp / "dynlma.elf"), "-e", "_start",
                 "--lma-base", "0x100000", "-l", "c", str(bm_obj)])
        assert p.returncode == 2 and "LK009" in p.stderr, (p.returncode, p.stderr)

        # 负例：--lma-base 用于非 ELF 输出 → LK009。
        if pe_asm.is_file():
            pe_obj = tmp / "pe.obj"
            assert run([args.tatum, "-f", "win64", "-o", str(pe_obj),
                        str(pe_asm)]).returncode == 0
            p = run([args.link, "-o", str(tmp / "pe.exe"), "-e", "_start",
                     "--lma-base", "0x100000", str(pe_obj)])
            assert p.returncode == 2 and "LK009" in p.stderr, (p.returncode, p.stderr)

        if linux:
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

            # 负例：找不到动态库 LK014。
            p = run([args.link, "-o", str(tmp / "nolib"), "-e", "_start",
                     "-l", "tatum_no_such_lib", str(dobj)])
            assert p.returncode == 1 and "LK014" in p.stderr, (p.returncode, p.stderr)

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

        # TC-391 / ADR-0245：边界符号默认生效，无需任何选项。
        bnd = tmp / "bnd.asm"
        bnd.write_text(
            "bits 64\nglobal _start\nextern __bss_start\nextern __bss_end\n"
            "extern __image_start\nsection .text\n_start:\n"
            "    dq __bss_start\n    dq __bss_end\n    dq __image_start\n"
            "    ret\nsection .bss\n    resb 16\n", encoding="utf-8")
        bndobj = tmp / "bnd.o"
        assert run([args.tatum, "-f", "elf64", "-o", str(bndobj),
                    str(bnd)]).returncode == 0
        bndexe = tmp / "bnd.elf"
        assert run([args.link, "-o", str(bndexe), "-e", "_start",
                    str(bndobj)]).returncode == 0
        bdata = bndexe.read_bytes()
        belf = parse_elf(bdata)
        btext = section_by_name(belf, ".text")
        bbss = section_by_name(belf, ".bss")
        assert btext and bbss, "缺少 .text/.bss"
        boff = btext["offset"]
        assert u64(bdata, boff) == bbss["addr"], hex(u64(bdata, boff))
        assert u64(bdata, boff + 8) == bbss["addr"] + bbss["size"], \
            hex(u64(bdata, boff + 8))
        loadv = min(ph["vaddr"] for ph in belf["phdrs"] if ph["type"] == PT_LOAD)
        assert u64(bdata, boff + 16) == loadv, hex(u64(bdata, boff + 16))

        # TC-402 / ADR-0251：reflect 元数据跨对象合并、name_off 修正与四个边界符号。
        ra = tmp / "refl_a.asm"
        ra.write_text(
            "bits 64\nglobal _start\n"
            "section .text\n_start:\n    ret\nalpha:\n    nop\nalpha_end:\n    ret\n"
            "reflect alpha, alpha_end\n", encoding="utf-8")
        rb = tmp / "refl_b.asm"
        rb.write_text(
            "bits 64\nglobal beta\n"
            "extern __tatum_symtab_start\nextern __tatum_symtab_end\n"
            "extern __tatum_strtab_start\nextern __tatum_strtab_end\n"
            "section .text\nbeta:\n    nop\nbeta_end:\n    nop\n"
            "reflect beta, beta_end\n"
            "section .data\nwalk:\n"
            "    dq __tatum_symtab_start\n    dq __tatum_symtab_end\n"
            "    dq __tatum_strtab_start\n    dq __tatum_strtab_end\n", encoding="utf-8")
        rao = tmp / "refl_a.o"
        rbo = tmp / "refl_b.o"
        for src, obj in ((ra, rao), (rb, rbo)):
            p = run([args.tatum, "-f", "elf64", "-o", str(obj), str(src)])
            assert p.returncode == 0, "reflect 汇编失败\n%s\n%s" % (p.stdout, p.stderr)
        refl_elf = tmp / "refl.elf"
        p = run([args.link, "-o", str(refl_elf), "-e", "_start", str(rao), str(rbo)])
        assert p.returncode == 0, "reflect 链接失败\n%s\n%s" % (p.stdout, p.stderr)
        rdata = refl_elf.read_bytes()
        relf = parse_elf(rdata)
        rsym = section_by_name(relf, ".tatum.symtab")
        rstr = section_by_name(relf, ".tatum.strtab")
        rtext = section_by_name(relf, ".text")
        rdat = section_by_name(relf, ".data")
        assert rsym and rstr and rtext and rdat, "缺少 reflect 节"
        assert rsym["flags"] == 2 and rstr["flags"] == 2, (rsym["flags"], rstr["flags"])
        assert rsym["size"] == 48 and rstr["size"] == 11, (rsym["size"], rstr["size"])
        assert rsym["addr"] < rstr["addr"] < rdat["addr"]
        assert rdata[rstr["offset"]:rstr["offset"] + rstr["size"]] == b"alpha\x00beta\x00"
        so = rsym["offset"]
        assert u64(rdata, so) == rtext["addr"] + 1, hex(u64(rdata, so))
        assert u64(rdata, so + 8) == rtext["addr"] + 2, hex(u64(rdata, so + 8))
        assert u32(rdata, so + 16) == 0 and u32(rdata, so + 20) == 0
        assert u64(rdata, so + 24) == rtext["addr"] + 16, hex(u64(rdata, so + 24))
        assert u64(rdata, so + 32) == rtext["addr"] + 17, hex(u64(rdata, so + 32))
        assert u32(rdata, so + 40) == 6 and u32(rdata, so + 44) == 0
        do = rdat["offset"]
        assert [u64(rdata, do + k * 8) for k in range(4)] == [
            rsym["addr"], rsym["addr"] + rsym["size"],
            rstr["addr"], rstr["addr"] + rstr["size"]]

        # 负例：不支持的输出格式在汇编时报 AS294 并点名格式。
        for fmt, bits in (("macho64", 64), ("elf32", 32), ("win32", 32), ("macho32", 32)):
            fsrc = tmp / ("refl_bad_%s.asm" % fmt)
            fsrc.write_text(
                "bits %d\nsection .text\nfoo:\n    nop\nreflect foo, foo\n" % bits,
                encoding="utf-8")
            p = run([args.tatum, "-f", fmt, "-o", str(tmp / ("refl_bad_%s.o" % fmt)),
                     str(fsrc)])
            assert p.returncode == 1 and "AS294" in p.stderr and fmt in p.stderr, \
                (fmt, p.returncode, p.stderr)

        # 负例：动态 ELF（-l）与 reflect 互斥 → LK009；无 reflect 的对照可链接。
        dso = tmp / "fake.so"
        dso.write_bytes(fake_dso_bytes())
        dyn_a = tmp / "refl_dyn.asm"
        dyn_a.write_text(
            "bits 64\nglobal _start\nextern foo\nsection .text\n"
            "_start:\n    call foo\n    ret\n"
            "alpha:\n    nop\nalpha_end:\n    nop\n"
            "reflect alpha, alpha_end\n", encoding="utf-8")
        dyn_b = tmp / "refl_dyn_plain.asm"
        dyn_b.write_text(
            "bits 64\nglobal _start\nextern foo\nsection .text\n"
            "_start:\n    call foo\n    ret\n", encoding="utf-8")
        dyn_ao = tmp / "refl_dyn.o"
        dyn_bo = tmp / "refl_dyn_plain.o"
        for src, obj in ((dyn_a, dyn_ao), (dyn_b, dyn_bo)):
            p = run([args.tatum, "-f", "elf64", "-o", str(obj), str(src)])
            assert p.returncode == 0, "动态用例汇编失败\n%s\n%s" % (p.stdout, p.stderr)
        p = run([args.link, "-o", str(tmp / "refl_dyn.elf"), "-e", "_start",
                 "-L", str(tmp), "-l", "fake.so", str(dyn_ao)])
        assert p.returncode == 1 and "LK009" in p.stderr, \
            (p.returncode, p.stderr)
        p = run([args.link, "-o", str(tmp / "refl_dyn_plain.elf"), "-e", "_start",
                 "-L", str(tmp), "-l", "fake.so", str(dyn_bo)])
        assert p.returncode == 0, "对照动态链接失败\n%s\n%s" % (p.stdout, p.stderr)

        # 负例：畸形 reflect 元数据（name_off 越界）→ LK008（退出码 1）。
        bad = bytearray(rao.read_bytes())
        bshoff = u64(bad, 40)
        bshnum = u16(bad, 60)
        bshstr = u16(bad, 62)
        bsh = [struct.unpack_from("<IIQQQQIIQQ", bad, bshoff + i * 64) for i in range(bshnum)]
        btab = bsh[bshstr][4]
        for s in bsh:
            nm_end = bad.index(b"\0", btab + s[0])
            if bad[btab + s[0]:nm_end] == b".tatum.symtab":
                struct.pack_into("<I", bad, s[4] + 16, 0xFFFF)
        badobj = tmp / "refl_bad_nameoff.o"
        badobj.write_bytes(bytes(bad))
        p = run([args.link, "-o", str(tmp / "refl_bad.elf"), "-e", "_start",
                 str(badobj), str(rbo)])
        assert p.returncode == 1 and "LK008" in p.stderr, (p.returncode, p.stderr)

    print("elf64_e2e: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
