#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""词法 DFA 生成器一致性检查（只读，在临时目录重新生成）。

1. 把 tools/lexer-dfa.json 复制到临时目录，重新运行 tools/gen_lexer_dfa.py，
   生成的四个制品必须与仓库内已提交产物逐字节一致：
   - docs/web/js/lexer-dfa.js
   - tests/lexer_diff/corpus.json
   - docs/img/lexer-dfa.svg
   - docs/syntax-v0.1.md 的 AUTOGEN 区域（两侧均无标记时视为一致）
2. 非法数据必须被干净拒绝（报错退出 1，而不是生成坏制品）：
   - 未知字符类
   - 转移缺少见证
   - 存在没有出边的孤立状态
"""

import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GEN = os.path.join(REPO, "tools", "gen_lexer_dfa.py")
JSON = os.path.join(REPO, "tools", "lexer-dfa.json")

sys.path.insert(0, os.path.join(REPO, "tools"))
import gen_lexer_dfa  # noqa: E402


def region(text):
    """提取 AUTOGEN 区域；无标记返回 None。"""
    m = re.search(re.escape(gen_lexer_dfa.MARK_START) + r"(.*?)" +
                  re.escape(gen_lexer_dfa.MARK_END), text, re.DOTALL)
    return m.group(1) if m else None


def read(path):
    with io.open(path, encoding="utf-8") as f:
        return f.read()


def check(cond, msg):
    if not cond:
        print("check_lexer_dfa: FAIL: %s" % msg, file=sys.stderr)
        sys.exit(1)


def main():
    # ---- 1. 再生成一致性 ----
    with tempfile.TemporaryDirectory() as tmp:
        os.makedirs(os.path.join(tmp, "tools"))
        shutil.copy(JSON, os.path.join(tmp, "tools", "lexer-dfa.json"))
        doc_copy = os.path.join(tmp, "syntax-v0.1.md")
        shutil.copy(os.path.join(REPO, "docs", "syntax-v0.1.md"), doc_copy)
        rc = subprocess.run(
            [sys.executable, GEN, "--root", tmp, "--doc-copy", doc_copy],
            capture_output=True, text=True)
        check(rc.returncode == 0,
              "generator failed: %s" % rc.stderr.strip())

        pairs = [
            ("docs/web/js/lexer-dfa.js", "docs/web/js/lexer-dfa.js"),
            ("tests/lexer_diff/corpus.json", "tests/lexer_diff/corpus.json"),
            ("docs/img/lexer-dfa.svg", "docs/img/lexer-dfa.svg"),
        ]
        for rel, repo_rel in pairs:
            got = read(os.path.join(tmp, rel))
            want = read(os.path.join(REPO, repo_rel))
            check(got == want,
                  "%s differs from regenerated output (%d vs %d bytes)"
                  % (repo_rel, len(want), len(got)))
        repo_doc = read(os.path.join(REPO, "docs", "syntax-v0.1.md"))
        tmp_doc = read(doc_copy)
        repo_region = region(repo_doc)
        check(repo_region is not None,
              "docs/syntax-v0.1.md missing AUTOGEN:lexer-dfa markers "
              "(§2.5 transition tables lost)")
        check(region(tmp_doc) == repo_region,
              "docs/syntax-v0.1.md AUTOGEN region differs from regenerated")

    # ---- 2. 非法数据被拒绝 ----
    data = json.loads(read(JSON))

    def expect_reject(mutate, needle):
        d = json.loads(json.dumps(data))
        mutate(d)
        with tempfile.TemporaryDirectory() as tmp:
            os.makedirs(os.path.join(tmp, "tools"))
            path = os.path.join(tmp, "tools", "lexer-dfa.json")
            with io.open(path, "w", encoding="utf-8") as f:
                json.dump(d, f, ensure_ascii=False)
            rc = subprocess.run(
                [sys.executable, GEN, "--root", tmp],
                capture_output=True, text=True)
            check(rc.returncode != 0,
                  "invalid data was not rejected (%s)" % needle)
            check(needle in rc.stderr,
                  "rejection message missing %r: %s" % (needle, rc.stderr))

    expect_reject(lambda d: d["transitions"][0].update({"on": "bogus"}),
                  "unknown char class")
    expect_reject(lambda d: d["transitions"][0].pop("witness"),
                  "without witness")
    expect_reject(lambda d: d["states"].append(
        {"id": "ORPHAN", "name": "孤立", "group": "main", "x": 0, "y": 0,
         "desc": "无出边"}), "no outgoing transitions")

    print("check_lexer_dfa: OK (regeneration identical; invalid data rejected)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
