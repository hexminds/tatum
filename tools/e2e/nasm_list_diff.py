#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""对字节不同的语料文件，用两边清单逐语句对比，定位第一处不同的编码。

nasm -l 与 tatum -l 都给出「源行号 / 偏移 / 字节 / 原文」，按源行号对齐后
比较字节串。宏展开的行在两边行号不同，对齐不上的行会跳过（并统计），
真实差异通常落在普通指令行上。

用法：

    python tools/e2e/nasm_list_diff.py simd\\i386\\jccolor-mmx.asm
"""
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
CORPUS = os.path.join(ROOT, 'tests', 'corpus', 'libjpeg-turbo-simd')
NASM = os.environ.get('NASM_BIN', 'nasm')
TATUM = os.environ.get('TATUM_BIN') or os.path.join(
    ROOT, 'build', 'bin', 'Debug', 'tatum.exe')
SYNTAX = os.environ.get('SYNTAX', 'nasm')
WORK = os.path.join(ROOT, 'temp', 'nasmlst')

# nasm:  "   37 00000000 8B4C4656<rep 2h>        PW_F0299..."
RE_NASM = re.compile(r'^\s*(\d+)\s+([0-9A-F]{8})\s+'
                     r'((?:[0-9A-F]{2}\s?)*)(<rep [0-9a-fA-F]+h?>)?\s{2,}(.*)$')
# tatum: "   19  00000000                           F_0_081 equ 5329"
RE_TATUM = re.compile(r'^\s*(\d+)\s+([0-9A-F]{8})\s+'
                      r'((?:[0-9A-F]{2}\s?)*?)\s{2,}(.*)$')


def parse(path, rx, rep_group=None):
    out = {}
    for l in open(path, 'r', encoding='utf-8', errors='replace'):
        m = rx.match(l.rstrip('\n'))
        if not m:
            continue
        ln, off = int(m.group(1)), m.group(2)
        hexs = re.sub(r'\s+', '', m.group(3))
        src = m.group(m.lastindex).strip()
        if not hexs:
            continue
        if rep_group and m.group(rep_group):
            mm = re.search(r'<rep ([0-9a-fA-F]+)h?>', m.group(rep_group))
            if mm:
                hexs = hexs * int(mm.group(1), 16)
        out.setdefault(ln, []).append((off, hexs, src))
    return out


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
    subprocess.run([NASM, '-f', fmt] + ['-I' + i for i in incs] +
                   ['-D' + dfn, '-l', nlst, '-o', os.path.join(WORK, 'n.o'),
                    src], check=True, capture_output=True)
    subprocess.run([TATUM, '--no-config', '--syntax', SYNTAX,
                    '-f', fmt] + sum([['-I', i] for i in incs], []) +
                   ['-D' + dfn, '-l', tlst, '-o', os.path.join(WORK, 't.o'),
                    src], check=True, capture_output=True)
    a, b = parse(nlst, RE_NASM, 4), parse(tlst, RE_TATUM)
    shown = total = 0
    for ln in sorted(set(a) & set(b)):
        for (oa, ha, sa), (ob, hb, sb) in zip(a[ln], b[ln]):
            if ha != hb:
                total += 1
                if shown < 30:
                    shown += 1
                    print('L%-5d nasm %s %-24s %s' % (ln, oa, ha[:24], sa[:58]))
                    print('      tat  %s %-24s %s' % (ob, hb[:24], sb[:58]))
    print('-- 行号对齐且字节不同：%d 条（打印前 %d）' % (total, shown))
    print('-- 仅 nasm 有 %d 行 / 仅 tatum 有 %d 行'
          % (len(set(a) - set(b)), len(set(b) - set(a))))


if __name__ == '__main__':
    main()
