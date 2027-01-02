#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""生成与校验诊断错误码表（ADR-0056 D6）。

单一数据源：src/diag_codes.def（每行 DIAG_CODE(码, 级别, 描述)）。

用法：
    python tests/gen_diag_codes.py           # 重新生成 docs/diagnostics.md
    python tests/gen_diag_codes.py --check   # 校验（CTest: diag_codes_check）
    python tests/gen_diag_codes.py --self-test  # 对校验函数做注入式自检

校验内容：
  1. 码格式合法（两字母前缀 + 三位序号）、同前缀内无重复、无空洞；
  2. 源码里出现的码都在 .def 中（防手滑写错码）；
  3. .def 中的码至少被一个调用点使用（防僵尸码）；
  4. 一个码只对应一个级别（防同码两种级别让脚本失效）；
  5. 重新生成的 docs/diagnostics.md 与已提交文档逐字节一致。
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEF = ROOT / "src" / "diag_codes.def"
DOC = ROOT / "docs" / "diagnostics.md"
TABLE = ROOT / "src" / "diag_codes_table.h"

# 阶段前缀 → 中文名（ADR-0056 D1）。新增前缀必须先在这里登记。
PREFIXES = {
    "CL": "命令行解析与配置",
    "IO": "文件读写与内存",
    "LX": "词法与记号",
    "PA": "语法",
    "EX": "执行、求值与宏展开",
    "PP": "预处理器",
    "AS": "汇编与编码",
    "SY": "符号表",
    "OB": "目标文件写出",
    "DS": "反汇编",
    "DB": "交互式前端 tatum-dbg",
    "LK": "链接器 tatum-link",
    "AR": "归档工具 tatum-ar",
    "DC": "文档注释",
    "NM": "符号检查工具 tatum-nm",
    "OD": "目标文件转储工具 tatum-objdump",
    "OC": "Object rewriting tool tatum-objcopy",
}

CODE_RE = re.compile(r"^([A-Z]{2})(\d{3})$")
DEF_RE = re.compile(
    r"DIAG_CODE\(\s*([A-Z]{2}\d{3})\s*,\s*(error|warning|note)\s*,\s*(.+?)\s*\)")
CODE_LIT = re.compile(r'"([A-Z]{2}\d{3})"')
CALL_RE = re.compile(r'\bdiag_(error|warn|note)_c(?:_at)?\s*\(\s*"([A-Z]{2}\d{3})"')
TOOL_CALL = re.compile(r'\bdiag_tool_error_c\s*\(\s*"([A-Z]{2}\d{3})"')
SINK_RE = re.compile(r'DIAG_(ERROR|WARNING|NOTE)\s*,\s*"([A-Z]{2}\d{3})"')
LEVEL_OF = {"error": "error", "warn": "warning", "note": "note",
            "ERROR": "error", "WARNING": "warning", "NOTE": "note"}
LEVEL_CONST = {"error": "DIAG_ERROR", "warning": "DIAG_WARNING",
               "note": "DIAG_NOTE"}

TOTAL_CALL = re.compile(
    r"\b(?:diag_(?:error|warn|note)(?:_c)?(?:_at)?|diag_tool_error_c)\s*\(")
CODED_CALL = re.compile(
    r"\b(?:diag_(?:error|warn|note)_c(?:_at)?|diag_tool_error_c)\s*\(")


def strip_comments(text):
    """去掉 // 与 /* */ 注释，跳过字符串/字符字面量，避免注释里的调用被计数。"""
    out, i, n = [], 0, len(text)
    while i < n:
        ch = text[i]
        if ch == '"' or ch == "'":
            quote = ch
            out.append(ch)
            i += 1
            while i < n:
                out.append(text[i])
                if text[i] == "\\":
                    if i + 1 < n:
                        out.append(text[i + 1])
                        i += 2
                        continue
                elif text[i] == quote:
                    i += 1
                    break
                i += 1
            continue
        if ch == "/" and i + 1 < n and text[i + 1] == "/":
            while i < n and text[i] != "\n":
                i += 1
            continue
        if ch == "/" and i + 1 < n and text[i + 1] == "*":
            i += 2
            # 块注释里的换行要保留：否则之后算出的「文件:行号」会整体偏小，
            # 门禁的失败信息指不到真正的位置（TC-082 加裸 stderr 门禁时发现）。
            while i + 1 < n and not (text[i] == "*" and text[i + 1] == "/"):
                if text[i] == "\n":
                    out.append("\n")
                i += 1
            i += 2
            continue
        out.append(ch)
        i += 1
    return "".join(out)


def parse_def(path):
    """返回 [(code, level, desc)]；格式错直接抛错（调用方转成校验失败）。"""
    entries, seen = [], set()
    for lineno, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        s = line.strip()
        if not s or s.startswith("/*") or s.startswith("*") or s.startswith("*/"):
            continue
        m = DEF_RE.fullmatch(s)
        if not m:
            raise ValueError(f"diag_codes.def:{lineno}: 无法解析：{s}")
        code, level, desc = m.group(1), m.group(2), m.group(3)
        if code in seen:
            raise ValueError(f"diag_codes.def:{lineno}: 码重复：{code}")
        seen.add(code)
        entries.append((code, level, desc))
    return entries


def scan_sources():
    """返回 (usages, stats)：usages=[(code, level_or_None, 文件:行)]，stats=覆盖率。

    覆盖率口径：**实际决定诊断内容的点**。除了 `diag_*` 直接调用，还包括
    「带 code 参数并把它透传给 diag_*_c」的格式化辅助出口的调用点
    （当前是 lang_parser 的 fail、lang_exec 的 exec_fail、expr 的 perr）——
    这些调用点握着码字面量，却不是 diag_* 调用，漏计会让覆盖率严重失真
    （TC-075）。识别用结构特征而不写死函数名：形参含 `const char *code`、
    函数体里出现 `diag_*_c`。
    """
    usages, total, coded = [], 0, 0
    defn = re.compile(r"\b(?:static\s+)?void\s+(?:diag_\w+|diag_tool_error_c)\s*\(")
    wrapper_def = re.compile(
        r"\b(?:(static)\s+)?(?:bool|void)\s+(\w+)\s*\(([^;{]*)\)\s*\{")
    texts = []
    for path in sorted((ROOT / "src").rglob("*.c")):
        raw = path.read_text(encoding="utf-8")
        # 函数定义也是 `diag_xxx(` 形态，先抹成占位，避免被当成调用点计数
        texts.append((path, defn.sub("void_def(", strip_comments(raw))))

    # 辅助出口（形参含 `const char *code`、函数体里出现 `diag_*_c`）的调用点
    # 可能分散在多个编译单元里（模块拆分后尤为常见）。`static` 辅助出口只
    # 在本文件可见，调用点也必然在本文件；非 `static` 的辅助出口要按**全仓**
    # 计数，不能假设调用点与定义同文件。
    static_defs = {}  # (path, name) -> 定义次数
    extern_defs = {}  # name -> 定义次数
    for path, text in texts:
        for m in wrapper_def.finditer(text):
            is_static, name, params = bool(m.group(1)), m.group(2), m.group(3)
            body = text[m.end():m.end() + 1200]
            if "const char *code" not in params.replace("  ", " "):
                continue
            if not re.search(r"\bdiag_(?:error|warn|note)_c", body):
                continue
            if is_static:
                key = (path, name)
                static_defs[key] = static_defs.get(key, 0) + 1
            else:
                extern_defs[name] = extern_defs.get(name, 0) + 1

    def count_calls(name, scope):
        pat = r"(?<![A-Za-z0-9_])" + name + r"\s*\("
        return sum(len(re.findall(pat, t)) for t in scope)

    for (path, name), ndef in static_defs.items():
        text = next(t for p, t in texts if p == path)
        calls = count_calls(name, [text]) - ndef
        total += calls
        coded += calls
    for name, ndef in extern_defs.items():
        calls = count_calls(name, [t for _p, t in texts]) - ndef
        total += calls
        coded += calls

    for path, text in texts:
        total += len(TOTAL_CALL.findall(text))
        coded += len(CODED_CALL.findall(text))
        for m in CALL_RE.finditer(text):
            line = text[: m.start()].count("\n") + 1
            usages.append((m.group(2), LEVEL_OF[m.group(1)], f"{path.name}:{line}"))
        for m in TOOL_CALL.finditer(text):
            line = text[: m.start()].count("\n") + 1
            usages.append((m.group(1), "error", f"{path.name}:{line}"))
        for m in SINK_RE.finditer(text):
            line = text[: m.start()].count("\n") + 1
            usages.append((m.group(2), LEVEL_OF[m.group(1)], f"{path.name}:{line}"))
        for m in CODE_LIT.finditer(text):
            code = m.group(1)
            if not any(u[0] == code for u in usages):
                line = text[: m.start()].count("\n") + 1
                usages.append((code, None, f"{path.name}:{line}"))
    return usages, {"total": total, "coded": coded}


RAW_STDERR = re.compile(
    r"\bfprintf\s*\(\s*stderr"
    r"|\bfputs\s*\([^;]*?\bstderr\b"
    r"|\bfputc\s*\([^;]*?\bstderr\b")
FUNC_DEF = re.compile(
    r"^[A-Za-z_][A-Za-z0-9_ \t\*]*?\b([A-Za-z_][A-Za-z0-9_]*)\s*\([^;{}]*\)\s*\{",
    re.MULTILINE)
NOT_A_FUNC = ("if", "for", "while", "switch", "return", "sizeof", "do")


def _function_spans(text):
    """返回 [(name, start, end)]：按花括号配平切出每个函数体的区间。"""
    spans = []
    for m in FUNC_DEF.finditer(text):
        name = m.group(1)
        if name in NOT_A_FUNC:
            continue
        start = m.end() - 1  # 指向 '{'
        depth, i, n = 0, start, len(text)
        while i < n:
            if text[i] == "{":
                depth += 1
            elif text[i] == "}":
                depth -= 1
                if depth == 0:
                    break
            i += 1
        spans.append((name, start, i))
    return spans


def scan_raw_stderr():
    """裸 stderr 输出点：必须落在 `*_sink` 函数体内（ADR-0058 D8）。

    覆盖率门禁只数 `diag_*` 调用点，所以历史上的
    `fprintf(stderr, "tatum-dbg: ...")` 一直不在统计里（TC-083 前有 21 处）。
    判定按「这条语句属于哪个函数」而不是按文件名放白名单——白名单会让同
    文件里新加的裸输出继续漏过去。
    """
    findings = []
    for path in sorted((ROOT / "src").rglob("*.c")):
        text = strip_comments(path.read_text(encoding="utf-8"))
        spans = _function_spans(text)
        for m in RAW_STDERR.finditer(text):
            line = text[: m.start()].count("\n") + 1
            owner = next((nm for nm, a, b in spans if a <= m.start() <= b), None)
            if owner is None or not owner.endswith("_sink"):
                findings.append(f"{path.name}:{line}（{owner or '函数体外'}）")
    return findings


def validate_raw_stderr(findings):
    """纯函数：裸 stderr 只允许出现在渲染器里。self-test 直接调用。"""
    if not findings:
        return []
    return ["裸 stderr 输出只能写在 `*_sink` 函数体内（ADR-0058 D8）："
            + "、".join(findings)]


def validate(entries, usages):
    """纯函数：返回错误消息列表（空表示通过）。self-test 直接调用。"""
    errs = []
    defined = {c: (lv, d) for c, lv, d in entries}

    # 1. 格式、前缀、序号连续
    by_prefix = {}
    for code, level, desc in entries:
        m = CODE_RE.match(code)
        if not m:
            errs.append(f"码格式非法：{code}")
            continue
        prefix, num = m.group(1), int(m.group(2))
        if prefix not in PREFIXES:
            errs.append(f"未登记的阶段前缀：{prefix}（{code}）")
        if not desc:
            errs.append(f"缺描述：{code}")
        if level not in ("error", "warning", "note"):
            errs.append(f"级别非法：{code} -> {level}")
        by_prefix.setdefault(prefix, []).append(num)
    for prefix, nums in sorted(by_prefix.items()):
        nums.sort()
        want = list(range(1, len(nums) + 1))
        if nums != want:
            missing = sorted(set(want) - set(nums))
            dupes = sorted({n for n in nums if nums.count(n) > 1})
            errs.append(f"{prefix} 序号不连续或重复：缺 {missing}，重 {dupes}")

    # 2/4. 源码里的码必须已登记；同码级别必须唯一且与声明一致
    level_seen = {}
    for code, level, where in usages:
        if code not in defined:
            errs.append(f"源码用了未登记的码：{code}（{where}）")
            continue
        if level is None:
            continue
        level_seen.setdefault(code, set()).add(level)
        if level != defined[code][0]:
            errs.append(f"{code} 级别不一致：.def 为 {defined[code][0]}，"
                        f"{where} 用的是 {level}")
    for code, levels in sorted(level_seen.items()):
        if len(levels) > 1:
            errs.append(f"{code} 出现多个级别：{sorted(levels)}")

    # 3. 僵尸码
    used = {c for c, _, _ in usages}
    for code in sorted(defined):
        if code not in used:
            errs.append(f"僵尸码（无任何调用点使用）：{code}")
    return errs


def validate_coverage(stats):
    """纯函数：码是必需契约（ADR-0056 D9），覆盖不足即判红。

    从「展示指标」升级为门禁（TC-080）：只要有调用点没带码，`--check`
    与生成模式都失败——否则「可选契约」在无人察觉时又会回来。
    """
    missing = stats["total"] - stats["coded"]
    if missing > 0:
        return [f"存在 {missing} 处未打码的诊断调用点"
                f"（{stats['coded']}/{stats['total']}）："
                "码是必需契约（ADR-0056 D9）"]
    return []


def render_table(entries):
    """生成 src/diag_codes_table.h：码 → 级别的 C 静态表（ADR-0057 D6）。

    只放码与级别、不放描述——描述仍只在 .def 与 docs/diagnostics.md，
    避免出现第三个副本。`static` + 头文件守卫，仅被 src/diag.c 包含。
    """
    lines = [
        "/* 由 tests/gen_diag_codes.py 从 src/diag_codes.def 生成，请勿手工编辑。",
        " * 用途：让 C 侧判定某个码的级别（ADR-0057 D6——抑制只作用于",
        " * warning 与 note，必须先知道码的级别）。 */",
        "#ifndef TATUM_DIAG_CODES_TABLE_H",
        "#define TATUM_DIAG_CODES_TABLE_H",
        "",
        "static const DiagCodeEntry DIAG_CODE_TABLE[] = {",
    ]
    for code, level, _desc in entries:
        lines.append(f'    {{"{code}", {LEVEL_CONST[level]}}},')
    lines.append("};")
    lines.append("")
    lines.append(f"#define DIAG_CODE_TABLE_LEN {len(entries)}")
    lines.append("")
    lines.append("#endif /* TATUM_DIAG_CODES_TABLE_H */")
    return "\n".join(lines) + "\n"


def validate_table(actual, entries):
    """纯函数：已提交的 C 码表必须与 .def 逐字节一致。"""
    if actual != render_table(entries):
        return ["src/diag_codes_table.h 与 diag_codes.def 不一致（请重新生成）"]
    return []


def render(entries, stats, usages):
    used = {c for c, _, _ in usages}
    lines = [
        "---",
        "title: 诊断错误码",
        "doc_id: DIAGNOSTICS",
        "version: 0.1",
        "status: Accepted",
        "owner: funnyddq",
        "last_reviewed: 2026-11-21",
        "category: quality",
        "source_of_truth: false",
        "---",
        "",
        "# 诊断错误码",
        "",
        "> 本文档由 `tests/gen_diag_codes.py` 从 `src/diag_codes.def` 自动生成，请勿手工编辑；新增或修改码时改数据文件后重新生成（`python tests/gen_diag_codes.py`）；CTest 用例 `diag_codes_check` 会强制校验码表与源码的一致性与本文同步。",
        "",
        "## 1. 契约",
        "",
        "诊断行的形态（ADR-0056 D2/D9）：",
        "",
        "```text",
        "<文件>:<行>:<列>: error[AS014]: <消息>",
        "<文件>:<行>: error[AS014]: <消息>         # 行号已知、列号未知",
        "tatum: error[CL005]: <消息>               # 无文件上下文的工具级诊断",
        "```",
        "",
        "级别固定为三级：`error`（出现即退出码 1）、`warning`（不影响退出码）、`note`（附注，如宏展开回溯链，不计数）。码一旦发布即不再改含义、不再复用；废弃只标注不删号。",
        "",
        "**码是必需契约**（ADR-0056 D9）：不存在 `error: <消息>` 这种无码形态。`too many errors (limit N), stopping` 归 `CL016`——它由 `--max-errors` 选项触发，属选项生效导致的截断。",
        "",
        "`warning` 与 `note` 可按码或按前缀抑制（`--suppress AS014`、`--suppress PP`；环境变量 `TATUM_SUPPRESS` 与配置文件 `\"suppress\"` 键同义，三来源取并集）。`error` **不可抑制**：指定 error 码会报 `CL017` 而不是静默失效。抑制是**完全丢弃**——不输出、不计入错误/警告计数（ADR-0057 D1/D4）。",
        "",
        "## 2. 覆盖率",
        "",
        "覆盖率是**门禁**（ADR-0056 D9）：`diag_codes_check` 要求 100%，任何未打码的调用点都会判红。当前进度：",
        "",
        "| 指标 | 数值 |",
        "| --- | --- |",
        f"| 诊断调用点总数 | {stats['total']} |",
        f"| 已打码调用点 | {stats['coded']} |",
        f"| 覆盖率 | {stats['coded'] * 100.0 / stats['total']:.1f}% |"
        if stats["total"] else "| 覆盖率 | — |",
        f"| 已登记码 | {len(entries)} |",
        f"| 阶段前缀 | {len({c[:2] for c, _, _ in entries})} / {len(PREFIXES)} |",
        "",
        "调用点按**实际决定诊断内容的点**计数：既包括 `diag_*` 直接调用，也包括带 `code` 参数并把它透传给 `diag_*_c` 的格式化辅助出口的调用点（当前是 `lang_parser.c` 的 `fail`、`lang_exec.c` 的 `exec_fail`、`expr.c` 的 `perr`）。后者的调用点握着码字面量却不是 `diag_*` 调用，漏计会让覆盖率严重失真（TC-075 补入，分母 496 → 586）。",
        "",
        "## 3. 码表",
        "",
    ]
    for prefix in PREFIXES:
        group = [(c, lv, d) for c, lv, d in entries if c.startswith(prefix)]
        if not group:
            continue
        lines.append(f"### {prefix} — {PREFIXES[prefix]}")
        lines.append("")
        lines.append("| 码 | 级别 | 含义 |")
        lines.append("| --- | --- | --- |")
        for code, level, desc in group:
            mark = "" if code in used else "（未使用）"
            lines.append(f"| `{code}` | {level} | {desc}{mark} |")
        lines.append("")
    return "\n".join(lines).rstrip("\n") + "\n"


def main(argv):
    if "--self-test" in argv:
        # 注入式自检：四类违规各构造一例，断言 validate 判红
        base = [("CL001", "error", "d1"), ("CL002", "error", "d2")]
        cases = [
            ("重复码", [("CL001", "error", "a"), ("CL001", "error", "b")],
             [("CL001", "error", "x:1")]),
            ("未登记码", base, [("CL009", "error", "x:1")]),
            ("僵尸码", base, [("CL001", "error", "x:1")]),
            ("同码两种级别", base,
             [("CL001", "error", "x:1"), ("CL001", "warning", "x:2")]),
        ]
        ok = 0
        for name, entries, usages in cases:
            errs = validate(entries, usages)
            if errs:
                ok += 1
            else:
                print(f"自检失败：{name} 未被判红")
        # 正例：无违规时必须通过
        good = validate(base, [("CL001", "error", "x:1"), ("CL002", "error", "x:2")])
        if good:
            print(f"自检失败：合法输入被判红 -> {good}")
        else:
            ok += 1
        # 覆盖率门禁：满覆盖通过，缺一处判红（ADR-0056 D9 / TC-080）
        if validate_coverage({"total": 3, "coded": 3}):
            print("自检失败：满覆盖被判红")
        elif not validate_coverage({"total": 3, "coded": 2}):
            print("自检失败：未打码的调用点未被判红")
        else:
            ok += 1
        # 码表生成物：脏表判红、干净表通过（ADR-0057 D6）
        if not validate_table("/* stale */", base):
            print("自检失败：脏表未被判红")
        elif validate_table(render_table(base), base):
            print("自检失败：一致的码表被判红")
        else:
            ok += 1
        # 裸 stderr 门禁：只在 `*_sink` 里允许（ADR-0058 D8）
        if validate_raw_stderr([]):
            print("自检失败：干净的扫描结果被判红")
        elif not validate_raw_stderr(["dbg.c:9（cmd_foo）"]):
            print("自检失败：非渲染器里的裸 stderr 未被判红")
        else:
            ok += 1
        print(f"self-test: {ok}/8")
        return 0 if ok == 8 else 1

    try:
        entries = parse_def(DEF)
    except ValueError as e:
        print(f"FAIL {e}")
        return 1
    usages, stats = scan_sources()
    errs = validate(entries, usages)
    errs.extend(validate_coverage(stats))
    # 第 7 条：裸 stderr 只允许出现在 `*_sink` 渲染器里（ADR-0058 D8）。
    # TC-083 起接入——`dbg.c` 的 21 处工具级输出已全部打码，只剩 `dbg_sink`
    # 与 `disasm_sink` 内的渲染。
    errs.extend(validate_raw_stderr(scan_raw_stderr()))
    text = render(entries, stats, usages)
    table = render_table(entries)

    if "--check" in argv:
        if DOC.exists() and DOC.read_text(encoding="utf-8") == text:
            pass
        else:
            errs.append("docs/diagnostics.md 与 diag_codes.def 不一致（请重新生成）")
        errs.extend(validate_table(
            TABLE.read_text(encoding="utf-8") if TABLE.exists() else "",
            entries))
        if errs:
            for e in errs:
                print(f"FAIL {e}")
            return 1
        print(f"OK {len(entries)} 个码 / 覆盖率 "
              f"{stats['coded']}/{stats['total']}")
        return 0

    if errs:
        for e in errs:
            print(f"FAIL {e}")
        return 1
    DOC.write_bytes((text).encode("utf-8"))
    TABLE.write_bytes((table).encode("utf-8"))
    print(f"已生成 {DOC.relative_to(ROOT)} 与 {TABLE.relative_to(ROOT)}："
          f"{len(entries)} 个码 / 覆盖率 "
          f"{stats['coded']}/{stats['total']}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
