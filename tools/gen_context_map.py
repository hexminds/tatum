#!/usr/bin/env python3

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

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

import env_config  # noqa: F401

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "docs" / "context-map.md"

# (路径, 收录的最大标题层级)
DOCS = [
    ("docs/index.md", 2),
    ("docs/development-status.md", 2),
    ("docs/high-level-design.md", 2),
    ("docs/design-insn-tables.md", 3),
    ("docs/design-disassembler.md", 2),
    ("docs/design-object-files.md", 2),
    ("docs/design-frontends.md", 2),
    ("docs/syntax-v0.1.md", 2),
    ("docs/macro-system.md", 2),
    ("docs/keywords.md", 2),
    ("docs/testing.md", 2),
    ("docs/guide-add-instruction.md", 2),
    ("docs/language-specification.md", 2),
    ("docs/plan/roadmap.md", 2),
    ("docs/plan/risks.md", 2),
    ("docs/requirements.md", 2),
    ("docs/traceability.md", 2),
    ("docs/security-privacy.md", 2),
    ("docs/operations.md", 2),
]

HEADING_RE = re.compile(r"^(#{1,6})\s+(.+)$")

PREAMBLE = """---
title: Context Map
doc_id: DOC-CONTEXT-MAP
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-19
category: overview
source_of_truth: false
---

# Context Map

This file answers one question: **which sections should I read for this task**. It is navigation,
not a source of truth; content and line numbers follow each document.

- **The only must-read-whole documents**: [`development-status.md`](./development-status.md) (≤ 24 KB)
  and the latest handoff under `.ai/sessions/`.
- **Read by section**: locate the start line in this table first, then read 1–3 sections with `Read`'s
  `offset`/`limit`, never more than 150 lines at a time.
- **Never read whole**: `development-log.md`, `test-cases.md`, `tests/test-cases.cmake`,
  `tools/insns.dat`, `src/lang_*tables.h`, Golden files, and any generated artifact.
- **Granularity**: level-two headings by default; `design-insn-tables.md` goes to level three (it is
  the largest document and is most often consulted batch by batch). For finer anchors use
  `grep -n '^### ' <doc>`.
- **`development-log.md` is not listed here**: it has nearly 200 sections and is appended batch by
  batch; locate by date or card number with `grep -nE '^## ' tracking/development-log.md`.
- **Line numbers drift**: this table was generated from measurements taken on 2026-12-19. Line
  numbers may shift after documents change; when a heading is unchanged, relocate it with
  `grep -n '^## ' <doc>`.

## 1. Reading Recipes by Task Type

| Task type | Must read | As needed (read sections, not whole files) |
| --- | --- | --- |
| Any task (starting point) | `AGENTS.md`, all of `development-status.md`, latest handoff | §2 of this file |
| Adding an instruction (data row) | `guide-add-instruction.md`, `design-insn-tables.md` §2 | `syntax-v0.1.md` §9 |
| New encoding kind | The above + the relevant module in `high-level-design.md` | The corresponding ADR, match/emit paths in `src/lang_asm.c` |
| Lexing / syntax / macros | The matching chapter in `syntax-v0.1.md` or `macro-system.md` | `high-level-design.md` §2–§3 |
| Disassembly | The matching chapter in `design-disassembler.md` | Data-row conventions in `design-insn-tables.md` |
| Object files | `design-object-files.md` | The corresponding ADR |
| Config / CLI | `keywords.md` §7, the Golden notes in `testing.md` | `src/opts.c` |
| Build / cross-platform | `operations.md` §2–§3 | `CMakeLists.txt` |
| Documentation batch | `index.md` §1.4, `testing.md` §1.1 | The relevant controlled documents |

## 1.1 Reading Paths by Role

Since the numbering was removed (ADR-0233), reading order is no longer implied by file-name prefixes;
this section states it:

| Role | Path |
| --- | --- |
| Contributor (implementation changes) | `AGENTS.md` → `development-status.md` → the matching FR in `requirements.md` → `high-level-design.md` → the matching low-level design topic → the relevant ADR → `testing.md` |
| User (looking up syntax/CLI) | `guide-user-manual.md` → `syntax-v0.1.md` / `macro-system.md` → `keywords.md` → `operations.md` |
| Reviewer (decisions and coverage) | `index.md` §1.1 → the `adr/` index → `traceability.md` → `security-privacy.md` → archived reports in `comparison/` |

To look up by change type see §1; to locate by section see §2.

## 2. Document Section Index
"""

TRAILER = """## 3. Frequently Used Locator Commands

```sh
grep -nE '^## |^### ' docs/design-insn-tables.md
grep -nE '^## ' tracking/development-log.md | tail -20
grep -n '^### ' .ai/sessions/INDEX.md
grep -n 'avx512' tools/insns.dat | head
```

## 4. Maintenance

Re-run `python tools/gen_context_map.py` to refresh line numbers and sizes; `--check` only compares
content and writes nothing.
Section headings are the only anchors that get referenced, so changing a heading changes the
navigation contract and requires regenerating this file in the same batch.
The size gate lives in `tools/check_context_budget.py`.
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
        parts.append(f"### `{rel}` — {size_kb:,.0f} KB / {len(lines)} lines\n")
        parts.append("| Section | Start line | Approx. KB |")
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


def keep_current_version(rendered: str) -> str:
    """沿用现有文件里的 version。

    文档门禁要求正文改动必须升版，而 PREAMBLE 里的 version 是编写时的基线常量。
    若生成器每次都写回该常量，`--check` 与 `doc_version --check` 会互相拉扯：
    升版后重跑生成器就被打回旧版，再被门禁判为「改了正文却没升版」。所以版本号
    归文档门禁管，生成器只沿用现值。
    """
    if not OUT.is_file():
        return rendered
    current = OUT.read_text(encoding="utf-8")
    match = re.search(r"^version:\s*(\S+)\s*$", current, re.MULTILINE)
    if not match:
        return rendered
    return re.sub(
        r"^version:\s*\S+\s*$",
        f"version: {match.group(1)}",
        rendered,
        count=1,
        flags=re.MULTILINE,
    )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="生成 docs/context-map.md")
    parser.add_argument("--check", action="store_true", help="只检查是否与生成结果一致")
    args = parser.parse_args(argv)

    rendered = keep_current_version(render())
    if args.check:
        current = OUT.read_text(encoding="utf-8") if OUT.is_file() else ""
        if current != rendered:
            print("context-map: docs/context-map.md 与生成结果不一致，请重跑本脚本")
            return 1
        print("context-map: ok")
        return 0

    OUT.write_bytes((rendered).encode("utf-8"))
    print(f"context-map: 已写入 {OUT.relative_to(ROOT)}（{len(rendered.encode('utf-8'))} 字节）")
    return 0


if __name__ == "__main__":
    sys.exit(main())
