# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""拆开 NASM 的遍数状态机：为什么「固定 2 趟」这个说法是错的。

三个问题，三组实验（判据都在源码里，脚本只负责复现）：

1. **遍数下限由什么决定？**  同一份两行源换输出格式、换 ``-O`` 档位，看
   ``-Ov`` 打印的 ``A+B+C`` 怎么变。源码依据：``asm/nasm.c`` 的循环里
   ``PASS_FIRST → PASS_OPT`` 是无条件推进的，只有 ``PASS_OPT`` 才检查
   ``global_offset_changed``，所以 ``PASS_OPT`` 至少跑一次。
2. **``-Ox`` 的遍数有没有上界？**  生成 n 组「前向 jmp + 130 字节填充」，
   n 从 1 翻到 32，看遍数是不是线性长——每遍只吃下一级收缩。
3. **为什么不能把展开结果物化一次复用？**  三组源在真汇编与 ``-E`` 下的
   行为差异：``%assign`` 里的 ``$``、``%if`` 里的标签偏移、``__?PASS?__``。

用法::

    python tools/probes/nasm_passes/pass_model.py
    python tools/probes/nasm_passes/pass_model.py --nasm /path/to/nasm.exe
    python tools/probes/nasm_passes/pass_model.py --scale 1 2 4 8 16 32 64

生成源写 ``temp/probes/nasm_passes/pass_model/``，不进仓库、不进 CTest
（见 ``tools/probes/README.md`` 的约定）。
"""

import argparse
import io
import os
import re
import subprocess
import sys

import gen

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_NASM = os.path.expanduser("~/AppData/Local/Programs/NASM/nasm.exe")
PASS_RE = re.compile(r"after (\d+)\+(\d+)\+(\d+) passes")
OUT_DIR = os.path.join(gen.DEFAULT_OUT, "pass_model")

# 一行「前向 jmp + 填充」：填充 130 字节，使 jmp 一开始装不进 rel8，
# 但只要前面有东西缩短，它就有机会缩到 2 字节。
JUMP_FILL = 130
FORMATS = ["bin", "elf64", "win64", "macho64"]
LEVELS = ["O0", "O1", "O2"]

# 三组语义实验：(标题, 源文本, 期望的真汇编产出说明)
SEMANTIC_CASES = [
    (
        "`%assign` 里的 `$`",
        "bits 64\n"
        "db 0x90\n"
        "%assign off $-$$\n"
        "db off\n",
    ),
    (
        "`%if` 里的标签偏移",
        "bits 64\n"
        "db 0,0,0,0,0\n"
        "here:\n"
        "%if (here - $$) == 5\n"
        "  db 0x11\n"
        "%endif\n",
    ),
    (
        "`__?PASS?__` 逐遍变化",
        "bits 64\n"
        "%if __?PASS?__ == 2\n"
        "  db 0xAA\n"
        "%else\n"
        "  db 0xBB\n"
        "%endif\n",
    ),
]


def nasm_path(explicit=None):
    for cand in (explicit, os.environ.get("NASM_EXE"), DEFAULT_NASM):
        if cand and os.path.isfile(cand):
            return cand
    sys.exit("找不到 nasm.exe：用 --nasm 或环境变量 NASM_EXE 指定")


def exec_nasm(nasm, args):
    """跑一次 nasm，返回 (返回码, stdout, stderr)；失败不抛异常（-E 本来就会失败）。"""
    proc = subprocess.run(
        [nasm] + args,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        universal_newlines=True,
    )
    return proc.returncode, proc.stdout, proc.stderr


def write_src(name, text):
    if not os.path.isdir(OUT_DIR):
        os.makedirs(OUT_DIR)
    path = os.path.join(OUT_DIR, name)
    with io.open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    return path


def cascade(n):
    """n 组「前向 jmp + 填充 + 目标标签」。"""
    lines = ["bits 64"]
    for i in range(n):
        lines.append("jmp .t%d" % i)
        lines.append("times %d db 0x90" % JUMP_FILL)
        lines.append(".t%d:" % i)
    lines.append("ret")
    return "\n".join(lines) + "\n"


def pass_counts(nasm, src, fmt="bin", level="Ox"):
    """返回 (A, B, C)；A 恒为 1（`print_final_report()` 里写死），B 是优化遍数。"""
    rc, _, err = exec_nasm(
        nasm, ["-%s" % level, "-Ov", "-f", fmt, "-o", os.devnull, src]
    )
    if rc != 0:
        sys.exit("nasm 汇编 %s 失败：\n%s" % (src, err))
    m = PASS_RE.search(err)
    if not m:
        sys.exit("没解析到遍数，nasm 输出：\n%s" % err)
    return tuple(int(x) for x in m.groups())


def hexbytes(nasm, src):
    out = os.path.join(OUT_DIR, os.path.splitext(os.path.basename(src))[0] + ".bin")
    rc, _, err = exec_nasm(nasm, ["-f", "bin", "-o", out, src])
    if rc != 0:
        return "汇编失败：" + first_line(err)
    with open(out, "rb") as f:
        return f.read().hex()


def first_line(text, needle=None):
    lines = [ln.strip().replace(OUT_DIR + os.sep, "") for ln in text.splitlines()]
    lines = [ln for ln in lines if ln]
    if needle:
        for ln in lines:
            if needle in ln:
                return ln
    return lines[0] if lines else "(无输出)"


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--nasm", help="nasm.exe 路径（默认 NASM_EXE 或 ~/AppData/...）")
    ap.add_argument(
        "--scale",
        nargs="+",
        type=int,
        default=[1, 2, 4, 8, 16, 32],
        help="级联实验的组数序列",
    )
    ap.add_argument("--fmt-level-n", type=int, default=16, help="格式/级别对照用的组数")
    args = ap.parse_args()

    nasm = nasm_path(args.nasm)
    print("nasm: %s\n" % nasm)

    tiny = write_src("tiny.asm", "bits 64\nmov rax, rbx\n")

    print("## 1. 同一份两行源，换格式换档位\n")
    print("| 输出格式 | `-O0` | `-Ox` |")
    print("| --- | --- | --- |")
    for fmt in FORMATS:
        a0 = pass_counts(nasm, tiny, fmt, "O0")
        ox = pass_counts(nasm, tiny, fmt, "Ox")
        print(
            "| `-f %s` | %d+%d+%d | %d+%d+%d |"
            % ((fmt,) + a0 + ox)
        )

    src = write_src("cascade%d.asm" % args.fmt_level_n, cascade(args.fmt_level_n))
    print("\n## 2. %d 组前向跳转，换优化档位\n" % args.fmt_level_n)
    print("| 档位 | 遍数 |")
    print("| --- | ---: |")
    for level in LEVELS + ["Ox"]:
        a, b, c = pass_counts(nasm, src, "bin", level)
        print("| `-%s` | %d+%d+%d = **%d** |" % (level, a, b, c, a + b + c))

    print("\n## 3. 组数线性放大（`-O2`，`-f bin`）\n")
    print("| 组数 n | 遍数 |")
    print("| ---: | ---: |")
    for n in args.scale:
        s = write_src("cascade%d.asm" % n, cascade(n))
        a, b, c = pass_counts(nasm, s, "bin", "O2")
        print("| %d | %d+%d+%d = **%d** |" % (n, a, b, c, a + b + c))

    print("\n## 4. 物化展开物为什么不等价\n")
    print("| 源 | 真汇编产出 | `-E` |")
    print("| --- | --- | --- |")
    rows = []
    for i, (title, text) in enumerate(SEMANTIC_CASES):
        path = write_src("sem%d.asm" % i, text)
        real = hexbytes(nasm, path)
        rc, out, err = exec_nasm(nasm, ["-E", path])
        # -E 要么报错退出，要么吐出一份与最终遍不同的展开文本
        if rc != 0:
            got = "rc=%d：%s" % (rc, first_line(err, "not supported"))
        else:
            body = [ln.strip() for ln in out.splitlines() if ln.strip().startswith("db")]
            got = "rc=0：`%s`" % (body[-1] if body else "(无 db 行)")
        print("| %s | `%s` | %s |" % (title, real, got))
        rows.append((title, text))

    print("\n源：\n")
    for title, text in rows:
        print("```nasm\n# %s\n%s```\n" % (title, text))


if __name__ == "__main__":
    main()
