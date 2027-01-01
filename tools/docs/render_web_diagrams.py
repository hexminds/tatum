#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""把 docs/web/dot/*.dot 渲染为 docs/web/img/*.svg（Graphviz，生成期工具）。

dot 不在 PATH 时探测常见安装位置（Windows 默认安装目录）。渲染产物
提交入库，站点运行时不需要 Graphviz。

用法：python tools/docs/render_web_diagrams.py
"""

import os
import shutil
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DOT_DIR = os.path.join(REPO, "docs", "web", "dot")
IMG_DIR = os.path.join(REPO, "docs", "web", "img")

CANDIDATES = [
    "C:/Program Files/Graphviz/bin/dot.exe",
    "C:/Program Files (x86)/Graphviz/bin/dot.exe",
]


def find_dot():
    path = shutil.which("dot")
    if path:
        return path
    for c in CANDIDATES:
        if os.path.exists(c):
            return c
    return None


def main():
    dot = find_dot()
    if not dot:
        print("render_web_diagrams: Graphviz dot not found "
              "(winget install graphviz)", file=sys.stderr)
        return 1
    os.makedirs(IMG_DIR, exist_ok=True)
    for name in sorted(os.listdir(DOT_DIR)):
        if not name.endswith(".dot"):
            continue
        src = os.path.join(DOT_DIR, name)
        dst = os.path.join(IMG_DIR, name[:-4] + ".svg")
        rc = subprocess.run([dot, "-Tsvg", src, "-o", dst],
                            capture_output=True, text=True)
        if rc.returncode != 0:
            print("render_web_diagrams: dot failed for %s:\n%s"
                  % (name, rc.stderr), file=sys.stderr)
            return 1
        print("rendered %s -> %s" % (name, name[:-4] + ".svg"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
