#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""列出 preproc.c 每个诊断调用点的所在函数与文案，便于按语义分批赋码。

用法：python tools/diag/pp_diag_sites.py [file]
默认列出 src/preproc.c。
"""
import importlib.util
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))

spec = importlib.util.spec_from_file_location(
    "pp_diag_survey", os.path.join(HERE, "pp_diag_survey.py"))
s = importlib.util.module_from_spec(spec)
spec.loader.exec_module(s)

FUNC_RE = re.compile(r"^(?:static\s+)?[A-Za-z_][\w \*]*?\b(\w+)\s*\(", re.M)


def funcs_at(lines):
    """返回每个行号所属的最近函数名。"""
    names = {}
    cur = "?"
    for i, ln in enumerate(lines, 1):
        if ln and ln[0] not in " \t#}" and "(" in ln and ";" not in ln:
            m = FUNC_RE.match(ln)
            if m and m.group(1) not in ("if", "for", "while", "switch", "return"):
                cur = m.group(1)
        names[i] = cur
    return names


def main(path):
    raw = open(path, encoding="utf-8").read()
    text = s.strip_comments(raw)
    fmap = funcs_at(raw.split("\n"))
    rows = []
    for line, fn, body in s.calls(text, raw):
        rows.append((line, fmap.get(line, "?"), fn, s.norm(body)))
    for line, func, fn, msg in rows:
        print(f"{line:5} {func:24} {fn:14} {msg}")
    print(f"# 共 {len(rows)} 处")


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "src", "preproc.c"))
