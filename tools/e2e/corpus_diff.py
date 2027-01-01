#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""真实 NASM 语料的端到端差分：tatum 预处理 + NASM 汇编 vs 纯 NASM 汇编。

对每个源文件：
  1) 基线   nasm -f elf32|elf64 <src> -o ref.o
  2) 被测   tatum --syntax=nasm -E <src> -o pp.asm
  3) 交叉   nasm -f elf32|elf64 pp.asm -o tat.o
  4) 判据   ref.o 与 tat.o 的全部 SHF_ALLOC PROGBITS 节字节相同

基线自己就编不过的文件（例如只作 %include 使用的片段）不计入分母。

用法：
  python tools/e2e/corpus_diff.py --work <工作目录> \
      [--corpus <语料根>] [--json <结果.json>] [--jobs N]

`--corpus` 默认指向入库的语料 tests/corpus/libjpeg-turbo-simd（见其
UPSTREAM.md）；语料根下需有 simd/i386/*.asm 与 simd/x86_64/*.asm
（libjpeg-turbo 布局）。i386 用 elf32 + -D__i386__，x86_64 用 elf64 +
-D__x86_64__，include 目录为 simd/nasm 与各自子目录。
"""
import argparse
import json
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from elf_sections import alloc_sections  # noqa: E402

# 入库语料：<repo>/tools/e2e -> <repo>/tests/corpus/libjpeg-turbo-simd
DEFAULT_CORPUS = os.path.normpath(
    os.path.join(HERE, '..', '..', 'tests', 'corpus', 'libjpeg-turbo-simd'))

NASM = os.environ.get('NASM_BIN', 'nasm')
TATUM = os.environ.get('TATUM_BIN', '')


def run(cmd, cwd=None):
    p = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True,
                       errors='replace')
    return p.returncode, p.stdout + p.stderr


def classify(diag):
    """把诊断折叠成可聚合的标签：去掉引号内容与数字，保留消息骨架。"""
    tags = set()
    for line in diag.splitlines():
        m = re.search(r'(error|warning): (.*)$', line)
        if not m:
            continue
        msg = re.sub(r"'[^']*'", "'X'", m.group(2))
        msg = re.sub(r'\b\d+\b', 'N', msg)
        tags.add('%s: %s' % (m.group(1), msg))
    return tags


def one_file(root, rel, fmt, defines, incdirs, work):
    src = os.path.join(root, rel)
    tag = os.path.normpath(rel).replace(os.sep, '__').replace('.asm', '')
    d = os.path.join(work, tag)
    os.makedirs(d, exist_ok=True)
    ref = os.path.join(d, 'ref.o')
    pp = os.path.join(d, 'pp.asm')
    tat = os.path.join(d, 'tat.o')

    def nasm_cmd(dst, source):
        cmd = [NASM, '-f', fmt]
        cmd += ['-I' + inc for inc in incdirs]
        cmd += ['-D' + dfn for dfn in defines]
        return cmd + ['-o', dst, source]

    rec = {'file': rel.replace(os.sep, '/'), 'fmt': fmt, 'defines': defines}
    rc, out = run(nasm_cmd(ref, src))
    if rc != 0:
        rec['result'] = 'baseline_fail'
        rec['baseline_diag'] = out.strip().splitlines()[:3]
        return rec

    tcmd = [TATUM, '--no-config', '--syntax=nasm', '-E']
    for inc in incdirs:
        tcmd += ['-I', inc]
    tcmd += ['-D' + dfn for dfn in defines]
    tcmd += ['-o', pp, src]
    rc, out = run(tcmd)
    rec['tags'] = sorted(classify(out))
    if rc != 0 or not os.path.exists(pp):
        rec['result'] = 'tatum_fail'
        rec['tatum_diag'] = [l for l in out.splitlines() if 'error:' in l][:5]
        return rec

    rc, out = run(nasm_cmd(tat, pp))
    if rc != 0:
        rec['result'] = 'pp_unassemblable'
        rec['nasm_on_pp_diag'] = out.strip().splitlines()[:5]
        return rec

    try:
        sa, oa = alloc_sections(ref)
        sb, ob = alloc_sections(tat)
    except Exception as e:                       # noqa: BLE001
        rec['result'] = 'compare_error'
        rec['detail'] = str(e)
        return rec
    if oa != ob:
        rec['result'] = 'section_set_diff'
        rec['detail'] = '%s vs %s' % (oa, ob)
        return rec
    diff = [n for n in oa if sa[n] != sb[n]]
    rec['sections'] = {n: sum(len(x) for x in sa[n]) for n in oa}
    if diff:
        rec['result'] = 'bytes_diff'
        rec['detail'] = diff
        return rec
    rec['result'] = 'pass'
    return rec


def collect_jobs(root):
    simd = os.path.join(root, 'simd')
    jobs = []
    for sub, fmt, define in (('i386', 'elf32', '__i386__'),
                             ('x86_64', 'elf64', '__x86_64__')):
        d = os.path.join(simd, sub)
        if not os.path.isdir(d):
            continue
        incdirs = [os.path.join(simd, 'nasm'), d]
        for name in sorted(os.listdir(d)):
            if name.endswith('.asm'):
                jobs.append((os.path.join('simd', sub, name), fmt,
                             [define], incdirs))
    return jobs


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--corpus', default=DEFAULT_CORPUS,
                    help='语料根，默认入库的 libjpeg-turbo SIMD 副本')
    ap.add_argument('--work', required=True)
    ap.add_argument('--json')
    ap.add_argument('--jobs', type=int, default=8)
    ap.add_argument('--label', default='')
    a = ap.parse_args()

    root = os.path.abspath(a.corpus)
    jobs = collect_jobs(root)
    os.makedirs(a.work, exist_ok=True)
    with ThreadPoolExecutor(max_workers=a.jobs) as ex:
        results = list(ex.map(
            lambda j: one_file(root, j[0], j[1], j[2], j[3], a.work), jobs))

    counts = {}
    for r in results:
        counts[r['result']] = counts.get(r['result'], 0) + 1
    eligible = [r for r in results if r['result'] != 'baseline_fail']
    passed = [r for r in eligible if r['result'] == 'pass']
    tags = {}
    for r in results:
        for t in r.get('tags', []):
            tags[t] = tags.get(t, 0) + 1

    print('== %s ==' % (a.label or root))
    print('files=%d baseline_fail=%d eligible=%d pass=%d'
          % (len(results), counts.get('baseline_fail', 0), len(eligible),
             len(passed)))
    for k in ('pass', 'bytes_diff', 'section_set_diff', 'pp_unassemblable',
              'tatum_fail', 'compare_error'):
        if k in counts:
            print('  %-18s %d' % (k, counts[k]))
    print('-- 诊断标签 --')
    for t, n in sorted(tags.items(), key=lambda kv: -kv[1])[:20]:
        print('  %4d  %s' % (n, t))
    bad = [r for r in eligible if r['result'] != 'pass']
    if bad:
        print('-- 未通过 --')
        for r in bad:
            detail = (r.get('detail') or (r.get('tatum_diag') or [''])[0]
                      or (r.get('nasm_on_pp_diag') or [''])[0])
            print('  %-30s %-18s %s' % (r['file'], r['result'], detail))
    if a.json:
        with open(a.json, 'w', encoding='utf-8') as f:
            json.dump({'label': a.label, 'counts': counts,
                       'tags': sorted(tags.items(), key=lambda kv: -kv[1]),
                       'results': results}, f, ensure_ascii=False, indent=1)
    return 0 if len(passed) == len(eligible) else 1


if __name__ == '__main__':
    sys.exit(main())
