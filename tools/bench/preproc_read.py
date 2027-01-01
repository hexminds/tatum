# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""对比预处理器按行读入与环形流读入的吞吐（ADR-0096 / TC-132）。

手动基准，不进 CTest：计时受机器与磁盘缓存影响，绝对值不作为契约。
每组先热身一轮，再跑 N 轮取中位数；每轮对同一批源文件逐个执行
`tatum --no-config -E --read-buffer=<n> -o <tmp> <file>`。

用法：
    python tools/bench/preproc_read.py --tatum build/bin/Release/tatum.exe \
        --corpus tests/corpus/libjpeg-turbo-simd --rounds 7
"""

import argparse
import statistics
import subprocess
import tempfile
import time
from pathlib import Path


def write_synthetic(directory):
    short = directory / "bench_short.asm"
    long_ = directory / "bench_long.asm"
    short.write_bytes(("db 1\n" * 20000).encode("utf-8"))
    long_.write_bytes(("; " + "x" * 10000 + "\ndb 1\n" + "db 2\n" * 100).encode("utf-8"))
    return short, long_


def time_once(binary, files, buffer_size, output, cwd, extra_for=None):
    started = time.perf_counter()
    for source in files:
        extra = extra_for(source) if extra_for else []
        proc = subprocess.run(
            [binary, "--no-config", "-E", f"--read-buffer={buffer_size}",
             *extra, "-o", str(output), str(source)],
            cwd=cwd, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        if proc.returncode != 0:
            raise RuntimeError(
                "tatum 失败（%s, N=%d）：%s"
                % (source, buffer_size, proc.stderr.decode("utf-8", "replace")))
    return time.perf_counter() - started


def bench_case(binary, label, files, cwd, output, sizes, rounds,
               extra_for=None):
    for size in sizes:
        time_once(binary, files, size, output, cwd, extra_for)
    result = {}
    for size in sizes:
        samples = [time_once(binary, files, size, output, cwd, extra_for)
                   for _ in range(rounds)]
        result[size] = statistics.median(samples)
    base = result[sizes[0]]
    print("| %s | %d | %.3f | %.3f |" %
          (label, sizes[0], base, base))
    for size in sizes[1:]:
        t = result[size]
        print("| %s | %d | %.3f | %.3f |" %
              (label, size, t, t / base))
    return result


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--tatum", required=True, help="tatum 可执行文件")
    ap.add_argument("--corpus", help="真实语料目录（*.asm）")
    ap.add_argument("--rounds", type=int, default=7, help="计时轮数")
    ap.add_argument("--sizes", default="0,64,4096,65536",
                    help="逗号分隔的缓冲区大小；第一个是基准 N=0")
    args = ap.parse_args()

    binary = str(Path(args.tatum).resolve())
    sizes = [int(x) for x in args.sizes.split(",")]
    if 0 not in sizes or sizes[0] != 0:
        ap.error("--sizes 必须以 0（按行读入）开头")

    with tempfile.TemporaryDirectory() as td:
        temp = Path(td)
        output = temp / "out.asm"
        short, long_ = write_synthetic(temp)
        print("| 语料 | 缓冲区 N | 中位(s) | 相对 N=0 |")
        print("| --- | ---: | ---: | ---: |")
        bench_case(binary, "合成：2 万短行", [short], temp, output,
                   sizes, args.rounds)
        bench_case(binary, "合成：单行 10 KB", [long_], temp, output,
                   sizes, args.rounds)
        if args.corpus:
            corpus = Path(args.corpus).resolve()
            files = sorted(corpus.rglob("*.asm"))
            if not files:
                ap.error("语料目录下没有 *.asm")
            simd = corpus / "simd"
            incdirs = [simd / "nasm", simd / "i386", simd / "x86_64"]

            def extra_for(source):
                args = []
                for d in incdirs:
                    args += ["-I", str(d)]
                if "x86_64" in source.parts:
                    args.append("-D__x86_64__")
                elif "i386" in source.parts:
                    args.append("-D__i386__")
                return args

            # 与 tools/e2e/corpus_diff.py 的口径一致：先由 NASM 判基线，
            # 这里用 N=0 的成功与否筛掉缺少 RGB_* 等外部定义的源文件。
            usable = []
            for source in files:
                try:
                    time_once(binary, [source], 0, output, corpus, extra_for)
                    usable.append(source)
                except RuntimeError:
                    pass
            print("（真实语料：%d 个文件可预处理，%d 个缺少外部定义被跳过）"
                  % (len(usable), len(files) - len(usable)))
            bench_case(binary, "真实语料：%d 文件" % len(usable), usable,
                       corpus, output, sizes, args.rounds, extra_for)


if __name__ == "__main__":
    main()
