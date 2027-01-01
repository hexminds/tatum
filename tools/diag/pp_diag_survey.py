#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""盘点 preproc.c 的全部诊断调用点，归一化文案后按文案分组。

用法：python tools/diag/pp_diag_survey.py [file ...]
默认盘点 src/preproc.c。
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

CALL_RE = re.compile(r"\b(diag_(?:error|warn|note)(?:_[a-z]+)*)\s*\(")
STR_LIT = re.compile(r'"((?:[^"\\]|\\.)*)"')


MASK = re.compile(r'"(?:[^"\\\n]|\\.)*"|\'(?:[^\'\\\n]|\\.)*\'')


def strip_comments(src: str) -> str:
    """把注释替换成空格（保留换行），偏移与原文一一对应。

    手写状态机容易在 `')'` 这类字符常量上跑偏；这里只处理 `//` 与 `/* */`，
    字面量里的注释符号靠 MASK 先占位避免误判。
    """
    def blank(m):
        return '"' + " " * (len(m.group(0)) - 2) + '"'

    masked = MASK.sub(blank, src)
    out = list(masked)
    i, n = 0, len(masked)
    while i < n:
        if masked.startswith("//", i):
            while i < n and masked[i] != "\n":
                out[i] = " "
                i += 1
            continue
        if masked.startswith("/*", i):
            out[i] = out[i + 1] = " "
            i += 2
            while i + 1 < n and not masked.startswith("*/", i):
                if masked[i] != "\n":
                    out[i] = " "
                i += 1
            if i + 1 < n:
                out[i] = out[i + 1] = " "
                i += 2
            continue
        i += 1
    return "".join(out)


def calls(text: str, raw: str = None):
    """在去掉注释的等长文本里定位调用，从原文（raw）取实参以保住字面量。"""
    raw = raw if raw is not None else text
    for m in CALL_RE.finditer(text):
        i = m.end()
        depth = 1
        while depth > 0 and i < len(text):
            if text[i] == "(":
                depth += 1
            elif text[i] == ")":
                depth -= 1
            i += 1
        body = raw[m.end():i - 1]
        line = text.count("\n", 0, m.start()) + 1
        yield line, m.group(1), body


def norm(body: str) -> str:
    """把实参里的字符串字面量拼起来，作为归一化文案。

    带码调用（`diag_error_c_at("PP075", ...)`）的首个字面量是诊断码，
    不是文案，先剥掉再拼接。
    """
    lits = STR_LIT.findall(body)
    if lits and re.fullmatch(r"[A-Z]{2}\d{3}", lits[0]):
        lits = lits[1:]
    joined = "".join(lits)
    return re.sub(r"\s+", " ", joined).strip()


def main(paths):
    rows = []
    for path in paths:
        raw = open(path, encoding="utf-8").read()
        text = strip_comments(raw)
        for line, fn, body in calls(text, raw):
            rows.append((path, line, fn, norm(body), re.sub(r"\s+", " ", body).strip()))

    # 按文案分组
    groups = {}
    for path, line, fn, msg, body in rows:
        groups.setdefault((fn.split("_")[1], msg), []).append((path, line))

    print(f"调用点总数: {len(rows)}  不同文案: {len(groups)}")
    for (level, msg), sites in sorted(groups.items(), key=lambda kv: (-len(kv[1]), kv[0])):
        print(f"[{level:5}] x{len(sites):<2} {msg!r}")
        for p, ln in sites:
            print(f"         {p}:{ln}")


if __name__ == "__main__":
    main(sys.argv[1:] or [os.path.join(ROOT, "src", "preproc.c")])
