#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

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
  5. `docs/index.md` 必须登记 `docs/` 根目录下的每份文档。
  6. ID 引用完整性：文中引用的 `ADR-NNNN`（对应 `docs/adr/` 文件）、
     `INV-NN`（对应 `docs/charter.md` 的不变量表）、`BUG-NNN`（对应
     `tracking/bug-log.md` 条目）、`SESSION-YYYYMMDD-NN`（对应
     `.ai/sessions/` 文件）、`FR-NN` / `NFR-NN`（对应
     `docs/requirements.md` 表格首列）必须存在。`TC-NNN` 暂不校验——
     任务卡尚未积累，等 `tracking/task-cards/` 有实体后开启。
  7. 追踪覆盖：`docs/requirements.md` 定义的每个 FR / NFR 必须在
     `docs/traceability.md` 里出现（即矩阵有对应行）。
  8. 子目录清单覆盖：受控子目录的实际 `.md` 文件集必须被其清单登记
     （`adr/`→`adr/README.md`、`comparison/`→`comparison/README.md`、
     其余→`index.md`），双向差集为空。
  9. 索引自述一致性：`index.md` 中「低层设计（N 份）」的数字
     必须与 §1.1 表格低层设计行的 `.md` 链接数一致。

  10. 搁置项追踪：ADR 正文出现「Not in this batch」段落（本仓库对
      「本批不做的搁置项」的统一标记）时，该 ADR 的 `ADR-NNNN` 必须
      出现在 `docs/plan/roadmap.md`（阶段/任务组/搁置项的唯一真值源）中，
      否则校验失败。

  11. 中文镜像版本对齐（TC-417）：有 `docs/zh-Hans/` 镜像的英文文档，其镜像
      frontmatter 的 `version` 与 `last_reviewed` 必须与英文源逐字相同
      （`document-versioning.md` §4）。版本超前英文源（数值更大）永远是错误；
      版本落后或日期不一致属于翻译滞后，记入 `tests/zh_hans_mirror_baseline.txt`
      的已知条目不算错误，不在基线中的条目判错；缺少镜像只警告不判错
      （框架阶段镜像逐批翻译，AGENTS.md §1）。

  12. 技术选型同步（ADR-0302+，或任何带 `**Technical selection sync**` 字段的
      Accepted ADR）：正文须含四要素（Background / Decision / Alternatives /
      Examples）、至少 2 个完整 fenced 代码块，并在 `docs/technology-selection.md`
      登记对应 ADR 编号。纯许可/治理类可写 `**Technical selection sync**: N/A`
      显式豁免；历史 ADR 不追改。

退出码：0 = 全部通过；1 = 存在问题（逐条打印）。
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

import env_config  # noqa: F401

ROOT = Path(__file__).resolve().parent.parent

REQUIRED_FIELDS = (
    "title",
    "version",
    "status",
    "owner",
    "last_reviewed",
    "source_of_truth",
)
DOC_STATUS = {"Draft", "Accepted", "Archived", "Deprecated"}
ADR_STATUS = {"Proposed", "Accepted", "Superseded", "Deprecated", "Rejected"}
VERSION_RE = re.compile(r"^\d+\.\d+$")
DATE_RE = re.compile(r"^\d{4}-\d{2}-\d{2}$")
ADR_FILE_RE = re.compile(r"^(\d{4})-(.+)\.md$")
ADR_ID_RE = re.compile(r"^ADR-(\d{4})$")
LINK_RE = re.compile(r"\]\(([^)\s]+)\)")

# 可引用的 ID 及其定义来源。占位形式（含 X 的，如 ADR-XXXX）不匹配这些
# 正则，因此模板不会被误判。
REF_RE = {
    "ADR": re.compile(r"\bADR-(\d{4})\b"),
    "INV": re.compile(r"\bINV-(\d{2})\b"),
    "BUG": re.compile(r"\bBUG-(\d{3})\b"),
    "SESSION": re.compile(r"\bSESSION-(\d{8}-\d{2})\b"),
    "FR": re.compile(r"\bFR-(\d{2,})\b"),
    "NFR": re.compile(r"\bNFR-(\d{2,})\b"),
    "RISK": re.compile(r"\bRISK-(\d{2})\b"),
}
BUG_HEADING_RE = re.compile(r"^##\s+(BUG-\d{3})\b", re.MULTILINE)
# 需求定义只认表格首列，避免「正文里引用一次就算定义」。
REQ_ROW_RE = re.compile(r"^\|\s*((?:N?FR)-\d{2,})\s*\|", re.MULTILINE)
RISK_ROW_RE = re.compile(r"^\|\s*(RISK-\d{2})\s*\|", re.MULTILINE)


# zh-Hans 是 docs/ 受控文档的中文译文镜像，属派生品：不参与 doc_id/ADR
# 编号唯一性、索引登记等事实源校验（否则与根英文版全部重复）。译文的
# 完整性由 prepare-docs + check_doc_links 在镜像层单独保证。
# `archive` holds historical standalone plans without frontmatter; `zh-Hans` is the
# Chinese translation mirror (exempt from doc_id/ADR/index gates).
EXEMPT_DIR_NAMES = {"archive", "zh-Hans"}


def controlled_files(root: Path) -> list[Path]:
    files = [root / "AGENTS.md"]
    docs = root / "docs"
    if docs.is_dir():
        for path in sorted(docs.rglob("*.md")):
            if EXEMPT_DIR_NAMES & set(path.parts):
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
    if (
        fields.get("status") == "Draft"
        and fields.get("source_of_truth") == "true"
    ):
        errors.append(
            f"{rel}: status=Draft 不得标 source_of_truth: true"
            "（Draft 不具约束力，见 index.md §3/§4）"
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
        if not resolved.exists() and not archived_session(root, cleaned):
            errors.append(
                f"{path.relative_to(root)}: 链接目标不存在：{target}"
            )
    return checked, errors


def archived_session(root: Path, cleaned: str) -> bool:
    """交接记录按月归档后，旧路径链接仍按文件名解析到 archive/（TC-238）。"""
    name = Path(cleaned).name
    if not name.startswith("SESSION-"):
        return False
    archive = root / ".ai" / "sessions" / "archive"
    if not archive.is_dir():
        return False
    return any(archive.rglob(name))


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


def defined_ids(root: Path) -> dict[str, set[str]]:
    """收集各类 ID 的已定义集合。缺失的定义源按空集处理。"""
    defined: dict[str, set[str]] = {kind: set() for kind in REF_RE}

    adr_dir = root / "docs" / "adr"
    if adr_dir.is_dir():
        for path in adr_dir.glob("*.md"):
            match = ADR_FILE_RE.match(path.name)
            if match and int(match.group(1)) != 0:
                defined["ADR"].add(f"ADR-{int(match.group(1)):04d}")

    charter = root / "docs" / "charter.md"
    if charter.is_file():
        nums = REF_RE["INV"].findall(charter.read_text(encoding="utf-8"))
        defined["INV"] = {f"INV-{n}" for n in nums}

    for bug_file in (
        root / "tracking" / "bug-log.md",
        root / "docs" / "reference" / "nasm-bugs.md",
    ):
        if bug_file.is_file():
            defined["BUG"] |= set(
                BUG_HEADING_RE.findall(bug_file.read_text(encoding="utf-8")))

    sessions = root / ".ai" / "sessions"
    if sessions.is_dir():
        # 递归：按月归档到 archive/<YYYY-MM>/ 的交接记录仍是合法的引用目标（TC-238）。
        for path in sessions.rglob("SESSION-*.md"):
            defined["SESSION"].add(path.stem)

    risks = root / "docs" / "plan" / "risks.md"
    if risks.is_file():
        defined["RISK"] = set(RISK_ROW_RE.findall(risks.read_text(encoding="utf-8")))

    req = root / "docs" / "requirements.md"
    if req.is_file():
        for token in REQ_ROW_RE.findall(req.read_text(encoding="utf-8")):
            defined["FR" if token.startswith("FR-") else "NFR"].add(token)

    return defined


def check_id_refs(path: Path, root: Path, defined: dict[str, set[str]]) -> tuple[int, list[str]]:
    """校验文中引用的 ID 都有定义；同一 token 只报一次。"""
    errors: list[str] = []
    text = path.read_text(encoding="utf-8")
    checked = 0
    for kind, pattern in REF_RE.items():
        seen: set[str] = set()
        for raw in pattern.findall(text):
            token = f"{kind}-{raw}"
            checked += 1
            if token in seen:
                continue
            seen.add(token)
            if token not in defined[kind]:
                errors.append(
                    f"{path.relative_to(root)}: 引用了未定义的 {token}"
                )
    return checked, errors


def check_traceability(
    root: Path, defined: dict[str, set[str]]
) -> tuple[int, list[str]]:
    """每条 FR/NFR 必须在 traceability.md 里有一行。"""
    tokens = defined["FR"] | defined["NFR"]
    if not tokens:
        return 0, []
    trace = root / "docs" / "traceability.md"
    if not trace.is_file():
        return 0, [
            "docs/traceability.md 不存在，但 docs/requirements.md 已定义需求"
        ]
    text = trace.read_text(encoding="utf-8")
    errors = [
        f"docs/traceability.md: 矩阵缺少 {token} 的行"
        for token in sorted(tokens)
        if token not in text
    ]
    return len(tokens), errors


def check_index(root: Path) -> tuple[int, list[str]]:
    errors: list[str] = []
    index = root / "docs" / "index.md"
    if not index.is_file():
        return 0, ["docs/index.md 不存在"]
    text = index.read_text(encoding="utf-8")
    listed = 0
    for path in sorted((root / "docs").glob("*.md")):
        if path.name == "index.md":
            continue
        listed += 1
        if path.name not in text:
            errors.append(f"docs/index.md: 文档地图未登记 {path.name}")
    return listed, errors


CN_DIGITS = {"零": 0, "一": 1, "二": 2, "三": 3, "四": 4, "五": 5,
             "六": 6, "七": 7, "八": 8, "九": 9, "十": 10}
# 受控子目录 → 其清单文件（相对 docs/）。清单为 None 表示由 index.md 登记。
SUBDIR_MANIFESTS: dict[str, str | None] = {
    "adr": "adr/README.md",
    "comparison": "comparison/README.md",
    "process": None,
    "plan": None,
    "reference": None,
    "onboarding": None,
    "learn": None,
    "external-tools": None,
}
SELF_CLAIM_RE = re.compile(
    r"低层设计（(\d+) 份）|Low-level design \((\d+) (?:parts?|documents?)\)"
)


def check_subdir_coverage(
    root: Path, docs: dict[Path, dict[str, str]]
) -> tuple[int, list[str]]:
    """子目录实际文件集与其清单登记集双向差集必须为空。"""
    errors: list[str] = []
    index = root / "docs" / "index.md"
    index_text = index.read_text(encoding="utf-8") if index.is_file() else ""
    checked = 0
    for subdir, manifest_rel in SUBDIR_MANIFESTS.items():
        directory = root / "docs" / subdir
        if not directory.is_dir():
            continue
        if manifest_rel is None:
            manifest_text = index_text
            manifest_label = "index.md"
        else:
            manifest = root / "docs" / manifest_rel
            manifest_text = (
                manifest.read_text(encoding="utf-8") if manifest.is_file() else ""
            )
            manifest_label = manifest_rel
        for path in sorted(directory.glob("*.md")):
            if path.name == "README.md":
                continue
            adr_match = ADR_FILE_RE.match(path.name) if subdir == "adr" else None
            if subdir == "adr":
                if not adr_match or int(adr_match.group(1)) == 0:
                    continue  # 非 ADR 文件或模板不要求登记
            checked += 1
            # ADR 索引用 ADR-NNNN 文本登记；其余清单用文件名。
            token = (
                f"ADR-{int(adr_match.group(1)):04d}"
                if adr_match
                else path.name
            )
            if token not in manifest_text:
                errors.append(
                    f"{manifest_label}: 未登记 {subdir}/{path.name}"
                )
    return checked, errors


def check_self_claims(root: Path) -> tuple[int, list[str]]:
    """索引里可证伪的自述断言。返回 (检查项数, 错误列表)。"""
    index = root / "docs" / "index.md"
    if not index.is_file():
        return 0, []
    text = index.read_text(encoding="utf-8")
    match = SELF_CLAIM_RE.search(text)
    if not match:
        return 0, []
    claimed = int(match.group(1) or match.group(2))
    row = next(
        (
            line
            for line in text.splitlines()
            if line.startswith("| 低层设计（") or line.startswith("| Low-level design (")
        ),
        "",
    )
    actual = len(LINK_RE.findall(row))
    if claimed != actual:
        return 1, [
            f"docs/index.md: 自述份数不一致——声明「低层设计（{claimed} 份）」，"
            f"表格实际 {actual} 份"
        ]
    return 1, []


def check_deferred_tracking(root: Path) -> tuple[int, list[str]]:
    """ADR 中「Not in this batch」搁置项必须在 roadmap.md 保留指针。"""
    errors: list[str] = []
    adr_dir = root / "docs" / "adr"
    if not adr_dir.is_dir():
        return 0, []
    roadmap = root / "docs" / "plan" / "roadmap.md"
    roadmap_text = roadmap.read_text(encoding="utf-8") if roadmap.is_file() else ""
    checked = 0
    for path in sorted(adr_dir.glob("*.md")):
        if path.name == "README.md":
            continue
        match = ADR_FILE_RE.match(path.name)
        if not match or int(match.group(1)) == 0:
            continue
        if "Not in this batch" not in path.read_text(encoding="utf-8"):
            continue
        checked += 1
        token = f"ADR-{int(match.group(1)):04d}"
        if token not in roadmap_text:
            errors.append(
                f"docs/plan/roadmap.md: {path.name} 含「Not in this batch」但未引用 {token}"
            )
    return checked, errors


TECH_SELECTION_MIN_ADR = 302
TECH_SELECTION_FIELD_RE = re.compile(r"(?im)^\*\*Technical selection sync\*\*:\s*(.+)$")
TECH_SELECTION_EXEMPT_RE = re.compile(r"^N/A\b", re.I)
TECH_ELEMENTS = (
    ("Background", re.compile(r"(?im)^##\s+\d+\.\s*Background\b")),
    ("Decision", re.compile(r"(?im)^##\s+\d+\.\s*Decision\b")),
    ("Alternatives", re.compile(r"(?im)^##\s+\d+\.\s*Alternatives\b")),
    ("Examples", re.compile(r"(?im)^##\s+\d+\.\s*.*Examples\b")),
)


def check_tech_selection_sync(root: Path) -> tuple[int, list[str]]:
    """New Accepted technical ADRs must carry four elements, two complete fenced
    code blocks, and an entry in docs/technology-selection.md (T4 gate)."""
    errors: list[str] = []
    adr_dir = root / "docs" / "adr"
    if not adr_dir.is_dir():
        return 0, []
    tech = root / "docs" / "technology-selection.md"
    tech_text = tech.read_text(encoding="utf-8") if tech.is_file() else ""
    checked = 0
    for path in sorted(adr_dir.glob("[0-9]*.md")):
        match = ADR_FILE_RE.match(path.name)
        if not match:
            continue
        num = int(match.group(1))
        if num == 0:
            continue
        text = path.read_text(encoding="utf-8")
        if "status: Accepted" not in text:
            continue
        field = TECH_SELECTION_FIELD_RE.search(text)
        if field is None and num < TECH_SELECTION_MIN_ADR:
            continue
        if field and TECH_SELECTION_EXEMPT_RE.match(field.group(1).strip()):
            continue
        checked += 1
        rel = path.relative_to(root).as_posix()
        adr_id = f"ADR-{num:04d}"
        if adr_id not in tech_text:
            errors.append(f"docs/technology-selection.md: 缺少 {adr_id} 的技术选型登记")
        for label, rx in TECH_ELEMENTS:
            if not rx.search(text):
                errors.append(f"{rel}: 技术选型四要素缺少 {label}")
        # Two complete fenced blocks open and close with 4 fence lines.
        if len(re.findall(r"(?m)^\s*```", text)) < 4:
            errors.append(f"{rel}: 至少需要 2 个完整 fenced 代码块")
    return checked, errors


MIRROR_BASELINE_REL = Path("tests") / "zh_hans_mirror_baseline.txt"


def _version_tuple(text: str) -> tuple[int, ...] | None:
    parts = text.split(".")
    if not parts or not all(p.isdigit() for p in parts):
        return None
    return tuple(int(p) for p in parts)


def load_mirror_baseline(root: Path) -> set[str]:
    """已知「镜像版本落后于英文源」的文档（相对 docs/，用正斜杠）。"""
    path = root / MIRROR_BASELINE_REL
    if not path.is_file():
        return set()
    entries: set[str] = set()
    for line in path.read_text(encoding="utf-8").splitlines():
        item = line.strip()
        if not item or item.startswith("#"):
            continue
        entries.add(item.replace("\\", "/"))
    return entries


def check_mirror_parity(root: Path) -> dict[str, object]:
    """zh-Hans 镜像 frontmatter 版本对齐检查（TC-417）。"""
    docs = root / "docs"
    mirror_root = docs / "zh-Hans"
    errors: list[str] = []
    warnings: list[str] = []
    misaligned: list[str] = []
    ahead = 0
    checked = 0
    aligned = 0
    if not docs.is_dir():
        return {
            "checked": 0,
            "aligned": 0,
            "misaligned": [],
            "ahead": 0,
            "errors": [],
            "warnings": [],
        }
    baseline = load_mirror_baseline(root)
    used_baseline: set[str] = set()
    for path in sorted(docs.rglob("*.md")):
        rel_parts = path.relative_to(docs).parts
        if EXEMPT_DIR_NAMES & set(rel_parts):
            continue
        rel = path.relative_to(docs).as_posix()
        mirror = mirror_root / rel
        if not mirror.is_file():
            warnings.append(f"docs/zh-Hans/{rel}: 缺少中文镜像")
            continue
        checked += 1
        label = f"docs/zh-Hans/{rel}"
        mirror_text = mirror.read_text(encoding="utf-8")
        mirror_lines = mirror_text.split("\n")
        if not mirror_lines or mirror_lines[0].strip() != "---":
            errors.append(f"{label}: 镜像缺少 frontmatter（首行不是 ---）")
            continue
        fields, field_errors = parse_frontmatter(mirror)
        if field_errors or fields is None:
            errors.append(f"{label}: 镜像 frontmatter 无法解析（{'; '.join(field_errors)}）")
            continue
        missing_fields = [k for k in ("version", "last_reviewed") if k not in fields]
        if missing_fields:
            errors.append(
                f"{label}: 镜像 frontmatter 缺少 {'、'.join(missing_fields)}"
            )
            continue
        source_fields, source_errors = parse_frontmatter(path)
        if source_errors or source_fields is None:
            warnings.append(f"docs/{rel}: 英文源 frontmatter 无法解析，跳过镜像比对")
            continue
        ev = source_fields.get("version", "")
        ed = source_fields.get("last_reviewed", "")
        mv = fields["version"]
        md = fields["last_reviewed"]
        if mv == ev and md == ed:
            aligned += 1
            continue
        misaligned.append(rel)
        mt = _version_tuple(mv)
        et = _version_tuple(ev)
        if mt is not None and et is not None and mt > et:
            ahead += 1
            errors.append(
                f"{label}: 镜像 version {mv} 高于英文源 {ev}（镜像只能落后，不能超前）"
            )
        elif rel in baseline:
            used_baseline.add(rel)
        else:
            errors.append(
                f"{label}: 镜像版本 {mv}/{md} 与英文源 {ev}/{ed} 不一致，"
                "且不在 tests/zh_hans_mirror_baseline.txt 基线中"
            )
    stale = sorted(baseline - used_baseline)
    for rel in stale:
        warnings.append(
            f"tests/zh_hans_mirror_baseline.txt: 条目 {rel} 已对齐或已不存在，可移除"
        )
    return {
        "checked": checked,
        "aligned": aligned,
        "misaligned": misaligned,
        "ahead": ahead,
        "errors": errors,
        "warnings": warnings,
    }


def run(root: Path) -> tuple[bool, list[str], list[str], dict[str, int]]:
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

    defined = defined_ids(root)
    ref_count = 0
    for path in files:
        checked, ref_errors = check_id_refs(path, root, defined)
        ref_count += checked
        errors.extend(ref_errors)

    traced, trace_errors = check_traceability(root, defined)
    errors.extend(trace_errors)

    adr_count, adr_errors = check_adr(root, docs)
    errors.extend(adr_errors)
    indexed, index_errors = check_index(root)
    errors.extend(index_errors)
    subdir_count, subdir_errors = check_subdir_coverage(root, docs)
    errors.extend(subdir_errors)
    claims, claim_errors = check_self_claims(root)
    errors.extend(claim_errors)
    deferred, deferred_errors = check_deferred_tracking(root)
    errors.extend(deferred_errors)
    tech_sync, tech_errors = check_tech_selection_sync(root)
    errors.extend(tech_errors)
    mirror = check_mirror_parity(root)
    errors.extend(mirror["errors"])  # type: ignore[arg-type]
    warnings: list[str] = list(mirror["warnings"])  # type: ignore[arg-type]

    stats = {
        "docs": len(files),
        "ids": len(ids),
        "links": link_count,
        "refs": ref_count,
        "traced": traced,
        "adrs": adr_count,
        "indexed": indexed,
        "subdir": subdir_count,
        "claims": claims,
        "deferred": deferred,
        "tech_sync": tech_sync,
        "mirror_checked": mirror["checked"],
        "mirror_aligned": mirror["aligned"],
        "mirror_misaligned": len(mirror["misaligned"]),  # type: ignore[arg-type]
    }
    return (not errors), errors, warnings, stats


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
    (root / ".ai" / "sessions").mkdir(parents=True)
    (root / "tracking").mkdir(parents=True)
    (root / "AGENTS.md").write_text(_fm("agents", "AGENTS"), encoding="utf-8")
    (root / "docs" / "a.md").write_text(
        _fm("a", "DOC-A") + "见 ADR-0001、BUG-001、INV-01。\n", encoding="utf-8"
    )
    (root / "docs" / "zh-Hans").mkdir(parents=True)
    (root / "docs" / "zh-Hans" / "a.md").write_text(_fm("a", "DOC-A"), encoding="utf-8")
    (root / "docs" / "charter.md").write_text(
        _fm("charter", "CHARTER") + "| INV-01 | 不变量样例 |\n", encoding="utf-8"
    )
    (root / "docs" / "index.md").write_text(
        _fm("index", "INDEX")
        + "见 a.md、charter.md、requirements.md、technology-selection.md、traceability.md、"
        "plan/risks.md、plan/roadmap.md。\n低层设计（1 份）\n| 低层设计（1 份） | [a.md](a.md) |\n",
        encoding="utf-8",
    )
    (root / "docs" / "plan").mkdir(parents=True)
    (root / "docs" / "plan" / "risks.md").write_text(
        _fm("risks", "PLAN-RISKS") + "| RISK-01 | 样例风险 |\n", encoding="utf-8"
    )
    (root / "docs" / "plan" / "roadmap.md").write_text(
        _fm("roadmap", "PLAN-ROADMAP") + "见 ADR-0002。\n", encoding="utf-8"
    )
    (root / "docs" / "comparison").mkdir(parents=True)
    (root / "docs" / "comparison" / "README.md").write_text(
        _fm("comparison index", "COMPARE-INDEX")
        + "归档 [old-report.md](old-report.md)。\n",
        encoding="utf-8",
    )
    (root / "docs" / "comparison" / "old-report.md").write_text(
        _fm("old report", "COMPARE-OLD"), encoding="utf-8"
    )
    (root / "docs" / "requirements.md").write_text(
        _fm("req", "REQ") + "| FR-01 | 样例需求 |\n",
        encoding="utf-8",
    )
    (root / "docs" / "traceability.md").write_text(
        _fm("trace", "TRACE") + "| FR-01 | 设计 | — | 实现 | 测试 | 已实现 |\n",
        encoding="utf-8",
    )
    (root / "tracking" / "bug-log.md").write_text(
        "# Bug 台账\n\n## BUG-001 样例\n", encoding="utf-8"
    )
    (root / ".ai" / "sessions" / "SESSION-20260101-01.md").write_text(
        "# 样例交接\n", encoding="utf-8"
    )
    (root / "docs" / "adr" / "README.md").write_text(
        _fm("adr index", "ADR-INDEX")
        + "| ADR-0001 | x |\n| ADR-0002 | y |\n| ADR-0003 | z |\n",
        encoding="utf-8",
    )
    (root / "docs" / "adr" / "0000-template.md").write_text(
        _fm("template", None, "ADR-XXXX"), encoding="utf-8"
    )
    (root / "docs" / "adr" / "0001-one.md").write_text(
        _fm("one", None, "ADR-0001"), encoding="utf-8"
    )
    (root / "docs" / "adr" / "0002-two.md").write_text(
        _fm("two", None, "ADR-0002") + "Not in this batch\n", encoding="utf-8"
    )
    (root / "docs" / "technology-selection.md").write_text(
        _fm("tech", "TECH") + "ADR-0003 选型登记。\n", encoding="utf-8"
    )
    (root / "docs" / "adr" / "0003-sample.md").write_text(
        _fm("sample", None, "ADR-0003")
        + "**Technical selection sync**: docs/technology-selection.md §1\n\n"
        + "## 1. Background and problem\n\n"
        + "## 2. Decision\n\n"
        + "## 3. Alternatives and reasons for rejection\n\n"
        + "## 4. Complete examples\n\n"
        + "```text\npositive\n```\n\n```text\nnegative\n```\n",
        encoding="utf-8",
    )


def _selftest() -> list[str]:
    """在临时目录逐类注入错误，确认每类都能被检出。"""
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
        (
            "引用未定义的 ADR",
            "docs/a.md",
            "未定义的 ADR-0007",
            lambda t: t + "另见 ADR-0007。\n",
        ),
        (
            "引用未定义的 BUG",
            "docs/a.md",
            "未定义的 BUG-009",
            lambda t: t + "另见 BUG-009。\n",
        ),
        (
            "引用未定义的 INV",
            "docs/a.md",
            "未定义的 INV-99",
            lambda t: t + "另见 INV-99。\n",
        ),
        (
            "引用未定义的 FR",
            "docs/a.md",
            "未定义的 FR-99",
            lambda t: t + "另见 FR-99。\n",
        ),
        (
            "引用未定义的 RISK",
            "docs/a.md",
            "未定义的 RISK-09",
            lambda t: t + "另见 RISK-09。\n",
        ),
        (
            "追踪矩阵缺行",
            "docs/requirements.md",
            "矩阵缺少 FR-02",
            lambda t: t + "| FR-02 | 新需求 |\n",
        ),
        (
            "子目录报告未登记",
            "docs/comparison/README.md",
            "未登记 comparison/old-report.md",
            lambda t: t.replace("[old-report.md](old-report.md)", "（无登记）"),
        ),
        (
            "索引自述份数与表格不符",
            "docs/index.md",
            "自述份数不一致",
            lambda t: t.replace("低层设计（1 份）", "低层设计（7 份）", 1),
        ),
        (
            "Draft 标 source_of_truth true",
            "docs/a.md",
            "status=Draft 不得标",
            lambda t: t.replace("status: Accepted", "status: Draft"),
        ),
        (
            "搁置项缺 roadmap 指针",
            "docs/adr/0001-one.md",
            "未引用 ADR-0001",
            lambda t: t + "Not in this batch\n",
        ),
        (
            "镜像日期不一致且不在基线",
            "docs/zh-Hans/a.md",
            "不一致，且不在 tests/zh_hans_mirror_baseline.txt 基线中",
            lambda t: t.replace("last_reviewed: 2026-11-15", "last_reviewed: 2026-12-01"),
        ),
        (
            "镜像 version 超前英文源",
            "docs/zh-Hans/a.md",
            "高于英文源",
            lambda t: t.replace("version: 0.1", "version: 0.2"),
        ),
        (
            "镜像 frontmatter 缺字段",
            "docs/zh-Hans/a.md",
            "缺少 last_reviewed",
            lambda t: t.replace("last_reviewed: 2026-11-15\n", ""),
        ),
        (
            "技术选型缺完整代码块",
            "docs/adr/0003-sample.md",
            "至少需要 2 个完整 fenced 代码块",
            lambda t: t.replace("```text\nnegative\n```\n", ""),
        ),
        (
            "技术选型缺登记引用",
            "docs/technology-selection.md",
            "缺少 ADR-0003 的技术选型登记",
            lambda t: t.replace("ADR-0003", "ADR-XXXX"),
        ),
    ]

    with tempfile.TemporaryDirectory() as tmp:
        base = Path(tmp) / "base"
        _build_fixture(base)
        ok, errors, _, _ = run(base)
        if not ok:
            failures.append(f"自检基线应通过，实际报错：{errors}")

        for label, rel, needle, mutate in cases:
            work = Path(tmp) / f"case-{label}"
            shutil.copytree(base, work)
            target = work / rel
            target.write_text(mutate(target.read_text(encoding="utf-8")), encoding="utf-8")
            ok2, errors2, _, _ = run(work)
            if ok2:
                failures.append(f"自检未检出：{label}")
            elif not any(needle in e for e in errors2):
                failures.append(f"自检错误信息不含 {needle!r}：{label}")

        # ADR 编号缺号：删掉 0001
        work = Path(tmp) / "case-adr-gap"
        shutil.copytree(base, work)
        (work / "docs" / "adr" / "0001-one.md").unlink()
        ok3, errors3, _, _ = run(work)
        if ok3 or not any("不连续" in e for e in errors3):
            failures.append(f"自检未检出：ADR 编号缺号（{errors3}）")

        # 中文镜像：落后且列入基线 → 不算错误；超前即使在基线也判错
        work = Path(tmp) / "case-mirror-baseline"
        shutil.copytree(base, work)
        (work / "tests").mkdir(parents=True)
        (work / "tests" / "zh_hans_mirror_baseline.txt").write_text(
            "# baseline\na.md\n", encoding="utf-8"
        )
        mirror = work / "docs" / "zh-Hans" / "a.md"
        mirror.write_text(
            mirror.read_text(encoding="utf-8").replace(
                "last_reviewed: 2026-11-15", "last_reviewed: 2026-12-01"
            ),
            encoding="utf-8",
        )
        ok4, errors4, _, _ = run(work)
        if not ok4:
            failures.append(f"自检误报：基线内的镜像落后应通过，实际报错：{errors4}")
        mirror.write_text(
            mirror.read_text(encoding="utf-8").replace("version: 0.1", "version: 0.2"),
            encoding="utf-8",
        )
        ok5, errors5, _, _ = run(work)
        if ok5 or not any("高于英文源" in e for e in errors5):
            failures.append(f"自检未检出：基线内的镜像 version 超前（{errors5}）")

        # 缺少镜像只警告不判错
        work = Path(tmp) / "case-mirror-missing"
        shutil.copytree(base, work)
        (work / "docs" / "zh-Hans" / "a.md").unlink()
        ok6, errors6, warnings6, _ = run(work)
        if not ok6:
            failures.append(f"自检误报：缺少镜像不应判错（{errors6}）")
        elif not any("缺少中文镜像" in w for w in warnings6):
            failures.append(f"自检未报告：缺少镜像应给出警告（{warnings6}）")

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
    parser.add_argument(
        "--mirror-parity",
        action="store_true",
        help="只跑中文镜像 frontmatter 版本对齐检查（TC-417）",
    )
    args = parser.parse_args(argv)

    if args.mirror_parity:
        result = check_mirror_parity(args.root)
        errors_m = result["errors"]
        warnings_m = result["warnings"]
        assert isinstance(errors_m, list) and isinstance(warnings_m, list)
        print(
            f"check_mirror_parity: {result['checked']} pairs, "
            f"{result['aligned']} aligned, "
            f"{len(result['misaligned'])} behind baseline, "  # type: ignore[arg-type]
            f"{result['ahead']} ahead"
        )
        for warn in warnings_m:
            print(f"  ! {warn}")
        if errors_m:
            print(f"check_mirror_parity: {len(errors_m)} 个问题")
            for err in errors_m:
                print(f"  - {err}")
            return 1
        return 0

    ok, errors, warnings, stats = run(args.root)
    for warn in warnings:
        print(f"  ! {warn}")
    if not ok:
        print(f"check_docs: {len(errors)} 个问题")
        for err in errors:
            print(f"  - {err}")
    else:
        print(
            f"check_docs: OK ({stats['docs']} docs, {stats['ids']} unique ids, "
            f"{stats['links']} links, {stats['refs']} id refs, "
            f"{stats['traced']} requirements traced, "
            f"{stats['adrs']} ADRs, {stats['indexed']} indexed, "
            f"{stats['deferred']} deferred tracked, "
            f"zh-Hans {stats['mirror_aligned']}/{stats['mirror_checked']} aligned, "
            f"{stats['mirror_misaligned']} behind baseline)"
        )

    rc = 0 if ok else 1

    # 自检独立于仓库状态：仓库暂时不一致时也要能证明门禁逻辑本身有效，
    # 否则"修到不报错"会成为唯一的判定依据。
    if args.selftest:
        failures = _selftest()
        if failures:
            print(f"check_docs selftest: {len(failures)} 个失败")
            for item in failures:
                print(f"  - {item}")
            rc = 1
        else:
            print("check_docs selftest: OK (all negative cases detected)")
    return rc


if __name__ == "__main__":
    sys.exit(main())
