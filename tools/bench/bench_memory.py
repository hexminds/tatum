#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""内存压力基线（`security-privacy.md` §2 的 T-02 测量脚本）。

用法::

    python tools/bench/bench_memory.py --exe build/bin/Release/tatum
    python tools/bench/bench_memory.py --exe build/bin/Release/tatum --reps 5

**数字只在 Release 上取**：Debug 的断言与不优化会把基线整体抬高，与
ADR-0037/0038 的历史数字也不可比。

输出一张 markdown 表：用例 / 输入规模 / 退出码 / 峰值工作集 / 首条诊断码。
口径与判据见 `security-privacy.md` §2.1。

四条硬约束（改本脚本前先读）：

1. **峰值取 `PeakWorkingSetSize`**（`psapi!GetProcessMemoryInfo`），由内核
   维护的单调峰值，**不是轮询采样**。做法是 `Popen` 之后立刻
   `OpenProcess(PROCESS_QUERY_INFORMATION)` 拿自己的句柄，`wait()` 之后再
   查一次——Windows 的进程对象在**最后一个句柄**关闭前一直存在，所以退出
   后仍读得到峰值。轮询 `WorkingSetSize` 会漏掉采样间隔内的峰值，对 0.2 秒
   量级的用例误差可观。
2. **只在 Windows 上跑**。POSIX 下脚本**明确拒绝**：`resource` 的
   `RUSAGE_CHILDREN.ru_maxrss` 是「所有已回收子进程的历史最大值」，不是单次
   峰值——连跑两个用例会拿到同一个数，那是**错的**而不是「近似」。POSIX 上
   的等价物是 `/usr/bin/time -v`（Maximum resident set size）。
3. **语料复用 `bench_assemble.BLOCKS`/`build_source`**，不另造一份：ADR-0037
   / ADR-0038 记的 159 / 131 / 74.3 MB 都是「20 万行 `int` 画像」，新数字
   必须与它们横向可比；复制语料只会让两份逐渐漂移。
4. **行为与峰值一起记**。T-02 要区分「吃 300 MB 但成功」和「吃 30 MB 然后
   被 §3 的上限拒绝」，所以每例都记退出码与**首条诊断码**（`[A-Z]{2}\\d{3}`）。
   拒绝要给码，不能静默截断。

本脚本**不注册进 CTest**：峰值随 OS 版本、页大小与 CRT 变化，断言必然抖；
判据是人工核对（与 `bench_assemble.py`、NFR-07 同一口径）。
"""

from __future__ import annotations

import argparse
import ctypes
import os
import random
import re
import subprocess
import sys
import tempfile
import time
from dataclasses import dataclass
from pathlib import Path

_HERE = Path(__file__).resolve().parent
if str(_HERE) not in sys.path:
    sys.path.insert(0, str(_HERE))

from bench_assemble import build_source  # noqa: E402  （语料同源，见约束 3）

MIB = 1 << 20
DIAG_RE = re.compile(r"\b[A-Z]{2}\d{3}\b")


@dataclass
class Case:
    """一个待测用例。``reps`` 为 0 表示用命令行给的值。"""

    name: str
    scale: str
    argv: list[str]
    reps: int = 0


@dataclass
class Result:
    """一次测量结果。"""

    case: Case
    rc: int
    peak: int
    code: str
    timed_out: bool
    seconds: float


class PeakReader:
    """Windows 峰值工作集读取器（约束 1）。"""

    def __init__(self) -> None:
        if os.name != "nt":
            raise SystemExit(
                "bench_memory.py: 峰值工作集只在 Windows 上测量。\n"
                "POSIX 请用 /usr/bin/time -v 的 "
                "\"Maximum resident set size\"；脚本刻意不提供\n"
                "RUSAGE_CHILDREN 的替代路径——它给的是所有子进程的历史最大值，"
                "不是单次峰值。")
        from ctypes import wintypes

        class Counters(ctypes.Structure):
            _fields_ = [
                ("cb", wintypes.DWORD),
                ("PageFaultCount", wintypes.DWORD),
                ("PeakWorkingSetSize", ctypes.c_size_t),
                ("WorkingSetSize", ctypes.c_size_t),
                ("QuotaPeakPagedPoolUsage", ctypes.c_size_t),
                ("QuotaPagedPoolUsage", ctypes.c_size_t),
                ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t),
                ("QuotaNonPagedPoolUsage", ctypes.c_size_t),
                ("PagefileUsage", ctypes.c_size_t),
                ("PeakPagefileUsage", ctypes.c_size_t),
            ]

        self._counters = Counters
        self._k32 = ctypes.WinDLL("kernel32", use_last_error=True)
        self._psapi = ctypes.WinDLL("psapi", use_last_error=True)
        self._k32.OpenProcess.restype = wintypes.HANDLE
        self._k32.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL,
                                          wintypes.DWORD]
        self._k32.CloseHandle.argtypes = [wintypes.HANDLE]
        self._psapi.GetProcessMemoryInfo.argtypes = [
            wintypes.HANDLE, ctypes.POINTER(Counters), wintypes.DWORD]

    def open(self, pid: int) -> int:
        # 0x0400 PROCESS_QUERY_INFORMATION | 0x0010 PROCESS_VM_READ
        handle = self._k32.OpenProcess(0x0400 | 0x0010, False, pid)
        if not handle:
            raise SystemExit("bench_memory.py: OpenProcess 失败（pid=%d, err=%d）"
                             % (pid, ctypes.get_last_error()))
        return handle

    def peak(self, handle: int) -> int:
        counters = self._counters()
        counters.cb = ctypes.sizeof(counters)
        if not self._psapi.GetProcessMemoryInfo(handle, ctypes.byref(counters),
                                                counters.cb):
            return 0
        return int(counters.PeakWorkingSetSize)

    def close(self, handle: int) -> None:
        self._k32.CloseHandle(handle)


def run_case(exe: Path, reader: PeakReader, case: Case, workdir: Path,
             timeout: float) -> Result:
    """跑一次，返回退出码、峰值与首条诊断码。"""
    log = workdir / "_stderr.log"
    started = time.perf_counter()
    with open(log, "wb") as sink:
        proc = subprocess.Popen([str(exe), "--no-config", *case.argv],
                                cwd=workdir, stdout=subprocess.DEVNULL,
                                stderr=sink)
        handle = reader.open(proc.pid)
        timed_out = False
        try:
            rc = proc.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            proc.kill()
            rc = proc.wait()
            timed_out = True
        peak = reader.peak(handle)
        reader.close(handle)
    elapsed = time.perf_counter() - started

    err = log.read_bytes().decode("utf-8", "replace")
    match = DIAG_RE.search(err)
    return Result(case=case, rc=rc, peak=peak,
                  code=match.group(0) if match else "-",
                  timed_out=timed_out, seconds=elapsed)


def build_cases(workdir: Path) -> list[Case]:
    """构造 T-02 的触发面（超大文件 / 超长行 / 巨量宏展开）+ 反汇编。"""
    out = workdir / "out.bin"
    cases: list[Case] = [
        Case("启动地板", "`--version`", ["--version"]),
    ]

    # 超大文件：同一份 int 画像，三档行数看线性度。
    for lines in (200_000, 800_000, 1_600_000):
        src = workdir / ("lines-%d.asm" % lines)
        n = build_source(src, lines, "int")
        cases.append(Case("行数 %dk" % (lines // 1000),
                          "%d 行 / %.1f MB" % (n, src.stat().st_size / MIB),
                          ["--syntax", "tatum", "-f", "bin",
                           "-o", str(out), str(src)]))

    # 超长行：整个数据在一行里，词法器按行切、没有行长上限。
    for mib in (1, 4):
        src = workdir / ("longline-%d.asm" % mib)
        src.write_bytes((
            "bits 64\norg 0x1000\ndb "
            + ",".join(["0x90"] * (mib * 1024 * 1024)) + "\n").encode("utf-8"))
        cases.append(Case("超长行 %d MiB" % mib,
                          "1 行 / %.1f MB" % (src.stat().st_size / MIB),
                          ["--syntax", "tatum", "-f", "bin",
                           "-o", str(out), str(src)]))

    # 巨量宏展开：等于上限允许（§3 的 1e6），超过必须带码拒绝。
    for count, label in ((1_000_000, "恰好上限"), (1_000_001, "超过上限")):
        src = workdir / ("rep-%d.asm" % count)
        src.write_bytes(("%%rep %d\n    nop\n%%endrep\n" % count).encode("utf-8"))
        cases.append(Case("%%rep %d（%s）" % (count, label),
                          "展开后 %d 条 nop" % count,
                          ["-f", "bin", "-o", str(out), str(src)]))

    # 反汇编：一次把整个文件读进内存的另一条路径。
    blob = workdir / "disasm-64m.bin"
    block = bytes(random.Random(20261121).randrange(256) for _ in range(1024))
    with open(blob, "wb") as fh:
        for _ in range(64 * 1024):
            fh.write(block)
    cases.append(Case("反汇编 64 MiB", "%.1f MB 任意字节"
                      % (blob.stat().st_size / MIB),
                      ["--disasm", "--disasm-bits", "64", str(blob)],
                      # 全随机字节几乎逐字节 UNKNOWN，实测一次约 48 秒（约
                      # 1.3 MB/s）；峰值与输入规模成正比、不是随机量，重复
                      # 三次只是白等。
                      reps=1))
    return cases


def format_table(results: list[Result]) -> str:
    lines = [
        "| 用例 | 输入 | rc | 峰值工作集 | 首条诊断 | 耗时 |",
        "| --- | --- | --- | --- | --- | --- |",
    ]
    for r in results:
        rc = "超时" if r.timed_out else str(r.rc)
        lines.append("| %s | %s | %s | %.1f MB | %s | %.2fs |" % (
            r.case.name, r.case.scale, rc, r.peak / MIB, r.code, r.seconds))
    return "\n".join(lines)


def main() -> int:
    ap = argparse.ArgumentParser(description="内存压力基线（T-02）")
    ap.add_argument("--exe", required=True, help="tatum 可执行文件（建议 Release）")
    ap.add_argument("--reps", type=int, default=3, help="每例重复次数，取峰值最大")
    ap.add_argument("--timeout", type=float, default=120.0, help="单次超时（秒）")
    args = ap.parse_args()

    exe = Path(args.exe).resolve()
    if not exe.is_file() and os.name == "nt" and exe.suffix != ".exe":
        exe = exe.with_suffix(".exe")  # 允许省掉 .exe
    if not exe.is_file():
        raise SystemExit("executable not found: %s" % exe)

    reader = PeakReader()
    with tempfile.TemporaryDirectory(prefix="tatum-mem-") as tmp_name:
        workdir = Path(tmp_name)
        cases = build_cases(workdir)
        results: list[Result] = []
        for case in cases:
            best: Result | None = None
            reps = case.reps or max(1, args.reps)
            for _ in range(reps):
                current = run_case(exe, reader, case, workdir, args.timeout)
                if best is None or current.peak > best.peak:
                    best = current
            assert best is not None
            results.append(best)
            print("  %-22s %6.1f MB  rc=%s  %s"
                  % (best.case.name, best.peak / MIB,
                     "timeout" if best.timed_out else best.rc, best.code),
                  file=sys.stderr)

    print()
    print(format_table(results))

    # 线性度：拿两档行数相除，说明「内存随输入线性增长」不是感觉。
    by_name = {r.case.name: r for r in results}
    small, large = by_name.get("行数 200k"), by_name.get("行数 800k")
    if small and large and small.peak:
        print()
        print("线性度：800k 行峰值是 200k 行的 **%.1f 倍**（行数 4.0 倍），"
              "每 100k 行约 **%.1f MB**；扣除启动地板 %.1f MB 后为 **%.2f 倍**。"
              % (large.peak / small.peak,
                 (large.peak - small.peak) / 6 / MIB,
                 by_name["启动地板"].peak / MIB,
                 (large.peak - by_name["启动地板"].peak)
                 / (small.peak - by_name["启动地板"].peak)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
