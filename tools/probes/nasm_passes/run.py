# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""量 NASM 的遍数，以及「每遍重跑预处理器」的实际代价。

两个问题，两种量法：

1. **一遍还是多遍？**  ``-Ov`` 会打印 ``assembly completed after A+B+C passes``，
   总数是 ``A+B+C``（``asm/nasm.c`` 里 ``pass_count()`` 反算）。逐文件、逐
   ``-O`` 档位打一遍，就能看出「源文件小则遍数少」这种直觉是否成立。
2. **重复展开要付多少？**  对同一份源量四个数：``-E``（只展开）、
   ``-O0``/``-Ox``（全量）、``-a`` 消费 ``-E`` 落下的展开文本（跳过展开）。
   差值即「重跑 pp」的成本；``-E`` + ``-a`` 与全量的对比即物化路线的收益。

用法::

    python tools/probes/nasm_passes/run.py              # 全部源，各 3 次取最小
    python tools/probes/nasm_passes/run.py --reps 5
    python tools/probes/nasm_passes/run.py --only tiny.asm heavy.asm

结果只用于文档里的数字，不进 CTest（见 tools/probes/README.md 的约定）。
"""

import argparse
import os
import re
import subprocess
import sys
import time

import gen

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_NASM = os.path.expanduser("~/AppData/Local/Programs/NASM/nasm.exe")
PASS_RE = re.compile(r"after (\d+)\+(\d+)\+(\d+) passes")

# 手写源（判据本身）在前，生成源在后
HANDWRITTEN = ["tiny.asm", "rep.asm", "heavy.asm"]


def nasm_path(explicit=None):
    for cand in (explicit, os.environ.get("NASM_EXE"), DEFAULT_NASM):
        if cand and os.path.isfile(cand):
            return cand
    sys.exit("找不到 nasm.exe：用 --nasm 或环境变量 NASM_EXE 指定")


def run(nasm, args, reps):
    """跑 reps 次取最小耗时；返回 (秒, 末次 stderr)。返回码非 0 时抛异常。"""
    best = None
    err = ""
    for _ in range(reps):
        t0 = time.perf_counter()
        proc = subprocess.run(
            [nasm] + args,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            universal_newlines=True,
        )
        dt = time.perf_counter() - t0
        if proc.returncode != 0:
            sys.exit("nasm %s 失败：\n%s" % (" ".join(args), proc.stderr))
        best = dt if best is None else min(best, dt)
        err = proc.stderr
    return best, err


def pass_counts(nasm, src, optimize):
    _, err = run(nasm, ["-" + optimize, "-Ov", "-f", "bin", "-o", os.devnull, src], 1)
    m = PASS_RE.search(err)
    if not m:
        sys.exit("没解析到遍数，nasm 输出：\n%s" % err)
    a, b, c = (int(x) for x in m.groups())
    return a + b + c


def count_lines(path):
    with open(path, "rb") as f:
        return sum(1 for _ in f)


def measure(nasm, src, reps):
    """返回该源的一整行数据。"""
    stem = os.path.splitext(os.path.basename(src))[0]
    # 展开文本一律落到 temp/probes（避免手写源旁边出现 .pp 被误提交）
    pp = os.path.join(gen.DEFAULT_OUT, stem + ".pp")
    run(nasm, ["-E", "-o", pp, src], 1)  # 物化展开文本，供 -a 消费

    row = {
        "name": os.path.basename(src),
        "lines": count_lines(src),
        "pp_lines": count_lines(pp),
        "pp": run(nasm, ["-E", src], reps)[0],
        "o0": run(nasm, ["-O0", "-f", "bin", "-o", os.devnull, src], reps)[0],
        "ox": run(nasm, ["-Ox", "-f", "bin", "-o", os.devnull, src], reps)[0],
        "a0": run(nasm, ["-a", "-O0", "-f", "bin", "-o", os.devnull, pp], reps)[0],
        "ax": run(nasm, ["-a", "-Ox", "-f", "bin", "-o", os.devnull, pp], reps)[0],
        "passes_o0": pass_counts(nasm, src, "O0"),
        "passes_ox": pass_counts(nasm, src, "Ox"),
    }
    return row


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--nasm", help="nasm.exe 路径（默认 NASM_EXE 或 ~/AppData/...）")
    ap.add_argument("--reps", type=int, default=3, help="每项取最小值的重复次数")
    ap.add_argument("--only", nargs="+", help="只测这几份源")
    args = ap.parse_args()

    nasm = nasm_path(args.nasm)
    generated = gen.generate()
    sources = [os.path.join(HERE, n) for n in HANDWRITTEN] + [
        generated[n] for n in ("plain.asm", "mac.asm", "jumps.asm")
    ]
    if args.only:
        wanted = set(args.only)
        sources = [p for p in sources if os.path.basename(p) in wanted]

    rows = [measure(nasm, p, args.reps) for p in sources]

    print("nasm: %s  reps=%d（取最小）\n" % (nasm, args.reps))
    print(
        "| 源 | 源行数 | 展开行数 | 遍数 -O0 | 遍数 -Ox | 全量 -O0 | 全量 -Ox "
        "| 仅展开 -E | 仅汇编 -a |"
    )
    print("| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |")
    for r in rows:
        print(
            "| `%s` | %d | %d | %d | %d | %.2f s | %.2f s | %.2f s | %.2f s |"
            % (
                r["name"],
                r["lines"],
                r["pp_lines"],
                r["passes_o0"],
                r["passes_ox"],
                r["o0"],
                r["ox"],
                r["pp"],
                r["a0"],
            )
        )

    print("\n物化路线（-E 落盘 + -a 汇编）对全量 -O0 的加速比：")
    for r in rows:
        total = r["pp"] + r["a0"]
        print(
            "  %-12s %.2f s vs %.2f s → %.2fx"
            % (r["name"], total, r["o0"], r["o0"] / total if total else 0.0)
        )


if __name__ == "__main__":
    main()
