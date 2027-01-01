#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""量出现有差距：把入库 NASM 语料直接交给 tatum 汇编前端（不是 pp）。

基线 nasm -f elf32|elf64 <src>，被测 tatum --syntax=<dialect> 同参数，
产物按 SHF_ALLOC PROGBITS 节字节比较。失败按诊断码归并。

用法：python tools/e2e/nasm_compat_probe.py
结果写入 temp/nasmcompat/result.json。
"""
import json
import os
import re
import subprocess
import sys
from collections import Counter
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
sys.path.insert(0, HERE)
from elf_sections import alloc_sections  # noqa: E402

CORPUS = os.path.join(ROOT, 'tests', 'corpus', 'libjpeg-turbo-simd')
NASM = os.environ.get('NASM_BIN', 'nasm')
TATUM = os.environ.get('TATUM_BIN') or os.path.join(
    ROOT, 'build', 'bin', 'Debug', 'tatum.exe')
WORK = os.path.join(ROOT, 'temp', 'nasmcompat')


def run(cmd):
    p = subprocess.run(cmd, capture_output=True, text=True, errors='replace')
    return p.returncode, (p.stdout or '') + (p.stderr or '')


def jobs():
    out = []
    for sub, fmt, dfn in (('i386', 'elf32', '__i386__'),
                          ('x86_64', 'elf64', '__x86_64__')):
        d = os.path.join(CORPUS, 'simd', sub)
        incs = [os.path.join(CORPUS, 'simd', 'nasm'), d]
        for name in sorted(os.listdir(d)):
            if name.endswith('.asm'):
                out.append((os.path.join('simd', sub, name), fmt, [dfn], incs))
    return out


def one(job):
    rel, fmt, defs, incs = job
    src = os.path.join(CORPUS, rel)
    tag = rel.replace(os.sep, '__')[:-4]
    d = os.path.join(WORK, tag)
    os.makedirs(d, exist_ok=True)
    ref = os.path.join(d, 'ref.o')
    tat = os.path.join(d, 'tat.o')

    nasm = [NASM, '-f', fmt] + ['-I' + i for i in incs] + \
           ['-D' + x for x in defs] + ['-o', ref, src]
    rc, out = run(nasm)
    if rc != 0:
        return {'file': rel, 'result': 'baseline_fail'}

    tc = [TATUM, '--no-config', '--syntax', os.environ.get('SYNTAX', 'nasm'), '-f', fmt] + \
         sum([['-I', i] for i in incs], []) + \
         ['-D' + x for x in defs] + ['-o', tat, src]
    rc, out = run(tc)
    if rc != 0:
        codes = sorted(set(re.findall(r'error\[([A-Z]{2}\d{3})\]', out)))
        if not codes:
            codes = sorted(set(re.findall(r'error: (.*)', out)))[:1]
        first = [l.strip() for l in out.splitlines() if 'error' in l][:2]
        return {'file': rel, 'result': 'tatum_fail', 'codes': codes,
                'first': first, 'nerr': out.count('error[')}
    try:
        a, na = alloc_sections(ref)
        b, nb = alloc_sections(tat)
    except Exception as e:  # noqa: BLE001
        return {'file': rel, 'result': 'compare_error', 'detail': str(e)}
    if na != nb:
        return {'file': rel, 'result': 'section_set_diff',
                'detail': '%s vs %s' % (na, nb)}
    diff = [n for n in na if a[n] != b[n]]
    if diff:
        return {'file': rel, 'result': 'bytes_diff', 'detail': diff}
    return {'file': rel, 'result': 'pass'}


def main():
    os.makedirs(WORK, exist_ok=True)
    js = jobs()
    with ThreadPoolExecutor(max_workers=8) as ex:
        rs = list(ex.map(one, js))
    cnt = Counter(r['result'] for r in rs)
    elig = [r for r in rs if r['result'] != 'baseline_fail']
    print('files=%d baseline_fail=%d eligible=%d pass=%d'
          % (len(rs), cnt['baseline_fail'], len(elig), cnt['pass']))
    for k, v in cnt.most_common():
        if k != 'baseline_fail':
            print('  %-18s %d' % (k, v))
    codes = Counter()
    for r in rs:
        for c in r.get('codes', []):
            codes[c] += 1
    print('-- 诊断码（按文件数）--')
    for c, n in codes.most_common(20):
        print('  %4d  %s' % (n, c))
    print('-- 未通过明细 --')
    for r in elig:
        if r['result'] == 'pass':
            continue
        extra = ('%s' % r.get('codes')) if r.get('codes') else ''
        msg = (r.get('first') or [''])[0] if r.get('first') else r.get('detail', '')
        print('  %-46s %-16s %s %s' % (r['file'], r['result'], extra, msg[:90]))
    with open(os.path.join(WORK, 'result.json'), 'w', encoding='utf-8') as f:
        json.dump(rs, f, ensure_ascii=False, indent=1)


if __name__ == '__main__':
    main()
