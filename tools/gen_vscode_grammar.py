#!/usr/bin/env python3

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""生成 VS Code TextMate 语法高亮文件（editors/vscode/syntaxes/tatum.tmLanguage.json）。

指令助记符来自单一数据源 tools/insns.dat 与 tools/nasm_unimplemented.dat
（展开 $group 组宏的成员助记符）；寄存器、伪操作、元指令等词法清单内联
在本脚本中，与 docs/syntax-v0.1.md 保持一致。生成物纳入源码树，正常开发
不依赖 Python；只有修改词法/指令数据时才需要重新生成。

用法：
    python tools/gen_vscode_grammar.py          # 重新生成语法文件
    python tools/gen_vscode_grammar.py --check  # 只校验，不写文件
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

import env_config  # noqa: F401

ROOT = Path(__file__).resolve().parent.parent
TOOLS = ROOT / "tools"
OUT = ROOT / "editors" / "vscode" / "syntaxes" / "tatum.tmLanguage.json"

# insns.dat 的 $group 定义行：$group <名称> {<助记符>:<值>, ...}
GROUP_RE = re.compile(r"^\$group\s+[a-z0-9]+\s+\{(.*)\}$")


def collect_mnemonics(path: Path) -> set[str]:
    """从指令数据源收集全部真实助记符（含 $group 成员，不含组名）。"""
    mnemonics: set[str] = set()
    for raw in path.read_text(encoding="utf-8").splitlines():
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        match = GROUP_RE.match(line)
        if match:
            for part in match.group(1).split(","):
                name = part.strip().partition(":")[0]
                if name:
                    mnemonics.add(name)
            continue
        if line.startswith("$"):
            continue  # 组模板行 / 未知组指令
        fields = line.split()
        if fields:
            mnemonics.add(fields[0])
    return mnemonics


def _alt(words: list[str]) -> str:
    """把词表按长度降序拼成 (?i)\b(?:...)\b 交替，长词优先利于回溯。"""
    ordered = sorted(sorted(words), key=len, reverse=True)
    return r"(?i)\b(?:" + "|".join(ordered) + r")\b"


# ---------------------------------------------------------------------------
# 词法清单（docs/syntax-v0.1.md）
# ---------------------------------------------------------------------------

# 元指令：控制流（§5）
META_CONTROL = ["if", "elseif", "else", "while", "repeat", "for",
                "break", "continue", "return"]
# 元指令：声明与其它（§4）
META_DECL = ["const", "var", "expr", "macro", "local", "import",
             "include", "assert"]

# 汇编伪操作：状态/符号（§9）
DIRECTIVES = ["bits", "org", "section", "cpu", "align", "times",
              "global", "extern", "type", "equ", "reflect"]
# 数据/预留伪操作（§9）
DATA_PSEUDO = ["db", "dw", "dd", "dq", "dt", "do", "dy", "dz",
               "float", "double",
               "resb", "resw", "resd", "resq", "rest", "reso", "resy", "resz"]
# 尺寸/距离修饰符
SIZE_MODIFIERS = ["byte", "word", "dword", "qword", "tword", "oword",
                  "yword", "zword", "near", "far", "short", "strict",
                  "rel", "abs"]
# 前缀修饰符（ADR-0168 §4）
PREFIXES = ["o16", "o32", "o64", "a16", "a32",
            "lock", "rep", "repe", "repz", "repne", "repnz"]

# 表达式内置函数（§4.2.1）
BUILTINS = ["defined", "is_macro", "is_reg", "is_mem", "is_imm",
            "sym_kind", "section_of"]


def build_grammar() -> dict:
    mnemonics = collect_mnemonics(TOOLS / "insns.dat")
    mnemonics |= collect_mnemonics(TOOLS / "nasm_unimplemented.dat")

    patterns: list[dict] = [
        # 文档块注释 /** ... */
        {
            "name": "comment.block.documentation.tatum",
            "begin": r"/\*\*",
            "end": r"\*/",
            "patterns": [{"include": "#doc-tag"}],
        },
        # 普通块注释 /* ... */
        {
            "name": "comment.block.tatum",
            "begin": r"/\*",
            "end": r"\*/",
        },
        # 文档行注释 ///
        {
            "name": "comment.line.documentation.tatum",
            "begin": r"///",
            "end": r"$",
            "patterns": [{"include": "#doc-tag"}],
        },
        # 行注释 //
        {
            "name": "comment.line.double-slash.tatum",
            "begin": r"//",
            "end": r"$",
        },
        # 反引号字符串（带转义）
        {
            "name": "string.quoted.backtick.tatum",
            "begin": "`",
            "end": "`",
            "patterns": [{"include": "#escape"}],
        },
        # 双引号字符串
        {
            "name": "string.quoted.double.tatum",
            "begin": '"',
            "end": '"',
        },
        # 单引号字符/字符串
        {
            "name": "string.quoted.single.tatum",
            "begin": "'",
            "end": "'",
        },
        # 元指令：控制流
        {
            "match": "#(?:" + "|".join(META_CONTROL) + r")\b",
            "name": "keyword.control.tatum",
        },
        # 元指令：声明
        {
            "match": "#(?:" + "|".join(META_DECL) + r")\b",
            "name": "keyword.other.meta.tatum",
        },
        # 局部标签 .name
        {
            "match": r"^[ \t]*(\.[A-Za-z_][A-Za-z0-9_]*)[ \t]*(?=:)",
            "captures": {"1": {"name": "entity.name.label.local.tatum"}},
        },
        # 普通标签 name:
        {
            "match": r"^[ \t]*([A-Za-z_][A-Za-z0-9_]*)[ \t]*(?=:)",
            "captures": {"1": {"name": "entity.name.function.tatum"}},
        },
        # 位置计数 $ / $$
        {
            "match": r"\$\$?",
            "name": "constant.language.position.tatum",
        },
        # 寄存器（通用）
        {
            "match": _alt([
                "rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
                "eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi",
                "ax", "cx", "dx", "bx", "sp", "bp", "si", "di",
                "al", "cl", "dl", "bl", "ah", "ch", "dh", "bh",
                "spl", "bpl", "sil", "dil",
                "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15",
                "r8b", "r9b", "r10b", "r11b", "r12b", "r13b", "r14b", "r15b",
                "r8w", "r9w", "r10w", "r11w", "r12w", "r13w", "r14w", "r15w",
                "r8d", "r9d", "r10d", "r11d", "r12d", "r13d", "r14d", "r15d",
            ]),
            "name": "variable.other.register.tatum",
        },
        # 段寄存器
        {
            "match": r"(?i)\b(?:cs|ds|es|fs|gs|ss)\b",
            "name": "variable.other.register.tatum",
        },
        # 控制/调试/测试寄存器
        {
            "match": r"(?i)\b(?:cr[0-9]+|dr[0-9]+|tr[0-9]+)\b",
            "name": "variable.other.register.tatum",
        },
        # 向量寄存器 xmm/ymm/zmm 0–31
        {
            "match": r"(?i)\b(?:xmm|ymm|zmm)(?:[0-9]|[12][0-9]|3[01])\b",
            "name": "variable.other.register.tatum",
        },
        # 掩码寄存器 k0–k7
        {
            "match": r"(?i)\bk[0-7]\b",
            "name": "variable.other.register.tatum",
        },
        # MMX 寄存器 mm0–mm7
        {
            "match": r"(?i)\bmm[0-7]\b",
            "name": "variable.other.register.tatum",
        },
        # x87 栈寄存器 st / st0–st7
        {
            "match": r"(?i)\bst[0-7]?\b",
            "name": "variable.other.register.tatum",
        },
        # 边界/瓦片寄存器 bnd0–bnd3 / tmm0–tmm7
        {
            "match": r"(?i)\b(?:bnd[0-3]|tmm[0-7])\b",
            "name": "variable.other.register.tatum",
        },
        # 指令指针
        {
            "match": r"(?i)\b(?:ip|eip|rip)\b",
            "name": "variable.other.register.tatum",
        },
        # 数字字面量：十六进制 / 二进制 / 八进制
        {
            "match": r"\b0[xX][0-9a-fA-F]+\b",
            "name": "constant.numeric.tatum",
        },
        {
            "match": r"\b0[bB][01]+\b",
            "name": "constant.numeric.tatum",
        },
        {
            "match": r"\b0[oO][0-7]+\b",
            "name": "constant.numeric.tatum",
        },
        # 广播后缀 1to16 / 1to8 / 1to4
        {
            "match": r"\b[0-9]+[tT][oO][0-9]+\b",
            "name": "constant.numeric.tatum",
        },
        # 浮点字面量
        {
            "match": r"\b(?:[0-9]+\.[0-9]+(?:[eE][+-]?[0-9]+)?|[0-9]+[eE][+-]?[0-9]+)\b",
            "name": "constant.numeric.tatum",
        },
        # 十进制整数
        {
            "match": r"\b[0-9]+\b",
            "name": "constant.numeric.tatum",
        },
        # 状态/符号伪操作
        {
            "match": _alt(DIRECTIVES),
            "name": "keyword.control.directive.tatum",
        },
        # 数据/预留伪操作
        {
            "match": _alt(DATA_PSEUDO),
            "name": "storage.type.tatum",
        },
        # 尺寸/距离修饰符
        {
            "match": _alt(SIZE_MODIFIERS),
            "name": "storage.modifier.tatum",
        },
        # 前缀修饰符
        {
            "match": _alt(PREFIXES),
            "name": "keyword.operator.prefix.tatum",
        },
        # 命名空间 / 范围操作符
        {
            "match": r"::",
            "name": "keyword.operator.namespace.tatum",
        },
        {
            "match": r"\.\.",
            "name": "keyword.operator.range.tatum",
        },
        # 通用操作符
        {
            "match": r"(?:<<|>>|==|!=|<=|>=|&&|\|\||[-+*/%<>&|^~!])",
            "name": "keyword.operator.tatum",
        },
        # 表达式内置函数
        {
            "match": _alt(BUILTINS),
            "name": "support.function.builtin.tatum",
        },
        # 指令助记符（最后兜底，避免与上面的修饰符/寄存器竞争）
        {
            "match": _alt(sorted(mnemonics)),
            "name": "keyword.operator.instruction.tatum",
        },
    ]

    return {
        "$schema": "https://raw.githubusercontent.com/martinring/"
                   "tmlanguage/master/tmlanguage.json",
        "name": "Tatum",
        "scopeName": "source.tatum",
        "fileTypes": ["ttm"],
        "patterns": patterns,
        "repository": {
            "doc-tag": {
                "match": r"@[A-Za-z][A-Za-z0-9_]*",
                "name": "keyword.other.tag.tatum",
            },
            "escape": {
                "match": r"\\.",
                "name": "constant.character.escape.tatum",
            },
        },
    }


def main() -> int:
    parser = argparse.ArgumentParser(description="生成 tatum.tmLanguage.json")
    parser.add_argument("--check", action="store_true",
                        help="只校验生成物是否最新，不写文件")
    args = parser.parse_args()

    grammar = build_grammar()
    text = json.dumps(grammar, ensure_ascii=False, indent=4) + "\n"

    if args.check:
        if not OUT.is_file():
            print(f"{OUT} 缺失，请运行生成器")
            return 1
        if OUT.read_text(encoding="utf-8") != text:
            print(f"{OUT} 已过期，请运行生成器")
            return 1
        print(f"{OUT} 已是最新")
        return 0

    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(text, encoding="utf-8")
    print(f"已生成 {OUT}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
