#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""8086 解码回读核对：用 iced-x86 把 tatum 产出的字节按 16 位反汇编，
确认「解码能还原源码写的写法」。

与 ``nasm_diff.py`` 的分工：
  * ``nasm_diff.py``  —— 与 NASM 3.02 比**字节**（对方可能错，见 BUG-015）
  * ``iced_check.py`` —— 用 iced-x86 解**自己的**字节（第三方解码器判责）

三条判据（对每条能汇编成功的用例）：
  1. 解码长度之和等于代码长度（没有残留字节、没有越界多解）；
  2. 解码出的指令条数为 1（含前缀的写法如 ``rep movsb`` 也算一条）；
  3. 助记符与源码一致（别名归一，``sal``/``shl``、``jz``/``je`` 等）；
  4. 源码里写出的寄存器名必须出现在解码结果里——这条能抓住
     「写 16 位、编 32 位」一类静默降级（BUG-012 就是靠它发现的）。

用法::

    python tests/compare_nasm/iced_check.py --tatum <path/to/tatum> [--verbose]

退出码：0 全部符合；1 有不符合；77 未安装 iced-x86（CTest 记为 SKIP）。
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from nasm_diff import CASES, HEADER  # noqa: E402  同一套用例，避免两处漂移

PREFIXES = {"lock", "rep", "repe", "repz", "repne", "repnz",
            "es", "cs", "ss", "ds"}
# 含数据定义伪指令的用例：产物里的数据字节会被 iced 当成指令解码，
# 「单条指令回读」判据不适用（字节一致性由 nasm_diff 覆盖）。
DATA_DIRECTIVE_RE = re.compile(r"\b(?:db|dw|dd|dq|dt|resb|resw|resd|resq)\b")
# 源码写法 -> iced 的 Mnemonic 文本
ALIAS = {
    "sal": "shl", "xlat": "xlat", "xlatb": "xlat",
    "retn": "ret", "loopz": "loope", "loopnz": "loopne",
    "repz": "repe", "repnz": "repne",
    "jc": "jb", "jnc": "jae",
    "jz": "je", "jnz": "jne",
    "jnae": "jb", "jnb": "jae", "jna": "jbe", "jnbe": "ja",
    "jnge": "jl", "jnl": "jge", "jnle": "jg", "jng": "jle",
    "jpe": "jp", "jpo": "jnp",
    "setz": "sete", "setnz": "setne",
    "retf": "ret", "wait": "fwait",
}
# 只核对通用寄存器：段寄存器常是默认段（`ss:[bp]`、`ds:[di]`），
# iced 的格式化会省略默认段前缀，拿它做判据会误报；段前缀由字节层
# （nasm_diff）与 Golden 覆盖。
#
# 例外：同编码的两种写法只能按字节区分，解码器一律给出其中一种。0x90
# 既是 NOP 也是 `xchg ax, ax`，iced 报 nop、也不再列出 ax——这一条只
# 核对「一条指令 + 长度 == 代码长度 + 助记符为该表列出的那个」。
EQUIV = {
    "xchg ax, ax": "nop",
}
REG_RE = re.compile(
    r"\b(al|ah|bl|bh|cl|ch|dl|dh|ax|bx|cx|dx|si|di|sp|bp)\b",
    re.IGNORECASE)
# iced 的格式化文本会带上前缀与远近修饰，取助记符前先剥掉。段前缀也在此列：
# `cs xlatb` 与 `xlatb` 的差别在字节层（2E D7 vs D7），由 nasm_diff 钉住。
DEC_PREFIXES = {"rep", "repe", "repne", "repz", "repnz", "lock",
                "es", "cs", "ss", "ds", "far", "near", "short"}


def split_source(line):
    """返回 (助记符, 操作数原文)。跳过 `lock`/`rep` 一类前缀。"""
    toks = line.split(None, 1)
    if not toks:
        return "", ""
    mn = toks[0].lower()
    rest = toks[1] if len(toks) > 1 else ""
    if mn in PREFIXES:
        return split_source(rest)
    return mn, rest


def norm_mn(mn):
    return ALIAS.get(mn, mn)


# 条件码取反表（键为 ALIAS 归一后的助记符）。用于识别「短跳 + jmp rel16」
# 这种长条件分支的展开形态：取反的条件跳过 jmp 才是语义等价。
INVERSE = {
    "je": "jne", "jne": "je",
    "jb": "jae", "jae": "jb",
    "jbe": "ja", "ja": "jbe",
    "jl": "jge", "jge": "jl",
    "jle": "jg", "jg": "jle",
    "js": "jns", "jns": "js",
    "jp": "jnp", "jnp": "jp",
    "jo": "jno", "jno": "jo",
}


def hex_operand(text):
    """把 `0x7C10` 与 iced 的 `7c10h` 统一成整数；无法解析时返回 None。"""
    t = text.strip().rstrip(",")
    try:
        if t.endswith(("h", "H")) and not t.startswith("0"):
            return int(t[:-1], 16)
        if t.lower().startswith("0x"):
            return int(t, 16)
    except ValueError:
        return None
    return None


def jcc_expanded_problem(texts, mn, ops):
    """核对「取反短跳 + jmp rel16」的长条件分支展开形态。

    返回 None 表示形态正确；否则返回问题描述（调用方据此报错）。
    TC-010：cpu 8086 没有 `0F 8x`，tatum 与 NASM 同样改发两条指令。
    """
    want = norm_mn(mn)
    inv = INVERSE.get(want)
    if not inv:
        return f"解出 {len(texts)} 条指令（期望 1 条）：{texts}"
    first = [w for w in texts[0].split() if w != "short"]
    second = texts[1].split()
    if not first or first[0] != inv:
        return (f"展开形态首条应为取反条件 {inv!r}，实得 {texts[0]!r}")
    if not second or second[0] != "jmp":
        return f"展开形态第二条应为 'jmp'，实得 {texts[1]!r}"
    if len(second) < 2:
        return f"展开形态的 jmp 缺少目标：{texts[1]!r}"
    got = hex_operand(second[1])
    want_target = hex_operand(ops)
    if got is None or want_target is None:
        return f"无法比较目标地址：源码 {ops!r} / 解码 {second[1]!r}"
    if got != want_target:
        return f"jmp 目标 {second[1]!r} != 源码目标 {ops!r}"
    return None


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--verbose", action="store_true")
    ap.add_argument("--jobs", type=int, default=8)
    args = ap.parse_args()

    try:
        import iced_x86
    except ImportError:
        print("SKIP: 未安装 iced-x86（pip install iced-x86）")
        return 77

    tmp = tempfile.mkdtemp(prefix="iced_check_")

    def one(item):
        idx, (cat, line) = item
        if DATA_DIRECTIVE_RE.search(line):
            # 含数据定义：产物字节 = 指令 + 数据，解码条数必然 > 1。
            return (cat, line, None, None, None, None)
        path = os.path.join(tmp, f"c{idx}.asm")
        out = os.path.join(tmp, f"c{idx}.bin")
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write(HEADER + line + "\n")
        if os.path.exists(out):
            os.remove(out)
        r = subprocess.run([args.tatum, "--no-config",
                            "-f", "bin", "-o", out, path],
                           capture_output=True, text=True)
        if r.returncode != 0 or not os.path.exists(out):
            return (cat, line, None, None, None, None)  # 已知缺口，跳过

        data = open(out, "rb").read()
        dec = iced_x86.Decoder(16, data)
        fmt = iced_x86.Formatter(iced_x86.FormatterSyntax.INTEL)
        texts, total = [], 0
        while dec.can_decode:
            insn = dec.decode()
            total += insn.len
            texts.append(fmt.format(insn).lower())
        mn, ops = split_source(line)
        return (cat, line, data, total, texts, (mn, ops))

    with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        rows = list(pool.map(one, enumerate(CASES)))

    bad, checked, skipped = [], 0, 0
    for cat, line, data, total, texts, src in rows:
        if src is None:
            skipped += 1
            continue
        checked += 1
        mn, ops = src
        problems = []
        if total != len(data):
            problems.append(f"解码 {total} 字节 != 代码 {len(data)} 字节")
        if len(texts) == 2:
            # 长条件分支展开（TC-010）：两条指令合起来等价于源码一条 jcc，
            # 判据换成「条件取反 + jmp 目标相同」。其余两指令情况仍报错。
            msg = jcc_expanded_problem(texts, mn, ops)
            if msg:
                problems.append(msg)
        elif len(texts) != 1:
            problems.append(f"解出 {len(texts)} 条指令（期望 1 条）：{texts}")
        if len(texts) == 1:
            words = [w for w in texts[0].split() if w not in DEC_PREFIXES]
            got_mn = words[0] if words else ""
            if line in EQUIV:
                if got_mn != EQUIV[line]:
                    problems.append(f"助记符 {got_mn!r} != 同编码写法 "
                                    f"{EQUIV[line]!r}")
            elif got_mn != norm_mn(mn) and got_mn != mn:
                problems.append(f"助记符 {got_mn!r} != 源码 {mn!r}")
            if line not in EQUIV:
                for reg in REG_RE.findall(ops):
                    if not re.search(rf"\b{reg.lower()}\b", texts[0]):
                        problems.append(f"源码寄存器 {reg} 未出现在解码结果里")
        if problems:
            bad.append((cat, line, data, texts, problems))
        if args.verbose:
            print(f"{'ok ' if not problems else 'BAD'} {line:32s}"
                  f" -> {' | '.join(texts)}")

    for cat, line, data, texts, problems in bad:
        print(f"\nFAIL [{cat}] {line}")
        print(f"  tatum={data.hex()}  解码={' | '.join(texts) if texts else '-'}")
        for p in problems:
            print(f"  - {p}")

    print(f"\n===== iced-x86 解码回读（{checked} 例核对，"
          f"{skipped} 例因 tatum 报错跳过）=====")
    print(f"  mismatch {len(bad):4d}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
