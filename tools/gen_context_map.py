#!/usr/bin/env python3
"""生成 docs/context-map.md：文档章节 → 起始行 → 约体量。

只依赖 Python 3 标准库（AGENTS.md §3 INV-05）。
用法：
    python tools/gen_context_map.py           # 重新生成
    python tools/gen_context_map.py --check   # 只检查是否与生成结果一致
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "docs" / "context-map.md"

# (路径, 收录的最大标题层级)
DOCS = [
    ("docs/00-index.md", 2),
    ("docs/development-status.md", 2),
    ("docs/05-high-level-design.md", 2),
    ("docs/design-insn-tables.md", 3),
    ("docs/design-disassembler.md", 2),
    ("docs/design-object-files.md", 2),
    ("docs/syntax-v0.1.md", 2),
    ("docs/macro-system.md", 2),
    ("docs/keywords.md", 2),
    ("docs/testing.md", 2),
    ("docs/guide-add-instruction.md", 2),
    ("docs/language-spec.md", 2),
    ("docs/plan/roadmap.md", 2),
    ("docs/plan/risks.md", 2),
    ("docs/03-requirements.md", 2),
    ("docs/07-traceability.md", 2),
    ("docs/08-security-privacy.md", 2),
    ("docs/09-operations.md", 2),
]

HEADING_RE = re.compile(r"^(#{1,6})\s+(.+)$")

PREAMBLE = """---
title: 上下文定位图
doc_id: DOC-CONTEXT-MAP
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# 上下文定位图

本文件回答一个问题：**这个任务该读哪几段**。它是导航，不是事实源；内容与行号以各文档为准。

- **唯一必读全文**：[`development-status.md`](./development-status.md)（≤ 20 KB）与 `.ai/sessions/` 最新一份交接。
- **按章节读**：先用本表定位起始行，再用 `Read` 的 `offset`/`limit` 读 1–3 段，单次不超过 150 行。
- **禁止整读**：`development-log.md`、`test-cases.md`、`tests/test-cases.cmake`、`tools/insns.dat`、`src/lang_*tables.h`、Golden 与任何生成物。
- **收录粒度**：默认到二级标题；`design-insn-tables.md` 到三级（它最大且最常被按批次查阅）。更细的锚点用 `grep -n '^### ' <doc>` 定位。
- **`development-log.md` 不在此表**：它近 200 节、按批次追加，回溯时用 `grep -nE '^## ' docs/development-log.md` 按日期或卡片号定位。
- **行号会漂移**：本表按 2026-12-02 实测生成；文档改动后行号可能偏移，标题不变时用 `grep -n '^## ' <doc>` 重新定位。

## 1. 按任务类型的读法

| 任务类型 | 必读 | 按需（读章节，不读全文） |
| --- | --- | --- |
| 任何任务（起点） | `AGENTS.md`、`development-status.md` 全文、最新交接 | 本文件 §2 |
| 新增指令（数据行） | `guide-add-instruction.md`、`design-insn-tables.md` §2 | `syntax-v0.1.md` §9 |
| 新编码种类 | 上者 + `05-high-level-design.md` 相关模块 | 对应 ADR、`src/lang_asm.c` 匹配/发射路径 |
| 词法 / 语法 / 宏 | `syntax-v0.1.md` 或 `macro-system.md` 对应章 | `05-high-level-design.md` §2–§3 |
| 反汇编 | `design-disassembler.md` 对应章 | `design-insn-tables.md` 的数据行约定 |
| 目标文件 | `design-object-files.md` | 对应 ADR |
| 配置 / CLI | `keywords.md` §7、`testing.md` 的 Golden 说明 | `src/opts.c` |
| 构建 / 跨平台 | `09-operations.md` §2–§3 | `CMakeLists.txt` |
| 文档批次 | `00-index.md` §1.4、`testing.md` §1.1 | 相关受控文档 |

## 2. 文档章节索引
"""

TRAILER = """## 3. 高频定位命令

```sh
grep -nE '^## |^### ' docs/design-insn-tables.md
grep -nE '^## ' docs/development-log.md | tail -20
grep -n '^### ' .ai/sessions/INDEX.md
grep -n 'avx512' tools/insns.dat | head
```

## 4. 维护

重跑 `python tools/gen_context_map.py` 即可刷新行号与体量；`--check` 只比较内容不写盘。
章节标题是唯一被引用的锚点，改标题等于改导航契约，须同批重新生成本文件。
体积门禁见 `tools/check_context_budget.py`。
"""


def section_kb(lines: list[str], start: int, end: int) -> float:
    total = sum(len(line.encode("utf-8")) + 1 for line in lines[start : end + 1])
    return total / 1024


def render() -> str:
    parts: list[str] = [PREAMBLE]
    for rel, max_level in DOCS:
        path = ROOT / rel
        if not path.is_file():
            continue
        text = path.read_text(encoding="utf-8")
        lines = text.split("\n")
        size_kb = len(text.encode("utf-8")) / 1024
        parts.append(f"### `{rel}` — {size_kb:,.0f} KB / {len(lines)} 行\n")
        parts.append("| 章节 | 起始行 | 约 KB |")
        parts.append("| --- | --- | --- |")
        heads = []
        in_fence = False
        for idx, line in enumerate(lines):
            if line.lstrip().startswith("```"):
                in_fence = not in_fence
                continue
            if in_fence:
                continue
            match = HEADING_RE.match(line)
            if not match:
                continue
            level = len(match.group(1))
            if level < 2 or level > max_level:
                continue
            heads.append((idx, level, match.group(2).strip()))
        for pos, (idx, level, title) in enumerate(heads):
            end = len(lines) - 1
            for next_idx, next_level, _ in heads[pos + 1 :]:
                if next_level <= level:
                    end = next_idx - 1
                    break
            label = ("#" * level) + " " + title.replace("|", "\\|")
            parts.append(f"| `{label}` | {idx + 1} | {section_kb(lines, idx, end):.1f} |")
        parts.append("")
    parts.append(TRAILER)
    return "\n".join(parts)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="生成 docs/context-map.md")
    parser.add_argument("--check", action="store_true", help="只检查是否与生成结果一致")
    args = parser.parse_args(argv)

    rendered = render()
    if args.check:
        current = OUT.read_text(encoding="utf-8") if OUT.is_file() else ""
        if current != rendered:
            print("context-map: docs/context-map.md 与生成结果不一致，请重跑本脚本")
            return 1
        print("context-map: ok")
        return 0

    OUT.write_text(rendered, encoding="utf-8", newline="\n")
    print(f"context-map: 已写入 {OUT.relative_to(ROOT)}（{len(rendered.encode('utf-8'))} 字节）")
    return 0


if __name__ == "__main__":
    sys.exit(main())
