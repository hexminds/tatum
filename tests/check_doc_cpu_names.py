#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""校验 docs/syntax-v0.1.md 的 cpu 名称与 tools/cpus.dat 一致。

两向检查：

1. 文档 9.3 节中以反引号书写的每个 cpu/isa 名称都必须能在
   tools/cpus.dat 的 [isa]/[cpu] 表（含别名）中解析——防止文档写出
   数据表并不接受的键名。典型回归：把 amd3dnow 写成 3dnow，该词会被
   词法分析当作数字字面量，`cpu 3dnow` 报 invalid numeric literal。
2. `[isa]` 的每个键与 `[cpu]` 的每个型号都必须出现在文档中——防止
   新增指令集或型号后漏写文档。
3. 每个 `[cpu]` 型号与 `[isa]` 键都必须至少有一个词法上可用的写法：
   以数字开头且含字母的记号（如 `386dx`）会被词法分析当作数字字面量
   而报 invalid numeric literal，纯数字名（如 `8086`）则可用。

只读检查，不生成任何文件；由 CTest 用例 doc_cpu_names 调用。
名称比较与汇编器一致：忽略大小写与 '-'、'_'、'.'。
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CPUS_DAT = ROOT / "tools" / "cpus.dat"
DOC = ROOT / "docs" / "syntax-v0.1.md"
SECTION = "### 9.3"

# 文档中同样以反引号出现、但不是 cpu/isa 名称的词：字段名、伪指令名、
# 指令名与字面量（9.3 节同时描述 bits 位宽，会点名几条 64 位专属指令）。
NOT_NAMES = {
    "parent", "max_bits", "data_bus", "addr_bus", "feat",
    "cpu", "section", "org", "all", "bits",
    "cdqe", "cqo", "movsq", "swapgs", "0x66", "0x67",
    # 9.3 节讲 bits 32/64 的模式默认值时会点名 REX 寄存器（`r8d`…）与
    # 「必须有 REX 才不退化」的低 8 位 / 扩展 xmm（ADR-0041）
    "r8d", "spl", "bpl", "sil", "dil", "xmm8",
    # 节属性与 elf64 目标文件（P9）：属性关键字、伪指令名与字段名
    "exec", "write", "alloc", "progbits", "nobits",
    "align", "resb", "sh_addralign",
    # COFF COMDAT 节声明（ADR-0278 D2）：三个属性名、六个选择名、leader 的
    # `global` 要求、节旗标与节符号 aux 的两个字段名、两个诊断码
    "comdat", "leader", "assoc",
    "nodup", "any", "same_size", "exact", "largest",
    "global", "IMAGE_SCN_LNK_COMDAT", "Number", "Selection", "AS148", "AS299", "AS300",
    # 9.3 节在讲「自然对齐随内容抬高」时点名数据伪指令（ADR-0031 D6）
    "db", "dw", "dd", "dq", "float", "double",
}

# 单个记号：以反引号包围、由字母数字开头的名称。含 '/' 或空格的
# 反引号片段（路径、错误消息）不会匹配。
TOKEN_RE = re.compile(r"`([A-Za-z0-9][A-Za-z0-9._\-]*)`")

# 以数字开头且含字母的记号会被词法分析当作数字字面量（`386dx` 报
# invalid numeric literal），因而无法用于 cpu 指令；纯数字名（`8086`）
# 走数字记号路径，可用。
UNUSABLE_RE = re.compile(r"^[0-9].*[A-Za-z]")


def normalize(name: str) -> str:
    return name.lower().replace("-", "").replace("_", "").replace(".", "")


def read_cpus() -> tuple[list[str], list[str], list[str], list[tuple[str, list[str]]]]:
    isa: list[str] = []
    cpus: list[str] = []
    aliases: list[str] = []
    pairs: list[tuple[str, list[str]]] = []
    section = None
    for raw in CPUS_DAT.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if line.startswith("["):
            section = line
            continue
        if not line or line.startswith("#"):
            continue
        fields = line.split()
        if section == "[isa]":
            isa.append(fields[0])
        elif section == "[cpu]":
            own = [] if fields[1] == "-" else [a.strip() for a in fields[1].split(",")]
            cpus.append(fields[0])
            aliases.extend(own)
            pairs.append((fields[0], own))
    return isa, cpus, aliases, pairs


def read_doc_section() -> str:
    lines = DOC.read_text(encoding="utf-8").splitlines()
    start = next((i for i, l in enumerate(lines) if l.startswith(SECTION)), None)
    if start is None:
        raise SystemExit("%s: section '%s' not found" % (DOC.name, SECTION))
    end = next((i for i in range(start + 1, len(lines))
                if lines[i].startswith("### ")), len(lines))
    return "\n".join(lines[start:end])


def main() -> int:
    isa, cpus, aliases, pairs = read_cpus()
    accepted = {normalize(n) for n in isa + cpus + aliases}
    tokens = TOKEN_RE.findall(read_doc_section())
    documented = {normalize(t) for t in tokens}

    problems = []
    for name in sorted(set(tokens)):
        if name in NOT_NAMES:
            continue
        if normalize(name) not in accepted:
            problems.append(
                "%s: '%s' is not an isa or cpu name in %s"
                % (DOC.name, name, CPUS_DAT.name))
    for name in isa + cpus:
        if normalize(name) not in documented:
            problems.append(
                "%s: name '%s' from %s is not documented"
                % (DOC.name, name, CPUS_DAT.name))
    for name, own in pairs:
        if not any(not UNUSABLE_RE.match(n) for n in [name] + own):
            problems.append(
                "%s: cpu '%s' has no name lexable inside `cpu` "
                "(digit-leading names containing letters are read as "
                "numbers); add an alphabetic alias"
                % (CPUS_DAT.name, name))
    for name in isa:
        if UNUSABLE_RE.match(name):
            problems.append(
                "%s: isa key '%s' cannot be written inside `cpu` "
                "(digit-leading key containing letters)"
                % (CPUS_DAT.name, name))

    for problem in problems:
        sys.stderr.write("check_doc_cpu_names: %s\n" % problem)
    if problems:
        return 1
    print("doc cpu names: %d isa keys, %d cpus, %d names documented"
          % (len(isa), len(cpus), len(set(tokens))))
    return 0


if __name__ == "__main__":
    sys.exit(main())
