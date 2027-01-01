#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""文档相对链接检查（源 docs/ 与站点镜像通用）。

默认检查 docs/ 下所有 Markdown 的相对链接：目标必须存在；落在 docs/
之外的链接只报告不判错——它们在 GitHub/IDE 里有效，但文档中心无法直接
访问。配合 ``--site`` 检查构建后的镜像（如 ``website/.docs``）时，相对
链接必须留在镜像内，目录链接还必须有 ``index.md`` 或 ``README.md``
入口页，否则判错。

用法::

    python tools/docs/check_doc_links.py
    python tools/docs/check_doc_links.py --strict
    python tools/docs/check_doc_links.py --site --docs website/.docs

退出码：0 = 通过（允许 outside 提示）；1 = 有错误；2 = 参数或目录错误。
脚本只依赖 Python 3 标准库，不进 CTest；站点镜像需先跑 prepare-docs。
"""

from __future__ import annotations

import argparse
import re
import sys
from dataclasses import dataclass
from pathlib import Path
from urllib.parse import unquote

# 与 tests/check_docs.py 保持同一种行内链接识别方式；另外补上引用式定义。
LINK_RE = re.compile(r"\]\(([^)\s]+)\)")
REF_RE = re.compile(r"^\s*\[[^\]]+\]:\s*(\S+)")
FENCE_RE = re.compile(r"^\s*(`{3,}|~{3,})")
SKIP_PREFIXES = ("http://", "https://", "mailto:", "tel:", "data:", "#")


@dataclass(frozen=True)
class Finding:
    kind: str
    file: Path
    target: str
    resolved: Path


def default_root() -> Path:
    """脚本位于 <repo>/tools/docs/ 时自动取仓库根；否则退回当前目录。"""
    candidate = Path(__file__).resolve().parent.parent.parent
    return candidate if (candidate / "docs").is_dir() else Path.cwd()


def mask_inline_code(line: str) -> str:
    """把行内代码（成对反引号）替换为空格，避免把示例里的 ]( 当链接。"""
    chars = list(line)
    index = 0
    while index < len(line):
        if line[index] != "`":
            index += 1
            continue
        end = index
        while end < len(line) and line[end] == "`":
            end += 1
        ticks = line[index:end]
        close = line.find(ticks, end)
        if close == -1:
            break
        for pos in range(index, close + len(ticks)):
            chars[pos] = " "
        index = close + len(ticks)
    return "".join(chars)


def iter_targets(path: Path):
    """产出 (行号, 链接目标)，跳过围栏代码块与行内代码。"""
    fence = ""
    for lineno, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        matched = FENCE_RE.match(line)
        if matched:
            marker = matched.group(1)[0]
            if not fence:
                fence = marker
            elif fence == marker:
                fence = ""
            continue
        if fence:
            continue
        scan = mask_inline_code(line)
        for target in LINK_RE.findall(scan):
            yield lineno, target
        reference = REF_RE.match(scan)
        if reference:
            yield lineno, reference.group(1)


def resolve_target(file: Path, raw: str) -> Path | None:
    """把链接目标解析为绝对路径；纯锚点/空目标返回 None。"""
    target = raw.split("#", 1)[0].split("?", 1)[0]
    if not target:
        return None
    return (file.parent / unquote(target)).resolve()


def has_site_entry(directory: Path) -> bool:
    """VitePress 的目录入口：index.md，或被 rewrites 映射的 README.md。"""
    return (directory / "index.md").is_file() or (directory / "README.md").is_file()


def check(
    docs: Path, site: bool, strict: bool, include_translations: bool = False
) -> tuple[int, list[Finding], list[Finding]]:
    """返回 (检查的链接数, 错误, outside 提示)。

    默认跳过 zh-Hans 译文目录：其中的相对链接按英文源布局书写，从译文位置
    解析必然越界；译文完整性由站点镜像（--site）单独校验。
    """
    errors: list[Finding] = []
    outside: list[Finding] = []
    checked = 0

    for file in sorted(docs.rglob("*.md")):
        if not include_translations and "zh-Hans" in file.parts:
            continue
        for _, raw in iter_targets(file):
            if raw.startswith(SKIP_PREFIXES) or raw.startswith("/"):
                continue
            if "{" in raw or "<" in raw:
                continue
            resolved = resolve_target(file, raw)
            if resolved is None:
                continue
            checked += 1

            if not resolved.exists():
                errors.append(Finding("missing", file, raw, resolved))
                continue

            inside = resolved == docs or docs in resolved.parents
            if not inside:
                finding = Finding("outside", file, raw, resolved)
                if site or strict:
                    errors.append(finding)
                else:
                    outside.append(finding)
                continue

            if site and resolved.is_dir() and resolved != docs and not has_site_entry(resolved):
                errors.append(Finding("no-entry", file, raw, resolved))

    return checked, errors, outside


def display_path(path: Path, root: Path) -> str:
    try:
        return path.relative_to(root).as_posix()
    except ValueError:
        return str(path)


def report(
    docs: Path,
    root: Path,
    checked: int,
    errors: list[Finding],
    outside: list[Finding],
    max_details: int,
) -> None:
    print(f"doc_links: {docs}（{checked} 条相对链接）")

    if outside:
        print(f"outside docs（存在但站点不可直达）: {len(outside)}")
        for finding in outside[:max_details]:
            print(f"  {display_path(finding.file, root)}: {finding.target}")
        if len(outside) > max_details:
            print(f"  ... 另有 {len(outside) - max_details} 条")

    if errors:
        print(f"错误: {len(errors)}")
        for finding in errors[:max_details]:
            print(
                f"  [{finding.kind}] {display_path(finding.file, root)}: "
                f"{finding.target} -> {finding.resolved}"
            )
        if len(errors) > max_details:
            print(f"  ... 另有 {len(errors) - max_details} 条")
        return

    print("OK")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="检查 Markdown 相对链接是否有效")
    parser.add_argument("--root", type=Path, help="仓库根目录（默认自动推断）")
    parser.add_argument("--docs", type=Path, help="文档目录（默认 <root>/docs；相对 --root）")
    parser.add_argument(
        "--site",
        action="store_true",
        help="按站点镜像检查：相对链接不得越出文档目录，目录必须有入口页",
    )
    parser.add_argument(
        "--strict",
        action="store_true",
        help="把 docs/ 之外的链接也判错（默认只提示）",
    )
    parser.add_argument(
        "--include-translations",
        action="store_true",
        help="连同 zh-Hans 译文目录一起检查（默认跳过，译文由站点镜像校验）",
    )
    parser.add_argument("--max-details", type=int, default=50, help="最多打印多少条明细")
    args = parser.parse_args(argv)

    root = (args.root or default_root()).resolve()
    docs = args.docs or Path("docs")
    docs = (root / docs).resolve() if not docs.is_absolute() else docs.resolve()
    if not docs.is_dir():
        print(f"doc_links: 文档目录不存在：{docs}", file=sys.stderr)
        return 2

    # 站点镜像里的译文链接已由 prepare-docs 改写正确，--site 时一并校验；
    # 源文档默认跳过译文目录（其相对链接按英文源布局书写，在译文位置解析会误报）。
    include_zh = args.include_translations or args.site
    checked, errors, outside = check(docs, args.site, args.strict, include_translations=include_zh)
    report(docs, root, checked, errors, outside, max(1, args.max_details))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
