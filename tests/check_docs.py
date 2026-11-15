#!/usr/bin/env python3
"""校验文档框架的一致性（frontmatter / doc_id / ADR / 链接 / 索引覆盖）。

用法：

    python tests/check_docs.py
    python tests/check_docs.py --root <仓库根>    # 供测试注入临时目录

校验项：

  1. `AGENTS.md` 与 `docs/**/*.md`（除 `docs/superpowers/`）必须带
     frontmatter，且 7 个字段齐全、取值合法。
  2. `doc_id`（ADR 用 `adr_id`）全局唯一；模板的占位 ID 跳过。
  3. ADR：文件名与 `adr_id` 一致、编号从 0001 起连续、`adr/README.md`
     索引表覆盖全部 ADR。
  4. 相对 Markdown 链接（`.md` 目标）必须指向存在的文件。
  5. `docs/00-index.md` 必须登记 `docs/` 根目录下的每份文档。

退出码：0 = 全部通过；1 = 存在问题（逐条打印）。
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

REQUIRED_FIELDS = (
    "title",
    "version",
    "status",
    "owner",
    "last_reviewed",
    "source_of_truth",
)
DOC_STATUS = {"Draft", "Accepted", "Deprecated"}
ADR_STATUS = {"Proposed", "Accepted", "Superseded", "Deprecated", "Rejected"}
VERSION_RE = re.compile(r"^\d+\.\d+$")
DATE_RE = re.compile(r"^\d{4}-\d{2}-\d{2}$")
ADR_FILE_RE = re.compile(r"^(\d{4})-(.+)\.md$")
ADR_ID_RE = re.compile(r"^ADR-(\d{4})$")
LINK_RE = re.compile(r"\]\(([^)\s]+)\)")


def controlled_files(root: Path) -> list[Path]:
    files = [root / "AGENTS.md"]
    docs = root / "docs"
    if docs.is_dir():
        for path in sorted(docs.rglob("*.md")):
            if "superpowers" in path.parts:
                continue
            files.append(path)
    return [p for p in files if p.is_file()]


def parse_frontmatter(path: Path) -> tuple[dict[str, str] | None, list[str]]:
    """返回 (字段字典, 错误列表)。首行不是 `---` 时返回 (None, [...])。"""
    try:
        text = path.read_text(encoding="utf-8")
    except OSError as exc:
        return None, [f"{path}: 无法读取（{exc}）"]
    lines = text.split("\n")
    if not lines or lines[0].strip() != "---":
        return None, [f"{path}: 缺少 frontmatter（首行不是 ---）"]
    fields: dict[str, str] = {}
    for idx in range(1, len(lines)):
        line = lines[idx]
        if line.strip() == "---":
            return fields, []
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        if ":" not in line:
            return None, [f"{path}:{idx + 1}: frontmatter 行无法解析：{line!r}"]
        key, _, value = line.partition(":")
        fields[key.strip()] = value.strip()
    return None, [f"{path}: frontmatter 未闭合（缺少结束的 ---）"]


def check_fields(
    path: Path, fields: dict[str, str], is_adr: bool, skip_values: bool = False
) -> list[str]:
    """校验字段完整性；skip_values=True 时只查存在性（用于含占位值的模板）。"""
    errors: list[str] = []
    rel = path.name
    id_key = "adr_id" if is_adr else "doc_id"
    if id_key not in fields:
        errors.append(f"{rel}: frontmatter 缺少 {id_key}")
    for key in REQUIRED_FIELDS:
        if key not in fields:
            errors.append(f"{rel}: frontmatter 缺少字段 {key}")
    if "title" in fields and not fields["title"]:
        errors.append(f"{rel}: title 为空")
    if skip_values:
        return errors
    if "version" in fields and not VERSION_RE.match(fields["version"]):
        errors.append(f"{rel}: version 应为 x.y，实际 {fields['version']!r}")
    allowed = ADR_STATUS if is_adr else DOC_STATUS
    if "status" in fields and fields["status"] not in allowed:
        errors.append(
            f"{rel}: status={fields['status']!r} 不在 {sorted(allowed)} 内"
        )
    if "owner" in fields and not fields["owner"]:
        errors.append(f"{rel}: owner 为空")
    if "last_reviewed" in fields and not DATE_RE.match(fields["last_reviewed"]):
        errors.append(
            f"{rel}: last_reviewed 应为 YYYY-MM-DD，实际 {fields['last_reviewed']!r}"
        )
    if "source_of_truth" in fields and fields["source_of_truth"] not in {
        "true",
        "false",
    }:
        errors.append(
            f"{rel}: source_of_truth 应为 true/false，实际 "
            f"{fields['source_of_truth']!r}"
        )
    return errors


def check_links(path: Path, root: Path) -> tuple[int, list[str]]:
    errors: list[str] = []
    checked = 0
    text = path.read_text(encoding="utf-8")
    for target in LINK_RE.findall(text):
        if target.startswith(("http://", "https://", "mailto:", "#")):
            continue
        if "{" in target or "<" in target:
            continue
        cleaned = target.split("#", 1)[0]
        if not cleaned.endswith(".md"):
            continue
        checked += 1
        resolved = (path.parent / cleaned).resolve()
        if not resolved.exists():
            errors.append(
                f"{path.relative_to(root)}: 链接目标不存在：{target}"
            )
    return checked, errors


def check_adr(root: Path, docs: dict[Path, dict[str, str]]) -> tuple[int, list[str]]:
    errors: list[str] = []
    adr_dir = root / "docs" / "adr"
    if not adr_dir.is_dir():
        return 0, ["docs/adr/ 目录不存在"]

    numbers: list[int] = []
    for path in sorted(adr_dir.glob("*.md")):
        if path.name == "README.md":
            continue
        match = ADR_FILE_RE.match(path.name)
        if not match:
            errors.append(f"docs/adr/{path.name}: 文件名应为 NNNN-slug.md")
            continue
        num = int(match.group(1))
        if num == 0:  # 模板
            continue
        numbers.append(num)
        fields = docs.get(path)
        if fields is None:
            continue
        adr_id = fields.get("adr_id", "")
        id_match = ADR_ID_RE.match(adr_id)
        if not id_match:
            errors.append(f"docs/adr/{path.name}: adr_id 应为 ADR-NNNN，实际 {adr_id!r}")
        elif int(id_match.group(1)) != num:
            errors.append(
                f"docs/adr/{path.name}: adr_id {adr_id} 与文件名编号 {num:04d} 不一致"
            )

    if numbers:
        expected = list(range(1, max(numbers) + 1))
        missing = [n for n in expected if n not in numbers]
        if missing:
            errors.append(
                "docs/adr/: ADR 编号不连续，缺少 "
                + ", ".join(f"ADR-{n:04d}" for n in missing)
            )
        duplicated = sorted({n for n in numbers if numbers.count(n) > 1})
        if duplicated:
            errors.append(
                "docs/adr/: ADR 编号重复 "
                + ", ".join(f"ADR-{n:04d}" for n in duplicated)
            )

    index = adr_dir / "README.md"
    if index.is_file():
        text = index.read_text(encoding="utf-8")
        for num in sorted(set(numbers)):
            if f"ADR-{num:04d}" not in text:
                errors.append(f"docs/adr/README.md: 索引缺少 ADR-{num:04d}")
    else:
        errors.append("docs/adr/README.md 不存在")

    return len(numbers), errors


def check_index(root: Path) -> tuple[int, list[str]]:
    errors: list[str] = []
    index = root / "docs" / "00-index.md"
    if not index.is_file():
        return 0, ["docs/00-index.md 不存在"]
    text = index.read_text(encoding="utf-8")
    listed = 0
    for path in sorted((root / "docs").glob("*.md")):
        if path.name == "00-index.md":
            continue
        listed += 1
        if path.name not in text:
            errors.append(f"docs/00-index.md: 文档地图未登记 {path.name}")
    return listed, errors


def run(root: Path) -> tuple[bool, list[str], dict[str, int]]:
    files = controlled_files(root)
    errors: list[str] = []
    docs: dict[Path, dict[str, str]] = {}
    ids: dict[str, Path] = {}

    for path in files:
        is_adr = (
            path.parent.name == "adr" and ADR_FILE_RE.match(path.name) is not None
        )
        fields, field_errors = parse_frontmatter(path)
        if field_errors:
            errors.extend(field_errors)
            continue
        assert fields is not None
        docs[path] = fields
        is_template = path.name == "0000-template.md"
        errors.extend(check_fields(path, fields, is_adr, skip_values=is_template))

        id_key = "adr_id" if is_adr else "doc_id"
        value = fields.get(id_key, "")
        if value and not re.match(r"^[A-Z][A-Z0-9-]*$", value):
            errors.append(f"{path.name}: {id_key}={value!r} 应为大写字母/数字/连字符")
        if value and value not in {"ADR-XXXX"}:
            if value in ids and ids[value] != path:
                errors.append(
                    f"{id_key} 重复：{value} 同时出现在 "
                    f"{ids[value].name} 与 {path.name}"
                )
            else:
                ids[value] = path

    link_count = 0
    for path in files:
        checked, link_errors = check_links(path, root)
        link_count += checked
        errors.extend(link_errors)

    adr_count, adr_errors = check_adr(root, docs)
    errors.extend(adr_errors)
    indexed, index_errors = check_index(root)
    errors.extend(index_errors)

    stats = {
        "docs": len(files),
        "ids": len(ids),
        "links": link_count,
        "adrs": adr_count,
        "indexed": indexed,
    }
    return (not errors), errors, stats


def _fm(title: str, doc_id: str | None, adr_id: str | None = None) -> str:
    lines = ["---", f"title: {title}"]
    if adr_id is not None:
        lines.append(f"adr_id: {adr_id}")
    if doc_id is not None:
        lines.append(f"doc_id: {doc_id}")
    lines += [
        "version: 0.1",
        "status: Accepted",
        "owner: tester",
        "last_reviewed: 2026-11-15",
        "source_of_truth: true",
        "---",
        "",
        f"# {title}",
        "",
    ]
    return "\n".join(lines)


def _build_fixture(root: Path) -> None:
    (root / "docs" / "adr").mkdir(parents=True)
    (root / "AGENTS.md").write_text(_fm("agents", "AGENTS"), encoding="utf-8")
    (root / "docs" / "a.md").write_text(_fm("a", "DOC-A"), encoding="utf-8")
    (root / "docs" / "00-index.md").write_text(
        _fm("index", "INDEX") + "见 a.md。\n", encoding="utf-8"
    )
    (root / "docs" / "adr" / "README.md").write_text(
        _fm("adr index", "ADR-INDEX")
        + "| ADR-0001 | x |\n| ADR-0002 | y |\n",
        encoding="utf-8",
    )
    (root / "docs" / "adr" / "0000-template.md").write_text(
        _fm("template", None, "ADR-XXXX"), encoding="utf-8"
    )
    (root / "docs" / "adr" / "0001-one.md").write_text(
        _fm("one", None, "ADR-0001"), encoding="utf-8"
    )
    (root / "docs" / "adr" / "0002-two.md").write_text(
        _fm("two", None, "ADR-0002"), encoding="utf-8"
    )


def _selftest() -> list[str]:
    """在临时目录注入 4 类错误，确认每类都能被检出。"""
    import shutil
    import tempfile

    failures: list[str] = []
    cases = [
        ("缺少 doc_id", "docs/a.md", "缺少 doc_id", lambda t: t.replace("doc_id: DOC-A\n", "")),
        (
            "adr_id 与文件名不一致",
            "docs/adr/0002-two.md",
            "不一致",
            lambda t: t.replace("adr_id: ADR-0002", "adr_id: ADR-0009"),
        ),
        (
            "链接目标不存在",
            "docs/a.md",
            "链接目标不存在",
            lambda t: t + "[坏链](./missing.md)\n",
        ),
    ]

    with tempfile.TemporaryDirectory() as tmp:
        base = Path(tmp) / "base"
        _build_fixture(base)
        ok, errors, _ = run(base)
        if not ok:
            failures.append(f"自检基线应通过，实际报错：{errors}")

        for label, rel, needle, mutate in cases:
            work = Path(tmp) / f"case-{label}"
            shutil.copytree(base, work)
            target = work / rel
            target.write_text(mutate(target.read_text(encoding="utf-8")), encoding="utf-8")
            ok2, errors2, _ = run(work)
            if ok2:
                failures.append(f"自检未检出：{label}")
            elif not any(needle in e for e in errors2):
                failures.append(f"自检错误信息不含 {needle!r}：{label}")

        # ADR 编号缺号：删掉 0001
        work = Path(tmp) / "case-adr-gap"
        shutil.copytree(base, work)
        (work / "docs" / "adr" / "0001-one.md").unlink()
        ok3, errors3, _ = run(work)
        if ok3 or not any("不连续" in e for e in errors3):
            failures.append(f"自检未检出：ADR 编号缺号（{errors3}）")

    return failures


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="校验文档框架一致性")
    parser.add_argument(
        "--root",
        type=Path,
        default=ROOT,
        help="仓库根目录（默认：脚本所在目录的上级）",
    )
    parser.add_argument(
        "--selftest",
        action="store_true",
        help="在临时目录注入错误，验证校验逻辑本身有效",
    )
    args = parser.parse_args(argv)

    ok, errors, stats = run(args.root)
    if not ok:
        print(f"check_docs: {len(errors)} 个问题")
        for err in errors:
            print(f"  - {err}")
        return 1
    print(
        f"check_docs: OK ({stats['docs']} docs, {stats['ids']} unique ids, "
        f"{stats['links']} links, {stats['adrs']} ADRs, "
        f"{stats['indexed']} indexed)"
    )

    if args.selftest:
        failures = _selftest()
        if failures:
            print(f"check_docs selftest: {len(failures)} 个失败")
            for item in failures:
                print(f"  - {item}")
            return 1
        print("check_docs selftest: OK (4/4 类错误均被检出)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
