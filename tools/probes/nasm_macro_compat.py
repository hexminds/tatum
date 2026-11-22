#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""NASM 宏/预处理器特性对照探针（取证用，不入 CTest）。

对 NASM 手册第 5 章（预处理器）、第 6 章（标准宏）、第 7 章（标准宏包）里的
每类特性写一段最小源码，``nasm -f bin`` 与 ``tatum --syntax=nasm -f bin``
各编一次，按「判定」分四档：

===========  ==========================================================
same         两侧都通过且产物逐字节相同
bytes_diff   两侧都通过但字节不同（最危险：用户侧静默发生）
gap          NASM 通过、tatum 拒绝
nasm_reject  NASM 自己就拒绝（用例写错，或本就是非法写法）
===========  ==========================================================

用法::

    python tools/probes/nasm_macro_compat.py --tatum build/bin/Debug/tatum.exe
        [--nasm <path>] [--filter SUBSTR] [--sections 5.3,5.5]

退出码恒为 0：这是取证脚本，不是门禁。缺口转成常设判据的动作见
``docs/comparison/nasm-macro-gap-2026-11.md`` §5（转正为
``tests/compare_nasm/nasm_macro_matrix.py``）。
"""

import argparse
import os
import shutil
import subprocess
import sys
import tempfile

CASES = []


def c(sec, name, src, extra=None):
    CASES.append((sec, name, src, extra or {}))


# ---- 5.1 展开次序 -------------------------------------------------------
c('5.1', 'line-continuation', 'bits 16\ndb 1, \\\n 2, \\\n 3\n')
c('5.1', 'comment-after-folding', 'bits 16\ndb 1, \\\n 2 ; tail\n')

# ---- 5.3 单行宏 ---------------------------------------------------------
c('5.3', 'define-plain', 'bits 16\n%define N 5\ndb N\n')
c('5.3', 'define-params', 'bits 16\n%define M(a,b) a+b\ndb M(1,2)\n')
c('5.3', 'define-num-modifier', 'bits 16\n%define V(a) a=1+2\ndb V(3)\n')
c('5.3', 'define-bang-modifier', 'bits 16\n%define S(a) %str(a!)\ndb S(2 + 2), 0\n')
c('5.3', 'define-amp-modifier', 'bits 16\n%define S(a) %str(a&)\ndb S(hi), 0\n')
c('5.3', 'define-greedy-modifier', 'bits 16\n%define G(a+) %count(a)\ndb G(1,2,3)\n')
c('5.3', 'define-mixed-overload', 'bits 16\n%define F 1\n%define F(x) x\ndb F, F(3)\n')
c('5.3', 'xdefine', 'bits 16\n%define A 1\n%define B A\n%xdefine C A\n%undef A\n%define A 2\ndb B, C\n')
c('5.3', 'mref', 'bits 16\n%define name bar\n%define foo_bar 22\ndb %[foo_%[name]]\n')
c('5.3', 'plus-join', 'bits 16\n%define cat(a,b) a%+b\ndb cat(1,2)\n')
c('5.3', 'self-name', 'bits 16\n%define nm(x) %str(%?)\ndb nm(1), 0\n')
c('5.3', 'decl-name', 'bits 16\n%idefine Nm(x) %str(%??)\ndb NM(1), 0\n')
c('5.3', 'star-self-name', 'bits 16\n%idefine Foo(x) %str(%*?)\ndb foo(1), 0\n')
c('5.3', 'star-decl-name', 'bits 16\n%idefine Foo(x) %str(%*??)\ndb FOO(1), 0\n')
c('5.3', 'undef', 'bits 16\n%define A 1\n%undef A\n%define A 2\ndb A\n')
c('5.3', 'assign', 'bits 16\n%assign n 3\n%assign n n+1\ndb n\n')
c('5.3', 'defstr', 'bits 16\n%defstr s hello\ndb s, 0\n')
c('5.3', 'idefstr', 'bits 16\n%idefstr S hello\ndb S, 0\n')
c('5.3', 'deftok', 'bits 16\n%deftok t "1,2"\ndb t\n')
c('5.3', 'ideftok', 'bits 16\n%ideftok T "1,2"\ndb T\n')
c('5.3', 'defalias', 'bits 16\n%define real 9\n%defalias alias real\ndb alias\n')
c('5.3', 'idefalias', 'bits 16\n%idefine real 9\n%idefalias alias real\ndb ALIAS\n')
c('5.3', 'undefalias', 'bits 16\n%define real 9\n%defalias alias real\n%undefalias alias\n%define alias 3\ndb alias\n')
c('5.3', 'ifdefalias', 'bits 16\n%define real 9\n%defalias alias real\n%ifdefalias alias\ndb 1\n%endif\n')
c('5.3', 'aliases-off', 'bits 16\n%define real 9\n%defalias alias real\n%aliases off\ndb real\n')
c('5.3', 'cond-comma', 'bits 16\n%define f(a,b) a%,b\ndb f(1,2)\n')
c('5.3', 'clear', 'bits 16\n%define a 1\n%clear\n%define a 2\ndb a\n')

# ---- 5.4 字符串操作 -----------------------------------------------------
c('5.4', 'strcat-comma', 'bits 16\n%strcat s "ab", "cd"\ndb s, 0\n')
c('5.4', 'strcat-nocomma', 'bits 16\n%strcat s "ab" "cd"\ndb s, 0\n')
c('5.4', 'strlen', 'bits 16\n%strlen n "abcd"\ndb n\n')
c('5.4', 'substr-comma', 'bits 16\n%substr s "abcdef", 2, 3\ndb s, 0\n')
c('5.4', 'substr-nocomma', 'bits 16\n%substr s "abcdef" 2,3\ndb s, 0\n')
c('5.4', 'substr-default-len', 'bits 16\n%substr s "abcdef", 3\ndb s, 0\n')
c('5.4', 'substr-negative-len', 'bits 16\n%substr s "abcdef", 2, -2\ndb s, 0\n')

# ---- 5.5 预处理器函数 ---------------------------------------------------
FNS = [
    ('abs', 'db %abs(-3)'),
    ('b2hs', 'dw %strlen(%b2hs(0x4142))'),
    ('chr', 'db %chr(65)'),
    ('cond', 'db %cond(1,7,8)'),
    ('count', 'db %count(1,2,3)'),
    ('eval', 'db %eval(1+2)'),
    ('find', 'db %find(3,10,20,30)'),
    ('hex', 'dw %hex(255)'),
    ('hs2b', 'db %hs2b("4142")'),
    ('num', 'db %strlen(%num(255))'),
    ('null', 'db 1%null(,2)'),
    ('ord', 'db %ord("A")'),
    ('sel', 'db %sel(2,10,20,30)'),
    ('selbits', 'db %selbits(1,2,4)'),
    ('str', 'db %str(1,2), 0'),
    ('strlen', 'db %strlen("abcd")'),
    ('substr', 'db %substr("abcdef",2,3), 0'),
    ('env', 'db %strlen(%env(PROBE_ENV)), 0'),
    ('realpath', 'db %strlen(%realpath("a.asm"))'),
    ('limit', 'db %strlen(%limit("rep")), 0'),
    ('map', 'db %count(%map(%sel,:,3,7,8,9)), 0'),
    ('tok', '%define t %tok("1,2")\ndb t'),
]
for n, body in FNS:
    c('5.5', 'fn-' + n, 'bits 16\n' + body + '\n')
for n, body in [('isdef', '%isdef(a) >= 1'), ('isidn', '%isidn(1,1)'),
                ('isnum', '%isnum(12)'), ('isstr', '%isstr("x")')]:
    c('5.5', 'is-' + n, 'bits 16\n%define a 1\n%if ' + body + '\ndb 1\n%endif\n')

# ---- 5.6 多行宏 ---------------------------------------------------------
c('5.6', 'overload', '%macro m 1\n db 0x%1\n%endmacro\n%macro m 2\n db 0x%1, 0x%2\n%endmacro\nbits 16\nm 1\nm 2,3\n')
c('5.6', 'local-label', '%macro lp 0\n%%top:\n jmp %%top\n%endmacro\nbits 16\nlp\nlp\n')
c('5.6', 'greedy-param', '%macro g 1+\n db %1\n%endmacro\nbits 16\ng 1,2,3\n')
c('5.6', 'param-range', '%macro r 3\n db %{1:2}\n db %{3:2}\n%endmacro\nbits 16\nr 1,2,3\n')
c('5.6', 'param-range-rev', '%macro r 3\n db %{3:2}\n%endmacro\nbits 16\nr 1,2,3\n')
c('5.6', 'param-range-neg', '%macro r 3\n db %{-1:-1}\n%endmacro\nbits 16\nr 1,2,3\n')
c('5.6', 'default-param', '%macro d 1-2 9\n db %1, %2\n%endmacro\nbits 16\nd 1\n')
c('5.6', 'default-unbounded', '%macro d 1-* 9\n db %1\n%endmacro\nbits 16\nd 1,2,3\n')
c('5.6', 'argc-zero', '%macro z 2\n db %0, %1, %2\n%endmacro\nbits 16\nz 5,6\n')
c('5.6', 'double-zero', 'bits 16\nlab:\n%macro p 0\n db 1\n%endmacro\np\n')
c('5.6', 'rotate', '%macro rot 3\n db %1\n %rotate 1\n db %1\n%endmacro\nbits 16\nrot 1,2,3\n')
c('5.6', 'rotate-negative', '%macro rot 3\n db %1\n %rotate -1\n db %1\n%endmacro\nbits 16\nrot 1,2,3\n')
c('5.6', 'param-join', '%macro j 2\n%1%2:\n%endmacro\nbits 16\nj la,bel\n db 1\n')
c('5.6', 'condcode-invert', '%macro jc 1\n j%-1 %%skip\n nop\n%%skip:\n%endmacro\nbits 16\njc nz\n')
c('5.6', 'condcode-check', '%macro jc 1\n j%+1 %%t\n%%t:\n%endmacro\nbits 16\njc z\n')
c('5.6', 'nolist', '%macro q 1.nolist\n db %1\n%endmacro\nbits 16\nq 5\n')
c('5.6', 'unmacro', '%macro u 0\n db 1\n%endmacro\n%unmacro u 0\nbits 16\ndb 2\n')
c('5.6', 'unimacro', '%imacro u 0\n db 1\n%endmacro\n%unimacro u 0\nbits 16\ndb 2\n')
c('5.6', 'exitmacro', '%macro e 0\n db 1\n %exitmacro\n db 2\n%endmacro\nbits 16\ne\n')

# ---- 5.7 条件汇编 -------------------------------------------------------
c('5.7', 'ifnidn', 'bits 16\n%ifnidn a,b\ndb 1\n%endif\n')
c('5.7', 'iftoken', 'bits 16\n%iftoken 1\ndb 1\n%else\ndb 2\n%endif\n')
c('5.7', 'ifempty', 'bits 16\n%ifempty\ndb 1\n%else\ndb 2\n%endif\n')
c('5.7', 'ifdirective', 'bits 16\n%ifdirective %define\ndb 1\n%else\ndb 2\n%endif\n')
c('5.7', 'ifusable', 'bits 16\n%ifusable fp\ndb 1\n%else\ndb 2\n%endif\n')
c('5.7', 'ifusing', 'bits 16\n%use fp\n%ifusing fp\ndb 1\n%else\ndb 2\n%endif\n')
c('5.7', 'iffile', 'bits 16\n%iffile "payload.bin"\ndb 1\n%else\ndb 2\n%endif\n',
  {'payload.bin': b'\x01'})

# ---- 5.8 %rep -----------------------------------------------------------
c('5.8', 'rep-exitrep', 'bits 16\n%rep 5\n db 1\n %exitrep\n db 2\n%endrep\n')
c('5.8', 'rep-nested', 'bits 16\n%rep 2\n %rep 2\n  db 7\n %endrep\n%endrep\n')

# ---- 5.9 文件与依赖 -----------------------------------------------------
c('5.9', 'include', '%include "inc1.inc"\nbits 16\ndb 9\n', {'inc1.inc': b'db 1,2\n'})
c('5.9', 'pathsearch', 'bits 16\n%pathsearch p "inc1.inc"\ndb 3\n', {'inc1.inc': b'db 1,2\n'})
c('5.9', 'depend', 'bits 16\n%depend "payload.bin"\ndb 1\n', {'payload.bin': b'\x01'})

# ---- 5.10 上下文栈 ------------------------------------------------------
c('5.10', 'push-pop', 'bits 16\n%push ctx1\ndb 1\n%pop\n')
c('5.10', 'pop-name', 'bits 16\n%push a\n%pop a\ndb 1\n')
c('5.10', 'ctx-label', 'bits 16\n%push c\n%$val equ 7\ndb %$val\n%pop\n')
c('5.10', 'ctx-outer-label', 'bits 16\n%push a\n%$v equ 1\n%push b\ndb %$$v\n%pop\n%pop\n')
c('5.10', 'ctx-macro', 'bits 16\n%push c\n%define %$loc 4\ndb %$loc\n%pop\n')
c('5.10', 'repl', 'bits 16\n%push a\n%repl b\n%ifctx b\ndb 1\n%endif\n%pop\n')

# ---- 5.11 栈帧 ---------------------------------------------------------
c('5.11', 'arg', 'bits 32\n%push f\n%stacksize flat\n%arg x:dword\nmov eax, 0\n%pop\n')
c('5.11', 'local', 'bits 32\n%push f\n%assign %$localsize 8\n%stacksize flat\n%local t:dword\nmov eax, 0\n%pop\n')

# ---- 5.12 用户诊断 -----------------------------------------------------
c('5.12', 'note', 'bits 16\n%note "hi"\ndb 1\n')

# ---- 5.13 %pragma ------------------------------------------------------
c('5.13', 'pragma-ignore', 'bits 16\n%pragma ignore whatever\ndb 1\n')
c('5.13', 'pragma-preproc', 'bits 16\n%pragma preproc sane_empty_expansion\ndb 1\n')
c('5.13', 'pragma-limit-rep', '%pragma limit rep 3\nbits 16\n%rep 2\ndb 1\n%endrep\n')

# ---- 5.14 其他 ---------------------------------------------------------
c('5.14', 'line-directive', '%line 100+1\nbits 16\ndb 1\n')
c('5.14', 'env-bang', 'bits 16\ndb %strlen(%!PROBE_ENV), 0\n')

# ---- 6.x 标准宏 --------------------------------------------------------
for m in ['__?FILE?__', '__?LINE?__', '__?BITS?__', '__?PASS?__',
          '__?OUTPUT_FORMAT?__', '__?DATE?__', '__?TIME?__',
          '__?NASM_MAJOR?__', '__?NASM_VER?__', '__?NASM_LIMITS?__',
          '__?LIST_OPTIONS?__', '__?SECT?__', '__?DEFAULT?__']:
    c('6.x', 'stdmac-' + m.strip('_?').replace('?__', '').lower().replace('_', '-'),
      'bits 32\n%%ifdef %s\ndb 1\n%%else\ndb 2\n%%endif\n' % m)
c('6.x', 'struc-base', 'bits 16\nstruc pt, -40\n .x resd 1\nendstruc\ndd pt, pt.x, pt_size\n')
c('6.x', 'alignb', 'bits 16\ndb 1\nalignb 4\ndb 2\n')
c('6.x', 'sectalign', 'bits 16\nsectalign 16\ndb 1\n')
c('6.x', 'align-two-args', 'bits 16\ndb 1\nalign 4, db 0x90\ndb 2\n')

# ---- 7.x 标准宏包 -----------------------------------------------------
for p in ['altreg', 'smartalign', 'fp', 'ifunc', 'masm', 'vtern']:
    c('7.x', 'use-' + p, 'bits 16\n%%use %s\ndb 1\n' % p)


def run(cmd, cwd, env):
    try:
        p = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True,
                           errors='replace', env=env, timeout=20)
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
    ap.add_argument('--nasm', default='nasm')
    ap.add_argument('--filter', default=None)
    ap.add_argument('--sections', default=None,
                    help='逗号分隔的章节前缀，如 5.3,5.5')
    ap.add_argument('--quiet', action='store_true')
    a = ap.parse_args()

    nasm = shutil.which(a.nasm) or a.nasm
    if not os.path.isfile(nasm):
        print('找不到 nasm：%s' % a.nasm)
        return 77
    if not os.path.isfile(a.tatum):
        print('找不到 tatum：%s' % a.tatum)
        return 1

    secs = tuple(a.sections.split(',')) if a.sections else None
    root = tempfile.mkdtemp(prefix='nasm_macro_')
    env = dict(os.environ)
    env['PROBE_ENV'] = 'hi'
    rows = []
    try:
        for sec, name, src, extra in CASES:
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
            rn, on = run([nasm, '-f', 'bin', '-o', 'a.bin', 'a.asm'], d, env)
            rt, ot = run([a.tatum, '--no-config', '--syntax=nasm', '-f', 'bin',
                          '-o', 't.bin', 'a.asm'], d, env)
            bn = bt = None
            if rn == 0 and os.path.exists(os.path.join(d, 'a.bin')):
                bn = open(os.path.join(d, 'a.bin'), 'rb').read()
            if rt == 0 and os.path.exists(os.path.join(d, 't.bin')):
                bt = open(os.path.join(d, 't.bin'), 'rb').read()
            if rn != 0:
                kind, note = 'nasm_reject', first_error(on)
            elif rt != 0:
                kind, note = 'gap', first_error(ot)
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
    bad = [r for r in rows if r[2] in ('gap', 'bytes_diff')]
    if bad and not a.quiet:
        print('\n缺口 %d 条：' % len(bad))
        for sec, name, kind, note in bad:
            print('  [%s] %-28s %s' % (sec, name, kind))
    return 0


if __name__ == '__main__':
    sys.exit(main())
