#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""语料端到端对拍：入库的 NASM 语料直接交给 ``tatum --syntax=nasm`` 汇编，
产物按 **SHF_ALLOC PROGBITS 节字节**与 ``nasm -f elf32|elf64`` 比较。

这是 ADR-0074 §5.2 的判据脚本，与 ``tests/compare_nasm/nasm_syntax_matrix.py``
分工：矩阵钉的是「每一种写法」，这里钉的是「真实工程的一整批文件」。
判据同样是**逐字节相同**，不是「能编过」。

语料里有一批文件 NASM 自己也编不过（缺上下文宏、片段文件），它们**不进
分母**；剩下的文件构成 `eligible`。仍然挂着的已知缺口登记在脚本末尾的
``KNOWN_GAP`` 里，键是相对语料根的路径、值是原因——缺口补上后必须删掉
对应条目，否则脚本会报「已通过但登记为缺口」，与矩阵脚本同一套防漂移设计。

用法::

    python tools/e2e/nasm_syntax_corpus.py --tatum <path/to/tatum> \
        [--corpus <dir>] [--nasm <path/to/nasm>] [--jobs N] \
        [--syntax nasm] [--json out.json] [--verbose]

退出码：0 全部符合预期；1 出现新的失败或已知缺口的状态变了；
77 找不到 NASM（CTest 记为 SKIP）。
"""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from collections import Counter
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from elf_sections import alloc_sections  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
DEFAULT_CORPUS = os.path.join(ROOT, 'tests', 'corpus', 'libjpeg-turbo-simd')

# 已知缺口：路径 → 原因。TC-109 之后 `struc` 一族已实现，表为空——机制
# 留着：新发现的缺口按同一形状登记，补上后必须删条目（否则脚本报「已通过
# 但登记为缺口」）。
KNOWN_GAP = {}


def jobs(corpus):
    out = []
    for sub, fmt, dfn in (('i386', 'elf32', '__i386__'),
                          ('x86_64', 'elf64', '__x86_64__')):
        d = os.path.join(corpus, 'simd', sub)
        if not os.path.isdir(d):
            continue
        incs = [os.path.join(corpus, 'simd', 'nasm'), d]
        for name in sorted(os.listdir(d)):
            if name.endswith('.asm'):
                out.append((os.path.join('simd', sub, name), fmt, [dfn], incs))
    return out


def run(cmd):
    p = subprocess.run(cmd, capture_output=True, text=True, errors='replace')
    return p.returncode, (p.stdout or '') + (p.stderr or '')


def one(job, cfg):
    rel, fmt, defs, incs = job
    src = os.path.join(cfg['corpus'], rel)
    tag = rel.replace(os.sep, '__').replace('/', '__')[:-4]
    d = os.path.join(cfg['work'], tag)
    os.makedirs(d, exist_ok=True)
    ref = os.path.join(d, 'ref.o')
    tat = os.path.join(d, 'tat.o')

    rc, _ = run([cfg['nasm'], '-f', fmt] + ['-I' + i for i in incs] +
                ['-D' + x for x in defs] + ['-o', ref, src])
    if rc != 0:
        # NASM 自己也编不过的文件（片段文件、缺上下文宏）不进分母。
        return {'file': rel.replace(os.sep, '/'), 'result': 'baseline_fail'}

    rc, out = run([cfg['tatum'], '--no-config', '--syntax', cfg['syntax'], '-f', fmt] +
                  sum([['-I', i] for i in incs], []) +
                  ['-D' + x for x in defs] + ['-o', tat, src])
    if rc != 0:
        codes = sorted(set(re.findall(r'error\[([A-Z]{2}\d{3})\]', out)))
        first = [l.strip() for l in out.splitlines() if 'error' in l][:2]
        return {'file': rel.replace(os.sep, '/'), 'result': 'tatum_fail',
                'codes': codes, 'first': first,
                'nerr': out.count('error[')}

    try:
        a, na = alloc_sections(ref)
        b, nb = alloc_sections(tat)
    except Exception as e:  # noqa: BLE001
        return {'file': rel.replace(os.sep, '/'), 'result': 'compare_error',
                'detail': str(e)}
    # 只比**节名集合**，不比节头顺序：判据是「节的字节相同」，节头顺序是
    # 元数据。NASM 的 ELF 后端按固定顺序发节（.text 在前），tatum 按声明
    # 顺序（本语料里 `SECTION SEG_CONST` 在前，于是 .data 在前），链接结果
    # 不受影响。
    if sorted(na) != sorted(nb):
        return {'file': rel.replace(os.sep, '/'), 'result': 'section_set_diff',
                'detail': '%s vs %s' % (na, nb)}
    diff = [n for n in na if a[n] != b[n]]
    if diff:
        return {'file': rel.replace(os.sep, '/'), 'result': 'bytes_diff',
                'detail': diff}
    return {'file': rel.replace(os.sep, '/'), 'result': 'pass'}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--tatum', required=True)
    ap.add_argument('--nasm', default=None)
    ap.add_argument('--corpus', default=DEFAULT_CORPUS)
    ap.add_argument('--syntax', default='nasm')
    ap.add_argument('--jobs', type=int, default=4)
    ap.add_argument('--json', default=None)
    ap.add_argument('--verbose', action='store_true')
    a = ap.parse_args()

    nasm = a.nasm or shutil.which('nasm')
    if not nasm:
        print('SKIP: 找不到 nasm（--nasm 指定或放进 PATH）')
        return 77
    if not os.path.isdir(a.corpus):
        print('SKIP: 语料目录不存在: %s' % a.corpus)
        return 77
    if not os.path.exists(a.tatum):
        print('SKIP: 找不到 tatum: %s' % a.tatum)
        return 77

    cfg = {'tatum': os.path.abspath(a.tatum), 'nasm': nasm,
           'corpus': os.path.abspath(a.corpus), 'syntax': a.syntax,
           'work': tempfile.mkdtemp(prefix='tatum-nasm-corpus-')}

    js = jobs(cfg['corpus'])
    with ThreadPoolExecutor(max_workers=a.jobs) as ex:
        rs = list(ex.map(lambda j: one(j, cfg), js))

    cnt = Counter(r['result'] for r in rs)
    elig = [r for r in rs if r['result'] != 'baseline_fail']
    print('files=%d baseline_fail=%d eligible=%d pass=%d'
          % (len(rs), cnt['baseline_fail'], len(elig), cnt['pass']))

    bad = 0
    for r in elig:
        gap = KNOWN_GAP.get(r['file'])
        if r['result'] == 'pass' and gap:
            print('  FAIL %s：已能逐字节编过，但 KNOWN_GAP 仍登记为「%s」，'
                  '请删掉该条目' % (r['file'], gap))
            bad += 1
        elif r['result'] != 'pass' and not gap:
            codes = r.get('codes') or []
            msg = (r.get('first') or [''])[0] if r.get('first') \
                else str(r.get('detail', ''))
            print('  FAIL %-46s %-16s %s %s'
                  % (r['file'], r['result'], codes, msg[:90]))
            bad += 1

    if a.verbose:
        for r in elig:
            print('  %-46s %s' % (r['file'], r['result']))
    codes = Counter()
    for r in elig:
        for c in r.get('codes', []):
            codes[c] += 1
    if codes:
        print('-- 未通过文件的诊断码（按文件数）--')
        for c, n in codes.most_common(20):
            print('  %4d  %s' % (n, c))

    if a.json:
        with open(a.json, 'w', encoding='utf-8') as f:
            json.dump(rs, f, ensure_ascii=False, indent=1)

    n_gap = cnt['pass'] + len([r for r in elig
                               if r['result'] != 'pass' and
                               KNOWN_GAP.get(r['file'])])
    print('eligible=%d 通过=%d 已知缺口=%d 与登记不符=%d'
          % (len(elig), cnt['pass'], len(KNOWN_GAP), bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
