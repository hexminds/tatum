#!/usr/bin/env python3

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""会话启动上下文的体积门禁。

只依赖 Python 3 标准库（AGENTS.md §3 INV-05）。上限来自 TC-238：
status 是唯一必读全文，必须保持小而新；交接与任务卡按单份控制，防止
「一次会话写一份长文」把后续每轮的检索成本推高。

用法：
    python tools/check_context_budget.py            # 检查仓库
    python tools/check_context_budget.py --selftest # 自检（临时目录）
"""

from __future__ import annotations

import argparse
import re
import sys
import tempfile
from pathlib import Path

import env_config  # noqa: F401

ROOT = Path(__file__).resolve().parent.parent

KB = 1024

# (glob, 单份上限字节, 说明, 生效日期)；生效日期为 None 表示全量检查。
# 生效日期用于「新记录必须达标、旧记录不动」：旧交接与旧任务卡已入库，
# 改写它们等于改历史事实（append-only），故只约束该日期及以后的文件。
# status 上限由 20 KB 调到 24 KB（2026-12-13）：英文事实源（ADR-0234）比同内容的
# 中文长约 13%，20 KB 是按中文校准的值；内容未增，只是语言变长。
# AGENTS.md 上限由 16 KB 调到 20 KB（2027-01-02，ADR-0313 / TC-536）：为加回
# .local/AGENTS.local.md 会话启动入口留出余量，整体仍受 --boot token 上限约束。
RULES: tuple[tuple[str, int, str, str | None], ...] = (
    (".ai/STATUS.md", 6 * KB, "自动状态看板（会话启动必读，由 gen_ai_index.py 生成）", None),
    ("docs/development-status.md", 24 * KB, "里程碑状态快照（按需查，大阶段切换时更新）", None),
    ("docs/context-map.md", 32 * KB, "章节定位图（按需查，不整读）", None),
    ("AGENTS.md", 20 * KB, "AI 协作契约（每次会话注入）", None),
    (".ai/sessions/SESSION-*.md", 8 * KB, "单份会话交接", "2026-12-02"),
    ("tracking/task-cards/TC-*.md", 24 * KB, "单张任务卡", "2026-12-02"),
)

SESSION_DATE_RE = re.compile(r"SESSION-(\d{4})(\d{2})(\d{2})-")
CARD_DATE_RE = re.compile(r"^created:\s*(\d{4})-(\d{2})-(\d{2})\s*$", re.MULTILINE)


def file_date(path: Path, glob: str) -> str | None:
    if glob.endswith("SESSION-*.md"):
        match = SESSION_DATE_RE.search(path.name)
        if match:
            return f"{match.group(1)}-{match.group(2)}-{match.group(3)}"
        return None
    if glob.endswith("TC-*.md"):
        head = path.read_text(encoding="utf-8", errors="replace")[:600]
        match = CARD_DATE_RE.search(head)
        if match:
            return f"{match.group(1)}-{match.group(2)}-{match.group(3)}"
    return None


def measure(glob: str, root: Path) -> list[Path]:
    pattern = glob
    if "/" in glob:
        head, tail = glob.rsplit("/", 1)
        base = root / head
        if not base.is_dir():
            return []
        return sorted(p for p in base.rglob(tail) if p.is_file())
    base = root / glob
    return [base] if base.is_file() else []


def check_root(root: Path, rules=RULES) -> tuple[list[str], list[str]]:
    """返回 (超限说明, 统计说明)。"""
    errors: list[str] = []
    notes: list[str] = []
    for glob, cap, label, since in rules:
        files = measure(glob, root)
        if not files:
            continue
        sizes = sorted(((p.stat().st_size, p) for p in files), reverse=True)
        notes.append(f"{label}: {len(files)} 份，最大 {sizes[0][0] / KB:.1f} KB / 上限 {cap / KB:.0f} KB")
        for size, path in sizes:
            if size <= cap:
                continue
            if since is not None:
                d = file_date(path, glob)
                if d is not None and d < since:
                    continue  # 生效日之前的旧记录：只提示，不判红
            rel = path.relative_to(root).as_posix()
            errors.append(
                f"{rel}: {size / KB:.1f} KB 超过上限 {cap / KB:.0f} KB（{label}）"
            )
    return errors, notes


def selftest() -> int:
    failures: list[str] = []
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        (root / "docs").mkdir()
        (root / ".ai" / "sessions").mkdir(parents=True)
        (root / "docs" / "development-status.md").write_text("ok", encoding="utf-8")
        errors, notes = check_root(
            root, (("docs/development-status.md", 100, "样例", None),)
        )
        if errors or not notes:
            failures.append("小文件应通过并给出统计")
        (root / "docs" / "development-status.md").write_text("x" * 200, encoding="utf-8")
        errors, _ = check_root(root, (("docs/development-status.md", 100, "样例", None),))
        if not errors:
            failures.append("超限文件应报错")
        archived = root / ".ai" / "sessions" / "archive" / "2026-11" / "SESSION-20261101-01.md"
        archived.parent.mkdir(parents=True)
        archived.write_text("y" * 200, encoding="utf-8")
        errors, _ = check_root(
            root, ((".ai/sessions/SESSION-*.md", 100, "交接", "2026-12-02"),)
        )
        if errors:
            failures.append("生效日之前的旧交接应放行")
        new_one = root / ".ai" / "sessions" / "SESSION-20261202-01.md"
        new_one.write_text("z" * 200, encoding="utf-8")
        errors, _ = check_root(
            root, ((".ai/sessions/SESSION-*.md", 100, "交接", "2026-12-02"),)
        )
        if not errors:
            failures.append("生效日之后的新交接应报错（且递归含归档目录）")
    for item in failures:
        print(f"selftest: {item}")
    if not failures:
        print("selftest: ok")
    return 0 if not failures else 1


def boot_files(root: Path) -> list[tuple[str, Path]]:
    """会话启动必读集合：AGENTS.md + status + 最新一份交接（按文件名倒序）。"""
    items: list[tuple[str, Path]] = []
    agents = root / "AGENTS.md"
    if agents.is_file():
        items.append(("AGENTS.md（每次注入）", agents))
    ai_status = root / ".ai" / "STATUS.md"
    if ai_status.is_file():
        items.append((".ai/STATUS.md（自动状态看板）", ai_status))
    else:
        status = root / "docs" / "development-status.md"
        if status.is_file():
            items.append(("development-status.md（必读全文）", status))
    sessions = root / ".ai" / "sessions"
    if sessions.is_dir():
        names = sorted((p for p in sessions.rglob("SESSION-*.md") if p.parent == sessions),
                       key=lambda p: p.name, reverse=True)
        if names:
            items.append((f"{names[0].name}（最新交接）", names[0]))
    return items


def estimate_tokens(path: Path) -> int:
    """粗估 token：中文按 0.65 token/字，其余按 3.8 字符/token。

    这是口径固定的估算，不是分词器实测；用于「有没有失控」的判据，
    阈值留足余量，不追求绝对值精确。
    """
    text = path.read_text(encoding="utf-8", errors="replace")
    cjk = sum(1 for ch in text if "\u4e00" <= ch <= "\u9fff")
    return int(cjk * 0.65 + (len(text) - cjk) / 3.8)


def check_boot(root: Path, max_tokens: int) -> tuple[list[str], list[str]]:
    errors: list[str] = []
    notes: list[str] = []
    total = 0
    for label, path in boot_files(root):
        tokens = estimate_tokens(path)
        total += tokens
        notes.append(f"{label}: {path.stat().st_size / KB:.1f} KB ≈ {tokens:,} tokens")
    notes.append(f"启动合计 ≈ {total:,} tokens / 上限 {max_tokens:,}")
    if total > max_tokens:
        errors.append(
            f"启动必读合计 ≈ {total:,} tokens，超过上限 {max_tokens:,}："
            "先把 status 的历史移入 development-log，再考虑压缩交接"
        )
    return errors, notes


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="检查会话启动上下文的体积上限")
    parser.add_argument("--selftest", action="store_true", help="在临时目录跑自检")
    parser.add_argument("--boot", action="store_true", help="估算启动必读的 token 总量")
    parser.add_argument("--max-tokens", type=int, default=20000,
                        help="--boot 的告警阈值（默认 20000）")
    args = parser.parse_args(argv)

    if args.selftest:
        return selftest()

    if args.boot:
        errors, notes = check_boot(ROOT, args.max_tokens)
        for note in notes:
            print(f"· {note}")
        if errors:
            print("")
            for err in errors:
                print(f"✗ {err}")
            return 1
        print("context-boot: ok")
        return 0

    errors, notes = check_root(ROOT)
    for note in notes:
        print(f"· {note}")
    if errors:
        print("")
        for err in errors:
            print(f"✗ {err}")
        print("")
        print("瘦身建议：历史移入 development-log（append-only），本文件只留当前有效事实。")
        return 1
    print("context-budget: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
