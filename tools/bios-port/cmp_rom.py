#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""逐条对比原始 5150 BIOS ROM 与 tatum 产物，把差异收敛成可读的 hunks。

用法::

    python tools/bios-port/cmp_rom.py <原始.bin> <tatum.bin> [选项]

选项::

    --limit N      最多打印多少个差异块（默认 20）
    --lst FILE     tatum 的 `-l` 清单，用来把偏移映射回 .asm 源行
    --context N    每个差异块两侧各多解几条指令（默认 1）

为什么不用「线性 zip 两串指令」：数据表（ASCII_TBL、CRT_CHAR_GEN 等）被当成
指令解码后两侧必然分叉，而且**一处长度差会让其后全部错位**，逐条 zip 的结果
是三千多条「不一致」，没有定位价值。这里改用 difflib 对解码流做序列比对，
得到「插入 / 删除 / 同长异写」三类 hunks，每个都带偏移，配合 `--lst` 可追到
源行。

需要 Python 包 `iced-x86`。
"""

import argparse
import difflib
import re
import sys

import iced_x86

BASE = 0xE000  # org：段内偏移从 0xE000 起算（物理 FE000-FFFFF）

# 清单行：`   12  E01A  B9 00 40                 mov CX, 0x4000`
# 续行（字节太多折行）只有十六进制，无行号与地址，这里跳过即可——偏移只认
# 首行，续行不影响「偏移 → 源码」映射。
LST_LINE_RE = re.compile(
    r"^\s*(\d+)\s+([0-9A-F]{4})\s+((?:[0-9A-F]{2}(?:\s+|$))*)(.*)$"
)


def decode(data):
    """返回 [(文件偏移, 长度, 解码文本, 原始字节)]，文件偏移 = ip - BASE。"""
    dec = iced_x86.Decoder(16, data, ip=BASE)
    fmt = iced_x86.Formatter(iced_x86.FormatterSyntax.INTEL)
    out = []
    while dec.can_decode:
        start = dec.ip - BASE
        ins = dec.decode()
        out.append((start, ins.len, fmt.format(ins), data[start:start + ins.len]))
    return out


def load_listing(path):
    """把 tatum 清单解析成 {文件偏移: (源行号, 源文本)}，只收带字节的行。"""
    mapping = {}
    try:
        text = open(path, encoding="utf-8", errors="replace").read()
    except OSError:
        return mapping
    for line in text.split("\n"):
        match = LST_LINE_RE.match(line)
        if not match:
            continue
        lno, addr, hexbytes, src = match.groups()
        if not hexbytes.strip():
            continue
        mapping[int(addr, 16) - BASE] = (int(lno), src.strip())
    return mapping


def fmt_bytes(raw, width=23):
    s = raw.hex(" ")
    return s if len(s) <= width else s[: width - 1] + "…"


def main(argv=None):
    ap = argparse.ArgumentParser(description="对比原始 ROM 与 tatum 产物")
    ap.add_argument("orig", help="原始 ROM 镜像")
    ap.add_argument("tatum", help="tatum 产物")
    ap.add_argument("--limit", type=int, default=20, help="最多打印的差异块数")
    ap.add_argument("--lst", help="tatum 的 -l 清单，用于映射源行")
    ap.add_argument("--context", type=int, default=1, help="差异块两侧的上下文条数")
    ap.add_argument(
        "--only",
        choices=("all", "bytes", "len"),
        default="all",
        help="只显示某一类差异块：bytes=同长异写，len=长度差（布局漂移源）",
    )
    args = ap.parse_args(argv)

    a = open(args.orig, "rb").read()
    b = open(args.tatum, "rb").read()
    if len(a) != len(b):
        print("!! 长度不同：原始 %d / tatum %d，先修长度再比对" % (len(a), len(b)))
        return 1

    lst = load_listing(args.lst) if args.lst else {}
    da, db = decode(a), decode(b)
    bytes_diff = sum(1 for x, y in zip(a, b) if x != y)
    print("原始 %d 字节 / %d 条；tatum %d 字节 / %d 条；逐字节不同 %d 处"
          % (len(a), len(da), len(b), len(db), bytes_diff))
    for off, (x, y) in enumerate(zip(a, b)):
        if x != y:
            print("首个字节差异 0x%04X（物理 0x%05X）：原始 %02X / tatum %02X"
                  % (off, BASE + off, x, y))
            break
    print()

    matcher = difflib.SequenceMatcher(
        None, [t for _, _, t, _ in da], [t for _, _, t, _ in db], autojunk=False
    )
    hunks = [op for op in matcher.get_opcodes() if op[0] != "equal"]

    def span(stream, lo, hi):
        return sum(stream[k][1] for k in range(lo, hi))

    same_len = sum(1 for _, i1, i2, j1, j2 in hunks
                   if span(da, i1, i2) == span(db, j1, j2))
    print("差异块 %d 个（同长异写 %d / 长度差 %d）"
          % (len(hunks), same_len, len(hunks) - same_len))
    print()

    if args.only != "all":
        want_same = args.only == "bytes"
        hunks = [h for h in hunks if (span(da, h[1], h[2]) == span(db, h[3], h[4]))
                 == want_same]

    for n, (tag, i1, i2, j1, j2) in enumerate(hunks[: args.limit], 1):
        la, lb = span(da, i1, i2), span(db, j1, j2)
        off_a = da[i1][0] if i1 < len(da) else len(a)
        off_b = db[j1][0] if j1 < len(db) else len(b)
        kind = "同长异写" if la == lb else "长度差 %+d" % (lb - la)
        print("#%d [%s] 原始 0x%04X（%d 条/%d 字节）  tatum 0x%04X（%d 条/%d 字节）"
              % (n, kind, off_a, i2 - i1, la, off_b, j2 - j1, lb))
        if lst and off_b in lst:
            print("   源行 %d: %s" % lst[off_b])
        for k in range(max(0, i1 - args.context), min(len(da), i2 + args.context)):
            mark = "  " if i1 <= k < i2 else "… "
            print("   原 %s0x%04X %-23s %s"
                  % (mark, da[k][0], fmt_bytes(da[k][3]), da[k][2]))
        for k in range(max(0, j1 - args.context), min(len(db), j2 + args.context)):
            mark = "  " if j1 <= k < j2 else "… "
            print("   新 %s0x%04X %-23s %s"
                  % (mark, db[k][0], fmt_bytes(db[k][3]), db[k][2]))
        print()

    if len(hunks) > args.limit:
        print("… 另有 %d 个差异块未打印（--limit 调整）" % (len(hunks) - args.limit))
    return 0 if not hunks else 1


if __name__ == "__main__":
    sys.exit(main())
