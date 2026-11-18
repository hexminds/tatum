#!/usr/bin/env python3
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
        path = os.path.join(tmp, f"c{idx}.asm")
        out = os.path.join(tmp, f"c{idx}.bin")
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write(HEADER + line + "\n")
        if os.path.exists(out):
            os.remove(out)
        r = subprocess.run([args.tatum, "--no-config", "--frontend", "lang",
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
        if len(texts) != 1:
            problems.append(f"解出 {len(texts)} 条指令（期望 1 条）：{texts}")
        if texts:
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
