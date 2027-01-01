#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""用户手册示例验证器：把手册里出现的每个示例实际跑一遍。

用法：
    python tools/um/um_check.py            # 跑全部用例
    python tools/um/um_check.py <关键字>    # 只跑名字含关键字的用例

每条用例打印 `<名字> :: <结果>`：
  - 默认给出产物字节的十六进制与长度；
  - `--emit-asm` 用例给出规范化 IR 文本；
  - `-l -` 用例给出清单文本；
  - 失败给出首条诊断原文。
手册里的「预期输出」一律以本脚本的输出为准。

默认用 build/bin/Debug/tatum.exe，可用环境变量 TATUM_BIN 覆盖。
"""

from __future__ import annotations

import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
TATUM = os.environ.get("TATUM_BIN") or os.path.join(
    ROOT, "build", "bin", "Debug", "tatum.exe")

CASES = []


def case(name, src, args=(), show="hex"):
    CASES.append((name, src, list(args), show))


def run_one(src, args, show, work):
    path = os.path.join(work, "c.asm")
    out = os.path.join(work, "c.bin")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(src)
    if os.path.exists(out):
        os.remove(out)
    if show == "asm":
        cmd = [TATUM, "--no-config", "--syntax", "tatum"] + args + [path]
    else:
        cmd = [TATUM, "--no-config", "--syntax", "tatum"] + args + ["-o", out, path]
    r = subprocess.run(cmd, capture_output=True, text=True)
    text = (r.stdout + r.stderr).strip()
    if show == "asm":
        return text.replace("\r\n", "\n")
    if show == "list" and r.returncode == 0:
        return text.replace("\r\n", "\n")
    if r.returncode != 0:
        first = " ".join(text.splitlines()) if text else "(无诊断)"
        return "ERR " + os.path.basename(first).replace("c.asm:", "c.asm:")
    data = open(out, "rb").read() if os.path.exists(out) else b""
    hexs = " ".join("%02X" % b for b in data) if data else "(无输出)"
    return "%s  [%d 字节]" % (hexs, len(data))


def main():
    pick = sys.argv[1] if len(sys.argv) > 1 else ""
    work = tempfile.mkdtemp(prefix="um-")
    for name, src, args, show in CASES:
        if pick and pick.lower() not in name.lower():
            continue
        print("### %s" % name)
        body = run_one(src, args, show, work)
        for line in body.splitlines():
            print("    " + line)
    return 0


exec(open(os.path.join(HERE, "um_cases.py"), encoding="utf-8").read())

if __name__ == "__main__":
    sys.exit(main())
