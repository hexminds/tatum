#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

# -*- coding: utf-8 -*-
"""NASM 宏/预处理器特性对照探针（取证用，不入 CTest）。

对 ``nasm -f bin`` 与 ``tatum --syntax=nasm -f bin`` 跑同一批源码，按**实际
结果**分四档报出来（不判对错、恒退出 0）：

===========  ==========================================================
same         两侧都通过且产物逐字节相同
bytes_diff   两侧都通过但字节不同（最危险：用户侧静默发生）
gap          NASM 通过、tatum 拒绝
nasm_reject  NASM 自己就拒绝（用例写错，或本就是非法写法）
===========  ==========================================================

**用例表不在这里**：单一来源是门禁脚本
``tests/compare_nasm/nasm_macro_matrix.py`` 的 ``CASES``（130 条，按 NASM 3.02
手册第 5/6/7 章分节），本探针只是换个口径复跑同一张表——两处各抄一份必然
漂移。判定（``EXPECT`` 表）也在那边，探针刻意不做判定，这样缺口修好之后
可以先看「实际变成什么」再决定改标签。

用法::

    python tools/probes/nasm_macro_compat.py --tatum build/bin/Debug/tatum.exe
        [--nasm <path>] [--filter SUBSTR] [--sections 5.3,5.5] [--quiet]

缺口清单与分块见 ``docs/comparison/nasm-macro-gap-2026-11.md``。
"""

import argparse
import importlib.util
import os
import shutil
import subprocess
import sys
import tempfile

_HERE = os.path.dirname(os.path.abspath(__file__))
_MATRIX = os.path.normpath(
    os.path.join(_HERE, '..', '..', 'tests', 'compare_nasm',
                 'nasm_macro_matrix.py'))


def load_cases():
    """从门禁脚本取用例表（只执行模块顶层，不跑 main）。"""
    if not os.path.isfile(_MATRIX):
        sys.stderr.write('找不到用例表：%s\n' % _MATRIX)
        sys.exit(1)
    spec = importlib.util.spec_from_file_location('nasm_macro_matrix', _MATRIX)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod.CASES


def run(cmd, cwd, env):
    try:
        p = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True,
                           errors='replace', env=env, timeout=30)
    except subprocess.TimeoutExpired:
        return 99, 'TIMEOUT'
    return p.returncode, (p.stdout or '') + (p.stderr or '')


def first_error(text):
    for line in text.splitlines():
        if 'error' in line:
            return line.strip()
    return (text.strip().splitlines() or [''])[0]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--tatum', required=True)
    ap.add_argument('--nasm', default=None)
    ap.add_argument('--syntax', default='nasm')
    ap.add_argument('--filter', default=None)
    ap.add_argument('--sections', default=None,
                    help='逗号分隔的章节前缀，如 5.3,5.5')
    ap.add_argument('--quiet', action='store_true')
    a = ap.parse_args()

    nasm = a.nasm or shutil.which('nasm')
    if not nasm:
        print('找不到 nasm：--nasm 指定或放进 PATH')
        return 77
    if not os.path.isfile(a.tatum):
        print('找不到 tatum：%s' % a.tatum)
        return 1

    secs = tuple(a.sections.split(',')) if a.sections else None
    env = dict(os.environ)
    env['PROBE_ENV'] = 'hi'
    root = tempfile.mkdtemp(prefix='nasm_macro_')
    rows = []
    try:
        for sec, name, src, extra in load_cases():
            if a.filter and a.filter not in name:
                continue
            if secs and not sec.startswith(secs):
                continue
            d = os.path.join(root, name)
            os.makedirs(d, exist_ok=True)
            with open(os.path.join(d, 'a.asm'), 'w',
                      encoding='utf-8', newline='\n') as f:
                f.write(src)
            for fn, data in extra.items():
                with open(os.path.join(d, fn), 'wb') as f:
                    f.write(data)
            rc_n, out_n = run([nasm, '-f', 'bin', '-o', 'a.bin', 'a.asm'], d, env)
            rc_t, out_t = run([a.tatum, '--no-config', '--syntax', a.syntax,
                               '-f', 'bin', '-o', 't.bin', 'a.asm'], d, env)
            bn = bt = None
            if rc_n == 0 and os.path.exists(os.path.join(d, 'a.bin')):
                with open(os.path.join(d, 'a.bin'), 'rb') as f:
                    bn = f.read()
            if rc_t == 0 and os.path.exists(os.path.join(d, 't.bin')):
                with open(os.path.join(d, 't.bin'), 'rb') as f:
                    bt = f.read()
            if rc_n != 0:
                kind, note = 'nasm_reject', first_error(out_n)
            elif rc_t != 0:
                kind, note = 'gap', first_error(out_t)
            elif bn == bt:
                kind, note = 'same', ''
            else:
                kind, note = 'bytes_diff', 'nasm=%s tatum=%s' % (
                    bn.hex()[:24], bt.hex()[:24])
            rows.append((sec, name, kind, note))
    finally:
        shutil.rmtree(root, ignore_errors=True)

    if not a.quiet:
        print('%-6s %-28s %-12s %s' % ('section', 'case', 'verdict', 'detail'))
        for sec, name, kind, note in rows:
            print('%-6s %-28s %-12s %s' % (sec, name, kind, note[:100]))
        print()
    cnt = {}
    for _, _, kind, _ in rows:
        cnt[kind] = cnt.get(kind, 0) + 1
    print('total=%d %s' % (len(rows),
                           ' '.join('%s=%d' % kv for kv in sorted(cnt.items()))))
    return 0


if __name__ == '__main__':
    sys.exit(main())
