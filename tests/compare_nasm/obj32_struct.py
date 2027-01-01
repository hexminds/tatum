#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""32 位目标文件结构对拍：tatum 与 NASM 3.02 的 elf32 / win32 / macho32 产物比结构。

**为什么不逐字节比**（三种格式各有几条刻意差异，逐字节必然假红）：

1. **节对齐**：tatum 的 `.text` 默认 16、`.data`/`.bss`/`.rodata` 默认 8
   （`sec_default_attrs`），并按该值上抬文件偏移；NASM 的 elf32/win32 按元素
   宽度取、macho32 的节 `align` 恒 0。于是不比 `align`、节文件偏移、Mach-O 的
   `addr`，只比**节大小**与（屏蔽重定位字段后的）**节字节**。
2. **重定位字段里的加数**：ELF32 的 REL 没有显式加数（加数只能在字段里），
   NASM 的 macho32 更是把 pc 相对的字段直接写成 `0 − 指令末尾偏移`、把本地符号
   写成 `节内偏移`。tatum 的写法是「字段保持编码值 + 重定位指向真实符号」。
   两者链接语义等价但字节不同，所以脚本**把被重定位的字段清零后再比字节**，
   并把重定位归约成 `(节名, 字段偏移, 语义类型, 目标)`，其中目标分两种：
   ``ext``（未定义符号，比符号名）与 ``local``（已定义目标，比「所在节 + 节内
   有效偏移」＝符号值 + 字段值）。这样 `R_386_32`、`IMAGE_REL_I386_DIR32`、
   `VANILLA(pcrel=0,len=2)` 三种编码会互相印证。
3. **重定位顺序**：macho32 里 NASM 按创建顺序写、tatum 按 `addr` 升序写
   （ADR-0047 D8），因此按**集合**比。
4. **Mach-O 节 flags 的 `S_ATTR_LOC_RELOC`/`S_ATTR_EXT_RELOC`**：tatum 只要该节
   有重定位就同时置两位；NASM 的 i386 后端按「本地/外部」分别置位，而它的
   x86-64 后端对纯外部节也置两位（`macho64_struct` 里就是这么比的）。这两位
   只是给链接器的提示，本脚本按掩码比（忽略 0x300）。
5. **COFF 的 `TimeDateStamp`、`.file`/`.absolut`/`@feat.00` 与节 ALIGN 位**：
   tatum 刻意不写前两者（可复现，ADR-0045 D5）；节 `Characteristics` 的 ALIGN
   位由第 1 条推出，NASM 还把未识别的 `.rodata` 当代码节（`0x60500020`）——
   因此 COFF 侧不比节 flags。

其它一律要求相等：格式标识（`e_machine` / `Machine` / `cputype`+`cpusubtype`+
`filetype` 与结构尺寸）、节的 `(名字, 大小, 字节)` 集合、重定位集合、符号集合
`(名字, 绑定, 所在节名, 节内值[, COFF Type])`。

win32 不支持 8/16 位重定位（ADR-0048 D5，NASM 同样报错），这类用例声明在
``expect_fail`` 里：两侧都必须失败。

用法::

    python tests/compare_nasm/obj32_struct.py --tatum <path/to/tatum> [--nasm <path>]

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

FORMATS = ("elf32", "win32", "macho32")

ELF32_EHDR = 52
ELF32_SHDR = 40
ELF32_SYM = 16
ELF32_REL = 8
ELF32_EM_386 = 3
ELF32_ET_REL = 1
ELF32_SHT_NOBITS = 8
ELF32_SHT_SYMTAB = 2
ELF32_SHT_REL = 9
ELF32_STT_SECTION = 3

COFF_FILE_HEADER = 20
COFF_SECTION = 40
COFF_SYM = 18
COFF_RELOC = 10
COFF_MACHINE_I386 = 0x14C
COFF_NAME_MAX = 8
COFF_CLASS_NULL = 0
COFF_CLASS_EXTERNAL = 2
COFF_CLASS_FILE = 103

MACHO_HEADER_32 = 28
MACHO_LC_SEGMENT = 0x1
MACHO_LC_SYMTAB = 0x2
SEGMENT_32_HEADER = 56
SECTION_32 = 68
NLIST_32 = 12
MACHO_RELOC = 8
MACHO_CPU_TYPE_I386 = 7
MACHO_FILETYPE_OBJECT = 1
MACHO_S_ZEROFILL = 0x1
MACHO_ATTR_LOC_EXT = 0x300  # 只比类型/属性，忽略「有无本地/外部重定位」两位

# 语义类型归一：三种格式的编号在这里对齐，宽度由类型推出
ELF32_KINDS = {1: "abs32", 2: "pc32", 10: "gotpc", 20: "abs16", 22: "abs8"}
COFF_KINDS = {0x6: "abs32", 0x14: "pc32"}
KIND_WIDTH = {"abs8": 1, "abs16": 2, "abs32": 4, "pc32": 4, "gotpc": 4}

# 每个用例：name / src（tatum 侧，三种格式共用）/ 可选 nasm 侧逐格式源
# / 可选 nasm_default（只给 nasm 用的源）/ 可选 expect_fail（格式集合）
CASES: list[dict] = [
    {
        "name": "call + 绝对寻址 + 数据重定位 + bss",
        "src": "global f\n"
               "extern g\n"
               "section .text\n"
               "f:\n"
               "    call g\n"
               "    mov eax, [g]\n"
               "    ret\n"
               "section .data\n"
               "    dd g\n"
               "    dd 0x11223344\n"
               "section .bss\n"
               "    resb 16\n",
    },
    {
        "name": "四节 + 本地符号 + 长符号名",
        "src": "global entry\n"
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
               "    dd local_helper\n"
               "section .bss\n"
               "    resb 8\n",
    },
    {
        # 8/16 位重定位：elf32 走 R_386_16/R_386_8，macho32 走 VANILLA 的
        # len=1/len=0，win32 两侧都必须报错（ADR-0048 D5）。
        "name": "窄字段重定位（16/8 位）",
        "src": "extern g\n"
               "section .text\n"
               "    dw g\n"
               "    db g\n"
               "section .data\n"
               "    dd g\n",
        "expect_fail": {"win32"},
    },
    {
        # 符号类型：elf32 落 st_info、win32 落 Type 字段（0x20 / 0），
        # macho32 无落点（ADR-0046 D4 / ADR-0047 D3）。
        "name": "符号 type（function / object）",
        "src": "global add\n"
               "global counter\n"
               "type add function\n"
               "type counter object\n"
               "section .text\n"
               "add:\n"
               "    ret\n"
               "section .data\n"
               "counter: dd 0\n",
        "nasm": {
            "macho32": "global add\n"
                       "global counter\n"
                       "section .text\n"
                       "add:\n"
                       "    ret\n"
                       "section .data\n"
                       "counter: dd 0\n",
        },
        "nasm_default": "global add:function\n"
                        "global counter\n"
                        "section .text\n"
                        "add:\n"
                        "    ret\n"
                        "section .data\n"
                        "counter: dd 0\n",
    },
    {
        # TC-125 / ADR-0089：两侧都用 NASM 方言的 `global add:function`；
        # ELF32 看 st_info=0x12，win32 看 COFF Type=0x20，macho32 两侧都拒。
        "name": "global sym:function（nasm 方言）",
        "src": "global add:function\n"
               "section .text\n"
               "add:\n"
               "    ret\n",
        "tatum_extra": ["--syntax=nasm"],
        "compare_symtype": True,
        "expect_fail": {"macho32"},
    },
    {
        # TC-126 / ADR-0090：ELF32 非 PC 上下文挂 R_386_GOTPC；
        # win32 与 macho32 都把 ..gotpc 当未定义符号拒绝。
        "name": "wrt ..gotpc（nasm 方言）",
        "src": "extern sym\n"
               "section .text\n"
               "    dd sym wrt ..gotpc\n"
               "    mov eax, [sym wrt ..gotpc]\n",
        "tatum_extra": ["--syntax=nasm"],
        "expect_fail": {"win32", "macho32"},
    },
]


class Obj32Error(Exception):
    pass


def _cstr(raw: bytes) -> str:
    return raw.split(b"\0", 1)[0].decode("utf-8", "replace")


def _signed(chunk: bytes) -> int:
    return int.from_bytes(chunk, "little", signed=True)


def parse_elf32(data: bytes, with_type: bool = False) -> dict:
    if len(data) < ELF32_EHDR or data[:4] != b"\x7fELF":
        raise Obj32Error("不是 ELF 文件")
    if data[4] != 1:
        raise Obj32Error("e_ident[EI_CLASS] 不是 32 位：%d" % data[4])
    (etype, machine, _ver, _entry, _phoff, shoff, _flags, ehsize, _phentsize,
     _phnum, shentsize, shnum, shstrndx) = struct.unpack_from(
        "<HHIIIIIHHHHHH", data, 16)
    if machine != ELF32_EM_386:
        raise Obj32Error("e_machine 不是 EM_386：%d" % machine)
    if etype != ELF32_ET_REL:
        raise Obj32Error("e_type 不是 ET_REL：%d" % etype)
    if ehsize != ELF32_EHDR or shentsize != ELF32_SHDR:
        raise Obj32Error("头/节头尺寸不是 52/40：%d/%d" % (ehsize, shentsize))

    shs = [struct.unpack_from("<IIIIIIIIII", data, shoff + i * shentsize)
           for i in range(shnum)]
    str_base = shs[shstrndx][4]
    names = [_cstr(data[str_base + s[0]:]) for s in shs]

    # 只保留用户节：符号/字符串/重定位节是 writer 的内部结构
    sections = {}
    for i, s in enumerate(shs):
        nm = names[i]
        if nm == "" or nm.startswith(".rel") or nm in (".symtab", ".strtab",
                                                       ".shstrtab"):
            continue
        sections[nm] = {
            "size": s[5],
            "data": b"" if s[1] == ELF32_SHT_NOBITS else data[s[4]:s[4] + s[5]],
        }

    symtab = next((s for s in shs if s[1] == ELF32_SHT_SYMTAB), None)
    if symtab is None:
        raise Obj32Error("没有 .symtab")
    sym_str = shs[symtab[6]][4]
    syms = []
    for k in range(symtab[5] // ELF32_SYM):
        nm, val, _size, info, _other, shndx = struct.unpack_from(
            "<IIIBBH", data, symtab[4] + k * ELF32_SYM)
        syms.append({
            "name": _cstr(data[sym_str + nm:]),
            "value": val,
            "bind": "global" if (info >> 4) == 1 else "local",
            "type": info & 0xF,
            "sect": shndx,
        })

    def resolve(idx: int) -> tuple:
        """把符号下标解成 (是否外部, 名字, 所在节名, 节内值)。"""
        if idx >= len(syms):
            raise Obj32Error("重定位指向不存在的符号 %d" % idx)
        s = syms[idx]
        if s["sect"] == 0 or s["sect"] >= len(names):
            return ("ext", s["name"], None, 0)
        return ("local", s["name"], names[s["sect"]], s["value"])

    relocs = []
    for s in shs:
        if s[1] != ELF32_SHT_REL:
            continue
        secname = names[s[7]]
        for k in range(s[5] // ELF32_REL):
            off, info = struct.unpack_from("<II", data, s[4] + k * ELF32_REL)
            kind = ELF32_KINDS.get(info & 0xFF)
            if kind is None:
                raise Obj32Error("未知 R_386 类型 %d" % (info & 0xFF))
            relocs.append(_reloc_rec(sections[secname]["data"], secname, off,
                                     kind, resolve(info >> 8)))

    # TC-125：带类型 global 的用例要比较 st_info 低 4 位；既有 `type` 指令
    # 用例延续旧口径（tatum 写 STT_OBJECT 而 NASM 无类型写 STT_NOTYPE，
    # 属于 ADR-0046 的既有有意差异），不能在这里顺手改写判据。
    if with_type:
        sym_set = {
            (s["name"], s["bind"], names[s["sect"]], s["value"], s["type"])
            for s in syms
            if s["name"] and s["type"] != ELF32_STT_SECTION
            and 0 < s["sect"] < len(names)
        }
        sym_set |= {(s["name"], "global", None, 0, s["type"])
                    for s in syms
                    if s["name"] and s["sect"] == 0 and s["bind"] == "global"}
    else:
        sym_set = {
            (s["name"], s["bind"], names[s["sect"]], s["value"])
            for s in syms
            if s["name"] and s["type"] != ELF32_STT_SECTION
            and 0 < s["sect"] < len(names)
        }
        sym_set |= {(s["name"], "global", None, 0)
                    for s in syms
                    if s["name"] and s["sect"] == 0 and s["bind"] == "global"}

    return {
        "sections": sections,
        "relocs": relocs,
        "syms": sym_set,
        "meta": {"e_machine": machine, "e_shentsize": shentsize},
    }


def _reloc_rec(secdata: bytes, secname: str, off: int, kind: str,
               target: tuple) -> tuple:
    """重定位统一表示：本地目标把「符号值 + 字段值」折成节内有效偏移。"""
    width = KIND_WIDTH[kind]
    field = _signed(secdata[off:off + width]) if width <= len(secdata) else 0
    if target[0] == "ext":
        return (secname, off, kind, "ext", target[1], 0)
    return (secname, off, kind, "local", target[2], target[3] + field)


def parse_coff32(data: bytes) -> dict:
    if len(data) < COFF_FILE_HEADER:
        raise Obj32Error("COFF 头不完整")
    (machine, nsections, _ts, sym_ptr, nsyms, opt, _chars) = struct.unpack_from(
        "<HHIIIHH", data, 0)
    if machine != COFF_MACHINE_I386:
        raise Obj32Error("Machine 不是 0x14C（i386）：0x%04X" % machine)

    sections = {}
    order = []
    off = COFF_FILE_HEADER + opt
    for _ in range(nsections):
        (name, _vsize, _vaddr, raw_size, raw_ptr, rel_ptr, _ln_ptr, nrel,
         _nln, _flags) = struct.unpack_from("<8sIIIIIIHHI", data, off)
        nm = _cstr(name)
        sections[nm] = {
            "size": raw_size,
            "data": data[raw_ptr:raw_ptr + raw_size] if raw_ptr else b"",
            "rel_ptr": rel_ptr,
            "nrel": nrel,
        }
        order.append(nm)
        off += COFF_SECTION

    if sym_ptr == 0 or nsyms == 0:
        raise Obj32Error("没有符号表")
    str_base = sym_ptr + nsyms * COFF_SYM

    def sym_name(base: int) -> str:
        raw = data[base:base + COFF_NAME_MAX]
        if raw[:4] == b"\0\0\0\0":
            # 前 4 字节为 0 表示「名字在字符串表里」，偏移在**后** 4 字节
            noff = struct.unpack_from("<I", raw, 4)[0]
            start = str_base + noff
            return data[start:data.index(b"\0", start)].decode("utf-8", "replace")
        if raw[:1] == b"/":  # tatum 的写法："/<字符串表偏移>"
            noff = int(_cstr(raw[1:]).strip() or "0")
            start = str_base + noff
            return data[start:data.index(b"\0", start)].decode("utf-8", "replace")
        return _cstr(raw)

    syms = []
    i = 0
    while i < nsyms:
        base = sym_ptr + i * COFF_SYM
        _nm, value, secnum, typ, klass, naux = struct.unpack_from(
            "<8sIhHBB", data, base)
        syms.append({
            "index": i,
            "name": sym_name(base),
            "value": value,
            "section": secnum,
            "type": typ,
            "class": klass,
        })
        i += 1 + naux
    by_index = {s["index"]: s for s in syms}

    def resolve(idx: int) -> tuple:
        s = by_index.get(idx)
        if s is None:
            raise Obj32Error("重定位指向不存在的符号 %d" % idx)
        if not (1 <= s["section"] <= len(order)):
            return ("ext", s["name"], None, 0)
        return ("local", s["name"], order[s["section"] - 1], s["value"])

    relocs = []
    for nm in order:
        s = sections[nm]
        for k in range(s["nrel"]):
            voff, symidx, rtype = struct.unpack_from(
                "<IIH", data, s["rel_ptr"] + k * COFF_RELOC)
            kind = COFF_KINDS.get(rtype)
            if kind is None:
                raise Obj32Error("未知 IMAGE_REL_I386 类型 0x%X" % rtype)
            relocs.append(_reloc_rec(s["data"], nm, voff, kind, resolve(symidx)))

    sym_set = set()
    for s in syms:
        if s["class"] in (COFF_CLASS_NULL, COFF_CLASS_FILE):
            continue
        nm = s["name"]
        if nm == "" or nm.startswith(".") or nm.startswith("@"):
            continue  # 空符号、节符号 .text/.data、NASM 的 .absolut/@feat.00
        if 1 <= s["section"] <= len(order):
            sym_set.add((nm, "global" if s["class"] == COFF_CLASS_EXTERNAL
                         else "local", order[s["section"] - 1], s["value"],
                         s["type"]))
        else:
            sym_set.add((nm, "undef", None, 0, s["type"]))

    return {
        "sections": {k: {"size": v["size"], "data": v["data"]}
                     for k, v in sections.items()},
        "relocs": relocs,
        "syms": sym_set,
        "meta": {"Machine": machine},
    }


def parse_macho32(data: bytes) -> dict:
    if len(data) < MACHO_HEADER_32:
        raise Obj32Error("Mach-O 头不完整")
    (magic, cputype, cpusub, filetype, ncmds, sizeofcmds, _flags) = \
        struct.unpack_from("<IiiIIII", data, 0)
    if magic != 0xFEEDFACE:
        raise Obj32Error("magic 不是 0xFEEDFACE：0x%08X" % magic)
    if cputype != MACHO_CPU_TYPE_I386:
        raise Obj32Error("cputype 不是 CPU_TYPE_I386：0x%X" % cputype)
    if filetype != MACHO_FILETYPE_OBJECT:
        raise Obj32Error("filetype 不是 MH_OBJECT：%d" % filetype)

    sections = []
    symtab = None
    off = MACHO_HEADER_32
    for _ in range(ncmds):
        cmd, cmdsize = struct.unpack_from("<II", data, off)
        if cmd == MACHO_LC_SEGMENT:
            (vmaddr, _vmsize, _fileoff, _filesize, maxprot, initprot,
             nsects, _sflags) = struct.unpack_from("<IIIIiiII", data, off + 24)
            if cmdsize != SEGMENT_32_HEADER + SECTION_32 * nsects:
                raise Obj32Error("LC_SEGMENT cmdsize 不是 56+68×N：%d" % cmdsize)
            if vmaddr != 0 or maxprot != 7 or initprot != 7:
                raise Obj32Error("段头 vmaddr/prot 异常：%d/%d/%d"
                                 % (vmaddr, maxprot, initprot))
            so = off + SEGMENT_32_HEADER
            for _i in range(nsects):
                sectname = _cstr(data[so:so + 16])
                segname = _cstr(data[so + 16:so + 32])
                (addr, size, offset_, align, reloff, nreloc, sflags,
                 _r1, _r2) = struct.unpack_from("<IIIIIIIII", data, so + 32)
                sections.append({
                    "sectname": sectname,
                    "segname": segname,
                    "addr": addr,
                    "size": size,
                    "align": align,
                    "reloff": reloff,
                    "nreloc": nreloc,
                    "flags": sflags,
                    "data": (b"" if (sflags & 0xFF) == MACHO_S_ZEROFILL
                             else data[offset_:offset_ + size]),
                })
                so += SECTION_32
        elif cmd == MACHO_LC_SYMTAB:
            symtab = struct.unpack_from("<IIII", data, off + 8)
        off += cmdsize

    if symtab is None:
        raise Obj32Error("没有 LC_SYMTAB（无符号时 tatum 会省略，NASM 不会）")
    symoff, nsyms, stroff, strsize = symtab
    if symoff + nsyms * NLIST_32 > len(data) or stroff + strsize > len(data):
        raise Obj32Error("LC_SYMTAB 越界")

    syms = []
    for i in range(nsyms):
        strx, ntype, nsect, _ndesc, nvalue = struct.unpack_from(
            "<IBBhI", data, symoff + i * NLIST_32)
        start = stroff + strx
        name = data[start:data.index(b"\0", start)].decode("utf-8", "replace")
        sect = None
        rel_value = nvalue
        if 1 <= nsect <= len(sections):
            sect = sections[nsect - 1]["sectname"]
            rel_value = nvalue - sections[nsect - 1]["addr"]
        if (ntype & 0x0E) == 0:
            bind = "undef"
        else:
            bind = "global" if (ntype & 0x01) else "local"
        syms.append({"name": name, "bind": bind, "sect": sect,
                     "value": rel_value})

    def resolve(idx: int) -> tuple:
        if idx >= len(syms):
            raise Obj32Error("重定位指向不存在的符号 %d" % idx)
        s = syms[idx]
        if s["sect"] is None:
            return ("ext", s["name"], None, 0)
        return ("local", s["name"], s["sect"], s["value"])

    relocs = []
    for s in sections:
        for k in range(s["nreloc"]):
            addr, info = struct.unpack_from("<iI", data,
                                            s["reloff"] + k * MACHO_RELOC)
            rtype = (info >> 28) & 0xF
            if rtype != 0:
                raise Obj32Error("i386 只应有 VANILLA 重定位，见到 type=%d" % rtype)
            pcrel = (info >> 24) & 1
            length = (info >> 25) & 3
            ext = (info >> 27) & 1
            kind = "pc32" if pcrel else {2: "abs32", 1: "abs16",
                                         0: "abs8"}.get(length)
            if kind is None:
                raise Obj32Error("未知 VANILLA length=%d" % length)
            symnum = info & 0xFFFFFF
            if ext:
                target = resolve(symnum)
            else:
                # extern = 0：r_symbolnum 是 1 基的节序号（不是符号下标）
                if not 1 <= symnum <= len(sections):
                    raise Obj32Error("本地重定位的节序号越界：%d" % symnum)
                target = ("local", "", sections[symnum - 1]["sectname"], 0)
            relocs.append(_reloc_rec(s["data"], s["sectname"], addr, kind, target))

    sym_set = {(s["name"], s["bind"], s["sect"], s["value"]) for s in syms}

    return {
        "sections": {s["sectname"]: {"size": s["size"], "data": s["data"],
                                     "flags": s["flags"] & ~MACHO_ATTR_LOC_EXT}
                     for s in sections},
        "relocs": relocs,
        "syms": sym_set,
        "meta": {"cputype": cputype, "cpusubtype": cpusub,
                 "filetype": filetype, "sizeofcmds": sizeofcmds},
    }


PARSERS = {"elf32": parse_elf32, "win32": parse_coff32, "macho32": parse_macho32}


def _masked(data: bytes, relocs: list, secname: str) -> bytes:
    """把被重定位的字段清零：加数放哪儿是格式细节，不是结构事实。"""
    buf = bytearray(data)
    for sec, off, kind, _tk, _tn, _eff in relocs:
        if sec != secname:
            continue
        for i in range(KIND_WIDTH[kind]):
            if off + i < len(buf):
                buf[off + i] = 0
    return bytes(buf)


def run(cmd: list[str], cwd: str) -> int:
    # 不用 text=True：诊断可能是本地代码页（中文 Windows 是 GBK）。
    proc = subprocess.run(cmd, cwd=cwd, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE)
    return proc.returncode


def compare_case(case: dict, fmt: str, tatum: str, nasm: str,
                 workdir: str) -> list[str]:
    name = case["name"]
    src = case["src"]
    nasm_src = case.get("nasm", {}).get(fmt, case.get("nasm_default", src))
    want_fail = fmt in case.get("expect_fail", ())
    label = "[%s / %s] " % (name, fmt)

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

    ours_rc = run([tatum, "--no-config", "-f", fmt,
                   *(case.get("tatum_extra", [])),
                   "-o", ours_path, src_path], workdir)
    theirs_rc = run([nasm, "-f", fmt, "-o", theirs_path, nasm_path], workdir)

    if want_fail:
        diffs = []
        if ours_rc == 0:
            diffs.append("tatum 本应报错却成功")
        if theirs_rc == 0:
            diffs.append("NASM 本应报错却成功（用例假设已过期）")
        return [label + d for d in diffs]

    if ours_rc != 0:
        return [label + "tatum 失败（退出码 %d）" % ours_rc]
    if theirs_rc != 0:
        return [label + "NASM 失败（退出码 %d）" % theirs_rc]

    if fmt == "elf32":
        ours = parse_elf32(open(ours_path, "rb").read(),
                           case.get("compare_symtype", False))
        theirs = parse_elf32(open(theirs_path, "rb").read(),
                             case.get("compare_symtype", False))
    else:
        ours = PARSERS[fmt](open(ours_path, "rb").read())
        theirs = PARSERS[fmt](open(theirs_path, "rb").read())

    diffs = []
    for key, value in ours["meta"].items():
        if theirs["meta"].get(key) != value:
            diffs.append("格式字段 %s 不同：tatum %s，NASM %s"
                         % (key, value, theirs["meta"].get(key)))

    ours_secs = set(ours["sections"])
    theirs_secs = set(theirs["sections"])
    if ours_secs != theirs_secs:
        diffs.append("节集合不同：tatum %s，NASM %s"
                     % (sorted(ours_secs), sorted(theirs_secs)))
    for sec in sorted(ours_secs & theirs_secs):
        a, b = ours["sections"][sec], theirs["sections"][sec]
        if a["size"] != b["size"]:
            diffs.append("节 %s 大小不同：tatum %d，NASM %d"
                         % (sec, a["size"], b["size"]))
        da = _masked(a["data"], ours["relocs"], sec)
        db = _masked(b["data"], theirs["relocs"], sec)
        if da != db:
            diffs.append("节 %s 字节不同（已屏蔽重定位字段）：tatum %s，NASM %s"
                         % (sec, da.hex(), db.hex()))
        if "flags" in a and a["flags"] != b.get("flags"):
            diffs.append("节 %s flags 不同：tatum 0x%x，NASM 0x%x"
                         % (sec, a["flags"], b.get("flags")))

    if sorted(ours["relocs"]) != sorted(theirs["relocs"]):
        diffs.append("重定位不同：\n  tatum %s\n  NASM  %s"
                     % (sorted(ours["relocs"]), sorted(theirs["relocs"])))

    if ours["syms"] != theirs["syms"]:
        diffs.append("符号不同：\n  tatum %s\n  NASM  %s"
                     % (sorted(ours["syms"]), sorted(theirs["syms"])))

    return [label + d for d in diffs]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--tatum", required=True, help="tatum 可执行文件")
    ap.add_argument("--nasm", default=None, help="NASM 路径（默认从 PATH 找）")
    args = ap.parse_args()

    nasm = args.nasm or shutil.which("nasm")
    if not nasm:
        print("skip: 未找到 NASM", file=sys.stderr)
        return 77
    if not os.path.exists(args.tatum):
        print("错误：找不到 tatum：%s" % args.tatum, file=sys.stderr)
        return 1

    failures: list[str] = []
    with tempfile.TemporaryDirectory() as workdir:
        for idx, case in enumerate(CASES):
            for fmt in FORMATS:
                # 目录名只用 ASCII：用例名里的中文在 Windows 临时目录下会乱码
                case_dir = os.path.join(workdir, "case_%d_%s" % (idx, fmt))
                os.makedirs(case_dir, exist_ok=True)
                try:
                    failures.extend(
                        compare_case(case, fmt, args.tatum, nasm, case_dir))
                except Obj32Error as exc:
                    failures.append("[%s / %s] 无法比较：%s"
                                    % (case["name"], fmt, exc))

    if failures:
        print("\n".join(failures), file=sys.stderr)
        print("%d 个差异" % len(failures), file=sys.stderr)
        return 1
    print("OK: %d 个用例 × %d 格式的结构与 NASM 一致"
          % (len(CASES), len(FORMATS)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
