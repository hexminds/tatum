# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""把 stage1.bin / stage2.bin 拼成 1.44 MiB 软盘镜像 boot64.img。

用法（在 examples/boot64/ 下）：
    python build.py --tatum ../../build/bin/Debug/tatum.exe

tatum 路径也可由环境变量 TATUM 指定；默认取 Release/Debug 产物。
"""
from __future__ import annotations

import argparse
import os
import shutil
import subprocess
from pathlib import Path

HERE = Path(__file__).resolve().parent
FLOPPY_SIZE = 1474560  # 1.44 MiB


def find_tatum(explicit: str | None) -> Path:
    if explicit:
        p = Path(explicit)
        if not p.is_file():
            raise SystemExit(f"tatum not found: {p}")
        return p
    env = os.environ.get("TATUM")
    if env and Path(env).is_file():
        return Path(env)
    for rel in (
        "../../build/bin/Release/tatum.exe",
        "../../build/bin/Debug/tatum.exe",
        "../../build/bin/tatum",
    ):
        p = (HERE / rel).resolve()
        if p.is_file():
            return p
    found = shutil.which("tatum")
    if found:
        return Path(found)
    raise SystemExit("tatum executable not found; pass --tatum or set TATUM")


def assemble(tatum: Path, src: Path, out: Path) -> None:
    cmd = [str(tatum), "-f", "bin", "-o", str(out), str(src)]
    subprocess.run(cmd, cwd=HERE, check=True)
    print(f"assembled {src.name} -> {out.name} ({out.stat().st_size} bytes)")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--tatum", help="path to tatum executable")
    args = ap.parse_args()

    tatum = find_tatum(args.tatum)
    stage1, stage2 = HERE / "stage1.bin", HERE / "stage2.bin"
    assemble(tatum, HERE / "stage1.asm", stage1)
    assemble(tatum, HERE / "stage2.asm", stage2)

    boot = stage1.read_bytes()
    if len(boot) != 512 or boot[-2:] != b"\x55\xaa":
        raise SystemExit("stage1.bin is not a valid 512-byte boot sector")

    stage2_bytes = stage2.read_bytes()
    if len(stage2_bytes) > 32 * 512:
        raise SystemExit("stage2.bin exceeds the 32 sectors loaded by stage1")
    if len(stage2_bytes) < 0x4000:
        raise SystemExit("stage2.bin too small: page tables not present")

    image = bytearray(FLOPPY_SIZE)
    image[0:512] = boot
    image[512:512 + len(stage2_bytes)] = stage2_bytes
    out = HERE / "boot64.img"
    out.write_bytes(image)
    print(f"wrote {out.name} ({len(image)} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
