#!/usr/bin/env python3
"""语料差分测试：真 tatum（C 实现）vs lexer-dfa.js（δ 解释器）。

对 tests/lexer_diff/corpus.json 的每条见证输入：
  - C 侧：tatum --frontend=lang --dump-tokens <临时文件>（文本模式打开，
    语料不含 \\r，两侧字节一致）
  - JS 侧：node docs/web/js/lexer-dfa-cli.js <stdin 传入同一见证字节>
比较退出码一致、stdout（记号转储）逐字节一致；词法失败时再比较
诊断的行、列与文案（C 侧从 stderr 提取 file:line:col: error: msg）。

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

C_ERR_RE = re.compile(r":(\d+):(\d+): error: (.*)$")


def run_c(tatum, witness):
    with tempfile.NamedTemporaryFile("wb", suffix=".tasm", delete=False) as f:
        f.write(witness.encode("utf-8"))
        path = f.name
    try:
        p = subprocess.run([tatum, "--frontend=lang", "--dump-tokens", path],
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
        if out_c != out_j:
            print("diff_lexer_dfa: FAIL: token dump mismatch for witness %d "
                  "%r\n--- C ---\n%s--- JS ---\n%s"
                  % (i, w, out_c.decode("utf-8", "replace"),
                     out_j.decode("utf-8", "replace")), file=sys.stderr)
            return 1
        if rc_c != 0:
            e_c = c_error(err_c)
            e_j = js_error(err_j)
            if e_c is None:
                print("diff_lexer_dfa: FAIL: C diagnostic not in "
                      "file:line:col: error: format for witness %d %r\n"
                      "  stderr=%r" % (i, w, err_c), file=sys.stderr)
                return 1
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
