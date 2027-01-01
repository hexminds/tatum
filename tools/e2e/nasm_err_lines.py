#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""按诊断码归并语料里每一条错误的**源码原文**，用来逐条清扫。

分两步，好处是行号一定对得上：先用 `-E` 把文件展开成 .pp（落盘），再对
.pp 跑 `--syntax <dialect> --no-preprocess`。展开文本里的行号就是 .pp 的行号，读它即可拿到
出错语句原文（宏展开的内容也在里面）。

用法：

    python tools/e2e/nasm_err_lines.py            # 全部码
    python tools/e2e/nasm_err_lines.py AS036      # 只看某个码
"""
import os
import re
import subprocess
import sys
from collections import Counter
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
sys.path.insert(0, HERE)
from nasm_compat_probe import jobs, run, NASM, TATUM  # noqa: E402

CODE = re.compile(r'^(.*?):(\d+):(\d+): (?:error|warning|note)\[([A-Z]{2}\d{3})\]: (.*)$')
WORK = os.path.join(ROOT, 'temp', 'nasmerr')
SYNTAX = os.environ.get('SYNTAX', 'nasm')


def one(job):
    rel, fmt, defs, incs = job
    src = os.path.join(ROOT, 'tests', 'corpus', 'libjpeg-turbo-simd', rel)
    tag = rel.replace(os.sep, '__')[:-4]
    d = os.path.join(WORK, tag)
    os.makedirs(d, exist_ok=True)
    pp = os.path.join(d, 'x.pp')
    rc, out = run([NASM, '-f', fmt] + ['-I' + i for i in incs] +
                  ['-D' + x for x in defs] + ['-o', os.devnull, src])
    if rc != 0:
        return []
    common = sum([['-I', i] for i in incs], []) + ['-D' + x for x in defs]
    rc, _ = run([TATUM, '--no-config', '-E', '--syntax', SYNTAX] + common +
                ['-o', pp, src])
    if rc != 0 or not os.path.exists(pp):
        return []
    assemble = ['--no-preprocess'] if SYNTAX != 'tatum' else []
    rc, out = run([TATUM, '--no-config', '--syntax', SYNTAX] + assemble +
                   ['-f', fmt, '-o', os.devnull, pp])
    if rc == 0:
        return []
    lines = open(pp, 'r', encoding='utf-8', errors='replace').read().splitlines()
    res = []
    for l in out.splitlines():
        m = CODE.match(l.strip())
        if not m:
            continue
        ln, col, code, msg = int(m.group(2)), m.group(3), m.group(4), m.group(5)
        txt = lines[ln - 1].strip() if 0 < ln <= len(lines) else ''
        res.append((code, msg, txt, '%s:%d:%s' % (rel, ln, col)))
    return res


def main():
    only = sys.argv[1] if len(sys.argv) > 1 else None
    with ThreadPoolExecutor(max_workers=8) as ex:
        allres = [r for rs in ex.map(one, jobs()) for r in rs]
    if only:
        allres = [r for r in allres if r[0] == only]
    by_code = Counter(r[0] for r in allres)
    print('总计 %d 条错误，%d 个码' % (len(allres), len(by_code)))
    for code, n in by_code.most_common():
        print('\n== %s  %d 条 ==' % (code, n))
        seen = {}
        for c, msg, txt, where in allres:
            if c != code:
                continue
            key = (msg, txt)
            seen.setdefault(key, [0, where])
            seen[key][0] += 1
        for (msg, txt), (n2, where) in sorted(seen.items(),
                                              key=lambda kv: -kv[1][0])[:30]:
            print('  %3d  %-46s | %s' % (n2, msg[:46], txt[:76]))
            print('       e.g. %s' % where)


if __name__ == '__main__':
    main()
