# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""启动 bochs 运行 boot64 引导程序。

用法（在 examples/boot64/ 下）：
    python build.py                 # 先重新汇编并生成软盘镜像
    python run_bochs.py             # 打开 bochs 窗口，敲 help 试试 shell

可执行文件查找顺序：--bochs 参数 → BOCHS 环境变量 → 常见安装路径 → PATH。
"""
from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
BOCHS_CANDIDATES = [
    r"C:\Program Files\Bochs-3.1\bochs.exe",
    # 源码树里直接编译的 bochs 通常落在 ~/src 下；不写死用户名。
    str(Path.home() / "src" / "bochs-3.1" / "bochs.exe"),
]


def find_bochs(explicit: str | None) -> str:
    if explicit:
        return explicit
    env = os.environ.get("BOCHS")
    if env:
        return env
    for p in BOCHS_CANDIDATES:
        if Path(p).is_file():
            return p
    found = shutil.which("bochs")
    if found:
        return found
    raise SystemExit("bochs not found; pass --bochs or set BOCHS")


def verify(bochs: str, config: str) -> int:
    """无界面跑一次，检查 0xE9 阶段标记 S2PLH。"""
    tmp = Path(tempfile.mkdtemp(prefix="tatum-boot64-"))
    try:
        src = (HERE / config).read_text(encoding="utf-8")
        src = re.sub(r"^display_library:.*$", "display_library: nogui", src, flags=re.M)
        log = tmp / "bochs.log"
        serial = tmp / "serial.out"
        src = src.replace("log: bochs.log", f"log: {log}")
        src = src.replace('dev="serial.out"', f'dev="{serial}"')
        cfg = tmp / "bochsrc.nogui"
        cfg.write_bytes((src).encode("utf-8"))

        cmd = [bochs, "-q", "-f", str(cfg)]
        print("verifying:", " ".join(cmd))
        try:
            cp = subprocess.run(
                cmd, cwd=HERE, stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT, timeout=12,
            )
            out = cp.stdout.decode("utf-8", errors="replace")
        except subprocess.TimeoutExpired as e:
            out = (e.stdout or b"").decode("utf-8", errors="replace")

        ok = "S2PLH" in out
        print(out)
        print("stage markers:", "S2PLH" if ok else "MISSING", "PASS" if ok else "FAIL")
        return 0 if ok else 1
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--bochs", help="path to bochs.exe")
    ap.add_argument("--config", default="bochsrc", help="bochs config file")
    ap.add_argument("--verify", action="store_true",
                    help="headless run; assert S2PLH stage markers")
    args = ap.parse_args()

    if not (HERE / "boot64.img").is_file():
        raise SystemExit("boot64.img missing; run build.py first")

    bochs = find_bochs(args.bochs)
    if args.verify:
        return verify(bochs, args.config)

    cmd = [bochs, "-q", "-f", args.config]
    print("running:", " ".join(cmd))
    return subprocess.run(cmd, cwd=HERE).returncode


if __name__ == "__main__":
    raise SystemExit(main())
