#!/usr/bin/env python3
"""`--disasm` 吞吐基线（`design-disassembler.md` §8.3）。

用法::

    python tools/bench_disasm.py --exe build/bin/Release/tatum
    python tools/bench_disasm.py --exe build/bin/Release/tatum --reps 7

四类输入（TC-087）：

| 类 | 构造 | 打的是什么 |
| --- | --- | --- |
| `roundtrip` | 80 万行源码 → 自己汇编成字节 → 反汇编 | **典型输入**（tatum 自己的产物） |
| `known-repeat` | 重复 `F3 0F 1E FA`（`endbr64`） | 已知编码的上界 |
| `random` | 均匀随机字节 | 下界（`08-security-privacy.md` §2.1 那条 45 秒的来源） |
| `prefix-dense` | `66 67 F2 F3` 循环 | 前缀扫描与截断分支 |

量的是**输入 MB / 秒**（不是输出行 / 秒）：输入的字节数才是用户给的量。
同时数输出行数并分出 `db` 行数——`db` 占比就是「有多少字节在走 §8 的退化
分支」，它比耗时更能说明瓶颈在哪。

三条口径（与 `bench_assemble.py` 一致）：

1. **Release 二进制**：Debug 的量级没有参考价值。
2. **中位而非均值**：首轮有冷缓存，均值会被它拉偏。
3. **不入 CTest**：吞吐在共享机器上必然抖，判据人工核对（NFR-07 同款）。
   stdout 落文件而不是 `DEVNULL`——真实用法会把清单写盘，格式化与写盘
   都该算进端到端。
"""

from __future__ import annotations

import argparse
import random
import statistics
import subprocess
import sys
import tempfile
import time
from dataclasses import dataclass
from pathlib import Path

_HERE = Path(__file__).resolve().parent
if str(_HERE) not in sys.path:
    sys.path.insert(0, str(_HERE))

from bench_assemble import build_source  # noqa: E402  （语料同源）

MIB = 1 << 20
ENDBR64 = b"\xF3\x0F\x1E\xFA"
PREFIXES = b"\x66\x67\xF2\xF3"


@dataclass
class Case:
    """一类输入。``reps`` 为 0 表示用命令行给的值。"""

    name: str
    note: str
    path: Path
    reps: int = 0


@dataclass
class Sample:
    """一次测量的结果。"""

    seconds: float
    rc: int
    lines: int
    db_lines: int


def _write_repeat(path: Path, unit: bytes, size: int) -> None:
    """把 ``unit`` 重复写到 ``size`` 字节。"""
    with open(path, "wb") as fh:
        whole, rest = divmod(size, len(unit))
        block = unit * min(whole, 4096)
        while whole > 0:
            take = min(whole, 4096)
            fh.write(block[:take * len(unit)])
            whole -= take
        if rest:
            fh.write(unit[:rest])


def build_cases(exe: Path, workdir: Path, big_mib: int) -> list[Case]:
    """造四类输入。``roundtrip`` 需要先汇编一份真实字节。"""
    cases: list[Case] = []

    # roundtrip：80 万行源码 → bin。这是「典型输入」，也是唯一能保证
    # 几乎每个字节都属于可认编码的一档。
    src = workdir / "roundtrip.asm"
    build_source(src, 800_000, "int")
    blob = workdir / "roundtrip.bin"
    done = subprocess.run([str(exe), "--no-config", "--frontend", "lang",
                           "-f", "bin", "-o", str(blob), str(src)],
                          stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    if done.returncode != 0:
        raise SystemExit("bench_disasm.py: 汇编 roundtrip 语料失败\n"
                         + done.stderr.decode("utf-8", "replace"))
    cases.append(Case("roundtrip", "tatum 自己汇编的 80 万行",
                      blob, reps=5))

    # 已知编码上界：定长、无前缀歧义。
    repeat = workdir / "known-repeat.bin"
    _write_repeat(repeat, ENDBR64, big_mib * MIB)
    cases.append(Case("known-repeat", "重复 endbr64", repeat, reps=5))

    # 下界：均匀随机。种子固定，结论可复现。
    rand = workdir / "random.bin"
    rng = random.Random(20261121)
    with open(rand, "wb") as fh:
        for _ in range(big_mib):
            fh.write(bytes(rng.randrange(256) for _ in range(1024)) * 1024)
    cases.append(Case("random", "均匀随机字节", rand, reps=5))

    # 前缀密集：走前缀扫描与「吃完前缀才发现没了」的分支。
    prefix = workdir / "prefix-dense.bin"
    _write_repeat(prefix, PREFIXES, big_mib * MIB)
    cases.append(Case("prefix-dense", "66/67/F2/F3 循环", prefix, reps=5))
    return cases


def run_once(exe: Path, case: Case, workdir: Path, timeout: float) -> Sample:
    log = workdir / "listing.txt"
    started = time.perf_counter()
    with open(log, "wb") as sink:
        proc = subprocess.run(
            [str(exe), "--no-config", "--disasm", "--disasm-bits", "64",
             str(case.path)],
            stdout=sink, stderr=subprocess.DEVNULL, timeout=timeout)
    elapsed = time.perf_counter() - started

    lines = db_lines = 0
    with open(log, "rb") as fh:
        for raw in fh:
            lines += 1
            if b"db 0x" in raw:
                db_lines += 1
    return Sample(elapsed, proc.returncode, lines, db_lines)


def main() -> int:
    ap = argparse.ArgumentParser(description="--disasm 吞吐基线")
    ap.add_argument("--exe", required=True, help="tatum 可执行文件（建议 Release）")
    ap.add_argument("--reps", type=int, default=5, help="每类重复次数，取中位")
    ap.add_argument("--mib", type=int, default=16, help="合成输入的 MiB 数")
    ap.add_argument("--timeout", type=float, default=300.0, help="单次超时（秒）")
    args = ap.parse_args()

    exe = Path(args.exe).resolve()
    if not exe.is_file() and exe.suffix != ".exe":
        exe = exe.with_suffix(".exe")
    if not exe.is_file():
        raise SystemExit("executable not found: %s" % exe)

    with tempfile.TemporaryDirectory(prefix="tatum-disasm-") as tmp_name:
        workdir = Path(tmp_name)
        results = []
        for case in build_cases(exe, workdir, args.mib):
            reps = case.reps or max(1, args.reps)
            samples = [run_once(exe, case, workdir, args.timeout)
                       for _ in range(reps)]
            med = statistics.median(s.seconds for s in samples)
            size = case.path.stat().st_size
            results.append((case, size, med, samples[0]))
            print("  %-13s %6.1f MB  %6.2fs  %6.2f MB/s  lines=%d db=%d"
                  % (case.name, size / MIB, med, size / MIB / med,
                     samples[0].lines, samples[0].db_lines), file=sys.stderr)

    print()
    print("| 输入类 | 构造 | 大小 | 中位耗时 | 吞吐 | 输出行 | 其中 `db` 行 | `db` 占比 |")
    print("| --- | --- | --- | --- | --- | --- | --- | --- |")
    for case, size, med, sample in results:
        share = (100.0 * sample.db_lines / sample.lines) if sample.lines else 0.0
        print("| `%s` | %s | %.1f MB | %.2fs | **%.1f MB/s** | %d | %d | %.1f%% |"
              % (case.name, case.note, size / MIB, med, size / MIB / med,
                 sample.lines, sample.db_lines, share))

    by_name = {r[0].name: r for r in results}
    fast, slow = by_name.get("roundtrip"), by_name.get("random")
    if fast and slow:
        fast_rate = fast[1] / MIB / fast[2]
        slow_rate = slow[1] / MIB / slow[2]
        print()
        print("典型输入与最坏输入相差 **%.1f 倍**（`roundtrip` %.1f MB/s vs "
              "`random` %.1f MB/s）；把 `random` 的吞吐外推到 64 MiB 约 "
              "**%.0f 秒**，与 TC-086 的 45 秒同量级。"
              % (fast_rate / slow_rate, fast_rate, slow_rate,
                 64 / slow_rate))
    return 0


if __name__ == "__main__":
    sys.exit(main())
