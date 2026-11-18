#!/usr/bin/env python3
"""逐条对比原始 5150 BIOS ROM 与 tatum 产物：给定 iced-x86 环境，按 16 位
解码两个 8KB 镜像，报告首个不符位置（偏移、两侧字节、解码文本）。

用法::

    python tools/bios-port/cmp_rom.py <原始.bin> <tatum.bin> [--limit N]

需要 Python 包 `iced-x86`。只作诊断用：数据表区域（ASCII_TBL、CRT_CHAR_GEN
等）按线性反汇编必然歪掉，两侧歪在同一处才算「代码段完全一致」。
"""

import sys

import iced_x86

BASE = 0xE000  # org：段内偏移从 0xE000 起算（物理 FE000-FFFFF）


def decode(data):
    dec = iced_x86.Decoder(16, data, ip=BASE)
    fmt = iced_x86.Formatter(iced_x86.FormatterSyntax.INTEL)
    out = []
    while dec.can_decode:
        ins = dec.decode()
        out.append((ins.ip - BASE, ins.len, fmt.format(ins)))
    return out


def main():
    a_path, b_path = sys.argv[1], sys.argv[2]
    limit = 20
    if "--limit" in sys.argv:
        limit = int(sys.argv[sys.argv.index("--limit") + 1])

    a = open(a_path, "rb").read()
    b = open(b_path, "rb").read()
    da, db = decode(a), decode(b)

    print("原始 %d 字节 / %d 条；tatum %d 字节 / %d 条"
          % (len(a), len(da), len(b), len(db)))

    bad = 0
    for (off_a, len_a, txt_a), (off_b, len_b, txt_b) in zip(da, db):
        if off_a != off_b or len_a != len_b or txt_a != txt_b:
            bad += 1
            if bad <= limit:
                print("\n#%d 偏移 原始=0x%04X tatum=0x%04X" % (bad, off_a, off_b))
                print("  原始 %-24s %s" % (a[off_a:off_a + len_a].hex(), txt_a))
                print("  tatum %-23s %s" % (b[off_b:off_b + len_b].hex(), txt_b))
    print("\n不一致 %d 条 / 共 %d 条" % (bad, min(len(da), len(db))))
    return 0 if bad == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
