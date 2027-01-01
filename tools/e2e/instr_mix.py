#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""指令混合对拍：从语料预处理结果中抽出真实指令行，逐条比编码。

数据来源是 `corpus_diff.py` 的产物（`--work` 下的 `pp.asm`）——即把宏
全部展开之后的纯指令流。抽行规则：

- 去掉 `;` 注释与前导标号，跳过伪指令与 `%` 开头的残余；
- 操作数里除寄存器名与宽度词外不得出现标识符（否则该行依赖 equ/外部
  符号，脱离上下文无法单独汇编），这类行只统计不测；
- 去重后每条在 `bits 32` 与 `bits 64` 下各编一次，与 NASM 逐字节比。

判据分工：`same` 为逐字节一致；`bytes_diff` 为两边都编得出但字节不同
（这才是编码正确性问题）；`tatum_reject` 为覆盖缺口；`nasm_reject` 为
该写法在对应位宽下本来就不合法。

用法：
  python tools/e2e/instr_mix.py --work <corpus_diff 的 work 目录> \
      [--out 结果.json] [--jobs N]
"""
import argparse
import glob
import json
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, '..', '..'))
NASM = os.environ.get('NASM_BIN', 'nasm')
TATUM = os.environ.get('TATUM_BIN') or os.path.join(
    REPO, 'temp', 'build-v2', 'bin', 'Debug', 'tatum.exe')

DIRECTIVES = {
    'bits', 'section', 'segment', 'global', 'extern', 'times', 'align',
    'alignb', 'alignz', 'db', 'dw', 'dd', 'dq', 'dt', 'do', 'dy', 'dz',
    'resb', 'resw', 'resd', 'resq', 'rest', 'equ', 'org', 'cpu', 'default',
    'struc', 'endstruc', 'istruc', 'iend', 'absolute', 'common', 'static',
}
SIZE_KW = {
    'byte', 'word', 'dword', 'qword', 'tword', 'oword', 'yword', 'zword',
    'xmmword', 'ymmword', 'near', 'far', 'short', 'strict',
}
PREFIX = {'lock', 'rep', 'repe', 'repne', 'repz', 'repnz', 'o16', 'o32',
          'a16', 'a32', 'a64', 'n64', 'bnd', 'notrack'}
LABEL_RE = re.compile(r'^\s*([A-Za-z_.$?@][\w.$?@#~]*)\s*:\s*')
IDENT_RE = re.compile(r'[A-Za-z_.$?@][\w.$?@#~]*')


def load_regs():
    regs = set()
    with open(os.path.join(REPO, 'tools', 'regs.dat'), encoding='utf-8') as f:
        for line in f:
            line = line.strip()
            if line and not line.startswith('#'):
                regs.add(line.split()[0].lower())
    return regs


def strip_comment(line):
    out, quote = [], None
    for ch in line:
        if quote:
            out.append(ch)
            if ch == quote:
                quote = None
        elif ch in '\'"`':
            quote = ch
            out.append(ch)
        elif ch == ';':
            break
        else:
            out.append(ch)
    return ''.join(out)


def extract(work, regs):
    forms, total, skipped = {}, 0, 0
    for path in glob.glob(os.path.join(work, '**', 'pp.asm'), recursive=True):
        with open(path, encoding='utf-8', errors='replace') as f:
            for raw in f:
                line = LABEL_RE.sub('', strip_comment(raw).strip()).strip()
                if not line:
                    continue
                parts = line.split(None, 1)
                mn = parts[0].lower().lstrip('%')
                if (mn in DIRECTIVES or mn in PREFIX or mn in SIZE_KW
                        or mn.startswith('%') or mn.startswith('.')
                        or mn.endswith(':')):
                    continue
                ops = parts[1] if len(parts) > 1 else ''
                idents = [i.lower() for i in IDENT_RE.findall(ops)]
                if [i for i in idents
                        if i not in regs and i not in SIZE_KW
                        and i not in PREFIX]:
                    skipped += 1
                    continue
                if any(q in line for q in '"\'`'):
                    continue
                total += 1
                key = re.sub(r'\s+', ' ', line)
                forms[key] = forms.get(key, 0) + 1
    return forms, total, skipped


def run(cmd):
    p = subprocess.run(cmd, capture_output=True, text=True, errors='replace')
    return p.returncode, p.stdout + p.stderr


def check(job):
    line, bits, probe = job
    os.makedirs(probe, exist_ok=True)
    name = os.path.join(probe, '%s_b%d' % (str(abs(hash(line)) % 10 ** 9), bits))
    src = name + '.asm'
    with open(src, 'w', encoding='utf-8', newline='\n') as f:
        f.write('bits %d\n%s\n' % (bits, line))
    rc_n, out_n = run([NASM, '-f', 'bin', '-o', name + '.nas', src])
    if rc_n != 0:
        return dict(line=line, bits=bits, result='nasm_reject',
                    nasm=out_n.strip().splitlines()[:1])
    ref = open(name + '.nas', 'rb').read()
    rc_t, out_t = run([TATUM, '--no-config', '--syntax', 'tatum', '-f', 'bin',
                       '-o', name + '.tat', src])
    if rc_t != 0:
        msg = [l for l in out_t.splitlines() if 'error:' in l]
        return dict(line=line, bits=bits, result='tatum_reject',
                    tatum=(msg[:1] or out_t.splitlines()[:1]))
    got = open(name + '.tat', 'rb').read()
    if got == ref:
        return dict(line=line, bits=bits, result='same', n=len(ref))
    off = next((i for i in range(min(len(got), len(ref)))
                if got[i] != ref[i]), min(len(got), len(ref)))
    return dict(line=line, bits=bits, result='bytes_diff', off=off,
                nasm=ref.hex(), tatum=got.hex())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--work', required=True)
    ap.add_argument('--probe', help='探针目录，默认 <work>/instr')
    ap.add_argument('--out')
    ap.add_argument('--jobs', type=int, default=16)
    a = ap.parse_args()

    probe = a.probe or os.path.join(a.work, 'instr')
    forms, total, skipped = extract(a.work, load_regs())
    print('指令行 %d 条（去重 %d 种），依赖符号跳过 %d 条'
          % (total, len(forms), skipped))

    jobs = [(line, bits, probe) for line in forms for bits in (32, 64)]
    with ThreadPoolExecutor(max_workers=a.jobs) as ex:
        results = list(ex.map(check, jobs))

    agg = {}
    for r in results:
        agg[(r['bits'], r['result'])] = agg.get((r['bits'], r['result']), 0) + 1
    for bits in (32, 64):
        print('-- bits %d --' % bits)
        for res in ('same', 'bytes_diff', 'tatum_reject', 'nasm_reject'):
            n = agg.get((bits, res), 0)
            if n:
                print('  %-14s %4d  (%5.1f%%)'
                      % (res, n, 100.0 * n / len(forms)))

    diffs = [r for r in results if r['result'] == 'bytes_diff']
    print('-- 字节不一致 %d 条（按助记符去重）--' % len(diffs))
    seen = set()
    for r in diffs:
        key = (r['line'].split()[0].lower(), r['bits'])
        if key in seen:
            continue
        seen.add(key)
        print('  [%d] %-40s nasm=%s tatum=%s'
              % (r['bits'], r['line'], r['nasm'], r['tatum']))

    missing = {}
    for r in results:
        if r['result'] == 'tatum_reject':
            mn = r['line'].split()[0].lower()
            missing[mn] = missing.get(mn, 0) + 1
    print('-- tatum 拒绝的助记符 --')
    for mn, n in sorted(missing.items(), key=lambda kv: -kv[1])[:20]:
        print('   %4d  %s' % (n, mn))
    if a.out:
        with open(a.out, 'w', encoding='utf-8') as f:
            json.dump(results, f, ensure_ascii=False, indent=1)
    return 0


if __name__ == '__main__':
    sys.exit(main())
