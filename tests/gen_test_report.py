#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""运行 CTest 并生成自包含的 HTML 测试报告。

版式模板在 tests/report/ 下（template.html 为总览页、case.template.html 为
用例详情页），本脚本只做取数、拼装与写盘，不内嵌样式，改版式直接改模板。

用法：
    python tests/gen_test_report.py                      # build/debug 的 Debug 全量
    python tests/gen_test_report.py --build-dir build/release  # Release 树
    python tests/gen_test_report.py --build-dir build-dev
    python tests/gen_test_report.py --no-run             # 复用已有 junit.xml 重新渲染
    python tests/gen_test_report.py --strict             # 有失败用例时以非零码退出

输出：tests/report/index.html 与 tests/report/cases/<用例名>.html
（两者都在 .gitignore 中，属构建产物。）

即使存在失败的测试也会生成报告；默认退出码 0，加 --strict 才随 ctest 失败。
"""

import argparse
import datetime
import json
import os
import re
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
# 说明数据与 docs/test-cases.md 共用同一解析器（单一数据源）
from gen_test_docs import parse_entries  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
TESTS_DIR = ROOT / "tests"
REPORT_DIR = TESTS_DIR / "report"
TEMPLATE = REPORT_DIR / "template.html"
CASE_TEMPLATE = REPORT_DIR / "case.template.html"
GOLDEN_CMAKE = TESTS_DIR / "golden" / "CMakeLists.txt"

# 含 '#' 指令的 lang 用例源文件后缀为 .ttm，其余 golden 用例为 .asm（ADR-0259 D1）
TTM_CASES = {
    "lang_basic",
    "lang_doc",
    "lang_dump_tokens",
    "lang_break_outside",
    "lang_multi_exec",
    "lang_multi_parse",
    "lang_redefinition",
    "lang_trace",
}

# 类型分布条的固定顺序与配色类: (标签, css 类)
TYPE_ORDER = [("单元", "unit"), ("宏", "macro"), ("Golden 正常", "golden"), ("Golden 错误", "fail")]


# ============================================================
# 外部命令
# ============================================================


def resolve_ctest(explicit):
    """优先用显式参数，其次 PATH，最后从 VS 安装目录里找。"""
    if explicit:
        return explicit
    found = shutil.which("ctest")
    if found:
        return found
    vswhere = Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")) / \
        "Microsoft Visual Studio" / "Installer" / "vswhere.exe"
    if vswhere.exists():
        res = subprocess.run(
            [str(vswhere), "-latest", "-products", "*",
             "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
             "-property", "installationPath"],
            capture_output=True, text=True, check=False)
        install = res.stdout.strip()
        if install:
            bin_dir = Path(install) / "Common7" / "IDE" / "CommonExtensions" / \
                "Microsoft" / "CMake" / "CMake" / "bin"
            for candidate in sorted(bin_dir.glob("ctest.exe")):
                return str(candidate)
    raise SystemExit("未找到 ctest：请用 --ctest 指定路径，或先激活 VS 环境")


def detect_config(build_dir):
    """从 CMakeCache.txt 读 CMAKE_BUILD_TYPE（单配置预设把配置固化在树里）。

    读不到时返回空串，报告里显示「（单配置）」。
    """
    cache = build_dir / "CMakeCache.txt"
    if not cache.exists():
        return ""
    for line in cache.read_text(encoding="utf-8", errors="replace").splitlines():
        if line.startswith("CMAKE_BUILD_TYPE:"):
            value = line.split("=", 1)[-1].strip()
            return value if value and value != "UNINITIALIZED" else ""
    return ""


def ctest_args(ctest, build_dir):
    return [ctest, "--test-dir", str(build_dir)]


def run_ctest(ctest, build_dir, junit):
    """跑全量 ctest 并落 JUnit XML；返回 ctest 退出码。"""
    junit.parent.mkdir(parents=True, exist_ok=True)
    cmd = ctest_args(ctest, build_dir) + ["--output-junit", str(junit)]
    print("运行测试：" + " ".join(cmd), flush=True)
    # stdin 接 /dev/null：个别用例会读 stdin，继承终端会在无人输入时挂住
    # （与 tools/build.py --test 的 stdin=DEVNULL 同一口径）。
    res = subprocess.run(cmd, stdin=subprocess.DEVNULL, check=False)
    return res.returncode


def load_commands(ctest, build_dir):
    """ctest --show-only=json-v1：取每个用例展开生成器表达式后的命令行。

    取不到时返回空表，报告只是不显示命令面板，不影响其余部分。
    """
    cmd = ctest_args(ctest, build_dir) + ["--show-only=json-v1"]
    try:
        res = subprocess.run(cmd, capture_output=True, text=True,
                             stdin=subprocess.DEVNULL, check=False)
    except OSError:
        return {}
    if res.returncode != 0 or not res.stdout.strip():
        return {}
    try:
        data = json.loads(res.stdout)
    except json.JSONDecodeError:
        return {}
    out = {}
    for test in data.get("tests", []):
        name = test.get("name")
        if name:
            out[name] = list(test.get("command") or [])
    return out


# ============================================================
# 数据来源
# ============================================================


def load_descriptions():
    """用例说明：tests/test-cases.cmake（与 docs/test-cases.md 同源）。"""
    text = (TESTS_DIR / "test-cases.cmake").read_text(encoding="utf-8")
    return {name: (group, purpose, cond, results)
            for name, group, purpose, cond, results in parse_entries(text)}


def load_fail_patterns():
    """错误用例的期望报错片段：tests/golden/CMakeLists.txt 的 GOLDEN_FAIL_CASES。"""
    text = GOLDEN_CMAKE.read_text(encoding="utf-8")
    m = re.search(r"set\(GOLDEN_FAIL_CASES\b(.*?)\n\)", text, re.S)
    if not m:
        return {}
    return dict(re.findall(r'"(fail_[A-Za-z0-9_]+):([^"]*)"', m.group(1)))


def load_junit(path):
    """解析 JUnit XML，返回用例列表（顺序即 ctest 定义顺序）。"""
    root = ET.parse(str(path)).getroot()
    cases = []
    for node in root.iter():
        # 兼容带命名空间的 JUnit（部分 ctest/CI 会给根节点加默认命名空间）
        if node.tag.split("}")[-1] != "testcase":
            continue
        name = node.get("name") or "unknown"
        sec = node.get("time") or "0"
        stdout = ""
        detail = ""
        status = "pass"
        for child in node:
            tag = child.tag.split("}")[-1]
            if tag == "system-out":
                stdout = (child.text or "").strip()
            elif tag == "failure":
                status = "fail"
                detail = child.get("message") or ""
                body = (child.text or "").strip()
                if body:
                    detail = f"{detail}\n{body}" if detail else body
            elif tag == "skipped":
                status = "skip"
        cases.append({
            "name": name,
            "status": status,
            "ms": seconds_to_ms(sec),
            "stdout": stdout,
            "detail": detail,
        })
    return cases


# ============================================================
# 文本与时间格式化
# ============================================================


def esc(text):
    """与既有报告一致的转义集合（不把单引号转成实体，便于阅读产物）。"""
    return (text.replace("&", "&amp;").replace("<", "&lt;")
                .replace(">", "&gt;").replace('"', "&quot;"))


def seconds_to_ms(sec):
    """秒 → 毫秒整数，按 CMake 版口径截断到毫秒（不四舍五入）。"""
    try:
        return int(float(sec) * 1000)
    except ValueError:
        return 0


def format_ms(ms):
    if ms >= 1000:
        return f"{ms // 1000}.{ms % 1000:03d} s"
    return f"{ms} ms"


def shell_quote(arg):
    """为空或含空白/引号/壳层特殊字符时加双引号。"""
    if arg == "" or re.search(r'[ "&|<>^]', arg):
        return '"' + arg.replace('"', '\\"') + '"'
    return arg


def case_type(name):
    if name.startswith("macro_"):
        return "宏"
    if name.startswith("golden_fail_"):
        return "Golden 错误"
    if name.startswith("golden_"):
        return "Golden 正常"
    if name.startswith("test_"):
        return "单元"
    return "其他"


# ============================================================
# 用例详情片段
# ============================================================


def code_block(path):
    """读文件渲染成带标题的代码块；不存在时给空串。"""
    if not path.exists():
        return ""
    rel = path.relative_to(ROOT).as_posix()
    return f"<div class=\"fname\">{rel}</div>\n<pre class=\"code\">{esc(path.read_text(encoding='utf-8', errors='replace'))}</pre>\n"


def case_inputs(name):
    blocks = ""
    if name.startswith("golden_"):
        case = name[len("golden_"):]
        ext = ".ttm" if case in TTM_CASES else ".asm"
        for path in (TESTS_DIR / "golden" / "cases" / f"{case}{ext}",
                     TESTS_DIR / "golden" / "fail_cases" / f"{case}{ext}"):
            blocks += code_block(path)
    elif name.startswith("test_"):
        blocks += code_block(TESTS_DIR / "unit" / f"{name}.c")
    elif name.startswith("macro_"):
        blocks += code_block(TESTS_DIR / "unit" / "nasm_macros" / f"test_{name[len('macro_'):]}.c")
    return blocks


def expected_html(name, fail_patterns):
    if name.startswith("golden_"):
        case = name[len("golden_"):]
        exp = TESTS_DIR / "golden" / "expected" / f"{case}.asm"
        if exp.exists():
            return f"<pre class=\"code\">{esc(exp.read_text(encoding='utf-8', errors='replace'))}</pre>\n"
        if case in fail_patterns:
            return ("<pre class=\"code reason\">"
                    f"应非零退出，且 stderr 匹配：{esc(fail_patterns[case])}</pre>\n")
        return ""
    if name.startswith("test_") or name.startswith("macro_"):
        return "<pre class=\"code reason\">单元测试内部断言，期望全部检查通过</pre>\n"
    return ""


def actual_html(name, stdout, build_dir):
    if name.startswith("golden_"):
        case = name[len("golden_"):]
        out = build_dir / "tests" / "golden" / f"{case}.out"
        if out.exists():
            return f"<pre class=\"code\">{esc(out.read_text(encoding='utf-8', errors='replace'))}</pre>\n"
    if stdout:
        return f"<pre class=\"code\">{esc(stdout)}</pre>\n"
    return "<pre class=\"code reason\">（无输出）</pre>\n"


def description_panel(name, descriptions):
    entry = descriptions.get(name)
    if not entry:
        return ""
    _, purpose, conditions, results = entry
    return (
        "  <section class=\"panel\">\n    <h2>用例说明</h2>\n    <div class=\"detail-body\">\n"
        f"      <p class=\"desc\"><strong>测试目的：</strong>{esc(purpose)}</p>\n"
        f"      <p class=\"desc\"><strong>测试条件：</strong>{esc(conditions)}</p>\n"
        f"      <p class=\"desc\"><strong>可能出现的测试结果：</strong>{esc(results)}</p>\n"
        "    </div>\n  </section>\n")


# ============================================================
# 命令行推导
# ============================================================


def join_command(argv):
    return " ".join(shell_quote(a) for a in argv)


def ctest_command(name, ctest, build_dir):
    return (f"{shell_quote(ctest)} --test-dir {shell_quote(str(build_dir))}"
            f" -R \"^{name}$\" --output-on-failure")


# 与 tests/golden/run_case.cmake、run_fail.cmake 里的 ARGS 判据必须一字不差：
# 那两个脚本在「没点名方言或执行模式」时补的是 `--syntax=nasm -E`（ADR-0260：
# 宏系统绑定到 --syntax，这套 golden 比较的是 NASM 方言的 % 预处理文本）。
# 这里若漏了这条补全，报告就会显示一条**从未执行过**的命令。
DIALECT_GIVEN_RE = re.compile(
    r"--syntax|--no-preprocess|--preprocess|--emit-asm|--dump-tokens|--disasm"
    r"|--emit-doc|-M|--dependencies|(^| )-E( |$)")


def with_default_dialect(args):
    """复现 run_case.cmake / run_fail.cmake 的补全：未点名方言就补 `--syntax=nasm -E`。"""
    if DIALECT_GIVEN_RE.search(" ".join(args)):
        return list(args)
    return ["--syntax=nasm", "-E", *args]


def run_command(name, ctx):
    """从 ctest 命令数组还原「实际执行的命令」。

    驱动脚本走 -D 参数，按脚本内部的真实拼装顺序展开成人能读的命令行
    （含脚本自己补的参数——不补就会显示出一条没跑过的命令）；其他用例
    （单元/宏/直接调 CLI）原样拼接。
    """
    commands = ctx["commands"]
    is_windows = ctx["is_windows"]
    build_dir = Path(ctx["build_dir"])

    argv = commands.get(name)
    if not argv:
        return ""

    script = ""
    for i, arg in enumerate(argv):
        if arg == "-P" and i + 1 < len(argv):
            script = Path(argv[i + 1]).name

    if not script:
        return join_command(argv)

    drv = {}
    for arg in argv:
        m = re.match(r"^-D([A-Za-z_][A-Za-z0-9_]*)=(.*)$", arg, re.S)
        if m:
            drv[m.group(1)] = m.group(2)

    def cmake_list(key):
        return [item for item in drv.get(key, "").split(";") if item]

    def cd_prefix(wd):
        if not wd:
            return ""
        return f'cd /d "{wd}" && ' if is_windows else f'cd "{wd}" && '

    prefix = ""
    if drv.get("ENV_NAME"):
        if is_windows:
            prefix += f'set "{drv["ENV_NAME"]}={drv.get("ENV_VALUE", "")}" && '
        else:
            prefix += f'{drv["ENV_NAME"]}={drv.get("ENV_VALUE", "")} '
    # run_default 的进程 cwd 是 OUT_DIR（不是 WORKING_DIR），单独处理。
    if script != "run_default.cmake":
        prefix += cd_prefix(drv.get("WORKING_DIR"))

    exe = shell_quote(drv.get("EXE", ""))

    if script in ("run_case.cmake", "run_fail.cmake"):
        case = drv.get("COPY_CASE") or drv.get("CASE", "")
        args = with_default_dialect(cmake_list("ARGS"))
        line = exe
        for item in args:
            line += " " + shell_quote(item)
        if script == "run_case.cmake":
            line += " -o " + shell_quote(drv.get("OUT", ""))
        if drv.get("NO_CASE"):
            pass  # 「缺输入文件」用例：脚本不追加输入参数
        elif drv.get("USE_STDIN"):
            line += " - " + shell_quote(case)
        else:
            line += " " + shell_quote(case)
        if script == "run_case.cmake":
            for item in cmake_list("ARGS_POST"):
                line += " " + shell_quote(item)
    elif script == "run_deps.cmake":
        line = exe + " -M"
        for item in cmake_list("ARGS"):
            line += " " + shell_quote(item)
        if drv.get("DEPS_OUT"):
            line += " -o " + shell_quote(drv["DEPS_OUT"])
        line += " " + shell_quote(drv.get("CASE", ""))
    elif script in ("run_pipeline.cmake", "run_pipeline_fail.cmake"):
        # 两段式：前段出中间 `.pp`、后段汇编它。中间文件与产物默认落在
        # `build/tests/golden/<stem>.pp|.bin`（脚本里的 CMAKE_CURRENT_BINARY_DIR）。
        corpus = drv.get("CASE", "")
        stem = drv.get("STEM") or Path(corpus).stem
        golden_bin = build_dir / "tests" / "golden"
        # 统一用正斜杠：与 CMake 传进来的 OUT/OUT_DIR 视觉一致（Windows 上
        # Path 拼接默认给反斜杠，同一屏里两种分隔符会让复制粘贴变难）。
        pp = (golden_bin / f"{stem}.pp").as_posix()
        args1 = cmake_list("ARGS1") or ["--syntax=nasm", "-E"]
        if script == "run_pipeline.cmake":
            out = drv.get("OUT") or (golden_bin / f"{stem}.bin").as_posix()
        else:
            out = (golden_bin / f"{stem}.out").as_posix()
        stage1 = exe
        for item in args1:
            stage1 += " " + shell_quote(item)
        stage1 += " -o " + shell_quote(pp) + " " + shell_quote(corpus)
        stage2 = exe
        for item in cmake_list("ARGS2"):
            stage2 += " " + shell_quote(item)
        stage2 += " -o " + shell_quote(out) + " " + shell_quote(pp)
        line = stage1 + " && " + stage2
    elif script == "run_default.cmake":
        # 不给 -o、不给 --syntax；cwd 是 OUT_DIR，产物由输入名派生
        out_dir = drv.get("OUT_DIR", "")
        line = cd_prefix(out_dir) + exe + " " + shell_quote(drv.get("CASE", ""))
        return (prefix + line) if prefix else line
    elif script == "run_disasm.cmake":
        # 先现汇编成 flat binary（cwd 里按 basename 落盘），再反汇编它
        wd = drv.get("WORKING_DIR", "")
        bin_name = Path(drv.get("OUT", "")).name
        case_abs = drv.get("CASE", "")
        build_line = (exe + " --no-config -f bin -o "
                      + shell_quote(bin_name) + " " + shell_quote(case_abs))
        dis_line = exe + " --disasm " + shell_quote(bin_name)
        for item in cmake_list("ARGS"):
            dis_line += " " + shell_quote(item)
        line = build_line + " && " + dis_line
        if wd:
            line += f"    # cwd: {wd}"
    else:
        line = join_command(argv)
    return prefix + line



# ============================================================
# 渲染
# ============================================================


def case_page(case, ctx):
    name = case["name"]
    status = case["status"]
    status_text = "通过" if status == "pass" else ("跳过" if status == "skip" else "失败")
    status_cls = " bad" if status not in ("pass", "skip") else ""
    type_label = case_type(name)

    cmd_rows = ""
    rerun = ctest_command(name, ctx["ctest"], ctx["build_dir"])
    if rerun:
        cmd_rows += (
            "      <div class=\"fname\">重新运行本用例（ctest）</div>\n"
            "      <div class=\"cmdrow\">\n"
            f"        <pre class=\"code cmd\" id=\"cmd-ctest\">{esc(rerun)}</pre>\n"
            "        <div class=\"cmdbtns\">\n"
            "          <button type=\"button\" class=\"cmdbtn\" data-cmd=\"cmd-ctest\">复制命令</button>\n"
            "        </div>\n"
            "      </div>\n")
    executed = run_command(name, ctx)
    if executed:
        cmd_rows += (
            "      <div class=\"fname\">实际执行的命令</div>\n"
            "      <div class=\"cmdrow\">\n"
            f"        <pre class=\"code cmd\" id=\"cmd-run\">{esc(executed)}</pre>\n"
            "        <div class=\"cmdbtns\">\n"
            "          <button type=\"button\" class=\"cmdbtn\" data-cmd=\"cmd-run\">复制命令</button>\n"
            "        </div>\n"
            "      </div>\n")
    cmd_panel = ""
    if cmd_rows:
        cmd_panel = ("  <section class=\"panel\">\n    <h2>测试命令</h2>\n    <div class=\"detail-body\">\n"
                     f"{cmd_rows}    </div>\n  </section>\n")

    fail_panel = ""
    if status != "pass":
        fail_panel = ("  <section class=\"panel\">\n    <h2>失败信息</h2>\n    <div class=\"detail-body\">\n"
                      f"<pre>{esc(case['detail'] or '（无输出）')}</pre>    </div>\n  </section>\n")

    return (
        "<main class=\"wrap\">\n"
        "<header class=\"hero\">\n"
        f"  <h1>{esc(name)}<span class=\"badge{status_cls}\">{status_text}</span></h1>\n"
        f"  <p class=\"meta\">类型：{esc(type_label)} · 耗时：{format_ms(case['ms'])} · "
        "<a class=\"back\" href=\"../index.html\">返回测试报告</a></p>\n"
        "</header>\n"
        f"{description_panel(name, ctx['descriptions'])}{cmd_panel}"
        "  <section class=\"panel\">\n"
        "    <h2>输入文件</h2>\n"
        "    <div class=\"detail-body\">\n"
        f"{case_inputs(name)}    </div>\n"
        "  </section>\n"
        "  <section class=\"panel\">\n"
        "    <h2>期望结果 / 实际输出</h2>\n"
        "    <div class=\"detail-body\">\n"
        "      <div class=\"diff\">\n"
        "        <div class=\"col\"><div class=\"colhead\">期望结果</div>\n"
        f"{expected_html(name, ctx['fail_patterns'])}        </div>\n"
        "        <div class=\"col\"><div class=\"colhead\">实际输出</div>\n"
        f"{actual_html(name, case['stdout'], ctx['build_dir'])}        </div>\n"
        "      </div>\n"
        "    </div>\n"
        "  </section>\n"
        f"{fail_panel}</main>\n")


def case_row(case):
    name = case["name"]
    status = case["status"]
    type_label = esc(case_type(name))
    type_cell = (f"<span class=\"type\" data-type=\"{type_label}\" "
                 f"title=\"点击仅显示该类型\">{type_label}</span>")
    name_cell = (f"<a class=\"case-link\" href=\"cases/{name}.html\" "
                 f"target=\"_blank\" rel=\"noopener\">{esc(name)}</a>")
    time_html = format_ms(case["ms"])
    pill = {"pass": "pass", "skip": "skip"}.get(status, "fail")
    label = {"pass": "通过", "skip": "跳过"}.get(status, "失败")

    if status == "pass" or status == "skip":
        row = ("<tr>\n"
               f"  <td><span class=\"pill {pill}\">{label}</span></td>\n"
               f"  <td>{type_cell}</td>\n"
               f"  <td class=\"name\">{name_cell}</td>\n"
               f"  <td class=\"num\">{time_html}</td>\n"
               "</tr>\n")
    else:
        row = ("<tr class=\"fail\">\n"
               f"  <td><span class=\"pill fail\">失败</span></td>\n"
               f"  <td>{type_cell}</td>\n"
               f"  <td class=\"name\">{name_cell}</td>\n"
               f"  <td class=\"num\">{time_html}</td>\n"
               "</tr>\n"
               "<tr class=\"fail\"><td colspan=\"4\"><details><summary>查看失败输出</summary>"
               f"<pre>{esc(case['detail'] or '（无输出）')}</pre></details></td></tr>\n")
    # 每个用例包在独立 tbody 中，分页/筛选/排序都按 tbody 粒度操作
    return (f"<tbody class=\"case-group\" data-type=\"{type_label}\" "
            f"data-status=\"{status}\" data-ms=\"{case['ms']}\">\n{row}</tbody>\n")


def type_bar(counts, total):
    segments = legend = tabs = ""
    kinds = 0
    for label, cls in TYPE_ORDER:
        cnt = counts.get(label, 0)
        if cnt <= 0 or total <= 0:
            continue
        tenths = (cnt * 1000 + total // 2) // total
        pct = f"{tenths // 10}.{tenths % 10}"
        kinds += 1
        segments += (f"<span class=\"seg {cls}\" data-type=\"{label}\" style=\"width: {pct}%\" "
                     f"title=\"{label}：{cnt} 个（{pct}%）\"></span>\n")
        legend += (f"<span class=\"item\" data-type=\"{label}\"><i class=\"dot {cls}\"></i>"
                   f"{label} <b>{cnt}</b>（{pct}%）</span>\n")
        tabs += (f"<button class=\"tab\" type=\"button\" role=\"tab\" data-type=\"{label}\">"
                 f"{label} <b>{cnt}</b></button>\n")
    tabs = (f"<button class=\"tab active\" type=\"button\" role=\"tab\" data-type=\"\">"
            f"全部 <b>{total}</b></button>\n") + tabs
    return segments, legend, tabs, kinds


def render(cases, ctx):
    total = len(cases)
    failed = sum(1 for c in cases if c["status"] == "fail")
    skipped = sum(1 for c in cases if c["status"] == "skip")
    passed = total - failed - skipped
    total_ms = sum(c["ms"] for c in cases)
    rate = (passed * 100 // total) if total else 0

    counts = {}
    for case in cases:
        counts[case_type(case["name"])] = counts.get(case_type(case["name"]), 0) + 1
    segments, legend, tabs, kinds = type_bar(counts, total)

    rows = "".join(case_row(c) for c in cases) or \
        "<tbody class=\"empty-group\"><tr><td colspan=\"4\" class=\"empty\">无</td></tr></tbody>\n"

    template = TEMPLATE.read_text(encoding="utf-8")
    values = {
        "BADGE_CLS": " bad" if failed else "",
        "RESULT_TEXT": "全部通过" if ctx["test_rc"] == 0 else "存在失败",
        "CONFIG": ctx["config"] or "（单配置）",
        "GENERATED": ctx["generated"],
        "TOTAL": str(total),
        "PASSED": str(passed),
        "FAILED": str(failed),
        "FAIL_CLS": " bad" if failed else "",
        "DURATION_HTML": format_ms(total_ms),
        "TYPE_KINDS": str(kinds),
        "TYPE_SEGMENTS": segments,
        "TYPE_LEGEND": legend,
        "TYPE_TABS": tabs,
        "RATE": str(rate),
        "ROWS": rows,
    }
    for key, value in values.items():
        template = template.replace("{{%s}}" % key, value)

    # 详情页复用总览页的内联样式，保持自包含（不引外部 css）
    style = re.search(r"<style>.*?</style>", template, re.S).group(0)
    case_tpl = CASE_TEMPLATE.read_text(encoding="utf-8")

    cases_dir = ctx["report"].parent / "cases"
    cases_dir.mkdir(parents=True, exist_ok=True)

    # 只清理「本次不再生成」的孤儿详情页（用例改名/删除的残留）。不要先全删
    # 再重建：几百次 unlink 既慢，也会撞上环境对批量删除的保护规则。
    keep = {f"{case['name']}.html" for case in cases}
    for stale in cases_dir.glob("*.html"):
        if stale.name not in keep:
            stale.unlink()

    for case in cases:
        page = (case_tpl.replace("{{STYLE}}", style)
                        .replace("{{NAME}}", esc(case["name"]))
                        .replace("{{BODY}}", case_page(case, ctx)))
        (cases_dir / f"{case['name']}.html").write_bytes((page).encode("utf-8"))

    ctx["report"].parent.mkdir(parents=True, exist_ok=True)
    ctx["report"].write_bytes((template).encode("utf-8"))
    return total, passed, failed, skipped, total_ms, rate


# ============================================================
# 入口
# ============================================================


def main(argv=None):
    parser = argparse.ArgumentParser(description="运行 CTest 并生成 HTML 测试报告")
    parser.add_argument("--ctest", help="ctest 可执行文件（默认自动查找）")
    parser.add_argument("--build-dir", default=str(ROOT / "build" / "debug"),
                        help="构建目录（默认 build/debug）")
    parser.add_argument("--junit", help="JUnit XML 输出路径（默认 <build-dir>/tests/junit.xml）")
    parser.add_argument("--report", default=str(REPORT_DIR / "index.html"),
                        help="报告首页路径（默认 tests/report/index.html）")
    parser.add_argument("--no-run", action="store_true",
                        help="不运行测试，直接复用已有 junit.xml 重新渲染")
    parser.add_argument("--strict", action="store_true",
                        help="存在失败用例时以非零码退出（默认只提示）")
    args = parser.parse_args(argv)

    build_dir = Path(args.build_dir).resolve()
    junit = Path(args.junit).resolve() if args.junit else build_dir / "tests" / "junit.xml"
    report = Path(args.report).resolve()

    ctest = resolve_ctest(args.ctest)
    config = detect_config(build_dir)
    if args.no_run:
        if not junit.exists():
            raise SystemExit(f"--no-run 需要已有 JUnit 结果：{junit}")
        test_rc = 0
    else:
        test_rc = run_ctest(ctest, build_dir, junit)
    if not junit.exists():
        raise SystemExit(f"测试未生成 JUnit 结果：{junit}")

    cases = load_junit(junit)
    if args.no_run:
        # 没有 ctest 退出码可依据，用失败用例数反推报告结论
        test_rc = 1 if any(c["status"] == "fail" for c in cases) else 0
    ctx = {
        "ctest": ctest,
        "build_dir": build_dir,
        "config": config,
        "report": report,
        "commands": load_commands(ctest, build_dir),
        "descriptions": load_descriptions(),
        "fail_patterns": load_fail_patterns(),
        "is_windows": os.name == "nt",
        "generated": datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S"),
        "test_rc": test_rc,
    }

    total, passed, failed, skipped, total_ms, rate = render(cases, ctx)
    print(f"HTML 测试报告已生成：{report}")
    print(f"用例 {total} 个：通过 {passed}、失败 {failed}、跳过 {skipped}；"
          f"耗时 {format_ms(total_ms)}；通过率 {rate}%")
    if failed:
        print("注意：存在失败的测试，详见报告。")
        return 1 if args.strict else 0
    return 0


if __name__ == "__main__":
    sys.exit(main())
