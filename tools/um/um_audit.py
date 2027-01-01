#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""把手册里所有 ```asm 代码块抽出来，逐个用 tatum 跑一遍并打印产物。

用于人工核对手册中写的「产物」是否与真实输出一致。
不判断对错，只打印事实。

用法：python tools/um/um_audit.py
默认用 build/bin/Debug/tatum.exe，可用环境变量 TATUM_BIN 覆盖。
"""

from __future__ import annotations

import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
TATUM = os.environ.get("TATUM_BIN") or os.path.join(
    ROOT, "build", "bin", "Debug", "tatum.exe")
DOC = os.path.join(ROOT, "docs", "guide-user-manual.md")


def main():
    text = open(DOC, encoding="utf-8").read()
    blocks = re.findall(r"```asm\n(.*?)```", text, re.S)
    work = tempfile.mkdtemp(prefix="um-audit-")
    print("共 %d 个 asm 代码块" % len(blocks))
    for i, src in enumerate(blocks, 1):
        path = os.path.join(work, "b.asm")
        out = os.path.join(work, "b.bin")
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write(src)
        if os.path.exists(out):
            os.remove(out)
        r = subprocess.run(
            [TATUM, "--no-config", "--syntax", "tatum", "-f", "bin", "-o", out, path],
            capture_output=True, text=True)
        first = src.strip().splitlines()[0][:48] if src.strip() else "(空)"
        if r.returncode != 0:
            msg = " ".join((r.stdout + r.stderr).splitlines())
            print("#%-3d %-50s ERR %s" % (i, first, msg))
            continue
        data = open(out, "rb").read() if os.path.exists(out) else b""
        hexs = " ".join("%02X" % b for b in data) if data else "(无输出)"
        if len(hexs) > 120:
            hexs = hexs[:120] + " …"
        print("#%-3d %-50s %s" % (i, first, hexs))
    return 0


if __name__ == "__main__":
    sys.exit(main())
