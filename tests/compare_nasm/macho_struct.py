#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""Mach-O（macho64）结构对拍：tatum 与 NASM 3.02 的 ``.o`` 比结构，不比整文件。

**为什么不能逐字节对拍**（ADR-0047 D6）：三处刻意的差异——

1. **节对齐**：tatum 按节的 ``align`` 上抬 ``addr``/``offset`` 并在文件里填零，
   NASM 的 macho64 把每节的 ``align`` 一律写 0、节与节之间不留缝隙。地址与
   文件偏移因此整体错位，但**节内字节**与**节内偏移**完全一致。本脚本只比
   节内字节、大小与 flags，不比 ``addr``/``offset``/``align``。
2. **重定位顺序**：NASM 按创建顺序写（``call g`` 在 ``[rel g]`` 之后才入库，
   所以 ``addr=0x7`` 排在 ``0x1`` 前面）；tatum 按 ``addr`` 升序写（ADR-0047 D4）。
   因此重定位按**集合**比较，不比顺序。
3. **符号 ``value``**：与第 1 条同源。本脚本把 ``value`` 换算成**节内偏移**
   （``value - 所在节 addr``）再比。

除这三项外：头字段、单个无名段（``vmaddr``/``maxprot``/``initprot``）、节的
``sectname``/``segname``/``size``/``flags``（含 ``S_ZEROFILL``）、重定位的
``(节名, 节内 offset, pcrel, length, extern, type, 目标符号名)``、符号的
``(名字, n_type, 节名, 节内 value)`` 集合都必须相等。

用法::

    python tests/compare_nasm/macho_struct.py --tatum <path/to/tatum> [--nasm <path>]

退出码：0 全部一致；1 有差异；77 未找到 NASM（CTest 记为 SKIP）。
"""

from __future__ import annotations

import argparse
import os
import shutil
import struct
import subprocess
import sys
import tempfile

MACHO_HEADER = 32
LC_SEGMENT_64 = 0x19
LC_SYMTAB = 0x2
SEGMENT_64_HEADER = 72
SECTION_64 = 80
NLIST_64 = 16
RELOC = 8

CPU_TYPE_X86_64 = 0x01000007
MH_OBJECT = 1
S_ZEROFILL = 0x1

# 每个用例给同一份源分别喂给 tatum（lang 前端）与 NASM。
# 注意：tatum 的 lang 前端没有 ``default rel``——无基址的符号位移默认就是
# RIP-relative（与 elf64/win64 一致），所以 NASM 侧要显式写 ``[rel g]``。
CASES: list[tuple[str, str, str]] = [
    (
        "call + rip 相对 + 数据 64 位重定位 + bss",
        "global f\n"
        "extern g\n"
        "section .text\n"
        "f:\n"
        "    call g\n"
        "    mov eax, [g]\n"
        "    ret\n"
        "section .data\n"
        "    dq g\n"
        "    dq 0x1122334455667788\n"
        "section .bss\n"
        "    resb 16\n",
        "default rel\n"
        "global f\n"
        "extern g\n"
        "section .text\n"
        "f:\n"
        "    call g\n"
        "    mov eax, [rel g]\n"
        "    ret\n"
        "section .data\n"
        "    dq g\n"
        "    dq 0x1122334455667788\n"
        "section .bss\n"
        "    resb 16\n",
    ),
    (
        "四节 + 本地符号 + 长符号名",
        "global entry\n"
        "extern ext_helper_name\n"
        "section .text\n"
        "entry:\n"
        "    call ext_helper_name\n"
        "    ret\n"
        "local_helper:\n"
        "    nop\n"
        "section .rodata\n"
        "    dd 0x2a\n"
        "section .data\n"
        "    dq local_helper\n"
        "section .bss\n"
        "    resb 8\n",
        "default rel\n"
        "global entry\n"
        "extern ext_helper_name\n"
        "section .text\n"
        "entry:\n"
        "    call ext_helper_name\n"
        "    ret\n"
        "local_helper:\n"
        "    nop\n"
        "section .rodata\n"
        "    dd 0x2a\n"
        "section .data\n"
        "    dq local_helper\n"
        "section .bss\n"
        "    resb 8\n",
    ),
    (
        "符号 type（function / object）",
        "global add\n"
        "global counter\n"
        "type add function\n"
        "type counter object\n"
        "section .text\n"
        "add:\n"
        "    ret\n"
        "section .data\n"
        "counter: dq 0\n",
        # NASM 的 macho64 没有符号类型语法（`global add:function` 会报
        # `unrecognised symbol type`），而 Mach-O 的 n_type 本来也不带类型。
        # 断言的是 `type` 指令在 macho64 下**不产生任何字节**（ADR-0047 D3）。
        "global add\n"
        "global counter\n"
        "section .text\n"
        "add:\n"
        "    ret\n"
        "section .data\n"
        "counter: dq 0\n",
    ),
]


class MachoError(Exception):
    pass


def _cstr16(raw: bytes) -> str:
    return raw.split(b"\0", 1)[0].decode("utf-8", "replace")


def parse_macho(data: bytes) -> dict:
    """把 Mach-O 64 对象解析成可比较的结构。"""
    if len(data) < MACHO_HEADER:
        raise MachoError("文件头不完整")
    (magic, cputype, cpusub, filetype, ncmds, sizeofcmds, _flags,
     _res) = struct.unpack_from("<IiiIIIII", data, 0)
    if magic != 0xFEEDFACF:
        raise MachoError("magic 不是 0xFEEDFACF：0x%08X" % magic)

    sections: list[dict] = []
    symtab = None
    seg_info = None
    off = MACHO_HEADER
    for _ in range(ncmds):
        cmd, cmdsize = struct.unpack_from("<II", data, off)
        if cmd == LC_SEGMENT_64:
            segname = _cstr16(data[off + 8:off + 24])
            (vmaddr, vmsize, fileoff, filesize, maxprot, initprot, nsects,
             _sflags) = struct.unpack_from("<QQQQiiII", data, off + 24)
            seg_info = {
                "name": segname,
                "vmaddr": vmaddr,
                "vmsize": vmsize,
                "fileoff": fileoff,
                "filesize": filesize,
                "maxprot": maxprot,
                "initprot": initprot,
            }
            so = off + SEGMENT_64_HEADER
            for _i in range(nsects):
                sectname = _cstr16(data[so:so + 16])
                seg = _cstr16(data[so + 16:so + 32])
                (addr, size, offset_, align, reloff, nreloc, sflags, _r1, _r2,
                 _r3) = struct.unpack_from("<QQIIIIIIII", data, so + 32)
                sections.append(
                    {
                        "sectname": sectname,
                        "segname": seg,
                        "addr": addr,
                        "size": size,
                        "offset": offset_,
                        "align": align,
                        "reloff": reloff,
                        "nreloc": nreloc,
                        "flags": sflags,
                        "data": (b"" if (sflags & 0xFF) == S_ZEROFILL
                                 else data[offset_:offset_ + size]),
                    }
                )
                so += SECTION_64
        elif cmd == LC_SYMTAB:
            symtab = struct.unpack_from("<IIII", data, off + 8)
        off += cmdsize

    if symtab is None:
        raise MachoError("没有 LC_SYMTAB")
    symoff, nsyms, stroff, strsize = symtab
    if symoff + nsyms * NLIST_64 > len(data) or stroff + strsize > len(data):
        raise MachoError("LC_SYMTAB 越界")

    by_index = {}
    syms = []
    for i in range(nsyms):
        strx, ntype, nsect, ndesc, nvalue = struct.unpack_from(
            "<IBBhQ", data, symoff + i * NLIST_64
        )
        start = stroff + strx
        name = data[start:data.index(b"\0", start)].decode("utf-8", "replace")
        # value 换算成节内偏移：节的 addr 随对齐策略而变（见模块 docstring）
        rel_value = nvalue
        if 1 <= nsect <= len(sections):
            rel_value = nvalue - sections[nsect - 1]["addr"]
        rec = {
            "index": i,
            "name": name,
            "type": ntype,
            "sect": nsect,
            "desc": ndesc,
            "value": nvalue,
            "rel_value": rel_value,
        }
        syms.append(rec)
        by_index[i] = rec

    relocs = []
    for s in sections:
        for k in range(s["nreloc"]):
            addr, info = struct.unpack_from("<iI", data, s["reloff"] + k * RELOC)
            symnum = info & 0xFFFFFF
            relocs.append(
                (
                    s["sectname"],
                    addr,
                    (info >> 24) & 1,       # pcrel
                    (info >> 25) & 3,       # length（2 = 4 字节）
                    (info >> 27) & 1,       # extern
                    (info >> 28) & 0xF,     # type
                    by_index[symnum]["name"] if symnum in by_index
                    else "<idx %d>" % symnum,
                )
            )

    return {
        "cputype": cputype,
        "cpusub": cpusub,
        "filetype": filetype,
        "ncmds": ncmds,
        "sizeofcmds": sizeofcmds,
        "segment": seg_info,
        "sections": sections,
        "relocs": relocs,
        "syms": syms,
    }


def run(cmd: list[str], cwd: str) -> None:
    # 与 coff_struct.py 同一理由：诊断可能是本地代码页，不能 text=True。
    proc = subprocess.run(cmd, cwd=cwd, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE)
    if proc.returncode != 0:
        raw = proc.stderr or proc.stdout or b""
        detail = raw.decode("utf-8", "replace").strip()
        raise MachoError("%s 失败：%s" % (cmd[0], detail))


def compare_case(name: str, src: str, nasm_src: str, tatum: str, nasm: str,
                 workdir: str) -> list[str]:
    src_path = os.path.join(workdir, "case.asm")
    nasm_path = os.path.join(workdir, "case_nasm.asm")
    with open(src_path, "w", encoding="utf-8", newline="\n") as f:
        f.write(src)
    with open(nasm_path, "w", encoding="utf-8", newline="\n") as f:
        f.write(nasm_src)

    ours_path = os.path.join(workdir, "ours.o")
    theirs_path = os.path.join(workdir, "theirs.o")
    for path in (ours_path, theirs_path):
        if os.path.exists(path):
            os.remove(path)

    run([tatum, "--no-config", "-f", "macho64",
         "-o", ours_path, src_path], workdir)
    run([nasm, "-f", "macho64", "-o", theirs_path, nasm_path], workdir)

    ours = parse_macho(open(ours_path, "rb").read())
    theirs = parse_macho(open(theirs_path, "rb").read())

    diffs: list[str] = []

    if ours["cputype"] != CPU_TYPE_X86_64:
        diffs.append("cputype 不是 x86-64：0x%X" % ours["cputype"])
    if ours["filetype"] != MH_OBJECT:
        diffs.append("filetype 不是 MH_OBJECT：%d" % ours["filetype"])
    for key in ("cputype", "cpusub", "filetype", "ncmds", "sizeofcmds"):
        if ours[key] != theirs[key]:
            diffs.append("头字段 %s 不同：tatum %s，NASM %s"
                         % (key, ours[key], theirs[key]))
    # 段头的 vmsize / filesize / fileoff 都由节对齐策略推出（D6 第 1 条），
    # 因此只比与对齐无关的字段；内部一致性由单测覆盖。
    for key in ("name", "vmaddr", "maxprot", "initprot"):
        a = ours["segment"][key] if ours["segment"] else None
        b = theirs["segment"][key] if theirs["segment"] else None
        if a != b:
            diffs.append("段 %s 不同：tatum %s，NASM %s" % (key, a, b))

    ours_sec = {(s["sectname"], s["segname"]): s for s in ours["sections"]}
    theirs_sec = {(s["sectname"], s["segname"]): s for s in theirs["sections"]}
    if set(ours_sec) != set(theirs_sec):
        diffs.append("节集合不同：tatum %s，NASM %s"
                     % (sorted(ours_sec), sorted(theirs_sec)))
    for key in sorted(set(ours_sec) & set(theirs_sec)):
        a, b = ours_sec[key], theirs_sec[key]
        label = "%s/%s" % key
        if a["size"] != b["size"]:
            diffs.append("节 %s 大小不同：tatum %d，NASM %d"
                         % (label, a["size"], b["size"]))
        if a["flags"] != b["flags"]:
            diffs.append("节 %s flags 不同：tatum 0x%x，NASM 0x%x"
                         % (label, a["flags"], b["flags"]))
        if a["data"] != b["data"]:
            diffs.append("节 %s 字节不同：tatum %s，NASM %s"
                         % (label, a["data"].hex(), b["data"].hex()))

    # 重定位按集合比（顺序刻意不同，ADR-0047 D4）
    if sorted(ours["relocs"]) != sorted(theirs["relocs"]):
        diffs.append("重定位不同：\n  tatum %s\n  NASM  %s"
                     % (sorted(ours["relocs"]), sorted(theirs["relocs"])))

    def sym_key(rec: dict, sections: list[dict]) -> tuple:
        sect = (sections[rec["sect"] - 1]["sectname"]
                if 1 <= rec["sect"] <= len(sections) else None)
        return (rec["name"], rec["type"], sect, rec["rel_value"])

    ours_syms = {sym_key(s, ours["sections"]) for s in ours["syms"]}
    theirs_syms = {sym_key(s, theirs["sections"]) for s in theirs["syms"]}
    if ours_syms != theirs_syms:
        diffs.append("符号不同：\n  tatum %s\n  NASM  %s"
                     % (sorted(ours_syms), sorted(theirs_syms)))

    return ["[%s] %s" % (name, d) for d in diffs]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--tatum", required=True, help="tatum 可执行文件")
    ap.add_argument("--nasm", default=None, help="NASM 路径（默认从 PATH 找）")
    args = ap.parse_args()

    nasm = args.nasm or shutil.which("nasm")
    if not nasm:
        print("skip: 未找到 NASM", file=sys.stderr)
        return 77

    tatum = args.tatum
    if not os.path.exists(tatum):
        print("错误：找不到 tatum：%s" % tatum, file=sys.stderr)
        return 1

    failures: list[str] = []
    with tempfile.TemporaryDirectory() as workdir:
        for idx, case in enumerate(CASES):
            name, src, nasm_src = case
            # 目录名只用 ASCII：用例名里的中文在 Windows 临时目录下会变成
            # 乱码（报错信息里难以定位），而且 NASM 的诊断会原样回显路径。
            case_dir = os.path.join(workdir, "case_%d" % idx)
            os.makedirs(case_dir, exist_ok=True)
            try:
                failures.extend(
                    compare_case(name, src, nasm_src, tatum, nasm, case_dir)
                )
            except MachoError as exc:
                failures.append("[%s] 无法比较：%s" % (name, exc))

    if failures:
        print("\n".join(failures), file=sys.stderr)
        print("%d 个差异" % len(failures), file=sys.stderr)
        return 1
    print("OK: %d 个用例的段/节/重定位/符号与 NASM 一致" % len(CASES))
    return 0


if __name__ == "__main__":
    sys.exit(main())
