#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""枚举「裸内存缺宽度报错、但宽度其实唯一」的助记符。

口径：单操作数助记符 + 内存操作数。多操作数场景里宽度通常由另一个
操作数共享给出，本来就不报错，不计入。

对每个助记符：
  1. `mn [rax]` 是否报 `operand size required`
  2. 若是，试 byte/word/dword/qword，数能编出几种
  3. 恰好 1 种 -> 「宽度唯一却拒收」

用法：python tools/diag/mem_width_survey.py
默认用 build/bin/Debug/tatum.exe，可用环境变量 TATUM_BIN 覆盖。
"""
import subprocess, sys, os, re, tempfile, collections

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TATUM = os.environ.get('TATUM_BIN') or os.path.join(
    ROOT, 'build', 'bin', 'Debug', 'tatum.exe')

def mnemonics():
    out = set()
    with open(os.path.join(ROOT, 'tools', 'insns.dat'), encoding='utf-8') as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            # `$group name {mn:op, ...}` 里的助记符并不单列成行（setcc 一族
            # 全靠它展开），漏掉就会把 30 条 set 指令判成「没有内存形式」。
            if line.startswith('$group'):
                body = line[len('$group'):].strip()
                i = body.find('{')
                if i >= 0 and body.endswith('}'):
                    for item in body[i + 1:-1].split(','):
                        mn = item.split(':')[0].strip()
                        if mn:
                            out.add(mn)
                continue
            if line.startswith('#'):
                continue
            if line.startswith('$'):
                continue
            parts = line.split()
            if len(parts) >= 2:
                out.add(parts[0])
    return sorted(out)

def run(src):
    with tempfile.TemporaryDirectory() as d:
        asm = os.path.join(d, 't.asm')
        with open(asm, 'w', encoding='utf-8', newline='\n') as f:
            f.write(src)
        p = subprocess.run([TATUM, '--syntax', 'tatum', '-f', 'bin',
                            asm, '-o', os.path.join(d, 't.bin')],
                           capture_output=True, text=True, timeout=30)
        return p.returncode, (p.stdout + p.stderr)

def main():
    mns = mnemonics()
    need_size = []
    for i, mn in enumerate(mns):
        rc, msg = run('bits 64\n%s [rax]\n' % mn)
        # 口径放宽：只要裸内存失败就收，不只看 `operand size required`。
        # fnstsw/fstsw 报的是「must be 'ax'」（ax 形式在同一位置先失配，
        # 抢走了诊断），但它们同样是「宽度唯一却拒收」。
        if rc != 0:
            need_size.append((mn, msg.strip().splitlines()[0] if msg.strip() else ''))
        if (i + 1) % 200 == 0:
            print('  ... %d/%d' % (i + 1, len(mns)), file=sys.stderr)

    print('裸内存失败的助记符: %d 个' % len(need_size))
    unique, multi, none = [], [], []
    for mn, _msg in need_size:
        ok = []
        for w in ('byte', 'word', 'dword', 'qword'):
            rc, _ = run('bits 64\n%s %s [rax]\n' % (mn, w))
            if rc == 0:
                ok.append(w)
        if len(ok) == 1:
            unique.append((mn, ok[0]))
        elif len(ok) > 1:
            multi.append((mn, ok))
        else:
            none.append(mn)

    print('\n--- 宽度唯一（可放开）: %d' % len(unique))
    print('  ' + ', '.join('%s=%s' % (m, w) for m, w in unique))
    print('\n--- 宽度多解（必须继续报错）: %d' % len(multi))
    print('  ' + ', '.join('%s(%s)' % (m, '/'.join(w[0] for w in ws))
                           for m, ws in multi))
    print('\n--- 四种宽度都编不出: %d' % len(none))
    print('  ' + ', '.join(none))

    print('\n--- 其中诊断不是 operand size required 的:')
    for mn, msg in need_size:
        if 'operand size required' not in msg:
            print('  %-12s %s' % (mn, msg))

if __name__ == '__main__':
    main()
