#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""ELF .eh_frame 端到端测试（TC-465 / ADR-0282 Slice A）。

用 tatum 汇编两个带 .cfi_* 的 ELF 对象，交给 tatum-link 合成静态映像，
再直接解析产物里的 .eh_frame：CIE 去重后只剩一条、每条 FDE 的 CIE 指针
都能解析回该 CIE、initial_location（pcrel 回填后）与 address_range 对齐
.text 里各函数的真实地址与长度。ELF64 与 ELF32 两条路径都覆盖，并断言
重复链接逐字节一致、畸形 .eh_frame 原样保留且不崩溃。
所有断言都是结构性的，不依赖宿主可执行（Windows 上也能跑）。
"""

import argparse
import struct
import subprocess

SKIP = 77


def u16(b, off):
    return struct.unpack_from("<H", b, off)[0]


def u32(b, off):
    return struct.unpack_from("<I", b, off)[0]


def u64(b, off):
    return struct.unpack_from("<Q", b, off)[0]


def parse_elf(data):
    assert data[:4] == b"\x7fELF", "missing ELF magic"
    is64 = data[4] == 2
    if is64:
        e_type = u16(data, 16)
        e_machine = u16(data, 18)
        phoff = u64(data, 32)
        shoff = u64(data, 40)
        phentsize, phnum, shentsize, shnum, shstrndx = struct.unpack_from("<HHHHH", data, 54)
        shfmt = "<IIQQQQIIQQ"
        phfmt = "<IIQQQQQQ"
    else:
        e_type = u16(data, 16)
        e_machine = u16(data, 18)
        phoff = u32(data, 28)
        shoff = u32(data, 32)
        phentsize, phnum, shentsize, shnum, shstrndx = struct.unpack_from("<HHHHH", data, 42)
        shfmt = "<IIIIIIIIII"
        phfmt = "<IIIIIIII"

    phdrs = []
    for i in range(phnum):
        v = struct.unpack_from(phfmt, data, phoff + i * phentsize)
        if is64:
            phdrs.append({"type": v[0], "flags": v[1], "offset": v[2], "vaddr": v[3],
                          "filesz": v[5], "memsz": v[6]})
        else:
            phdrs.append({"type": v[0], "offset": v[1], "vaddr": v[2],
                          "filesz": v[4], "memsz": v[5], "flags": v[6]})

    raw = [struct.unpack_from(shfmt, data, shoff + i * shentsize) for i in range(shnum)]
    strtab = data[raw[shstrndx][4]:raw[shstrndx][4] + raw[shstrndx][5]]

    def cstr(off):
        end = strtab.index(b"\0", off)
        return strtab[off:end].decode("ascii", "replace")

    secs = []
    for v in raw:
        if is64:
            secs.append({"name": cstr(v[0]), "type": v[1], "flags": v[2], "addr": v[3],
                         "offset": v[4], "size": v[5], "align": v[8], "entsize": v[9]})
        else:
            secs.append({"name": cstr(v[0]), "type": v[1], "flags": v[2], "addr": v[3],
                         "offset": v[4], "size": v[5], "align": v[8], "entsize": v[9]})
    return {"is64": is64, "type": e_type, "machine": e_machine, "phdrs": phdrs, "sections": secs}


def section(elf, name):
    for sh in elf["sections"]:
        if sh["name"] == name:
            return sh
    return None


def eh_records(data, sh):
    """把 .eh_frame 切成记录，返回 [(offset, length, is_cie, cie_off)]。"""
    out = []
    off = sh["offset"]
    end = off + sh["size"]
    p = 0
    while off + p + 4 <= end:
        ln = u32(data, off + p)
        if ln == 0:
            break
        cid = u32(data, off + p + 4)
        cie = (p + 4) - cid if cid else None
        out.append((p, ln, cid == 0, cie))
        p += 4 + ln
    return out


def fde_pcrel_target(data, sh, rec_off):
    """FDE 的 initial_location 是 pcrel sdata4：绝对值 = 字段 VA + 值。"""
    field = sh["addr"] + rec_off + 8
    val = struct.unpack_from("<i", data, sh["offset"] + rec_off + 8)[0]
    rng = u32(data, sh["offset"] + rec_off + 12)
    return field + val, rng


def run(cmd):
    return subprocess.run(cmd, capture_output=True, text=True)


def assemble(tatum, src, path, fmt):
    path.write_text(src, encoding="utf-8")
    obj = path.with_suffix(".o")
    p = run([tatum, "--syntax", "nasm", "-f", fmt, "-o", str(obj), str(path)])
    assert p.returncode == 0, "assemble failed\n%s\n%s" % (p.stdout, p.stderr)
    return obj


SRC_A = """\
bits 64
section .text
global _start
global foo
extern bar
_start:
.cfi_startproc
call foo
call bar
ret
.cfi_endproc
foo:
.cfi_startproc
push rbp
.cfi_def_cfa_offset 16
.cfi_offset rbp, -16
mov rbp, rsp
.cfi_def_cfa_register rbp
pop rbp
ret
.cfi_endproc
"""

SRC_B = """\
bits 64
section .text
global bar
bar:
.cfi_startproc
nop
ret
.cfi_endproc
"""

SRC_A32 = """\
bits 32
section .text
global _start
global foo
extern bar
_start:
.cfi_startproc
call foo
call bar
ret
.cfi_endproc
foo:
.cfi_startproc
push ebp
.cfi_def_cfa_offset 8
.cfi_offset ebp, -8
mov ebp, esp
.cfi_def_cfa_register ebp
pop ebp
ret
.cfi_endproc
"""

SRC_B32 = """\
bits 32
section .text
global bar
bar:
.cfi_startproc
nop
ret
.cfi_endproc
"""


def check_image(link, tmp, tag, src_a, src_b, fmt, ranges):
    a = assemble(link["tatum"], src_a, tmp / ("%s_a.asm" % tag), fmt)
    b = assemble(link["tatum"], src_b, tmp / ("%s_b.asm" % tag), fmt)
    out = tmp / ("%s.out" % tag)
    p = run([link["link"], "-o", str(out), "-e", "_start", str(a), str(b)])
    assert p.returncode == 0, "%s: link failed\n%s\n%s" % (tag, p.stdout, p.stderr)
    data = out.read_bytes()

    elf = parse_elf(data)
    assert elf["type"] == 2, "%s: not ET_EXEC" % tag
    text = section(elf, ".text")
    eh = section(elf, ".eh_frame")
    assert text and eh, "%s: missing .text/.eh_frame" % tag
    assert eh["flags"] & 0x2, "%s: .eh_frame not SHF_ALLOC" % tag
    assert eh["flags"] & 0x4 == 0, "%s: .eh_frame should not be executable" % tag
    assert eh["align"] == 8, "%s: .eh_frame align %d" % (tag, eh["align"])
    assert eh["size"] > 0, "%s: empty .eh_frame" % tag

    # RX 段覆盖：.eh_frame 必须落在第一个 PT_LOAD 内（ADR-0282 D4）。
    loads = [ph for ph in elf["phdrs"] if ph["type"] == 1]
    rx = [ph for ph in loads if ph["flags"] & 0x1]
    assert rx, "%s: no executable PT_LOAD" % tag
    assert rx[0]["vaddr"] <= eh["addr"] < rx[0]["vaddr"] + rx[0]["filesz"], \
        "%s: .eh_frame outside RX segment" % tag

    recs = eh_records(data, eh)
    cies = [r for r in recs if r[2]]
    fdes = [r for r in recs if not r[2]]
    assert len(cies) == 1, "%s: expected one merged CIE, got %d" % (tag, len(cies))
    assert len(fdes) == 3, "%s: expected 3 FDEs, got %d" % (tag, len(fdes))
    for _, _, _, cie in fdes:
        assert cie == cies[0][0], "%s: FDE CIE pointer does not resolve to the CIE" % tag

    text_vma = text["addr"]
    # 第二个输入对象的 .text 按 16 对齐接到第一个之后（汇编器固定对齐）。
    bar_base = (ranges[0] + ranges[1] + 15) // 16 * 16
    want = [(text_vma, ranges[0]), (text_vma + ranges[0], ranges[1]), (text_vma + bar_base, 2)]
    got = sorted(fde_pcrel_target(data, eh, r[0]) for r in fdes)
    want_sorted = sorted(want)
    assert got == want_sorted, "%s: FDE (pc, range) %r != %r" % (tag, got, want_sorted)

    # 重复链接逐字节一致。
    out2 = tmp / ("%s_again.out" % tag)
    p = run([link["link"], "-o", str(out2), "-e", "_start", str(a), str(b)])
    assert p.returncode == 0, "%s: second link failed" % tag
    assert out2.read_bytes() == data, "%s: repeat link not byte-identical" % tag
    return a, b


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--link", required=True)
    ap.add_argument("--tmp", default=None)
    args = ap.parse_args()

    import tempfile
    from pathlib import Path

    tmp = Path(args.tmp) if args.tmp else Path(tempfile.mkdtemp(prefix="tatum_eh_frame_"))
    tmp.mkdir(parents=True, exist_ok=True)
    link = {"tatum": args.tatum, "link": args.link}

    try:
        check_image(link, tmp, "elf64", SRC_A, SRC_B, "elf64", ranges=(11, 6))
        check_image(link, tmp, "elf32", SRC_A32, SRC_B32, "elf32", ranges=(11, 5))

        # 畸形 .eh_frame（CIE 指针指向节外）不得让链接器崩溃，原样保留。
        a, b = assemble(args.tatum, SRC_A, tmp / "bad_a.asm", "elf64"), \
            assemble(args.tatum, SRC_B, tmp / "bad_b.asm", "elf64")
        raw = bytearray(a.read_bytes())
        elf = parse_elf(bytes(raw))
        eh = section(elf, ".eh_frame")
        struct.pack_into("<I", raw, eh["offset"] + 28, 0x7FFFFFFF)
        bad = tmp / "bad.o"
        bad.write_bytes(bytes(raw))
        out = tmp / "bad.out"
        p = run([args.link, "-o", str(out), "-e", "_start", str(bad), str(b)])
        assert p.returncode == 0, "linker rejected malformed .eh_frame\n%s" % p.stderr
        out_elf = parse_elf(out.read_bytes())
        out_eh = section(out_elf, ".eh_frame")
        assert out_eh["size"] == eh["size"] + section(parse_elf(b.read_bytes()), ".eh_frame")["size"]
    except AssertionError as e:
        print("eh_frame_e2e: FAIL: %s" % e)
        return 1
    print("eh_frame_e2e: PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
