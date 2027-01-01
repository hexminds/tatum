#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""文档版本提交锁：正文改了但 frontmatter 的 version 没升，就拒绝提交。

用法：

    python tests/doc_version.py --check                     # 提交锁（默认动作）
    python tests/doc_version.py --bump docs/high-level-design.md # 版本 +0.1 并刷新日期
    python tests/doc_version.py --selftest                  # 在临时仓库验证锁有效
    python tests/doc_version.py --root <仓库根>             # 供测试注入临时目录

规则见 `docs/process/document-versioning.md`：

  - 与 `HEAD` 比对；`HEAD` 中不存在的文件（新增文档）不要求升版。
  - 去掉 frontmatter 后的正文不一致、而 `version` 未变 → 报错。
  - 生成物（`docs/test-cases.md`、`docs/diagnostics.md`）、模板
    （`adr/0000-template.md`）、独立计划（`docs/superpowers/`）豁免。
  - 不在 git 仓库内（如解压的源码包）→ 打印 skipped 并以 0 退出。

退出码：0 = 通过或跳过；1 = 存在未升版的改动。
"""

from __future__ import annotations

import argparse
import datetime
import re
import subprocess
import sys
from pathlib import Path

import env_config  # noqa: F401

ROOT = Path(__file__).resolve().parent.parent

EXEMPT_NAMES = {"test-cases.md", "diagnostics.md", "0000-template.md"}
EXEMPT_DIRS = {"superpowers", "zh-Hans"}
VERSION_RE = re.compile(r"^version:\s*(\d+)\.(\d+)\s*$", re.MULTILINE)
DATE_LINE_RE = re.compile(r"^last_reviewed:\s*.*$", re.MULTILINE)


def controlled_files(root: Path) -> list[Path]:
    files = [root / "AGENTS.md"]
    docs = root / "docs"
    if docs.is_dir():
        for path in sorted(docs.rglob("*.md")):
            if EXEMPT_DIRS & set(path.parts):
                continue
            if path.name in EXEMPT_NAMES:
                continue
            files.append(path)
    return [p for p in files if p.is_file()]


def split_frontmatter(text: str) -> tuple[str, str]:
    """返回 (frontmatter 文本, 正文)。无 frontmatter 时前者为空串。"""
    lines = text.split("\n")
    if not lines or lines[0].strip() != "---":
        return "", text
    for idx in range(1, len(lines)):
        if lines[idx].strip() == "---":
            return "\n".join(lines[1:idx]), "\n".join(lines[idx + 1 :])
    return "", text


def read_version(text: str) -> tuple[int, int] | None:
    head, _ = split_frontmatter(text)
    match = VERSION_RE.search(head)
    if not match:
        return None
    return int(match.group(1)), int(match.group(2))


def git(root: Path, *args: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        ["git", "-C", str(root), *args],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )


def is_git_repo(root: Path) -> bool:
    try:
        result = git(root, "rev-parse", "--is-inside-work-tree")
    except (OSError, subprocess.SubprocessError):
        return False
    return result.returncode == 0 and result.stdout.strip() == "true"


def head_text(root: Path, rel: str) -> str | None:
    result = git(root, "show", f"HEAD:{rel}")
    if result.returncode != 0:
        return None
    return result.stdout


def _changed_since_head(root: Path) -> set[str] | None:
    """Return paths modified relative to HEAD under AGENTS.md or docs/.

    Using one `git diff --name-only -z HEAD` avoids spawning `git show` once
    per controlled document (355+ subprocesses on Windows -> ~12.5s).
    Returns None if the diff command fails so the caller falls back safely.
    """
    result = git(root, "diff", "--name-only", "-z", "HEAD", "--", "AGENTS.md", "docs")
    if result.returncode != 0:
        return None
    return {p for p in result.stdout.split("\0") if p}


def check(root: Path) -> tuple[bool, list[str], dict[str, int]]:
    if not is_git_repo(root):
        return True, [], {"skipped": 1, "checked": 0, "stale": 0}

    changed = _changed_since_head(root)
    errors: list[str] = []
    checked = 0
    stale = 0
    for path in controlled_files(root):
        rel = path.relative_to(root).as_posix()
        if changed is not None and rel not in changed:
            continue
        old = head_text(root, rel)
        if old is None:  # 新增文档
            continue
        new = path.read_text(encoding="utf-8")
        if old == new:
            continue
        checked += 1
        old_version = read_version(old)
        new_version = read_version(new)
        if old_version is None or new_version is None:
            continue  # frontmatter 缺失由 check_docs.py 报
        if split_frontmatter(old)[1] == split_frontmatter(new)[1]:
            continue  # 只改了元数据
        if new_version == old_version:
            stale += 1
            errors.append(
                f"{rel}: 正文已改但 version 仍为 {old_version[0]}.{old_version[1]}"
                f"（应升为 {old_version[0]}.{old_version[1] + 1}）"
            )
    return (not errors), errors, {"skipped": 0, "checked": checked, "stale": stale}


def bump(root: Path, targets: list[str]) -> int:
    today = datetime.date.today().isoformat()
    rc = 0
    for raw in targets:
        path = (root / raw).resolve() if not Path(raw).is_absolute() else Path(raw)
        if not path.is_file():
            print(f"doc_version: 文件不存在：{raw}")
            rc = 1
            continue
        text = path.read_text(encoding="utf-8")
        version = read_version(text)
        if version is None:
            print(f"doc_version: {raw} 没有 version 字段，跳过")
            rc = 1
            continue
        new_version = f"{version[0]}.{version[1] + 1}"
        head, body = split_frontmatter(text)
        if not head:
            print(f"doc_version: {raw} 没有 frontmatter，跳过")
            rc = 1
            continue
        new_head = VERSION_RE.sub(f"version: {new_version}", head, count=1)
        if DATE_LINE_RE.search(new_head):
            new_head = DATE_LINE_RE.sub(f"last_reviewed: {today}", new_head, count=1)
        new_text = "---\n" + new_head + "\n---\n" + body
        with path.open("w", encoding="utf-8", newline="\n") as handle:
            handle.write(new_text)
        print(f"doc_version: {raw} {version[0]}.{version[1]} -> {new_version}")
    return rc


def _selftest() -> list[str]:
    """在临时 git 仓库里验证：不升版被拒、升版通过、新增文件放行。"""
    import tempfile

    failures: list[str] = []
    doc = "---\ntitle: 样例\ndoc_id: DOC-SAMPLE\nversion: 0.1\nstatus: Accepted\n" \
          "owner: tester\nlast_reviewed: 2026-01-01\nsource_of_truth: true\n---\n\n# 样例\n\n正文\n"

    with tempfile.TemporaryDirectory() as tmp:
        repo = Path(tmp)
        (repo / "docs").mkdir()
        (repo / "AGENTS.md").write_text("---\ntitle: a\nversion: 0.1\n---\n\n规则\n", encoding="utf-8")
        target = repo / "docs" / "sample.md"
        target.write_text(doc, encoding="utf-8")

        git(repo, "init", "-q")
        git(repo, "-c", "user.email=t@example.com", "-c", "user.name=t", "add", "-A")
        git(repo, "-c", "user.email=t@example.com", "-c", "user.name=t", "commit", "-qm", "init")

        # 基线应通过
        ok, errors, _ = check(repo)
        if not ok:
            failures.append(f"自检基线应通过，实际：{errors}")

        # 正文改了但不升版 → 必须失败
        target.write_text(doc.replace("正文\n", "正文改了\n"), encoding="utf-8")
        ok2, errors2, stats2 = check(repo)
        if ok2:
            failures.append("自检未检出：正文改动未升版")
        elif not any("应升为 0.2" in e for e in errors2):
            failures.append(f"自检错误信息不提应升版本：{errors2}")
        if stats2["stale"] != 1:
            failures.append(f"自检 stale 计数应为 1，实际 {stats2['stale']}")

        # 用 --bump 升版后应通过
        if bump(repo, ["docs/sample.md"]) != 0:
            failures.append("自检：--bump 执行失败")
        ok3, errors3, _ = check(repo)
        if not ok3:
            failures.append(f"自检：升版后仍报错：{errors3}")
        if read_version(target.read_text(encoding="utf-8")) != (0, 2):
            failures.append("自检：--bump 未把版本改为 0.2")

        # 新增文档（HEAD 中不存在）→ 放行
        (repo / "docs" / "new.md").write_text(
            doc.replace("DOC-SAMPLE", "DOC-NEW"), encoding="utf-8"
        )
        ok4, errors4, _ = check(repo)
        if not ok4:
            failures.append(f"自检：新增文档不应被要求升版：{errors4}")

        # 生成物豁免
        (repo / "docs" / "test-cases.md").write_text(doc, encoding="utf-8")
        ok5, errors5, _ = check(repo)
        if not ok5:
            failures.append(f"自检：生成物应豁免：{errors5}")

    return failures


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="文档版本提交锁")
    parser.add_argument("--root", type=Path, default=ROOT, help="仓库根目录")
    parser.add_argument(
        "--check", action="store_true", help="检查正文改动是否伴随版本升级（默认动作）"
    )
    parser.add_argument("--bump", nargs="+", metavar="FILE", help="给指定文档版本 +0.1")
    parser.add_argument("--selftest", action="store_true", help="在临时仓库验证锁有效")
    args = parser.parse_args(argv)

    if args.bump:
        return bump(args.root, args.bump)

    ok, errors, stats = check(args.root)
    if stats["skipped"]:
        print("doc_version: skipped（不在 git 仓库内）")
    elif not ok:
        print(f"doc_version: {len(errors)} 处正文改动未升版")
        for err in errors:
            print(f"  - {err}")
        print("  修复：python tests/doc_version.py --bump <文件>")
    else:
        print(
            f"doc_version: OK ({stats['checked']} 份文档已变更，"
            f"版本均已升级)"
        )

    rc = 0 if ok else 1
    if args.selftest:
        failures = _selftest()
        if failures:
            print(f"doc_version selftest: {len(failures)} 个失败")
            for item in failures:
                print(f"  - {item}")
            rc = 1
        else:
            print("doc_version selftest: OK (4 项：基线/未升版/升版后/新增与豁免)")
    return rc


if __name__ == "__main__":
    sys.exit(main())
