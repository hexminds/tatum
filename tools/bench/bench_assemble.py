#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""汇编器端到端耗时基线（F 组性能工作的测量脚本）。

用法：

    python tools/bench/bench_assemble.py --exe build/bin/Release/tatum \\
        [--lines 200000] [--profile int|vec] [--reps 7]

输出：最小/中位/平均耗时与折算的语句吞吐。计时口径与判据见
`docs/adr/0029-perf-reg-lookup.md` §4。

本脚本**不注册进 CTest**：计时断言在共享机器上必然抖动，量化判据只能人工
核对（`docs/testing.md` §1.1 的验证矩阵不包含计时项）。
"""

from __future__ import annotations

import argparse
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

# 两种合成负载：
#   int —— 通用寄存器与内存寻址为主，寄存器名集中在 rax..rdi/eax..edi；
#   vec —— xmm/ymm 为主，寄存器名落在表尾（线性查找的最坏区）。
BLOCKS = {
    "int": [
        "    mov rax, rbx",
        "    add rax, 1",
        "    mov [rax+8], rbx",
        "    imul rax, rbx, 4",
        "    movzx ecx, byte [rax]",
        "    cmp rax, rbx",
        "    jne .L{n}",
        ".L{n}:",
        "    push rbp",
        "    pop rbp",
        "    shl rax, 3",
        "    and rax, 0xFF",
        "    mov rdx, [rbx+rcx*4]",
        "    lea rsi, [rdi+16]",
        "    xor eax, eax",
        "    jmp .L{n}",
    ],
    "vec": [
        "    vaddps ymm0, ymm1, ymm2",
        "    vmulps ymm3, ymm4, ymm5",
        "    vpaddd ymm6, ymm7, ymm8",
        "    vpxor ymm9, ymm10, ymm11",
        "    vmovaps ymm12, [rax]",
        "    vmovups [rbx+32], ymm13",
        "    addps xmm0, xmm1",
        "    mulps xmm2, xmm3",
        "    movaps xmm4, [rcx+16]",
        "    pshufd xmm5, xmm6, 0x1B",
        "    jmp .L{n}",
        ".L{n}:",
        "    mov rax, rbx",
    ],
}


def build_source(path: Path, lines: int, profile: str) -> int:
    """写出合成源文件，返回实际行数。"""
    block = BLOCKS[profile]
    out = ["bits 64", "org 0x1000", "entry:"]
    i = 0
    while len(out) < lines:
        for tpl in block:
            out.append(tpl.replace("{n}", str(i)))
        i += 1
    path.write_bytes(("\n".join(out) + "\n").encode("utf-8"))
    return len(out)


def run_once(exe: Path, src: Path, out_bin: Path) -> float:
    t0 = time.perf_counter()
    proc = subprocess.run(
        [str(exe), "--no-config", "--syntax", "tatum", "-f", "bin",
         "-o", str(out_bin), str(src)],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    dt = time.perf_counter() - t0
    if proc.returncode != 0:
        sys.stderr.write(proc.stderr.decode("utf-8", "replace"))
        raise SystemExit("assembly failed (rc=%d)" % proc.returncode)
    return dt


def main() -> int:
    ap = argparse.ArgumentParser(description="端到端汇编耗时基线")
    ap.add_argument("--exe", required=True, help="tatum 可执行文件")
    ap.add_argument("--lines", type=int, default=200000, help="合成源行数")
    ap.add_argument("--profile", choices=sorted(BLOCKS), default="int")
    ap.add_argument("--reps", type=int, default=7, help="计时次数（取最小与中位）")
    ap.add_argument("--keep", action="store_true", help="保留生成的源文件")
    args = ap.parse_args()

    exe = Path(args.exe).resolve()
    if not exe.is_file():
        raise SystemExit("executable not found: %s" % exe)

    tmp_ctx = tempfile.TemporaryDirectory(prefix="tatum-bench-")
    tmp = Path(tmp_ctx.name)
    src = tmp / "bench.asm"
    out_bin = tmp / "bench.bin"
    n_lines = build_source(src, args.lines, args.profile)

    run_once(exe, src, out_bin)  # 预热：文件系统缓存与进程启动开销不入账
    times = [run_once(exe, src, out_bin) for _ in range(args.reps)]

    print("%s profile=%s lines=%d bytes=%d" %
          (exe.name, args.profile, n_lines, out_bin.stat().st_size))
    print("min=%.3fs med=%.3fs mean=%.3fs  (%.0f lines/s @med)" % (
        min(times), statistics.median(times), statistics.mean(times),
        n_lines / statistics.median(times)))
    if args.keep:
        print("source: %s" % src)
    else:
        tmp_ctx.cleanup()
    return 0


if __name__ == "__main__":
    sys.exit(main())
