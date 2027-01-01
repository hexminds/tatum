#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""定位 .text 第一处字节不同的语句：按偏移而不是按行号对齐。

清单里的字节可能被截断（nasm 长串会写成 `<rep Nh>`），所以不以字节串为准：
先用 elf_sections 取出两边 .text，找出第一个不同的偏移，再到两份清单里各
找「覆盖该偏移」的语句，把两边的源文本一起打出来。

用法：

    python tools/e2e/nasm_first_diff.py simd\\i386\\jccolor-mmx.asm
"""
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
sys.path.insert(0, HERE)
from elf_sections import alloc_sections  # noqa: E402

CORPUS = os.path.join(ROOT, 'tests', 'corpus', 'libjpeg-turbo-simd')
NASM = os.environ.get('NASM_BIN', 'nasm')
TATUM = os.environ.get('TATUM_BIN') or os.path.join(
    ROOT, 'build', 'bin', 'Debug', 'tatum.exe')
SYNTAX = os.environ.get('SYNTAX', 'nasm')
WORK = os.path.join(ROOT, 'temp', 'nasmlst')

RE_NASM = re.compile(r'^\s*(\d+)\s+([0-9A-F]{8})\s+'
                     r'((?:[0-9A-F]{2}\s?)*)(<rep [0-9a-fA-F]+h?>)?\s{2,}(.*)$')
RE_TATUM = re.compile(r'^\s*(\d+)\s+([0-9A-F]{8})\s+'
                      r'((?:[0-9A-F]{2}\s?)*?)\s{2,}(.*)$')


def parse(path, rx, rep_group=None):
    """-> [(offset, nbytes, line, src)]，保持清单顺序。"""
    out = []
    for l in open(path, 'r', encoding='utf-8', errors='replace'):
        m = rx.match(l.rstrip('\n'))
        if not m:
            continue
        off = int(m.group(2), 16)
        hexs = re.sub(r'\s+', '', m.group(3))
        src = m.group(m.lastindex).strip()
        if not hexs:
            continue
        nb = len(hexs) // 2
        if rep_group and m.group(rep_group):
            mm = re.search(r'<rep ([0-9a-fA-F]+)h?>', m.group(rep_group))
            if mm:
                nb *= int(mm.group(1), 16)
        out.append((off, nb, int(m.group(1)), src))
    return out


def cover(lst, off):
    best = None
    for o, nb, ln, src in lst:
        if o <= off < o + max(nb, 1):
            best = (o, nb, ln, src)
    return best


def main():
    rel = sys.argv[1]
    fmt = 'elf64' if 'x86_64' in rel else 'elf32'
    dfn = '__x86_64__' if fmt == 'elf64' else '__i386__'
    parts = rel.replace('/', os.sep).split(os.sep)
    sub = parts[1] if len(parts) > 2 else parts[0]
    src = os.path.join(CORPUS, rel)
    incs = [os.path.join(CORPUS, 'simd', 'nasm'),
            os.path.join(CORPUS, 'simd', sub)]
    os.makedirs(WORK, exist_ok=True)
    nlst = os.path.join(WORK, 'n.lst')
    tlst = os.path.join(WORK, 't.lst')
    no = os.path.join(WORK, 'n.o')
    to = os.path.join(WORK, 't.o')
    subprocess.run([NASM, '-f', fmt] + ['-I' + i for i in incs] +
                   ['-D' + dfn, '-l', nlst, '-o', no, src],
                   check=True, capture_output=True)
    subprocess.run([TATUM, '--no-config', '--syntax', SYNTAX,
                    '-f', fmt] + sum([['-I', i] for i in incs], []) +
                   ['-D' + dfn, '-l', tlst, '-o', to, src],
                   check=True, capture_output=True)
    sa, na = alloc_sections(no)
    sb, nb = alloc_sections(to)
    for name in na:
        x = b''.join(sa[name])
        y = b''.join(sb.get(name, []))
        if x == y:
            continue
        n = min(len(x), len(y))
        pos = next((i for i in range(n) if x[i] != y[i]), n)
        print('== %s 第一处不同：+0x%X（nasm 长 %d，tatum 长 %d）'
              % (name, pos, len(x), len(y)))
        print('   nasm: %s' % x[pos:pos + 12].hex(' '))
        print('   tatum: %s' % y[pos:pos + 12].hex(' '))
        la = cover(parse(nlst, RE_NASM, 4), pos)
        lb = cover(parse(tlst, RE_TATUM), pos)
        if la:
            print('   nasm L%d (+0x%X/%dB): %s' % (la[2], la[0], la[1], la[3][:70]))
        if lb:
            print('   tat  L%d (+0x%X/%dB): %s' % (lb[2], lb[0], lb[1], lb[3][:70]))
        # 布局从哪一行开始错位：按源顺序找第一个偏移不同的语句。
        A = parse(nlst, RE_NASM, 4)
        B = parse(tlst, RE_TATUM)
        ma, mb = {}, {}
        for o, n2, ln, s2 in A:
            ma.setdefault(ln, []).append((o, n2, s2))
        for o, n2, ln, s2 in B:
            mb.setdefault(ln, []).append((o, n2, s2))
        shown = 0
        for ln in sorted(set(ma) & set(mb)):
            for (oa, na2, sa2), (ob, nb2, sb2) in zip(ma[ln], mb[ln]):
                if oa != ob:
                    shown += 1
                    print('   偏移错位 L%-4d nasm +0x%X/%dB %-34s | tat +0x%X/%dB %s'
                          % (ln, oa, na2, sa2[:34], ob, nb2, sb2[:34]))
                    break
            if shown >= 4:
                break


if __name__ == '__main__':
    main()
