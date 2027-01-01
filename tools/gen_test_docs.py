#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""生成与校验测试用例说明文档。

单一数据源：tests/test-cases.cmake（每个 CTest 用例一条 tatum_case_descr）。

用法：
    python tests/gen_test_docs.py           # 重新生成 docs/test-cases.md
    python tests/gen_test_docs.py --check   # 校验（CTest: test_docs_sync）

校验内容：
  1. 数据文件可解析：无重复用例、分组合法；
  2. 数据文件覆盖 tests/ 下 CMakeLists 注册的全部 CTest 用例，且无多余条目；
  3. 重新生成的 docs/test-cases.md 与已提交文档逐字节一致。
"""

import re
import sys
from pathlib import Path

import env_config  # noqa: F401

ROOT = Path(__file__).resolve().parent.parent
DATA = ROOT / "tests" / "test-cases.cmake"
DOC = ROOT / "docs" / "test-cases.md"

# 只扫描这些 CMakeLists 中的 add_test 注册
CMAKE_LISTS = [
    ROOT / "tests" / "CMakeLists.txt",
    ROOT / "tests" / "golden" / "CMakeLists.txt",
    ROOT / "tests" / "unit" / "CMakeLists.txt",
    ROOT / "tests" / "unit" / "nasm_macros" / "CMakeLists.txt",
]

GROUPS = ["正常用例", "错误用例", "单元测试", "检查脚本"]

# tatum_case_descr 记录：固定字段顺序，每个字段一行、双引号包裹
ENTRY_RE = re.compile(
    r"tatum_case_descr\(\s*"
    r"NAME\s+([A-Za-z0-9_]+)\s+"
    r"GROUP\s+\"([^\"]*)\"\s+"
    r"PURPOSE\s+\"([^\"]*)\"\s+"
    r"CONDITIONS\s+\"([^\"]*)\"\s+"
    r"RESULTS\s+\"([^\"]*)\"\s*\)"
)

DOC_HEADER = """---
title: 测试用例说明
doc_id: TESTCASES
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-15
category: quality
source_of_truth: false
---

# 测试用例说明

> 本文档由 `tests/gen_test_docs.py` 从 `tests/test-cases.cmake` 自动生成，请勿手工编辑；需要修改说明时改数据文件后重新生成（`python tests/gen_test_docs.py`）；同样的说明会渲染到 HTML 测试报告（`test-report` 目标）的用例详情页；新增、改名或删除测试用例时，必须同步维护 `tests/test-cases.cmake` 并重新生成本文档，CTest 用例 `test_docs_sync` 会强制校验覆盖与同步。

每个用例的说明包含三部分：

- **测试目的**：该用例验证的语言特性或错误处理行为。
- **测试条件**：输入文件、命令行参数、环境变量、期望文件与驱动脚本等运行条件。
- **可能出现的测试结果**：通过标准，以及失败时最可能的含义。

"""


def parse_entries(text):
    """解析数据文件，返回按出现顺序排列的 (name, group, purpose, conditions, results)。"""
    entries = []
    seen = set()
    for m in ENTRY_RE.finditer(text):
        name, group, purpose, conditions, results = m.groups()
        if name in seen:
            raise SystemExit(f"test-cases.cmake 中用例 {name} 重复定义")
        seen.add(name)
        if group not in GROUPS:
            raise SystemExit(
                f"用例 {name} 的分组 {group!r} 非法（应为 {'/'.join(GROUPS)}）")
        entries.append((name, group, purpose, conditions, results))
    return entries


def split_cmake_items(src, lists):
    """按空白拆分 CMake 列表项（尊重双引号），并展开 ${VAR} 引用。"""
    items = []
    cur = ""
    in_q = False
    for ch in src:
        if in_q:
            if ch == '"':
                in_q = False
            else:
                cur += ch
        elif ch == '"':
            in_q = True
        elif ch.isspace():
            if cur:
                items.append(cur)
                cur = ""
        else:
            cur += ch
    if cur:
        items.append(cur)
    out = []
    for it in items:
        m = re.fullmatch(r"\$\{([A-Za-z0-9_]+)\}", it)
        if m and m.group(1) in lists:
            out.extend(lists[m.group(1)])
        else:
            out.append(it)
    return out


_SET_RE = re.compile(r"(?m)^[ \t]*set\(\s*([A-Za-z0-9_]+)\s+")


def parse_set_lists(text):
    """解析文件中的 set(NAME ...) 列表变量（支持跨行与带引号项）。"""
    lists = {}
    for m in _SET_RE.finditer(text):
        name = m.group(1)
        j = m.end()
        depth = 1
        n = len(text)
        while j < n and depth:
            if text[j] == "(":
                depth += 1
            elif text[j] == ")":
                depth -= 1
            j += 1
        lists[name] = split_cmake_items(text[m.end():j - 1], lists)
    return lists


_FOREACH_RE = re.compile(
    r"foreach\s*\(\s*(\w+)\s+(.*?)\)([\s\S]*?)\n\s*endforeach\s*\(([^)]*)\)"
)
# 直接注册的用例名（捕获后不得还有字面量或 ${ 拼出的更长名字，
# 以排除 foreach 模板 add_test(NAME golden_${c}) 的前缀伪匹配）
_ADD_TEST_NAME_RE = re.compile(r"add_test\s*\(\s*NAME\s+([A-Za-z0-9_]+)(?![A-Za-z0-9_]*\$\{)")
# foreach 内的名字模板，如 golden_${c} 或 ${t}
_TMPL_RE = re.compile(
    r"add_test\s*\(\s*NAME\s+([^\s()]*\$\{[A-Za-z0-9_]+\}[^\s()]*)")


def collect_test_names(text, lists):
    """从 CMakeLists 文本收集注册的全部 CTest 用例名。

    支持两种形式：直接 add_test(NAME xxx)，以及 foreach 循环内以
    ${var} 拼出的名字（如 add_test(NAME golden_${c})）。模板中的
    ${token} 一律替换为循环项的名字部分；循环项为 name:pattern 形式
    时取冒号前的名字。
    """
    names = []
    for m in _FOREACH_RE.finditer(text):
        _, item_src, body, _ = m.groups()
        for it in split_cmake_items(item_src, lists):
            base = it.split(":", 1)[0]
            for t in _TMPL_RE.finditer(body):
                names.append(re.sub(r"\$\{[A-Za-z0-9_]+\}", base, t.group(1)))
    for m in _ADD_TEST_NAME_RE.finditer(text):
        names.append(m.group(1))
    return names


def render(entries):
    parts = [DOC_HEADER]
    for group in GROUPS:
        group_entries = [e for e in entries if e[1] == group]
        if not group_entries:
            continue
        parts.append(f"## {group}\n\n")
        for name, _, purpose, conditions, results in group_entries:
            parts.append(f"### {name}\n\n")
            parts.append(f"- **测试目的**：{purpose}\n")
            parts.append(f"- **测试条件**：{conditions}\n")
            parts.append(f"- **可能出现的测试结果**：{results}\n\n")
    return "".join(parts)


def check():
    errors = []
    data = DATA.read_text(encoding="utf-8")
    entries = parse_entries(data)

    registered = []
    for path in CMAKE_LISTS:
        text = path.read_text(encoding="utf-8")
        lists = parse_set_lists(text)
        registered.extend(collect_test_names(text, lists))
    reg_set = set(registered)
    if len(registered) != len(reg_set):
        errors.append("CMakeLists 中注册了同名用例")
    entry_set = {e[0] for e in entries}
    missing = sorted(reg_set - entry_set)
    extra = sorted(entry_set - reg_set)
    if missing:
        errors.append("以下用例已注册但缺少说明：" + ", ".join(missing))
    if extra:
        errors.append("以下用例写了说明但未注册：" + ", ".join(extra))

    if DOC.exists():
        want = render(entries)
        got = DOC.read_text(encoding="utf-8")
        if got != want:
            errors.append(
                f"{DOC.relative_to(ROOT)} 与数据文件不同步，"
                "请运行 python tests/gen_test_docs.py 重新生成")
    else:
        errors.append(f"{DOC.relative_to(ROOT)} 不存在")

    if errors:
        for e in errors:
            print("FAIL:", e)
        return 1
    print(f"OK: {len(reg_set)} 个注册用例均有说明，文档已同步")
    return 0


def main():
    if "--check" in sys.argv:
        return check()
    data = DATA.read_text(encoding="utf-8")
    entries = parse_entries(data)
    DOC.write_bytes((render(entries)).encode("utf-8"))
    print(f"已生成 {DOC.relative_to(ROOT)}：{len(entries)} 个用例")
    return 0


if __name__ == "__main__":
    sys.exit(main())
