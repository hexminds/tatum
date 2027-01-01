#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""语料差分测试：真 tatum（C 实现）vs lexer-dfa.js（δ 解释器）。

对 tests/lexer_diff/corpus.json 的每条见证输入：
  - C 侧：tatum --dump-tokens <临时文件>（文本模式打开，
    语料不含 \\r，两侧字节一致）
  - JS 侧：node docs/web/js/lexer-dfa-cli.js <stdin 传入同一见证字节>
比较退出码一致、stdout（记号转储）逐字节一致；词法失败时只比较出错位置
之前的记号前缀（tatum 有词法恢复、报错后继续扫，δ 解释器模拟纯 DFA、遇错
即停），再比较首条诊断的行、列与文案。

Node 不可用时以 77 退出（CTest SKIP_RETURN_CODE）。任何不一致退出 1。
"""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

REPO = os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__))))
CORPUS = os.path.join(REPO, "tests", "lexer_diff", "corpus.json")
CLI = os.path.join(REPO, "docs", "web", "js", "lexer-dfa-cli.js")

# 诊断行可能带稳定错误码（ADR-0056）：`file:line:col: error[LX003]: msg`。
# 码只在 C 侧存在（JS 演示器不带码），因此解析时把 `[码]` 整段吃掉，
# 两边比对的仍只是「位置 + 消息正文」——差分口径不变。
C_ERR_RE = re.compile(r":(\d+):(\d+): error(?:\[[A-Z]{2}\d{3}\])?: (.*)$", re.M)


def run_c(tatum, witness):
    with tempfile.NamedTemporaryFile("wb", suffix=".asm", delete=False) as f:
        f.write(witness.encode("utf-8"))
        path = f.name
    try:
        p = subprocess.run([tatum, "--dump-tokens", path],
                           capture_output=True)
        err = p.stderr.decode("utf-8", "replace").replace("\r\n", "\n")
        return p.returncode, p.stdout, err
    finally:
        os.unlink(path)


def run_js(witness):
    p = subprocess.run(["node", CLI], input=witness.encode("utf-8"),
                       capture_output=True)
    return p.returncode, p.stdout, p.stderr.decode("utf-8", "replace")


def c_error(stderr):
    m = C_ERR_RE.search(stderr)
    if not m:
        return None
    return (int(m.group(1)), int(m.group(2)), m.group(3))


def js_error(stderr):
    m = C_ERR_RE.search(stderr)
    if not m:
        return None
    return (int(m.group(1)), int(m.group(2)), m.group(3))


TOK_RE = re.compile(r"^(\d+):(\d+) ")


def before_error(dump, line, col):
    """截取出错位置之前的记号行（dump 已按 \\n 归一化）。

    出错位置上的记号也算「恢复产物」——非法字面量会产出一个值为 0 的记号、
    未结束字符串会产出一个空串记号，DFA 侧都没有，故一并截掉。
    """
    keep = []
    for row in dump.decode("utf-8", "replace").splitlines(True):
        m = TOK_RE.match(row)
        if m and (int(m.group(1)), int(m.group(2))) >= (line, col):
            break
        keep.append(row)
    return "".join(keep).encode("utf-8")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    args = ap.parse_args()

    if shutil.which("node") is None:
        print("diff_lexer_dfa: node not found, skipping", file=sys.stderr)
        return 77

    with open(CORPUS, encoding="utf-8") as f:
        witnesses = json.load(f)

    for i, w in enumerate(witnesses):
        rc_c, out_c, err_c = run_c(args.tatum, w)
        rc_j, out_j, err_j = run_js(w)
        # C 侧 stdout 为 Windows 文本模式，\n 被翻译为 \r\n；按
        # run_case.cmake 的惯例归一化后逐字节比较
        out_c = out_c.replace(b"\r\n", b"\n")
        if rc_c != rc_j:
            print("diff_lexer_dfa: FAIL: exit code mismatch for witness %d "
                  "%r\n  C rc=%d stderr=%r\n  JS rc=%d stderr=%r"
                  % (i, w, rc_c, err_c, rc_j, err_j), file=sys.stderr)
            return 1
        e_c = None
        if rc_c != 0:
            e_c = c_error(err_c)
            if e_c is None:
                print("diff_lexer_dfa: FAIL: C diagnostic not in "
                      "file:line:col: error: format for witness %d %r\n"
                      "  stderr=%r" % (i, w, err_c), file=sys.stderr)
                return 1
            # 出错见证只比「出错位置之前」的记号前缀：tatum 在报错后继续扫
            # （ADR-0039 D2 词法恢复），而 δ 解释器模拟的是纯 DFA、遇错即停。
            # 恢复行为不是 DFA 的一部分，另由 golden 与单测钉住。
            out_c = before_error(out_c, e_c[0], e_c[1])
        if out_c != out_j:
            print("diff_lexer_dfa: FAIL: token dump mismatch for witness %d "
                  "%r\n--- C ---\n%s--- JS ---\n%s"
                  % (i, w, out_c.decode("utf-8", "replace"),
                     out_j.decode("utf-8", "replace")), file=sys.stderr)
            return 1
        if rc_c != 0:
            e_j = js_error(err_j)
            if e_j is None:
                print("diff_lexer_dfa: FAIL: JS diagnostic not in "
                      "file:line:col: error: format for witness %d %r\n"
                      "  stderr=%r" % (i, w, err_j), file=sys.stderr)
                return 1
            if e_c != e_j:
                print("diff_lexer_dfa: FAIL: diagnostic mismatch for witness "
                      "%d %r\n  C error=%r\n  JS error=%r"
                      % (i, w, e_c, e_j), file=sys.stderr)
                return 1

    print("diff_lexer_dfa: OK (%d witnesses, dumps byte-identical)" %
          len(witnesses))
    return 0


if __name__ == "__main__":
    sys.exit(main())
