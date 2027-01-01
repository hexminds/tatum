#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""NASM 3.02 指令覆盖审计（ADR-0115 / TC-163）。

以 NASM 3.02 手册 Appendix F 为候选全集，用固定模板做黑盒双汇编，
只输出「NASM 接受而 tatum 拒绝」的候选并分类。只读：不改指令表、
不改三判据、不补指令。

用法::

    python tools/probes/audit_insn_coverage.py --self-test
    python tools/probes/audit_insn_coverage.py --pdf <nasmdoc.pdf> \
        --nasm <nasm.exe> --tatum <tatum.exe> --out <report.md>
    python tools/probes/audit_insn_coverage.py --check --report <report.md>

``--check`` 重跑审计并与既有报告逐字节比对，用于人工复核。脚本不进
CTest（依赖本机 NASM 安装与 PDF）。
"""

from __future__ import annotations

import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path

TEMPLATE_VERSION = 1
"""操作数模板集版本号；模板改动必须升版，否则 --check 无法发现漂移。"""

REPORT_DATE = "2026-11-30"
"""报告落盘日期（归档快照冻结）；更新报告时随之改动并升报告 version。"""

TEMPLATES: tuple[str, ...] = (
    "",
    "al", "ax", "eax", "rax",
    "al, bl", "ax, bx", "eax, ebx", "rax, rbx",
    "eax, 1", "ax, 1", "al, 1",
    "xmm0, xmm1", "ymm0, ymm1", "zmm0, zmm1",
    "[eax]", "eax, [ebx]", "[eax], eax",
    "xmm0, [eax]", "zmm0, [eax], 1",
    "eax, ebx, ecx",
)

APPENDIX_TITLE = "Appendix F: Instruction List"
PSEUDO_HEAD = "F.1.1 Special instructions"
NEXT_SECTION = re.compile(r"^\s*F\.1\.2")
ENTRY = re.compile(r"^\s{4,}([A-Z][A-Z0-9_.]*)\s{2,}(\S.*?)\s*$")
FLAGS = re.compile(r"[A-Z0-9_,.\-]+")

SUPPORTED = "supported"
CANDIDATE = "candidate"
UNDETERMINED = "undetermined"


@dataclass(frozen=True)
class Entry:
    """附录 F 的一条指令条目（助记符、操作数类型词、CPU/特性标记）。"""

    mnemonic: str
    operands: str
    flags: str


def extract_appendix_f(text: str) -> list[Entry]:
    """从 pdftotext -layout 的全文提取附录 F 的机器指令条目。

    排除 F.1.1 的 pseudo-ops 段；终止于下一个 Appendix（或全文末尾）。
    PDF 分页会把续行的前导空格压掉一截，所以条目行的缩进用「至少 4
    空格」而不是固定列。
    """
    lines = text.splitlines(keepends=False)
    start = next((i for i, l in enumerate(lines) if APPENDIX_TITLE in l), None)
    if start is None:
        return []
    pseudo = next((i for i in range(start + 1, len(lines))
                   if PSEUDO_HEAD in lines[i]), start)
    first_insn = next((i for i in range(pseudo + 1, len(lines))
                       if NEXT_SECTION.match(lines[i])), pseudo + 1)
    end = next((i for i in range(first_insn, len(lines))
                if re.match(r"^\s*Appendix G:", lines[i])), len(lines))
    out: list[Entry] = []
    for line in lines[first_insn:end]:
        m = ENTRY.match(line)
        if not m:
            continue
        # 最后一列是 CPU/特性标记；无操作数的行（如 NOP）只有这一列。
        parts = m.group(2).split()
        if not parts or not FLAGS.fullmatch(parts[-1]):
            continue
        out.append(Entry(m.group(1).lower(), " ".join(parts[:-1]), parts[-1]))
    return out


def classify(nasm_ok: bool, tatum_ok: bool) -> str:
    """按 ADR-0115 D2 给双汇编结果分类。"""
    if nasm_ok:
        return SUPPORTED if tatum_ok else CANDIDATE
    return UNDETERMINED


def template_fingerprint() -> str:
    """返回模板集的稳定摘要，随报告存档以发现模板漂移。"""
    blob = f"v{TEMPLATE_VERSION}\n" + "\n".join(TEMPLATES) + "\n"
    return hashlib.sha256(blob.encode("utf-8")).hexdigest()[:16]


def report_body(text: str) -> str:
    """去掉归档 frontmatter 后的正文。

    frontmatter 里的 `version` 由 `tests/doc_version.py --bump` 维护，
    与审计结果无关；`--check` 只对拍正文，否则每次升版都会假报差异。
    """
    if not text.startswith("---\n"):
        return text
    end = text.find("\n---\n", 4)
    if end < 0:
        return text
    return text[end + 5:]


def render_report(entries: list[Entry], groups: dict[str, list[tuple[str, str]]],
                  source_note: str) -> str:
    """纯函数渲染报告，保证同输入逐字节相同、同一源码只列一次。"""
    groups = {k: list(dict.fromkeys(v)) for k, v in groups.items()}
    uniq_mn = len({e.mnemonic for e in entries})
    out: list[str] = [
        "---",
        f"title: NASM 3.02 指令覆盖审计（{REPORT_DATE}）",
        "doc_id: COMPARE-INSN-COVERAGE-AUDIT",
        "version: 0.1",
        "status: Draft",
        "owner: funnyddq",
        f"last_reviewed: {REPORT_DATE}",
        "source_of_truth: false",
        "---",
        "",
        "# NASM 3.02 指令覆盖审计",
        "",
        "## 判据与语料",
        "",
        "- 判据：ADR-0115 D1–D5；实施：TC-163。",
        f"- 语料来源：{source_note}",
        f"- 附录 F 机器指令条目：{len(entries)}（唯一助记符 {uniq_mn}）",
        f"- TEMPLATE_VERSION={TEMPLATE_VERSION}",
        f"- template-sha256={template_fingerprint()}",
        "",
        "## 统计",
        "",
        "| 分类 | 条数 |",
        "| --- | ---: |",
    ]
    for key, label in (
        (SUPPORTED, "两侧都成功（非缺口）"),
        (CANDIDATE, "候选缺口"),
        (UNDETERMINED, "未定（模板未覆盖）"),
    ):
        out.append(f"| {label} | {len(groups.get(key, []))} |")
    out += ["", "## 候选缺口（NASM 接受、tatum 拒绝）", "",
            "| 源码（`bits 64`） | tatum 诊断 |", "| --- | --- |"]
    for src, diag in groups.get(CANDIDATE, []):
        out.append(f"| `{src}` | {diag} |")
    out += ["", "## 未定（两侧均失败，模板未覆盖该形态）", ""]
    for src, diag in groups.get(UNDETERMINED, []):
        out.append(f"- `{src}`" + (f" — {diag}" if diag else ""))
    out += ["", "## 已支持（仅计数，不逐条列）", "",
            f"共 {len(groups.get(SUPPORTED, []))} 条助记符在试探模板下两侧都成功，"
            "包括由 tatum 手写分派族支持的 `in`/`sgdt`/`lgdt` 一类名字差集假阳性。",
            "", "## 口径边界", "",
            "- 候选只表示「手册列出、本机 NASM 接受、tatum 拒绝」，不是缺陷判定。",
            "- 已登记偏离需人工对照 ADR-0074 §4.2 后逐条标注；本脚本不自动定性。",
            "- 补登记须另开 ADR/TC 并定逐字节判据；本审计不改任何产物。",
            ""]
    return "\n".join(out)


def self_test() -> int:
    """4 条纯函数断言（红阶段先写，全部依赖尚未实现的代码）。"""
    sample = "\n".join(
        [
            "230",
            "      Appendix F: Instruction List",
            " F.1.1 Special instructions (pseudo-ops)",
            "      DB                                         PSEUDO",
            "      EQU              imm                       PSEUDO,DFV",
            " F.1.2 No operation",
            "      NOP                                        BESTDIS,8086",
            "      MOV              reg_al,mem_offs           SM0-1,8086",
            "      MOV              rm64,reg64                SM0-1,LONG",
            "",
        ]
    )
    got = extract_appendix_f(sample)
    assert [e.mnemonic for e in got] == ["nop", "mov", "mov"], got
    assert got[0].operands == "" and got[0].flags == "BESTDIS,8086", got[0]

    assert classify(True, True) == SUPPORTED
    assert classify(True, False) == CANDIDATE
    assert classify(False, False) == UNDETERMINED

    fp = template_fingerprint()
    assert len(fp) == 16 and re.fullmatch(r"[0-9a-f]{16}", fp), fp

    groups = {
        SUPPORTED: [("sgdt [eax]", "")],
        CANDIDATE: [("movdiri [eax], eax", "error[AS122]")],
        UNDETERMINED: [("out", "")],
    }
    report = render_report(got, groups, "nasmdoc.pdf 3.02")
    assert f"TEMPLATE_VERSION={TEMPLATE_VERSION}" in report
    assert "template-sha256=" + fp in report
    assert "movdiri [eax], eax" in report and "error[AS122]" in report
    assert report.startswith("---\n") and "doc_id: COMPARE-INSN-COVERAGE-AUDIT" in report
    assert render_report(got, groups, "nasmdoc.pdf 3.02") == report
    # frontmatter 的 version 由 doc_version.py 维护，不参与 --check 对拍。
    assert report_body("---\nversion: 0.1\n---\nbody\n") == "body\n"
    assert report_body("body\n") == "body\n"

    # 附录 F 同一助记符有多条 addressing mode，报告必须按源码去重。
    dup = {k: list(v) for k, v in groups.items()}
    dup[CANDIDATE].append(dup[CANDIDATE][0])
    dup[UNDETERMINED].append(dup[UNDETERMINED][0])
    assert render_report(got, dup, "nasmdoc.pdf 3.02") == report
    return 0


def _normalize_diag(raw: bytes, src: Path) -> str:
    """只留最后一条错误行并去掉临时路径，保证报告逐字节可复现。"""
    text = raw.decode("utf-8", "replace")
    lines = [l.strip() for l in text.splitlines()
             if "error[" in l or "warning[" in l]
    line = lines[-1] if lines else ""
    line = line.replace(str(src) + ":", "")
    return line.strip()


def _probe_one(index: int, mn: str, nasm: str, tatum: str,
               tmp: Path) -> tuple[str, str, str]:
    """对单个助记符逐模板试探，命中第一个 NASM 成功的形式即停。"""
    stem = re.sub(r"[^A-Za-z0-9]", "_", mn)
    src = tmp / f"p{index:05d}_{stem}.asm"
    nbin = src.with_suffix(".nasm.bin")
    tbin = src.with_suffix(".tatum.bin")
    for tpl in TEMPLATES:
        src.write_bytes((f"bits 64\n{mn} {tpl}\n").encode("utf-8"))
        rn = subprocess.run(
            [nasm, "-f", "bin", "-o", str(nbin), str(src)],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
        )
        if rn.returncode != 0:
            continue
        code = f"{mn} {tpl}".strip()
        rt = subprocess.run(
            [tatum, "--syntax", "nasm", "-f", "bin", "-o", str(tbin), str(src)],
            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
        )
        key = classify(True, rt.returncode == 0)
        return key, code, "" if key == SUPPORTED else _normalize_diag(rt.stderr, src)
    return UNDETERMINED, mn, ""


def _run_audit(args: argparse.Namespace) -> str:
    pdftotext = args.pdftotext or shutil.which("pdftotext")
    nasm = args.nasm or shutil.which("nasm")
    if not pdftotext or not Path(pdftotext).is_file():
        raise SystemExit("pdftotext not found; pass --pdftotext")
    if not nasm or not Path(nasm).is_file():
        raise SystemExit("nasm not found; pass --nasm")
    tatum = args.tatum
    if not Path(tatum).is_file():
        raise SystemExit(f"tatum not found: {tatum}")

    # 手册定位：--pdf > $NASMDOC_PDF > NASM 同目录的 nasmdoc.pdf > 当前目录。
    # 不写死本机绝对路径；Windows 版 NASM 安装包把手册与 nasm.exe 放在一起。
    env_pdf = os.environ.get("NASMDOC_PDF")
    beside_nasm = Path(nasm).resolve().parent / "nasmdoc.pdf"
    pdf = Path(args.pdf) if args.pdf else Path(
        env_pdf or (beside_nasm if beside_nasm.is_file() else "nasmdoc.pdf"))
    if not pdf.is_file():
        raise SystemExit(f"manual PDF not found: {pdf}; pass --pdf or set NASMDOC_PDF")

    with tempfile.TemporaryDirectory(prefix="tatum-cov-") as td:
        tmp = Path(td)
        txt = tmp / "nasmdoc.txt"
        subprocess.run([pdftotext, "-layout", str(pdf), str(txt)], check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        entries = extract_appendix_f(txt.read_text(encoding="utf-8", errors="replace"))
        if not entries:
            raise SystemExit("appendix F not found or empty in the PDF")
        # 附录 F 每个助记符有多条 addressing mode；按唯一助记符探测一次，
        # 避免同一源码在报告里重复出现（TC-163 去重断言）。
        mnemonics = list(dict.fromkeys(e.mnemonic for e in entries))
        with ThreadPoolExecutor(max_workers=args.jobs) as pool:
            results = list(pool.map(
                lambda pair: _probe_one(pair[0], pair[1], str(nasm), str(tatum), tmp),
                enumerate(mnemonics),
            ))

    groups: dict[str, list[tuple[str, str]]] = {
        SUPPORTED: [], CANDIDATE: [], UNDETERMINED: []
    }
    for key, code, diag in results:
        groups[key].append((code, diag))
    for key in groups:
        groups[key].sort(key=lambda item: item[0])
    ver = subprocess.run([str(nasm), "-v"], capture_output=True, text=True).stdout.strip()
    source = f"{pdf.name}（{ver}）"
    return render_report(entries, groups, source)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--self-test", action="store_true", help="run pure-function assertions")
    ap.add_argument("--pdf", help="NASM 3.02 manual PDF "
                    "(default: $NASMDOC_PDF, else nasmdoc.pdf beside nasm)")
    ap.add_argument("--pdftotext", help="pdftotext executable (default: PATH)")
    ap.add_argument("--nasm", help="NASM 3.02 executable (default: PATH)")
    ap.add_argument("--tatum", default="build/bin/Release/tatum.exe",
                    help="tatum executable to audit")
    ap.add_argument("--out", help="write the rendered report here")
    ap.add_argument("--report", help="existing report for --check comparison")
    ap.add_argument("--check", action="store_true", help="re-run and byte-compare with --report")
    ap.add_argument("--jobs", type=int, default=8, help="parallel probe workers")
    args = ap.parse_args(argv)
    if args.self_test:
        return self_test()

    report = _run_audit(args)
    if args.check:
        if not args.report or not Path(args.report).is_file():
            raise SystemExit("--check needs an existing --report")
        old = Path(args.report).read_text(encoding="utf-8")
        if report_body(old) == report_body(report):
            print("check: report matches current audit")
            return 0
        print(f"check: report differs ({len(old.splitlines())} vs "
              f"{len(report.splitlines())} lines)", file=sys.stderr)
        return 1
    if not args.out:
        raise SystemExit("pass --out <file> or --check --report <file>")
    Path(args.out).write_bytes((report).encode("utf-8"))
    m = re.findall(r"\| (?:候选缺口|未定（模板未覆盖）) \| (\d+) \|", report)
    print(f"report: {args.out}; candidate={m[0] if m else '?'}, undetermined={m[1] if len(m)>1 else '?'}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
