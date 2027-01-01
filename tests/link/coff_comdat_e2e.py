#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""COFF COMDAT 端到端测试（TC-462 / ADR-0278 D2）。

用 `tatum -f win64` 汇编带 `section name(comdat=…, leader=…, assoc=…)` 声明的
对象，再交给 `tatum-link` 链接，逐条核对 COFF COMDAT 选择规则 1-6 的端到端
行为（`src/link/link_coff.c` 的既有读取逻辑就是集成契约）：

  1 nodup     —— 重复的 COMDAT 直接报 LK004（退出码 1）；
  2 any       —— 重复的被丢弃，保留第一份，链接成功；
  3 same_size —— 大小相同可丢弃（成功），大小不同报 LK004；
  4 exact     —— 内容相同可丢弃（成功），内容不同报 LK004；
  5 assoc     —— 随主 COMDAT 一起丢弃（成功且内容只出现一次）；
  6 largest   —— 只发射较大的一份（较早副本在布局前丢弃，TC-468）；附大节 + 后续
                 非 COMDAT 节的 VMA 检查。

不运行宿主产物：所有断言都是退出码、诊断码与 PE 镜像字节。
"""

import argparse
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

SKIP = 77


def run(cmd):
    return subprocess.run(cmd, capture_output=True, text=True)


def pe_sections(data):
    """返回 PE32+ 镜像的 [(节名, 内容字节)]，内容按 VirtualSize 截断。"""
    assert data[:2] == b"MZ", "输出不是 PE"
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    assert data[pe:pe + 4] == b"PE\0\0"
    coff = pe + 4
    nsec = struct.unpack_from("<H", data, coff + 2)[0]
    optsz = struct.unpack_from("<H", data, coff + 16)[0]
    sh = coff + 20 + optsz
    out = []
    for i in range(nsec):
        base = sh + i * 40
        name = data[base:base + 8].rstrip(b"\0").decode("ascii", "replace")
        vsize = struct.unpack_from("<I", data, base + 8)[0]
        rawsz = struct.unpack_from("<I", data, base + 16)[0]
        raw = struct.unpack_from("<I", data, base + 20)[0]
        out.append((name, data[raw:raw + (vsize or rawsz)]))
    return out


def section_bytes(data, name=".text"):
    for nm, body in pe_sections(data):
        if nm == name:
            return body
    raise AssertionError("PE 输出里没有 %s 节" % name)


def section_rva(data, name):
    """返回 PE32+ 镜像中指定节的 VirtualAddress。"""
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    coff = pe + 4
    nsec = struct.unpack_from("<H", data, coff + 2)[0]
    optsz = struct.unpack_from("<H", data, coff + 16)[0]
    sh = coff + 20 + optsz
    for i in range(nsec):
        base = sh + i * 40
        nm = data[base:base + 8].rstrip(b"\0").decode("ascii", "replace")
        if nm == name:
            return struct.unpack_from("<I", data, base + 12)[0]
    raise AssertionError("PE 输出里没有 %s 节" % name)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--link", required=True)
    args = ap.parse_args()

    if not Path(args.tatum).is_file() or not Path(args.link).is_file():
        print("coff_comdat_e2e: 缺少 tatum 或 tatum-link，跳过")
        return SKIP

    with tempfile.TemporaryDirectory(prefix="tatum-comdat-") as tmp:
        tmp = Path(tmp)

        def asm(name, text):
            src = tmp / (name + ".asm")
            src.write_text(text, encoding="utf-8")
            obj = tmp / (name + ".obj")
            p = run([args.tatum, "-f", "win64", "-o", str(obj), str(src)])
            assert p.returncode == 0, "汇编 %s 失败\n%s\n%s" % (name, p.stdout, p.stderr)
            return obj

        def link(name, objs, entry="f"):
            out = tmp / (name + ".exe")
            p = run([args.link, "-o", str(out), "-e", entry] + [str(o) for o in objs])
            return p, out

        def comdat(sel, body):
            return ("global f\n"
                    "section .text(exec, comdat=%s, leader=f)\n"
                    "f:\n%s" % (sel, body))

        # ---- 2 any：重复的被丢弃，保留第一份（AA 90 C3 / BB 90 C3）。 ----
        a = asm("any_a", comdat("any", "    db 0xAA\n    nop\n    ret\n"))
        b = asm("any_b", comdat("any", "    db 0xBB\n    nop\n    ret\n"))
        p, any_out = link("any", [a, b])
        assert p.returncode == 0, "any 选择应链接成功：%s%s" % (p.stdout, p.stderr)
        any_bytes = any_out.read_bytes()
        text = section_bytes(any_bytes)
        assert text == b"\xAA\x90\xC3", "any 应保留第一份 COMDAT：%s" % text.hex()
        # 可复现：同一输入两次链接逐字节一致。
        p, any_out2 = link("any2", [a, b])
        assert p.returncode == 0 and any_out2.read_bytes() == any_bytes

        # ---- 1 nodup：重复即 LK004（退出码 1）。 ----
        na = asm("nodup_a", comdat("nodup", "    db 0xAA\n    ret\n"))
        nb = asm("nodup_b", comdat("nodup", "    db 0xBB\n    ret\n"))
        p, _ = link("nodup", [na, nb])
        assert p.returncode == 1 and "LK004" in p.stderr, \
            "nodup 重复应报 LK004/1：rc=%d %s" % (p.returncode, p.stderr)

        # ---- 3 same_size：同大小成功，不同大小 LK004。 ----
        sa = asm("size_a", comdat("same_size", "    db 0xAA\n    nop\n    ret\n"))
        sb = asm("size_b", comdat("same_size", "    db 0xBB\n    nop\n    ret\n"))
        p, size_out = link("size", [sa, sb])
        assert p.returncode == 0, "same_size 同大小应成功：%s%s" % (p.stdout, p.stderr)
        assert section_bytes(size_out.read_bytes()) == b"\xAA\x90\xC3"
        sc = asm("size_c", comdat("same_size", "    db 0xCC\n    nop\n    nop\n    ret\n"))
        p, _ = link("size_bad", [sa, sc])
        assert p.returncode == 1 and "LK004" in p.stderr, \
            "same_size 大小不同应报 LK004/1：rc=%d %s" % (p.returncode, p.stderr)

        # ---- 4 exact：内容相同成功，内容不同 LK004。 ----
        ea = asm("exact_a", comdat("exact", "    db 0xAA\n    ret\n"))
        eb = asm("exact_b", comdat("exact", "    db 0xAA\n    ret\n"))
        p, exact_out = link("exact", [ea, eb])
        assert p.returncode == 0, "exact 内容相同应成功：%s%s" % (p.stdout, p.stderr)
        assert section_bytes(exact_out.read_bytes()) == b"\xAA\xC3"
        ec = asm("exact_c", comdat("exact", "    db 0xBB\n    ret\n"))
        p, _ = link("exact_bad", [ea, ec])
        assert p.returncode == 1 and "LK004" in p.stderr, \
            "exact 内容不同应报 LK004/1：rc=%d %s" % (p.returncode, p.stderr)

        # ---- 6 largest：只发射较大的一份，较早副本不进入镜像（TC-468）。 ----
        la = asm("larg_a", comdat("largest", "    db 0xAA\n    ret\n"))
        lb = asm("larg_b", comdat("largest", "    db 0xBB\n    nop\n    ret\n"))
        p, largest_out = link("largest", [la, lb])
        assert p.returncode == 0, "largest 应成功（不报 LK004）：%s%s" % (p.stdout, p.stderr)
        largest_bytes = largest_out.read_bytes()
        assert section_bytes(largest_bytes) == b"\xBB\x90\xC3", \
            "largest 应只保留较大副本：%s" % section_bytes(largest_bytes).hex()
        # 可复现：同一输入两次链接逐字节一致。
        p, largest_out2 = link("largest2", [la, lb])
        assert p.returncode == 0 and largest_out2.read_bytes() == largest_bytes

        # ---- 6 largest + 后续非 COMDAT 节：VMA 随胜出副本大小前移。 ----
        # 第一份 0x800 字节，第二份 0x801 字节：修复后 .text 大小 0x801，
        # .data 的 RVA 为 0x2000；双份发射时 .text 为 0x1001，.data 会落到
        # 0x3000。
        ba = asm("larg_big_a", comdat("largest", "    times 0x800 db 0xAA\n"))
        bb = asm("larg_big_b",
                 comdat("largest", "    times 0x801 db 0xBB\n") +
                 "section .data\n    db 0x5A, 0x6B\n")
        p, big_out = link("largest_big", [ba, bb])
        assert p.returncode == 0, "largest 大节应成功：%s%s" % (p.stdout, p.stderr)
        big_bytes = big_out.read_bytes()
        text = section_bytes(big_bytes)
        assert len(text) == 0x801 and text == b"\xBB" * 0x801, \
            "largest 大节应只保留较大副本：size=%d" % len(text)
        assert section_bytes(big_bytes, ".data") == b"\x5A\x6B"
        assert section_rva(big_bytes, ".data") == 0x2000, \
            "largest 胜出后 .data 的 RVA 应为 0x2000：0x%x" % section_rva(big_bytes, ".data")

        # ---- 5 assoc：关联节随主 COMDAT 一起丢弃，内容只出现一次。 ----
        aa = asm("assoc_a",
                 "global f\n"
                 "section .text(exec, comdat=any, leader=f)\n"
                 "f:\n    db 0xAA\n    ret\n"
                 "section .text.part(exec, comdat=assoc, assoc=.text)\n"
                 "    db 0x11\n")
        ab = asm("assoc_b",
                 "global f\n"
                 "section .text(exec, comdat=any, leader=f)\n"
                 "f:\n    db 0xBB\n    ret\n"
                 "section .text.part(exec, comdat=assoc, assoc=.text)\n"
                 "    db 0x22\n")
        p, assoc_out = link("assoc", [aa, ab])
        assert p.returncode == 0, "assoc 应成功：%s%s" % (p.stdout, p.stderr)
        image = b"".join(body for _, body in pe_sections(assoc_out.read_bytes()))
        assert 0xAA in image, "assoc：主 COMDAT 应保留第一份：%s" % image.hex()
        assert 0x22 not in image, "assoc：被丢弃主节的关联节也应丢弃：%s" % image.hex()
        assert image.count(0x11) == 1, "assoc：保留的关联内容应恰好一份：%s" % image.hex()

        # ---- 负例：非 COMDAT 重复定义仍是 LK004。 ----
        pa = asm("plain_a", "global g\nsection .text\ng:\n    ret\n")
        pb = asm("plain_b", "global g\nsection .text\ng:\n    ret\n")
        p, _ = link("plain_dup", [pa, pb], entry="g")
        assert p.returncode == 1 and "LK004" in p.stderr, \
            "非 COMDAT 重复定义应报 LK004/1：rc=%d %s" % (p.returncode, p.stderr)

    print("coff_comdat_e2e: 选择规则 1-6 与负例全部通过")
    return 0


if __name__ == "__main__":
    sys.exit(main())
