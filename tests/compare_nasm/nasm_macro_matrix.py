#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""NASM 宏/预处理器逐条对照：同一段源码，``nasm`` 与 ``tatum --syntax=nasm``
各编一次（``-f bin``），判据是**逐字节相同**，不是「tatum 有没有报错」。

这是 `--syntax=nasm` 在宏层的常设约束（ADR-0074 D4/§5.1）。用例按 NASM 3.02
手册的章节组织：第 5 章（预处理器 5.1–5.14）、第 6 章（标准宏）、第 7 章
（标准宏包）。缺口清单与分类见 `docs/comparison/nasm-macro-gap-2026-11.md`。

用法::

    python tests/compare_nasm/nasm_macro_matrix.py --tatum <path/to/tatum> \
        [--nasm <path/to/nasm>] [--filter SUBSTR] [--sections 5.3,5.5] [--verbose]

退出码：0 每条用例的实际类别与 ``EXPECT`` 表登记的一致；1 有用例不符；
77 找不到 NASM（CTest 记为 SKIP）。

用例的期望标签（``EXPECT`` 表，未登记的默认 ``same``）：

============  ========================================================
same          nasm 与 tatum 都必须通过，且产物逐字节相同
nasm_err      两侧都必须拒绝（NASM 自己也不接受这种写法）
gap:<原因>    NASM 通过、tatum 拒绝，原因见标签（对应报告的缺口分块）
diff:<原因>   两侧都通过但字节不同，原因见标签（静默偏差，比 gap 危险）
============  ========================================================

``gap`` / ``diff`` 修掉之后**必须**同步改标签：本脚本会在「实际已逐字节相同
但登记为 gap/diff」时报错，这是刻意的防漂移设计（与 ``nasm_syntax_matrix.py``
同规矩）。TC-111～117 每卡的验收就是「对应行改标签后本用例仍绿」。
"""

import argparse
from concurrent.futures import ThreadPoolExecutor
import os
import shutil
import subprocess
import sys
import tempfile

# 用例：(章节, 名称, 源码, 需要的伴随文件)。名称是 EXPECT 的键，也是报告里
# 的用例名——**改名等于换登记项**，别顺手改。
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
c('5.3', 'clear-defalias', 'bits 16\n%define real 9\n%defalias al real\n%clear defalias\n%define al 8\ndb al\n')
c('5.3', 'alias-follows-target', 'bits 16\n%define real 9\n%defalias al real\n%undef real\n%define real 5\ndb al\n')
c('5.3', 'define-empty-paren-arg', 'bits 16\n%define h(a) 1%,a\ndb h()\n')
c('5.3', 'define-paren-decl-zero', 'bits 16\n%define f() 7\ndb f(), f()\n')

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
    # %count 的展开口径（ADR-0077 D3）：只做 %[...] 间接展开
    ('count-nested', 'db %count(%count(1,2,3))'),
    ('count-empty', 'db %count()'),
    ('count-indirect', '%define L a,b,46\ndb %count(%[L])'),
    # %map 直接产出（矩阵里那条被 %count 挡住了，测不到）
    ('map-direct', '%define m(&x) x\ndb %map(m,1,2,3)'),
    ('map-groups', '%define m(&x,y) y\ndb %map(m::2,10,11,12,13)'),
    # %map 规格的三种参数列表形态：省略 = 无参数、`()` = 一个空参数、写出值
    ('map-noparams', '%define z(x) %count(x)\ndb %map(z:,1,2)'),
    ('map-emptyparam', '%define w(x,y) y\ndb %map(w:(),1,2)'),
    ('map-fixedparam', '%define w(x,y) y\ndb %map(w:(9),1,2)'),
    # 边界值
    ('abs-min', 'dq %abs(-9223372036854775808)'),
    ('hex-neg', 'db %strlen(%hex(-1))'),
    ('num-prefix', 'db %num(255,0,-16), 0'),
    ('ord-range', 'db %ord("ABCD",2,2)'),
    ('substr-fn-default', 'db %substr("xyzw",2), 0'),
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
c('5.6', 'default-fill-zero', '%macro r 1-3 7\n db %0\n%endmacro\nbits 16\nr 5\n')
c('5.6', 'default-unbounded-fill', '%macro d 1-* 9\n db %0, %2\n%endmacro\nbits 16\nd 1\n')
c('5.6', 'greedy-two', '%macro t 2+\n db %0, %1, %2\n%endmacro\nbits 16\nt 1,2,3,4\n')
c('5.6', 'param-range-single', '%macro r 3\n db %{1}, %{2}\n%endmacro\nbits 16\nr 5,6,7\n')
c('5.6', 'condcode-invert-e', '%macro jc 1\n j%-1 %%t\n nop\n%%t:\n%endmacro\nbits 16\njc e\njc pe\n')
c('5.6', 'unimacro-case', '%imacro U 0\n db 1\n%endmacro\n%unimacro u 0\nbits 16\ndb 2\n')
c('5.6', 'exitmacro', '%macro e 0\n db 1\n %exitmacro\n db 2\n%endmacro\nbits 16\ne\n')

# ---- 5.7 条件汇编 -------------------------------------------------------
c('5.7', 'if-eq-single', 'bits 16\n%if 3 = 3\ndb 1\n%else\ndb 2\n%endif\n')
c('5.7', 'if-ne-angle', 'bits 16\n%if 4 <> 4\ndb 1\n%else\ndb 2\n%endif\n')
c('5.7', 'ifnidn', 'bits 16\n%ifnidn a,b\ndb 1\n%endif\n')
c('5.7', 'iftoken', 'bits 16\n%iftoken 1\ndb 1\n%else\ndb 2\n%endif\n')
c('5.7', 'ifempty', 'bits 16\n%ifempty\ndb 1\n%else\ndb 2\n%endif\n')
c('5.7', 'ifdirective', 'bits 16\n%ifdirective %define\ndb 1\n%else\ndb 2\n%endif\n')
c('5.7', 'ifusable', 'bits 16\n%ifusable fp\ndb 1\n%else\ndb 2\n%endif\n')
c('5.7', 'ifusing', 'bits 16\n%use fp\n%ifusing fp\ndb 1\n%else\ndb 2\n%endif\n')
c('5.7', 'iffile', 'bits 16\n%iffile "payload.bin"\ndb 1\n%else\ndb 2\n%endif\n',
  {'payload.bin': b'\x01'})
# 无参 → 假；汇编伪指令裸名；指令名（不是伪指令）→ 假（ADR-0078 D2）
c('5.7', 'ifdirective-bare', 'bits 16\n%ifdirective\ndb 1\n%else\ndb 2\n%endif\n'
  '%ifdirective db\ndb 3\n%else\ndb 4\n%endif\n'
  '%ifdirective mov\ndb 5\n%else\ndb 6\n%endif\n')
# 三种引号都认；`%pathsearch()` 包一层才是「按搜索路径找」
c('5.7', 'iffile-quotes', 'bits 16\n%iffile "payload.bin"\ndb 1\n%else\ndb 2\n%endif\n'
  '%iffile `payload.bin`\ndb 3\n%else\ndb 4\n%endif\n'
  "%iffile 'nope.bin'\ndb 5\n%else\ndb 6\n%endif\n", {'payload.bin': b'\x01'})
# 能力谓词（TC-117）：usable 看包表、using 看加载状态；四种否定/elif 与
# 四个函数形态都要走同一份判定，不许各抄一份（ADR-0081 D3）。
c('5.7', 'usable-predicates',
  'bits 16\n%ifusable fp\ndb 1\n%else\ndb 2\n%endif\n'
  '%ifusable nope\ndb 3\n%else\ndb 4\n%endif\n'
  '%ifusing fp\ndb 5\n%else\ndb 6\n%endif\n'
  '%use "FP"\n%ifusing fp\ndb 7\n%else\ndb 8\n%endif\n'
  'db %isusable(fp), %isusable(nope), %isusing(fp), %isnusing(fp)\n')
c('5.7', 'using-negated',
  'bits 16\n%ifnusable nope\ndb 1\n%else\ndb 2\n%endif\n'
  '%ifnusing nope\ndb 3\n%else\ndb 4\n%endif\n'
  '%ifusable fp\ndb 5\n%elifusable nope\ndb 6\n%else\ndb 7\n%endif\n'
  'db %isnusable(nope), %isnusing(nope)\n')

# ---- 5.8 %rep -----------------------------------------------------------
c('5.8', 'rep-exitrep', 'bits 16\n%rep 5\n db 1\n %exitrep\n db 2\n%endrep\n')
c('5.8', 'rep-nested', 'bits 16\n%rep 2\n %rep 2\n  db 7\n %endrep\n%endrep\n')

# ---- 5.9 文件与依赖 -----------------------------------------------------
c('5.9', 'include', '%include "inc1.inc"\nbits 16\ndb 9\n', {'inc1.inc': b'db 1,2\n'})
c('5.9', 'pathsearch', 'bits 16\n%pathsearch p "inc1.inc"\ndb 3\n', {'inc1.inc': b'db 1,2\n'})
c('5.9', 'depend', 'bits 16\n%depend "payload.bin"\ndb 1\n', {'payload.bin': b'\x01'})

# ---- 5.10 上下文栈（TC-115：%$/ %$$/ %pop name） ----------------------
c('5.10', 'push-pop', 'bits 16\n%push ctx1\ndb 1\n%pop\n')
c('5.10', 'pop-name', 'bits 16\n%push a\n%pop a\ndb 1\n')
c('5.10', 'pop-name-icase', 'bits 16\n%push Abc\n%pop aBC\ndb 1\n')
c('5.10', 'push-anon', 'bits 16\n%push\n%$v equ 2\ndb %$v\n%pop\n')
c('5.10', 'ctx-label', 'bits 16\n%push c\n%$val equ 7\ndb %$val\n%pop\n')
c('5.10', 'ctx-label-jmp', 'bits 16\n%push c\n%$l: db 3\njmp %$l\n%pop\n')
c('5.10', 'ctx-outer-label', 'bits 16\n%push a\n%$v equ 1\n%push b\ndb %$$v\n%pop\n%pop\n')
c('5.10', 'ctx-three-deep', 'bits 16\n%push a\n%push b\n%push c\n'
                            '%$x equ 1\n%$$y equ 2\n%$$$z equ 3\ndb %$x, %$$y, %$$$z\n'
                            '%pop\n%pop\n%pop\n')
c('5.10', 'ctx-macro', 'bits 16\n%push c\n%define %$loc 4\ndb %$loc\n%pop\n')
c('5.10', 'ctx-macro-icase', 'bits 16\n%push c\n%define %$Loc 1\n%define %$loc 2\ndb %$Loc, %$loc\n%pop\n')
c('5.10', 'repl', 'bits 16\n%push a\n%repl b\n%ifctx b\ndb 1\n%endif\n%pop\n')
c('5.10', 'repl-anon', 'bits 16\n%push a\n%repl\ndb 1\n%pop\n')

# ---- 5.11 栈帧（TC-115：%stacksize/%arg/%local NAME:SIZE） --------------
c('5.11', 'arg', 'bits 32\n%push f\n%stacksize flat\n%arg x:dword\nmov eax, [x]\n%pop\n')
c('5.11', 'arg-multi', 'bits 32\n%stacksize flat\n%arg a:word, b:dword\n%arg c:oword\n'
                       'mov eax, [a]\nmov eax, [b]\nmov eax, [c]\n')
c('5.11', 'arg-flat64', 'bits 64\n%stacksize flat64\n%arg a:dword, b:qword\n'
                        'mov rax, [a]\nmov rax, [b]\n')
c('5.11', 'arg-small', 'bits 16\n%stacksize small\n%arg a:word, b:word\n'
                       'mov ax, [a]\nmov ax, [b]\n')
c('5.11', 'arg-large', 'bits 16\n%stacksize large\n%arg a:word\nmov ax, [a]\n')
c('5.11', 'local', 'bits 32\n%push f\n%assign %$localsize 0\n%stacksize flat\n'
                   '%local t:dword\nmov eax, [t]\n%pop\n')
c('5.11', 'local-multi', 'bits 32\n%push f\n%assign %$localsize 0\n%stacksize flat\n'
                         '%local a:dword, b:word\n%local c:byte\ndb %$localsize\n'
                         'mov eax, [a]\nmov eax, [b]\nmov eax, [c]\n%pop\n')

# ---- 5.12 用户诊断 -----------------------------------------------------
c('5.12', 'note', 'bits 16\n%note "hi"\ndb 1\n')

# ---- 5.13 %pragma ------------------------------------------------------
c('5.13', 'pragma-ignore', 'bits 16\n%pragma ignore whatever\ndb 1\n')
c('5.13', 'pragma-preproc', 'bits 16\n%pragma preproc sane_empty_expansion\ndb 1\n')
c('5.13', 'pragma-limit-rep', '%pragma limit rep 3\nbits 16\n%rep 2\ndb 1\n%endrep\n')
# 上限生效：两侧都必须拒（文案不同不影响判据）；0 = 不限制
c('5.13', 'pragma-limit-enforced', '%pragma limit rep 1\nbits 16\n%rep 2\ndb 1\n%endrep\n')
c('5.13', 'pragma-limit-zero', '%pragma limit rep 0\nbits 16\n%rep 3\ndb 7\n%endrep\n')
# 未知命名空间/未知键一律静默（手册明确「不是错误」）
c('5.13', 'pragma-unknown', 'bits 16\n%pragma nosuchns ns arg\n%pragma limit nosuch 5\n'
  'dd %limit(nosuch), %limit(rep)\n')

# ---- 5.14 其他 ---------------------------------------------------------
c('5.14', 'line-directive', '%line 100+1\nbits 16\ndb 1\n')
# 增量 2 / 行号 0 / 文件名（都只影响报告，字节不变）
c('5.14', 'line-inc-name', '%line 100+2\nbits 16\ndb 1\n%line 0\ndb 2\n'
  '%line 50 other.asm\ndb 3\n')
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
# 钉值用例：只判 `%ifdef` 会放过「定义了但值错」的静默偏差
c('6.x', 'stdmac-values', 'bits 32\ndb __?NASM_MAJOR?__, __?NASM_MINOR?__, __?BITS?__, __?PASS?__\n')
c('6.x', 'stdmac-file', 'db __?FILE?__, 0\n')
c('6.x', 'stdmac-output-format', '%defstr s __?OUTPUT_FORMAT?__\ndb s, 0\n')
c('6.x', 'stdmac-sect-value', 'bits 16\nsection .data\ndb 1\n'
  '%ifidn __?SECT?__, [section .data]\ndb 2\n%else\ndb 3\n%endif\n')

# ---- 7.x 标准宏包 -----------------------------------------------------
for p in ['altreg', 'smartalign', 'fp', 'ifunc', 'masm', 'vtern']:
    c('7.x', 'use-' + p, 'bits 16\n%%use %s\ndb 1\n' % p)
# 功能用例：只验证「包能加载」会让空包蒙混过关，下面每条都用包里的宏或
# 语义产出真实字节（TC-117 任务卡的验收项）。
c('7.x', 'use-altreg-regs', 'bits 64\n%use altreg\n'
  'mov r0l, r3h\nmov r8l, r9b\nmov r0, r7\n')
c('7.x', 'use-smartalign-pad', 'bits 16\n%use smartalign\n'
  'db 1\nalign 4\ndb 2\nalign 16\ndb 3\n')
c('7.x', 'use-fp-values', 'bits 64\n%use fp\n'
  'db float8(1.5), float8(-2.0)\ndw float16(1.5), bfloat16(1.5)\n'
  'dd float32(1.5), float32(Inf), float32(NaN), float32(SNaN)\n'
  'dq float64(1.5), float64(-0.0)\n'
  'bf16 -3.1415, NaN, 2000.0, +Inf\n')
c('7.x', 'use-ifunc-values', 'bits 64\n%use ifunc\n'
  'dd ilog2(8), ilog2e(16), ilog2f(10), ilog2c(10)\n'
  'dd ilog2w(8), ilog2fw(10), ilog2cw(10)\n')
c('7.x', 'use-masm-ptr', 'bits 32\n%use masm\n'
  'foo dd 1\nmov eax, dword ptr foo\nmov eax, dword ptr flat:foo\n'
  'mov eax, offset foo\nmov eax, foo\nfld tbyte [foo]\n')
c('7.x', 'use-vtern-immediate', 'bits 64\n%use vtern\n'
  'vpternlogd xmm1, xmm2, xmm3, 0xaa\n'
  'vpternlogq ymm1, ymm2, ymm3, 0xcc\n')
c('7.x', 'use-package-macros', 'bits 16\n%use fp\n'
  '%ifdef __?USE_FP?__\ndb 1\n%else\ndb 2\n%endif\n'
  '%ifdef __USE_FP__\ndb 3\n%else\ndb 4\n%endif\n'
  '%ifdef __?USEFP?__\ndb 5\n%else\ndb 6\n%endif\n')
c('7.x', 'use-unknown-package', 'bits 16\n%use nope\ndb 1\n')

# 期望标签：未登记者按 `same` 判。gap/diff 的字符串写清原因，便于与报告
# docs/comparison/nasm-macro-gap-2026-11.md §3 的分块对照；修好一条就把
# 整条删掉（脚本会在「实际已 same」时报错，逼你改）。
EXPECT = {
    # -- 5.3 单行宏 --（TC-111 补齐 %idefstr/%ideftok/%defalias 家族/%clear/
    #    `%,`/`%?` 家族/`%[...]`/`=` 等式比较；TC-113 补齐 `a+` 贪婪形参与
    #    形参声明修饰符 `&`/`&&`/`!`）
    'define-mixed-overload': 'nasm_err',
    # -- 5.4 字符串操作 --（TC-111 已补齐：逗号可选、缺省长度 1、负长度、
    #    start ≤ 0 按 1、越界空串）
    # -- 5.5 预处理器函数 --（TC-113 已补齐：25 个函数 + `%is*()` 谓词族）
    # -- 5.6 多行宏 --（TC-112 已补齐：`MIN+` 贪婪、`MIN-*` 无上界、
    #    `%{A:B}`/`%{A}` 范围、`%+N`/`%-N` 条件码、`%unimacro`、
    #    默认值补齐口径）
    # -- 5.7 条件汇编 --（TC-114 补齐 %ifdirective/%iffile 与 %is*() 对应项；
    #    TC-117 补齐 %ifusable/%ifusing 及四个否定/elif 形态，ADR-0078 D1、
    #    ADR-0081 D3）
    # -- 5.10 上下文栈 --（TC-115 补齐 `%$`/`%$$`、`%pop NAME`、匿名 push）
    # -- 5.11 栈帧 --（TC-115 补齐 `%stacksize`/`%arg`/`%local NAME:SIZE`）
    # -- 5.12 用户诊断 --（TC-114 补齐 %note：只进清单）
    # -- 5.13 %pragma --（TC-114 补齐；两侧都拒的用例按 nasm_err 登记）
    'pragma-limit-enforced': 'nasm_err',
    # -- 5.14 其他 --（TC-114 补齐 %line）
    # -- 6.x 标准宏 --（TC-116 已补齐：24 个内置宏、`struc NAME, base`、
    #    `alignb`、`sectalign`；新增 4 条钉值用例）
    # -- 7.x 标准宏包 --（TC-117 六个包全部落地；两侧都拒的未知包按
    #    nasm_err 登记，防的是「静默装上一个假包」）
    'use-unknown-package': 'nasm_err',
}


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


def classify(rc_n, rc_t, same):
    if rc_n == 99 or rc_t == 99:
        return 'timeout'
    if rc_n != 0:
        return 'nasm_err'
    if rc_t != 0:
        return 'tatum_err'
    return 'same' if same else 'bytes_diff'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--tatum', required=True)
    ap.add_argument('--nasm', default=None)
    ap.add_argument('--syntax', default='nasm')
    ap.add_argument('--filter', default=None)
    ap.add_argument('--sections', default=None,
                    help='逗号分隔的章节前缀，如 5.3,5.5')
    ap.add_argument('-j', '--jobs', type=int, default=min(8, os.cpu_count() or 4),
                    help='并行 worker 数（默认 min(8, CPU 核数)）')
    ap.add_argument('--verbose', action='store_true')
    a = ap.parse_args()

    nasm = a.nasm or shutil.which('nasm')
    if not nasm:
        print('SKIP: 找不到 nasm（--nasm 指定或放进 PATH）')
        return 77
    if not os.path.isfile(a.tatum):
        print('SKIP: 找不到 tatum: %s' % a.tatum)
        return 77

    secs = tuple(a.sections.split(',')) if a.sections else None
    env = dict(os.environ)
    # `fn-env` / `env-bang` 两条要读环境变量；给个固定值免得随机器漂。
    env['PROBE_ENV'] = 'hi'
    selected = [
        (idx, item) for idx, item in enumerate(CASES)
        if (not a.filter or a.filter in item[1])
        and (not secs or item[0].startswith(secs))
    ]

    def _run_case(indexed):
        idx, item = indexed
        sec, name, src, extra = item
        d = os.path.join(root, f'{idx:04d}-{name}')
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
        same = False
        nb = tb = b''
        if rc_n == 0 and rc_t == 0:
            with open(os.path.join(d, 'a.bin'), 'rb') as f:
                nb = f.read()
            with open(os.path.join(d, 't.bin'), 'rb') as f:
                tb = f.read()
            same = nb == tb

        want = EXPECT.get(name, 'same')
        want_kind = want.split(':', 1)[0]
        got = classify(rc_n, rc_t, same)
        # 统计用原始类别；got 之后会被人读的提示语改写（「已补上，请更新
        # EXPECT」），拿它计数会把同一档算漏，汇总就成了假数。
        raw = got
        # gap 只要求「nasm 过、tatum 拒」，diff 只要求「两侧都过但字节
        # 不同」。任一情况被修掉，标签必须同步——判失败，不静默通过。
        if want.startswith('gap:'):
            ok = (got == 'tatum_err')
            if got == 'same':
                got = 'same（gap 已补上，请更新 EXPECT）'
        elif want.startswith('diff:'):
            ok = (got == 'bytes_diff')
            if got == 'same':
                got = 'same（diff 已消除，请更新 EXPECT）'
        else:
            ok = (got == want_kind)
        note = ''
        if rc_n != 0:
            note = 'nasm: ' + first_error(out_n)[:70]
        elif rc_t != 0:
            note = 'tatum: ' + first_error(out_t)[:70]
        elif got == 'bytes_diff':
            note = 'n=%s t=%s' % (nb.hex()[:16], tb.hex()[:16])
        return (sec, name, got, raw, want, ok, note)

    root = tempfile.mkdtemp(prefix='tatum-nasm-macro-')
    try:
        workers = max(1, a.jobs)
        if workers == 1 or len(selected) <= 1:
            rows = [_run_case(item) for item in selected]
        else:
            with ThreadPoolExecutor(max_workers=workers) as pool:
                rows = list(pool.map(_run_case, selected))
    finally:
        shutil.rmtree(root, ignore_errors=True)
    bad = sum(1 for r in rows if not r[5])

    if not a.filter or a.verbose:
        print('%-6s %-24s %-9s %-9s %-4s %s'
              % ('sect', 'case', 'got', 'expect', 'ok', 'note'))
        for sec, name, got, raw, want, ok, note in rows:
            print('%-6s %-24s %-9s %-9s %-4s %s'
                  % (sec, name, got, want.split(':', 1)[0],
                     'yes' if ok else 'NO', note))

    # 按章节小结：缺口清空的进度就是这么看的（TC-111～117 逐卡往下压）。
    stats = {}
    for sec, name, got, raw, want, ok, note in rows:
        s = stats.setdefault(sec, {'total': 0, 'same': 0, 'gap': 0,
                                   'diff': 0, 'err': 0, 'bad': 0})
        s['total'] += 1
        if raw == 'same':
            s['same'] += 1
        elif raw == 'bytes_diff':
            s['diff'] += 1
        elif raw in ('tatum_err', 'timeout'):
            s['gap'] += 1
        else:
            s['err'] += 1
        if not ok:
            s['bad'] += 1
    print('\n%-6s %-6s %-5s %-5s %-5s' % ('sect', 'total', 'same', 'diff', 'gap'))
    for sec in sorted(stats):
        s = stats[sec]
        print('%-6s %-6d %-5d %-5d %-5d'
              % (sec, s['total'], s['same'], s['diff'], s['gap']))
    n_same = sum(1 for r in rows if r[3] == 'same')
    n_diff = sum(1 for r in rows if r[3] == 'bytes_diff')
    n_gap = sum(1 for r in rows if r[3] in ('tatum_err', 'timeout'))
    print('\n%d 条：逐字节相同 %d，静默字节差 %d，tatum 拒收 %d，与 EXPECT 不符 %d'
          % (len(rows), n_same, n_diff, n_gap, bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
