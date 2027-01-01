#!/usr/bin/env python3

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""生成 .ai/sessions/INDEX.md 与 tracking/task-cards/INDEX.md。

两份索引都是生成物：由本脚本按目录现状重写，**不要手工编辑**。
TC-238（3352606）新增了两个 INDEX 但内容为空，导致「会话启动只读最新一份」
依赖的检索入口实际不存在；本脚本按该卡设计的口径补上内容：
sessions 一行一条（日期 / 会话 / 主体 / 位置，按 `### <YYYY-MM>` 分月），
task-cards 按状态分组（**只读卡片的 status 字段，不改任何卡**）。

用法：
    python tools/gen_ai_index.py           # 重新生成两份索引
    python tools/gen_ai_index.py --check   # 只校验，不写文件（不一致则退出码 1）

索引只从以下位置取数：
    .ai/sessions/SESSION-*.md、.ai/sessions/archive/**/SESSION-*.md
    tracking/task-cards/TC-*.md
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

import env_config  # noqa: F401

ROOT = Path(__file__).resolve().parent.parent
SESSIONS = ROOT / ".ai" / "sessions"
CARDS = ROOT / "tracking" / "task-cards"

SESSION_RE = re.compile(r"^SESSION-(\d{4})(\d{2})(\d{2})-\d{2}$")
CARD_RE = re.compile(r"^(TC-\d+)(?:-.*)?$")

# task-cards 的状态分组顺序；出现表外状态时统一落到最后并原样显示。
CARD_STATUS_ORDER = [
    "Confirmed",
    "In Progress",
    "Done",
    "Completed",
    "Complete",
    "Draft",
    "Open",
    "Superseded",
]
CARD_STATUS_FALLBACK = "Other"


def read_frontmatter(path: Path) -> dict[str, str]:
    """读取文件头部的 key: value 块；容忍两种历史写法（session_id / doc_id）。"""
    try:
        text = path.read_text(encoding="utf-8")
    except OSError:
        return {}
    if not text.startswith("---"):
        return {}
    end = text.find("\n---", 3)
    if end < 0:
        return {}
    fm: dict[str, str] = {}
    for raw in text[3:end].splitlines():
        if not raw.strip() or raw.startswith((" ", "\t", "#")):
            continue
        if ":" not in raw:
            continue
        key, value = raw.split(":", 1)
        fm[key.strip()] = value.strip().strip('"').strip("'")
    return fm


def first_heading(path: Path) -> str:
    try:
        text = path.read_text(encoding="utf-8")
    except OSError:
        return ""
    for line in text.splitlines():
        if line.startswith("# "):
            return line[2:].strip()
    return ""


# 旧记录（2026-11）的 H1 常常只有会话号，主体写在「本轮目标/完成/做了什么」小节里。
# 历史上出现过「本轮目标」「本轮完成」「本轮做了什么」「本轮流程」等写法，按「本轮」前缀收口。
GOAL_PREFIX = "本轮"
GOAL_HEADINGS_EN = {"Objective", "Goal", "Summary", "Outcome"}
GOAL_RANK = (("目标", 0), ("完成", 1), ("做了什么", 2), ("流程", 3))


def goal_section(path: Path) -> str:
    """取「本轮…」小节的第一段，作为 H1 只有会话号时的兜底主体。"""
    try:
        lines = path.read_text(encoding="utf-8").splitlines()
    except OSError:
        return ""
    candidates: list[tuple[int, int]] = []
    for i, line in enumerate(lines):
        if not line.startswith("## "):
            continue
        head = line[3:].strip()
        if not (head.startswith(GOAL_PREFIX) or head in GOAL_HEADINGS_EN):
            continue
        rank = len(GOAL_RANK)
        for needle, order in GOAL_RANK:
            if needle in head:
                rank = order
                break
        candidates.append((rank, i))
    for _, start in sorted(candidates):
        for follow in lines[start + 1 :]:
            text = follow.strip()
            if not text:
                continue
            if text.startswith("#"):
                break
            return text
    return ""


def cell(text: str) -> str:
    """表格单元转义：竖线会破坏列，换行已被去掉。"""
    return text.replace("|", "\\|").strip()


TOPIC_LIMIT = 100


def topic_cell(text: str) -> str:
    """索引只用于定位，主体截断到 100 字符；细节到原记录里看。"""
    text = text.strip()
    # 旧记录的小节常以列表项开头，去掉 `1. ` / `- ` / `* ` 之类的记号。
    stripped = re.sub(r"^(?:[-*+]|\d+[.)])\s+", "", text)
    if stripped:
        text = stripped
    if len(text) > TOPIC_LIMIT:
        text = text[: TOPIC_LIMIT - 1].rstrip() + "…"
    return cell(text)


def collect_sessions() -> list[dict[str, str]]:
    rows: list[dict[str, str]] = []
    paths = sorted(SESSIONS.glob("SESSION-*.md"))
    paths += sorted((SESSIONS / "archive").rglob("SESSION-*.md"))
    for path in paths:
        m = SESSION_RE.match(path.stem)
        if not m:
            continue
        fm = read_frontmatter(path)
        date = fm.get("date") or f"{m.group(1)}-{m.group(2)}-{m.group(3)}"
        topic = fm.get("topic") or fm.get("title") or first_heading(path)
        topic = topic.strip()
        if topic.startswith(path.stem):
            topic = topic[len(path.stem) :].strip(" :-")
        if not topic:
            topic = goal_section(path)
        rows.append(
            {
                "date": date,
                "month": date[:7],
                "session": path.stem,
                "topic": topic,
                "location": path.relative_to(SESSIONS).as_posix(),
            }
        )
    rows.sort(key=lambda r: (r["date"], r["session"]), reverse=True)
    return rows


def render_sessions(rows: list[dict[str, str]]) -> str:
    months: dict[str, list[dict[str, str]]] = {}
    for row in rows:
        months.setdefault(row["month"], []).append(row)
    current = sum(1 for _ in SESSIONS.glob("SESSION-*.md"))
    archived = sum(1 for _ in (SESSIONS / "archive").rglob("SESSION-*.md"))
    out = [
        "# Sessions Index",
        "",
        "> 生成物：`python tools/gen_ai_index.py`。**不要手工编辑**——新交接记录写完后重跑生成器。",
        "> 定位：`grep -n '^### ' .ai/sessions/INDEX.md` 直接跳到月份。",
        "> **不要整读**本文件（约 60 KB）：用 grep 找条，只打开命中的那一份。",
        f"> 收录 {len(rows)} 份：当前 {current} 份，归档 {archived} 份。",
        "",
    ]
    # 跨月必须用 ### 锚点，而一个表格不能跨 ### 断裂，因此按「分月小表」组织，
    # 每段自带表头。
    for month in sorted(months, reverse=True):
        out.append(f"### {month}（{len(months[month])} 份）")
        out.append("")
        out.append("| Date | Session | Topic | Location |")
        out.append("| --- | --- | --- | --- |")
        for row in months[month]:
            out.append(
                f"| {row['date']} | `{row['session']}` | {topic_cell(row['topic'])} | "
                f"[{row['location']}]({row['location']}) |"
            )
        out.append("")
    return "\n".join(out).rstrip("\n") + "\n"


def collect_cards() -> tuple[list[dict[str, str]], dict[str, int]]:
    rows: list[dict[str, str]] = []
    counts: dict[str, int] = {}
    for path in sorted(CARDS.glob("TC-*.md")):
        m = CARD_RE.match(path.stem)
        if not m:
            continue
        fm = read_frontmatter(path)
        status = fm.get("status") or "Unknown"
        counts[status] = counts.get(status, 0) + 1
        rows.append(
            {
                "card": m.group(1),
                "title": fm.get("title") or first_heading(path) or m.group(1),
                "level": fm.get("level") or "-",
                "created": fm.get("created") or "-",
                "status": status,
                "location": path.name,
            }
        )
    rows.sort(key=lambda r: r["card"])
    return rows, counts


def render_cards(rows: list[dict[str, str]], counts: dict[str, int]) -> str:
    order = [s for s in CARD_STATUS_ORDER if s in counts]
    order += sorted(s for s in counts if s not in CARD_STATUS_ORDER)
    out = [
        "# Task Cards Index",
        "",
        "> 生成物：`python tools/gen_ai_index.py`。**不要手工编辑**——卡片状态改完后重跑生成器。",
        "> 本索引只读 `status` 字段，不改变任何卡的状态。",
        f"> 收录 {len(rows)} 张：" + "、".join(f"{s} {counts[s]}" for s in order) + "。",
        "",
        "## By Status",
        "",
    ]
    for status in order:
        group = [r for r in rows if r["status"] == status]
        out.append(f"### {status}（{len(group)}）")
        out.append("")
        out.append("| Card | Title | Level | Created | Location |")
        out.append("| --- | --- | --- | --- | --- |")
        for row in group:
            out.append(
                f"| {row['card']} | {cell(row['title'])} | {row['level']} | {row['created']} | "
                f"[{row['location']}]({row['location']}) |"
            )
        out.append("")
    return "\n".join(out).rstrip("\n") + "\n"


def write_or_check(path: Path, content: str, check: bool) -> bool:
    """返回 True 表示已对齐（或已写入）。"""
    old = path.read_text(encoding="utf-8") if path.exists() else ""
    if old == content:
        print(f"✓ {path.relative_to(ROOT).as_posix()}")
        return True
    if check:
        old_lines = old.splitlines()
        new_lines = content.splitlines()
        print(f"✗ {path.relative_to(ROOT).as_posix()} 与目录现状不一致", file=sys.stderr)
        print(f"  现有 {len(old_lines)} 行，应为 {len(new_lines)} 行", file=sys.stderr)
        print("  修复：python tools/gen_ai_index.py", file=sys.stderr)
        return False
    path.write_bytes((content).encode("utf-8"))
    print(f"↻ {path.relative_to(ROOT).as_posix()} 已重写")
    return True


def _card_num(card_id: str) -> int:
    m = re.search(r"(\d+)", card_id)
    return int(m.group(1)) if m else 0


def count_adrs() -> int:
    adr_dir = ROOT / "docs" / "adr"
    if not adr_dir.is_dir():
        return 0
    return sum(
        1
        for p in adr_dir.glob("[0-9]*.md")
        if p.is_file() and not p.name.startswith("0000-")
    )


def collect_open_bugs() -> list[str]:
    bug_log = ROOT / "tracking" / "bug-log.md"
    if not bug_log.is_file():
        return []
    text = bug_log.read_text(encoding="utf-8", errors="replace")
    parts = re.split(r"(?m)^(?=#{2,3}\s+BUG-\d+)", text)
    open_ids: list[str] = []
    for part in parts:
        m = re.match(r"^#{2,3}\s+(BUG-\d+)", part)
        if not m:
            continue
        if re.search(r"(?im)(?:status|状态)\s*[*：:]+\s*`?Open`?(?:\b|$|[（(])", part):
            open_ids.append(m.group(1))
    return open_ids


def render_status(
    sessions: list[dict[str, str]],
    cards: list[dict[str, str]],
    counts: dict[str, int],
) -> str:
    order = [s for s in CARD_STATUS_ORDER if s in counts]
    order += sorted(s for s in counts if s not in CARD_STATUS_ORDER)
    summary_counts = ", ".join(f"{s} {counts[s]}" for s in order)
    adr_count = count_adrs()
    open_bugs = collect_open_bugs()
    latest_session = sessions[0] if sessions else None
    active_states = {"Confirmed", "In Progress"}
    active_cards = sorted(
        [c for c in cards if c["status"] in active_states],
        key=lambda r: _card_num(r["card"]),
        reverse=True,
    )
    active_total = len(active_cards)
    active_cards = active_cards[:10]
    recent_cards = sorted(cards, key=lambda r: _card_num(r["card"]), reverse=True)[:5]
    recent_sessions = sessions[:5]

    out = [
        "# Workspace Status Board",
        "",
        "> Generated by `python tools/gen_ai_index.py`. Do not edit by hand.",
        "> Session-start quick view (<= 6 KB). Milestone-level snapshot lives in `docs/development-status.md` (updated at milestone boundaries only).",
        "",
        "## Overview",
        "",
        f"- **Task cards**: {len(cards)} ({summary_counts})",
        f"- **Sessions**: {len(sessions)}"
        + (
            f" (latest: [{latest_session['session']}](sessions/{latest_session['location']}))"
            if latest_session
            else ""
        ),
        f"- **ADRs**: {adr_count}",
        f"- **Open bugs**: {len(open_bugs)}"
        + (f" ({', '.join(open_bugs)})" if open_bugs else " (none)"),
        "",
        "## Active Task Cards",
        "",
    ]
    if active_cards:
        out.append("| Card | Status | Level | Title |")
        out.append("| --- | --- | --- | --- |")
        for row in active_cards:
            out.append(
                f"| [{row['card']}](../tracking/task-cards/{row['location']}) | {row['status']} | {row['level']} | {cell(row['title'])} |"
            )
    else:
        out.append("None.")
    out.extend(
        [
            "",
            "## Recent 5 Task Cards",
            "",
            "| Card | Status | Level | Created | Title |",
            "| --- | --- | --- | --- | --- |",
        ]
    )
    for row in recent_cards:
        out.append(
            f"| [{row['card']}](../tracking/task-cards/{row['location']}) | {row['status']} | {row['level']} | {row['created']} | {cell(row['title'])} |"
        )
    out.extend(
        [
            "",
            "## Recent 5 Sessions",
            "",
            "| Date | Session | Topic |",
            "| --- | --- | --- |",
        ]
    )
    for row in recent_sessions:
        out.append(
            f"| {row['date']} | [{row['session']}](sessions/{row['location']}) | {topic_cell(row['topic'])} |"
        )
    out.append("")
    return "\n".join(out)


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description="生成 .ai 与 tracking 下的索引与状态看板")
    ap.add_argument("--check", action="store_true", help="只校验，不写文件")
    args = ap.parse_args(argv)

    sessions = collect_sessions()
    cards, counts = collect_cards()
    if not sessions:
        print("gen_ai_index: 没找到 SESSION-*.md", file=sys.stderr)
        return 1
    if not cards:
        print("gen_ai_index: 没找到 TC-*.md", file=sys.stderr)
        return 1

    ok = write_or_check(SESSIONS / "INDEX.md", render_sessions(sessions), args.check)
    ok &= write_or_check(CARDS / "INDEX.md", render_cards(cards, counts), args.check)
    ok &= write_or_check(ROOT / ".ai" / "STATUS.md", render_status(sessions, cards, counts), args.check)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
