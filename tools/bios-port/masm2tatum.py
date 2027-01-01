# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

# -*- coding: utf-8 -*-
"""把 IBM 5150 BIOS 的 MASM 源码翻译成 tatum 可编译的 .asm。

用法（在 tatum 仓库根目录）：
    python tools/bios-port/masm2tatum.py [--tatum <tatum.exe>]

输入：`temp/bios/PCBIOS.ASM`（IBM 5150 BIOS 04/24/81 的 MASM 源码，
      外部材料，不入库，需自备，见 tools/bios-port/README.md）
产物：`temp/bios/tatum/pcbios.asm`
编译：tatum --no-config --syntax tatum -f bin -o pcbios.bin pcbios.asm

地址模型
--------
原文件 7 个段，只有 CODE 与 VECTOR 产生 ROM 字节：

    ABS0      AT 0000H   RAM，IVT
    STACK     AT 0030H   RAM，初始化用栈
    DATA      AT 0040H   RAM，BIOS 数据区
    XXDATA    AT 0050H   RAM
    VIDEO_RAM AT 0B800H  显存
    CODE      AT 0F000H  ROM：段内 0 起 56K 填充 + 版权串 + 代码 + 表
    VECTOR    AT 0FFFFH  ROM 末尾复位向量

所以取 `org 0xE000`：符号值 = 段内偏移 = `F000:xxxx` 里的 xxxx，
bin 输出就是物理 FE000-FFFFF 这 8KB。其余段不产生字节，字段引用折成
绝对偏移（DS 段内写 `[0x42]`，ES=0 段写 `es:[0x8]`）。

与 MASM 的语法差异（本脚本负责改写）
------------------------------------
    OFFSET X        → X                   tatum 里裸符号就是地址
    X[REG]          → [X+REG]             tatum 不认 MASM 的 `sym[reg]`
    SHORT / PTR     → 去掉 / byte|word    分支自动松弛，宽度前缀无 ptr
    DUP(n)          → resb/resw/resd      count 必须是常量（正好都是）
    DUP 带初值       → 展开成重复操作数    tatum 没有 DUP
    EQU（数值）      → 数值内联             省掉一层编译期文本替换
    EQU $-X         → `名字_END - X`       在该行插一个 `名字_END:` 锚点
    字段名           → word [0x42]         裸符号在 tatum 里是立即数而非内存
    ES:字段          → word es:[0x8]       段超越写在方括号外
    'text' (db)     → "text"              tatum 单引号只收一个字符
    XLAT CS:表       → cs xlatb             段前缀词，与原始 ROM 的 2E D7 一致
    ！PROC FAR 内 RET → retf               MASM 按过程属性选 CA/C3，tatum 没有过程概念
    JMP RESET(VECTOR)→ db 0xEA + dw ...    VECTOR 段的远跳要显式给段值

`XLAT CS:表` 为什么直译成 `cs xlatb`：MASM 的写法是「段超越 + 可选的表操作
数」，`XLAT` 本身不带操作数，段前缀作用在隐含的 BX 上（原始 ROM 编出
`2E D7`）。这类指令的内存操作数由指令隐含，没有方括号可挂 `es:[...]`，所以
tatum 提供了与 `rep`/`lock` 同层的**段前缀词**（ADR-0013 / FR-73），
`cs xlatb` 编 `2E D7`，与 NASM 的同一写法逐字节一致。

注意 `cs: xlatb`（带冒号）**不是任何一家的写法**：NASM 报
`instruction expected, found ':'`，tatum 会把它当标签定义而静默编出 `D7`
（BUG-018 的问题 (a)，仍未修）。段前缀词不带冒号（BUG-018 追记）。
"""

import io
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
# BIOS 源码目录：默认 <repo>/temp/bios，可用环境变量 TATUM_BIOS_DIR 覆盖
BIOS_DIR = os.environ.get('TATUM_BIOS_DIR') or os.path.normpath(
    os.path.join(ROOT, 'temp', 'bios'))
SRC = os.path.join(BIOS_DIR, 'PCBIOS.ASM')
OUT_DIR = os.path.join(BIOS_DIR, 'tatum')
OUT = os.path.join(OUT_DIR, 'pcbios.asm')

SEG_BASE = {
    'ABS0': 0x0000,
    'STACK': 0x0030,
    'DATA': 0x0040,
    'XXDATA': 0x0050,
    'VIDEO_RAM': 0xB800,
    'CODE': 0xF000,
    'VECTOR': 0xFFFF,
}

ROM_ORG = 0xE000        # 符号值 = 段内偏移（= F000:xxxx 的 xxxx），输出从段内 0xE000 起
VECTOR_REL = 0xFFF0 - ROM_ORG   # 复位向量在输出文件里的偏移
ROM_SIZE = 0x2000
FINAL_BIN = os.path.join(OUT_DIR, 'pcbios.bin')
FINAL_LST = os.path.join(OUT_DIR, 'pcbios.lst')
TATUM_EXE = ''          # 由 main() 从 --tatum 写入


def fill_ff(n):
    """生成 n 字节 0xFF 填充。tatum 的 `resb` 在 bin 输出里出 0x00，
    而原始 ROM 的未用区是 0xFF —— 差别会被 ROM 逐字节对拍抓出来。"""
    lines = []
    while n > 0:
        take = min(n, 16)
        lines.append('    db %s' % ', '.join(['0xff'] * take))
        n -= take
    return lines


def write_tasm(lines):
    io.open(OUT, 'w', encoding='utf-8', newline='\n').write('\n'.join(lines) + '\n')


def assemble(src, out_bin):
    """用 tatum 汇编 .asm，并同时刷新清单（`-l`）。

    清单是 `verify_rom.py` 判定数据区的唯一依据：它给出哪些区间是
    `db`/`dw`/`resb`，从而把「数据被当指令解码」的假差异排除掉。
    清单与二进制必须同批产出——留下上一轮的清单会让数据区落在错误的
    地址上，把两段数据误判成代码差异（本轮就踩了一次）。
    """
    r = subprocess.run(
        [TATUM_EXE, '--no-config', '--syntax', 'tatum', '-f', 'bin',
         '-l', FINAL_LST, '-o', out_bin, src],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if r.returncode != 0:
        sys.stderr.write(r.stdout.decode('utf-8', 'replace'))
        sys.stderr.write(r.stderr.decode('utf-8', 'replace'))
        raise SystemExit('汇编失败：%s' % src)


# ---------------------------------------------------------------- 词法

def strip_comment(s):
    out, quote = [], None
    for ch in s:
        if quote:
            out.append(ch)
            if ch == quote:
                quote = None
            continue
        if ch in "'\"":
            quote = ch
            out.append(ch)
            continue
        if ch == ';':
            break
        out.append(ch)
    return ''.join(out)


def upper_outside_quotes(s):
    out, quote = [], None
    for ch in s:
        if quote:
            out.append(ch)
            if ch == quote:
                quote = None
            continue
        if ch in "'\"":
            quote = ch
            out.append(ch)
            continue
        out.append(ch.upper())
    return ''.join(out)


TOKEN_RE = re.compile(r"""
    \s*(?:
        (?P<hex>0[xX][0-9A-Fa-f]+)(?![0-9A-Za-z_])
      | (?P<num>(?:[0-9][0-9A-Fa-f]*[HhBbQqOoDd]?))(?![0-9A-Za-z_])
      | (?P<chr>'(?:\\.|[^'])')
      | (?P<id>[A-Za-z_][A-Za-z0-9_]*)
      | (?P<op>[-+*/()&|^~])
      | (?P<dollar>\$)
    )""", re.X)


class ExprError(Exception):
    pass


def parse_number(tok):
    body, suffix = tok[:-1], tok[-1].upper()
    if suffix.isdigit():
        return int(tok, 10)
    if suffix == 'H':
        return int(body, 16)
    if suffix == 'B':
        return int(body, 2)
    if suffix in ('Q', 'O'):
        return int(body, 8)
    if suffix == 'D':
        return int(body, 10)
    raise ExprError('bad number %r' % tok)


class Evaluator(object):
    """MASM 常量表达式：十六/八/二/十进制后缀、NOT/LOW/HIGH、四则与位运算。"""

    def __init__(self, syms=None):
        self.syms = syms or {}
        self.toks = []
        self.i = 0

    def eval(self, text):
        self.toks = []
        s = text.strip()
        pos = 0
        while pos < len(s):
            m = TOKEN_RE.match(s, pos)
            if not m:
                raise ExprError('cannot tokenize %r at %d' % (s, pos))
            pos = m.end()
            self.toks.append((m.lastgroup, m.group(m.lastgroup)))
        self.i = 0
        val = self._or()
        if self.i != len(self.toks):
            raise ExprError('trailing tokens in %r' % text)
        return val

    def _peek(self):
        return self.toks[self.i] if self.i < len(self.toks) else (None, None)

    def _bin(self, sub, ops):
        val = sub()
        while True:
            kind, txt = self._peek()
            if kind == 'op' and txt in ops:
                self.i += 1
                val = ops[txt](val, sub())
            else:
                return val

    def _or(self):
        return self._bin(self._xor, {'|': lambda a, b: a | b})

    def _xor(self):
        return self._bin(self._and, {'^': lambda a, b: a ^ b})

    def _and(self):
        return self._bin(self._add, {'&': lambda a, b: a & b})

    def _add(self):
        return self._bin(self._mul, {'+': lambda a, b: a + b,
                                     '-': lambda a, b: a - b})

    def _mul(self):
        def div(a, b):
            if b == 0:
                raise ExprError('division by zero')
            return a // b
        return self._bin(self._factor, {'*': lambda a, b: a * b, '/': div})

    def _factor(self):
        kind, txt = self._peek()
        if kind is None:
            raise ExprError('unexpected end of expression')
        self.i += 1
        if kind == 'hex':
            return int(txt, 16)
        if kind == 'num':
            return parse_number(txt)
        if kind == 'chr':
            body = txt[1:-1]
            return ord(body[1]) if body.startswith('\\') else ord(body[0])
        if kind == 'dollar':
            raise ExprError('$ is not a constant here')
        if kind == 'id':
            name = txt.upper()
            if name == 'NOT':
                return ~self._factor()
            if name == 'LOW':
                return self._factor() & 0xFF
            if name == 'HIGH':
                return (self._factor() >> 8) & 0xFF
            if name not in self.syms:
                raise ExprError('unknown symbol %r' % txt)
            v = self.syms[name]
            if not isinstance(v, int):
                raise ExprError('symbol %r is not numeric' % txt)
            return v
        if kind == 'op' and txt == '(':
            val = self._or()
            k2, t2 = self._peek()
            if k2 != 'op' or t2 != ')':
                raise ExprError('missing )')
            self.i += 1
            return val
        if kind == 'op' and txt == '~':
            return ~self._factor()
        if kind == 'op' and txt in '+-':
            v = self._factor()
            return -v if txt == '-' else v
        raise ExprError('unexpected token %r' % txt)


def split_top_commas(s):
    parts, cur, depth, quote = [], [], 0, None
    for ch in s:
        if quote:
            cur.append(ch)
            if ch == quote:
                quote = None
            continue
        if ch in "'\"":
            quote = ch
            cur.append(ch)
            continue
        if ch in '([':
            depth += 1
        elif ch in ')]':
            depth -= 1
        if ch == ',' and depth == 0:
            parts.append(''.join(cur))
            cur = []
            continue
        cur.append(ch)
    if cur:
        parts.append(''.join(cur))
    return [p.strip() for p in parts if p.strip() != '']


DUP_RE = re.compile(r'^(.*?)\s+DUP\s*\((.*)\)\s*$', re.I)


def str_bytes(text):
    body = text[1:-1]
    out = bytearray()
    i = 0
    while i < len(body):
        ch = body[i]
        if ch == '\\' and i + 1 < len(body):
            out.append(ord(body[i + 1]))
            i += 2
        else:
            out.append(ord(ch) & 0xFF)
            i += 1
    return bytes(out)


def quote_bytes(raw):
    """字节序列 → tatum 双引号字符串（可打印原样，其余 \\xNN）。"""
    out = []
    for b in raw:
        if b == 0x22:
            out.append('\\x22')
        elif 32 <= b < 127:
            out.append(chr(b))
        else:
            out.append('\\x%02X' % b)
    return '"%s"' % ''.join(out)


class Line(object):
    __slots__ = ('no', 'text', 'label', 'mnem', 'ops')

    def __init__(self, no, text):
        self.no = no
        self.text = text
        self.label = None
        self.mnem = None
        self.ops = []


def load_lines(src):
    lines = []
    for idx, raw in enumerate(src, 1):
        t = strip_comment(raw).strip()
        t = upper_outside_quotes(t)
        ln = Line(idx, t)
        if not t:
            lines.append(ln)
            continue
        m = re.match(r'^([A-Z_][A-Z0-9_]*)\s+SEGMENT\b(.*)$', t)
        if m:
            ln.mnem, ln.label = 'SEGMENT', m.group(1)
            lines.append(ln)
            continue
        m = re.match(r'^([A-Z_][A-Z0-9_]*)\s+ENDS$', t)
        if m:
            ln.mnem, ln.label = 'ENDS', m.group(1)
            lines.append(ln)
            continue
        m = re.match(r'^([A-Z_][A-Z0-9_]*)\s*:\s*(.*)$', t)
        if m:
            ln.label = m.group(1)
            t = m.group(2).strip()
            ln.text = t
            if not t:
                lines.append(ln)
                continue
        m = re.match(r'^([A-Z_][A-Z0-9_]*)\s+(PROC|ENDP|LABEL|EQU|DB|DW|DD)\b\s*(.*)$', t)
        if m and ln.label is None:
            ln.label = m.group(1)
            ln.mnem = m.group(2)
            rest = m.group(3).strip()
            if ln.mnem in ('DB', 'DW', 'DD'):
                ln.ops = split_top_commas(rest)
            elif ln.mnem == 'LABEL':
                ln.ops = rest.split()
            else:
                ln.ops = [rest] if rest else []
            lines.append(ln)
            continue
        if ln.mnem is None and t:
            head = t.split(None, 1)
            ln.mnem = head[0]
            ln.ops = split_top_commas(head[1]) if len(head) > 1 else []
        lines.append(ln)
    return lines


BRANCH = frozenset((
    'jmp', 'call', 'loop', 'loope', 'loopne', 'loopz', 'loopnz', 'jcxz',
    'jz', 'jnz', 'je', 'jne', 'ja', 'jae', 'jb', 'jbe', 'jc', 'jnc',
    'jg', 'jge', 'jl', 'jle', 'jo', 'jno', 'jp', 'jnp', 'js', 'jns'))

MEM_ONLY_RE = re.compile(r'^(\[[^\]]*\]|(?:es|cs|ds|ss):\[[^\]]*\])$', re.I)
MEM_WIDTH_RE = re.compile(r'^(byte|word|dword)\s+(\[[^\]]*\]|(?:es|cs|ds|ss):\[[^\]]*\])$', re.I)
REG_ONLY_RE = re.compile(
    r'^(al|ah|bl|bh|cl|ch|dl|dh|ax|bx|cx|dx|si|di|bp|sp|es|cs|ss|ds)$', re.I)

WIDTH_OF = {'DB': 1, 'DW': 2, 'DD': 4}


def item_size(text, width, ev):
    """一个 DB/DW/DD 操作数占多少字节。"""
    text = text.strip()
    m = DUP_RE.match(text)
    if m:
        return ev.eval(m.group(1)) * item_size(m.group(2).strip(), width, ev)
    if text == '?':
        return width
    if text.startswith("'"):
        n = len(str_bytes(text))
        return max(width, ((n + width - 1) // width) * width)
    return width


def main():
    global TATUM_EXE
    argv = sys.argv[1:]
    tatum_exe = argv[argv.index('--tatum') + 1] if '--tatum' in argv else None
    TATUM_EXE = tatum_exe or ''

    src = io.open(SRC, encoding='utf-8', errors='replace').read().split('\n')
    lines = load_lines(src)

    # K0-K7（AVX-512 掩码寄存器）、R8-R15（x86-64 通用寄存器）、A16/A32 与
    # O16/O32（地址/操作数宽度前缀）在汇编器里都是保留记号，`jz K1` 会被当成
    # 跳到一个寄存器。给这类标签加尾字母。
    rename = {}
    for ln in lines:
        if ln.label and (re.match(r'^(K[0-7]|R([0-9]|1[0-9])|[AO](16|32|64))$', ln.label)):
            rename[ln.label] = ln.label + 'X'
    if rename:
        pat = re.compile(r'\b(%s)\b' % '|'.join(rename))
        for ln in lines:
            if ln.label in rename:
                ln.label = rename[ln.label]
            ln.ops = [pat.sub(lambda m: rename[m.group(1)], o) for o in ln.ops]
        sys.stderr.write('重命名保留名标签 %d 个：%s\n'
                         % (len(rename), ', '.join(sorted(rename))))

    # ---------------- 第一趟：RAM 段字段偏移、EQU 常量、$ 锚点
    syms = {}       # 名 -> int（常量）| ('field', 偏移, 宽度) | ('label', 名) | ('diff', 锚点名, 基名)
    equ_pending = []
    anchors = {}        # 行号 -> 锚点名（`EQU $-X` 用）
    ev = Evaluator()

    cur_seg = None
    off = {}
    for ln in lines:
        if ln.mnem == 'SEGMENT':
            cur_seg = ln.label
            off[cur_seg] = 0
            continue
        if ln.mnem == 'ENDS':
            cur_seg = None
            continue
        if cur_seg is None:
            if ln.mnem == 'EQU':
                equ_pending.append((ln.label, ' '.join(ln.ops)))
            continue
        if ln.mnem == 'EQU':
            expr = ' '.join(ln.ops)
            m = re.match(r'^\$\s*-\s*([A-Z_][A-Z0-9_]*)$', expr.replace(' ', ''))
            if m:
                anchor = '%s_END' % ln.label
                anchors[ln.no] = anchor
                syms[ln.label] = ('diff', anchor, m.group(1))
            else:
                equ_pending.append((ln.label, expr))
            continue
        if ln.mnem == 'ORG':
            off[cur_seg] = ev.eval(' '.join(ln.ops))
            continue
        if ln.mnem == 'LABEL':
            if cur_seg in ('CODE', 'VECTOR'):
                syms[ln.label] = ('label', ln.label)
            else:
                if ln.ops and ln.ops[0].startswith('FAR'):
                    syms[ln.label] = ('far', SEG_BASE[cur_seg], off[cur_seg])
                else:
                    w = 4 if ln.ops and ln.ops[0].startswith('DWORD') else (
                        2 if ln.ops and ln.ops[0].startswith('WORD') else 1)
                    syms[ln.label] = ('field', off[cur_seg], w)
            continue
        if ln.mnem == 'PROC':
            if cur_seg in ('CODE', 'VECTOR'):
                syms[ln.label] = ('label', ln.label)
            continue
        if ln.mnem == 'ENDP':
            continue
        if ln.mnem in WIDTH_OF:
            width = WIDTH_OF[ln.mnem]
            if ln.label and cur_seg not in ('CODE', 'VECTOR'):
                syms[ln.label] = ('field', off[cur_seg], width)
            size = 0
            for item in ln.ops:
                try:
                    size += item_size(item, width, ev)
                except ExprError:
                    size += width
            off[cur_seg] += size
            continue

    for _ in range(6):
        progress = False
        ev2 = Evaluator(dict((k, v) for k, v in syms.items() if isinstance(v, int)))
        for name, expr in equ_pending:
            if name in syms:
                continue
            try:
                syms[name] = ev2.eval(expr)
                progress = True
            except ExprError:
                pass
        if not progress:
            break
    missing = [n for n, _ in equ_pending if n not in syms]
    if missing:
        sys.stderr.write('未解析的 EQU: %s\n' % ', '.join(sorted(set(missing))))
    # 段名当数值用（`DW CODE` 之类），段的基址就是它的段值
    for name, base in SEG_BASE.items():
        syms.setdefault(name, base)

    # ---------------- 操作数改写
    seg_alt = '|'.join(sorted(SEG_BASE, key=len, reverse=True))
    sym_alt = '|'.join(re.escape(n) for n in sorted(syms, key=len, reverse=True))
    name_re = re.compile(r'\b(%s)\b' % sym_alt)
    seg_re = re.compile(r'\b(%s)\b' % seg_alt)
    num_re = re.compile(r'\b([0-9][0-9A-Fa-f]*)([HhBbQqOoDd])\b')

    def norm_numbers(s):
        def sub(m):
            try:
                return '0x%X' % parse_number(m.group(1) + m.group(2))
            except Exception:
                return m.group(0)
        return num_re.sub(sub, s)

    width_hint = {'w': None}

    def rewrite_ops(text):
        width_hint['w'] = None
        s = norm_numbers(text.strip())
        # OFFSET：取地址而不是内容。先用哨兵圈住（纯序号占位，避免被符号
        # 替换命中），符号替换完再还原成「标签名」或「数值」。
        marks = {}

        def _off(m):
            k = len(marks)
            marks[k] = m.group(1)
            return '\x01%d\x01' % k
        s = re.sub(r'\bOFFSET\s+([A-Z_][A-Z0-9_]*)', _off, s)
        s = re.sub(r'\bSHORT\s+', '', s)
        s = re.sub(r'\bNEAR\s+PTR\s+', '', s)
        s = re.sub(r'\bFAR\s+PTR\s+', 'far ', s)
        s = re.sub(r'\b(BYTE|WORD|DWORD|QWORD)\s+PTR\s+',
                   lambda m: m.group(1).lower() + ' ', s)

        def _sym_index(m):
            if m.group(1).lower() in ('byte', 'word', 'dword', 'qword', 'far', 'ptr'):
                return m.group(0)
            return '[%s+%s]' % (m.group(1), m.group(2))
        s = re.sub(r'([A-Z_][A-Z0-9_]*)\s*\[([^\]]+)\]', _sym_index, s)

        def _segname(m):
            return '0x%X' % SEG_BASE[m.group(1)]
        # 段名当立即数（MOV AX,DATA）——只在没有段超越冒号时替换
        s = seg_re.sub(_segname, s)

        def _name(m):
            v = syms[m.group(1)]
            head = m.string[:m.start()]
            if isinstance(v, int):
                return ('0x%X' % v) if v >= 0 else str(v)
            if v[0] == 'label':
                # 方括号内的标签必须保持原值：符号值就是段内偏移（orig 0xE000
                # 让 F000:E876 的标签取 0xE876），减掉段基址会把地址算错
                # 0xE000。曾经因为 tatum 拒收 >0x7FFF 的 disp16 而在这里减，
                # 属 BUG-016 的绕法，缺陷修掉后已删除（TC-011）。
                return v[1]
            if v[0] == 'diff':
                return '%s - %s' % (v[1], v[2])
            if v[0] == 'far':
                return '0x%X:0x%X' % (v[1], v[2])
            off_v, w = v[1], v[2]
            width = {1: 'byte', 2: 'word', 4: 'dword'}[w]
            width_hint['w'] = width
            if head.count('[') > head.count(']'):
                return '0x%X' % off_v
            if re.search(r'(es|cs|ds|ss)\s*:\s*$', head, re.I):
                # 段超越后面紧跟字段：宽度留给段超越规则提到前面去
                return '%s 0x%X' % (width, off_v)
            if head.rstrip().endswith(('byte', 'word', 'dword', 'far')):
                return '[0x%X]' % off_v
            return '%s [0x%X]' % (width, off_v)
        s = name_re.sub(_name, s)

        def _sent(m):
            v = syms.get(marks[int(m.group(1))])
            if v is None:
                return marks[int(m.group(1))]
            if isinstance(v, int):
                return ('0x%X' % v) if v >= 0 else str(v)
            if v[0] == 'field':
                return '0x%X' % v[1]
            if v[0] == 'far':
                return '0x%X' % v[2]
            if v[0] == 'label' and m.string[:m.start()].count('[') > \
                    m.string[:m.start()].count(']'):
                # 同 _name：方括号内的标签不加不减，见 BUG-016 / TC-011
                return v[1]
            return v[1]
        s = re.sub(r'\x01(\d+)\x01', _sent, s)
        # `word [0x10]+1` → `word [0x10+1]`（MASM 的 字段+1 落在方括号外）
        s = re.sub(r'\[([^\[\]]+)\]\s*([-+]\s*[0-9A-Za-z_]+)',
                   lambda mm: '[%s%s]' % (mm.group(1), mm.group(2).replace(' ', '')), s)

        # `ES:xxx` → `es:[...]`；宽度前缀要提到段超越前面
        m = re.match(r'^(ES|CS|DS|SS)\s*:\s*(.+)$', s)
        if m:
            seg, body = m.group(1).lower(), m.group(2).strip()
            width = ''
            mw = re.match(r'^(byte|word|dword)\s+(.*)$', body)
            if mw:
                width, body = mw.group(1) + ' ', mw.group(2).strip()
            if not (body.startswith('[') and body.endswith(']')):
                body = '[%s]' % body
            s = '%s%s:%s' % (width, seg, body)
        # MASM 的 `NOT x` 是位取反，tatum 没有这个运算符：整串能算就折成常量
        try:
            v = ev.eval(s)
            return ('0x%X' % v) if v >= 0 else str(v)
        except ExprError:
            return s

    # ---------------- 手改写：源码里硬编码的 ROM 绝对偏移
    # 原文件用 `0FF13H`、`0E4B7H` 这种「烧录后的真实地址」直接寻址自己的表，
    # 换个布局就全错。改成符号引用，注释里本来也写明了对应的是哪张表。
    PATCH = {
        700: ('0FF13H', 'mov si, VECTOR_TABLE+32'),   # OFFSET VECTOR_TABLE+32
        966: ('0E4B7H', 'mov bx, ASCII_TBL'),         # OFFSET ASCII_TBL（XLAT 表）
        1041: ('0FEF3H', 'mov si, VECTOR_TABLE'),     # OFFSET VECTOR_TABLE
        4355: ('0FA6EH', 'mov si, CRT_CHAR_GEN'),     # OFFSET CRT_CHAR_GEN
        4498: ('0FA6EH', 'mov di, CRT_CHAR_GEN'),
    }
    raw = dict((ln.no, ln.text) for ln in lines)
    for no, (needle, _) in sorted(PATCH.items()):
        if needle.replace(' ', '') not in raw.get(no, '').replace(' ', ''):
            sys.stderr.write('  PATCH 行号漂移：%d 上找不到 %r（实际 %r）\n'
                             % (no, needle, raw.get(no, '')))

    # ---------------- 第二趟：发射（这里才能拿到全部常量）
    ev = Evaluator(dict((k, v) for k, v in syms.items() if isinstance(v, int)))
    code_out = []
    vector_out = []
    vector_bytes = 0
    cur_seg = None
    pos = {}
    proc_far = []          # 过程栈：True = PROC FAR（决定裸 RET 编 retf 还是 ret）
    for ln in lines:
        if ln.mnem == 'SEGMENT':
            cur_seg = ln.label
            pos[cur_seg] = 0
            continue
        if ln.mnem == 'ENDS':
            cur_seg = None
            continue
        if cur_seg not in ('CODE', 'VECTOR'):
            continue
        target = code_out if cur_seg == 'CODE' else vector_out

        if ln.no in anchors:
            target.append('%s:' % anchors[ln.no])

        if ln.mnem == 'ENDP':
            if proc_far:
                proc_far.pop()
            continue
        if ln.mnem in ('EQU', 'ORG', 'ASSUME', 'END',
                       'PAGE', 'TITLE', 'NAME'):
            continue
        if ln.mnem == 'PROC':
            proc_far.append(any('FAR' in o.upper() for o in ln.ops))
            target.append('%s:' % ln.label)
            continue
        if ln.mnem == 'LABEL':
            target.append('%s:' % ln.label)
            continue
        if ln.mnem in WIDTH_OF:
            width = WIDTH_OF[ln.mnem]
            emitted = []
            for item in ln.ops:
                emitted.extend(emit_item(item, width, ev, ln.mnem))
            # 段首的 `DB 57344 DUP(?)`（FILL LOWEST 56K）在物理 ROM 里不存在，
            # org 已经把它补偿掉了，这里必须丢掉，否则整段前移 56K。
            if (cur_seg == 'CODE' and not code_out and not ln.label
                    and emitted and all(e.startswith('res') for e in emitted)):
                continue
            text = ', '.join(emitted)
            stmt = emitted[0] if emitted and emitted[0].startswith('res') \
                else '%s %s' % (ln.mnem.lower(), text)
            if ln.label:
                target.append('%s: %s' % (ln.label, stmt))
            else:
                target.append('    %s' % stmt)
            if cur_seg == 'VECTOR':
                for item in ln.ops:
                    try:
                        vector_bytes += item_size(item, width, ev)
                    except ExprError:
                        vector_bytes += width
            continue
        if not ln.mnem:
            if ln.label:
                target.append('%s:' % ln.label)
            continue

        mnem = ln.mnem.lower()
        if ln.no in PATCH:
            if ln.label:
                target.append('%s:' % ln.label)
            target.append('    ' + PATCH[ln.no][1])
            continue
        if cur_seg == 'VECTOR' and mnem == 'jmp':
            # VECTOR 段的 `JMP RESET` 是跨段远跳：显式给段值
            if ln.label:
                target.append('%s:' % ln.label)
            target.append('    db 0xEA')
            target.append('    dw %s' % rewrite_ops(ln.ops[0]))
            target.append('    dw 0x%X' % SEG_BASE['CODE'])
            vector_bytes += 5
            continue
        parts = []
        hint = None
        for o in ln.ops:
            parts.append(rewrite_ops(o))
            if width_hint['w']:
                hint = width_hint['w']
        # `MOV 字段[BX],常量`：MASM 由字段定宽，tatum 必须显式写
        if (len(parts) >= 2 and MEM_ONLY_RE.match(parts[0])
                and not REG_ONLY_RE.match(parts[-1].strip())):
            parts[0] = '%s %s' % (hint or 'word', parts[0])
        # `TEST 寄存器,内存`：8086 的 TEST 只有 r/m,r 与 r/m,imm 两种形式，
        # MASM 会自己换位（TEST 不写回，换位等价）。
        if (mnem == 'test' and len(parts) == 2
                and REG_ONLY_RE.match(parts[0])
                and MEM_WIDTH_RE.match(parts[1])):
            parts = [parts[1], parts[0]]
        # LDS/LES 的宽度由目标寄存器定，指针字段的 dword 前缀要摘掉
        if mnem in ('lds', 'les', 'lss') and len(parts) == 2:
            parts[1] = re.sub(r'^(dword|word|byte)\s+', '', parts[1])
        # `NOT 常量` 折出来的负立即数要按目标宽度截断（-129 & 0xFF = 0x7F）
        if len(parts) == 2 and re.match(r'^-\d+$', parts[-1]):
            small = (parts[0].lower().startswith('byte')
                     or parts[0].lower() in ('al', 'ah', 'bl', 'bh',
                                             'cl', 'ch', 'dl', 'dh'))
            parts[-1] = '0x%X' % (int(parts[-1]) & (0xFF if small else 0xFFFF))
        ops = ', '.join(parts)
        # `PROC FAR` 里的裸 `RET n` 是**远返回**：MASM 按过程的 FAR/NEAR 属性
        # 选 CA / C3，源码看不出来。tatum 没有过程概念，不补就会把 `retf 2`
        # （CA 02 00）编成 `ret 2`（C2 02 00）——栈上少弹 CS，静默错。
        if mnem == 'ret' and proc_far and proc_far[-1]:
            mnem = 'retf'
        stmt = ('%s %s' % (mnem, ops)).strip()
        if mnem == 'xlat':
            # MASM 的 `XLAT CS:表`：段超越挂在可选表操作数上，表名不参与编码，
            # 只贡献段前缀（原始 ROM 的 2E D7 可证）。tatum 支持段前缀词
            # （ADR-0013 / FR-73），直译成 `cs xlatb` 即可，无需再改写成
            # `mov al, cs:[bx]`（那样每处多 1 字节）。
            stmt = 'cs xlatb' if 'cs:' in ops.lower() else 'xlatb'
        # MASM 的 `LODS 字段` 只借操作数定宽度，地址恒为 DS:SI
        elif mnem in ('lods', 'stos', 'scas', 'movs', 'cmps'):
            w = 'w' if any(p.lower().startswith('word') for p in parts) else 'b'
            stmt = mnem + w
        if ln.label:
            target.append('%s:' % ln.label)
        target.append('    ' + stmt)

    # ---------------- 拼装 + 复位向量定位
    if not os.path.isdir(OUT_DIR):
        os.makedirs(OUT_DIR)

    head = [
        '// 由 IBM PC BIOS 04/24/81 的 MASM 源码翻译而来（自动生成，勿手改）',
        '// 生成器：tatum/tools/bios-port/masm2tatum.py',
        '// 目标：tatum --syntax tatum -f bin；org 0 → 符号值 = F000:xxxx 的段内偏移',
        '// 映像：8KB ROM，物理 FE000-FFFFF，段内 0xFFF0 处是复位向量',
        'bits 16',
        'org 0x%X' % ROM_ORG,
        '',
    ]

    body = list(code_out)
    # 复位向量必须落在 ROM 偏移 0x1FF0；填多少字节取决于代码段的实际长度，
    # 而指令长度要两趟布局才知道 —— 所以先编一次拿长度，再写死填充常量。
    pad = None
    if TATUM_EXE:
        probe = os.path.join(OUT_DIR, '_probe.asm')
        io.open(probe, 'w', encoding='utf-8', newline='\n').write('\n'.join(head + body) + '\n')
        binp = os.path.join(OUT_DIR, '_probe.bin')
        try:
            assemble(probe, binp)
        except SystemExit:
            raise SystemExit('探针编译失败（先修语法）')
        pad = VECTOR_REL - os.path.getsize(binp)
        if pad < 0:
            raise SystemExit('代码段已超出 %d 字节，放不进复位向量之前' % VECTOR_REL)

    if pad is None:
        pad = 0
        sys.stderr.write('未指定 --tatum，复位向量定位按 0 填充（不保证落在 0xFFF0）\n')
    if pad:
        body.append('')
        body.append('// 定位复位向量到 ROM 偏移 0x%X' % VECTOR_REL)
        body.append('// 未用区域按原始 ROM 填 0xFF（PCBIOS.TXT：FFDA-FFEF 应为 FF）')
        body.extend(fill_ff(pad))
    body.extend(vector_out)
    tail = ROM_SIZE - (VECTOR_REL + vector_bytes)
    if tail == 3:
        # 原始 ROM 的 FFFD/FFFE 是 FF 填充，FFFF 是校验字节
        # （PCBIOS.TXT：... 30 34 2F 32 34 2F 38 31 FF FF EB）
        body.append('    db 0xff, 0xff')
        body.append('    db 0x00                     // ROM 校验字节，生成器回填')
    elif tail > 0:
        body.extend(fill_ff(tail))

    write_tasm(head + body)
    print('wrote %s' % OUT)
    print('  代码行 %d，复位向量 %d 字节，填充 %d，尾部 %d'
          % (len(code_out), vector_bytes, pad, max(0, tail)))

    # 校验字节要等整个映像定长才知道，所以先按占位编一遍、算出来再回填复编。
    # 5150 的 POST 会累加 8KB，和不为 0 就报 checksum error 并拒绝启动。
    if tatum_exe:
        assemble(OUT, FINAL_BIN)
        chk = (-sum(io.open(FINAL_BIN, 'rb').read())) & 0xFF
        text = io.open(OUT, encoding='utf-8', newline='').read()
        text = re.sub(r'db 0x00(\s+// ROM 校验字节)',
                      lambda m: 'db 0x%02X%s' % (chk, m.group(1)), text, count=1)
        write_tasm(text.rstrip('\n').split('\n'))
        assemble(OUT, FINAL_BIN)
        buf = io.open(FINAL_BIN, 'rb').read()
        print('  产物 %s：%d 字节，字节和 mod 256 = %d，校验字节 0x%02X'
              % (os.path.basename(FINAL_BIN), len(buf), sum(buf) % 256, chk))

    # tatum 的 lang 语法与 NASM 几乎重合（只差注释符号），同一份源码换成
    # `;` 注释就能交给 NASM 汇编 —— 用它交叉验证「字节是不是对的」，
    # 也用来量「8KB 装不装得下」（tatum 的短编码缺口会在这里显形）。
    if '--nasm' in argv:
        nasm_out = os.path.join(OUT_DIR, 'pcbios.nasm')
        conv = []
        for ln in (head + body):
            st = ln.lstrip()
            conv.append(ln[:len(ln) - len(st)] + ';' + st[2:] if st.startswith('//') else ln)
        io.open(nasm_out, 'w', encoding='utf-8', newline='\n').write('\n'.join(conv) + '\n')
        binp = os.path.join(OUT_DIR, 'pcbios.nasm.bin')
        r = subprocess.run(['nasm', '-f', 'bin', '-o', binp, nasm_out],
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        msg = r.stderr.decode('utf-8', 'replace').strip()
        if msg:
            print(msg)
        if os.path.exists(binp):
            print('  NASM 交叉汇编：%d 字节（8KB ROM 的代码区上限 %d）'
                  % (os.path.getsize(binp), VECTOR_REL))


def emit_item(item, width, ev, mnem):
    """DB/DW/DD 操作数 → tatum 文本列表（DUP 会展开成多条）。"""
    text = item.strip()
    m = DUP_RE.match(text)
    if m:
        count = ev.eval(m.group(1))
        inner = m.group(2).strip()
        if inner in ('?', ''):
            return ['%s %d' % (('resb', 'resw', 'resd')[width - 1], count)]
        one = emit_item(inner, width, ev, mnem)
        out = []
        for _ in range(count):
            out.extend(one)
        return out
    if text == '?':
        return ['0']
    if text.startswith("'"):
        raw = str_bytes(text)
        if width == 1:
            return [quote_bytes(raw)]
        val = 0
        for i, b in enumerate(raw[:width]):
            val |= b << (8 * i)
        return ['0x%X' % val]
    try:
        val = ev.eval(text)
    except ExprError:
        # 数据里的 `DW OFFSET 标签`：tatum 裸符号就是地址
        return [re.sub(r'\bOFFSET\s+', '', text)]
    return ['0x%X' % (val & 0xFFFFFFFF) if val >= 0 else str(val)]


if __name__ == '__main__':
    main()
