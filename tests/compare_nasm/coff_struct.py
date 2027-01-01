#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""COFF（win64）结构对拍：tatum 与 NASM 3.02 的 ``.obj`` 比结构，不比整文件。

**为什么不能逐字节对拍**：NASM 的 COFF 头里写 ``TimeDateStamp``（每次不同），
并且固定产出一个记录源码绝对路径的 ``.file`` 符号。同一份源在不同时刻、不同
目录下字节都不同，逐字节比较必然失败。ADR-0045 D5 决定 tatum 不复制这两项
（产物必须可复现），于是口径改为**结构对拍**：

1. 节：同名节的字节序列必须相等（``.bss`` 只比大小）；
2. 重定位：``(目标节名, offset, COFF 类型, 目标符号名)`` 四元组必须相等；
3. 全局符号：``(名字, 所在节名, 值, Type)`` 集合相等——不比较符号表下标，
   因为 NASM 还会写 ``.file``/``.absolut`` 与各自的 aux 记录，下标不可比；
   ``Type`` 一并比较，这样 ``type … function``（ADR-0046）也被盖住。

用例的两份源可以不同（``CASES`` 第三项）：类型声明在 tatum 侧是独立指令
``type f function``，在 NASM 侧只能写成 ``global f:function``。

用法::

    python tests/compare_nasm/coff_struct.py --tatum <path/to/tatum> [--nasm <path>]

退出码：0 全部一致；1 有差异；77 未找到 NASM（CTest 记为 SKIP）。
"""

from __future__ import annotations

import argparse
import os
import shutil
import struct
import subprocess
import sys
import tempfile

COFF_FILE_HEADER = 20
COFF_SECTION = 40
COFF_SYM = 18
COFF_RELOC = 10

SYM_CLASS_EXTERNAL = 2
SYM_CLASS_STATIC = 3

# 每个用例给同一份源分别喂给 tatum（lang 前端）与 NASM；第三项可选，
# 用于「两侧语法不同」的用例（目前只有 `type` 指令）。
# 第四项可选：传给 tatum 的额外参数（如 `--syntax=nasm`），用于两侧语法
# 相同的 NASM 方言用例。
CASES: list[tuple[str, ...]] = [
    (
        "call + 绝对寻址 + 全局符号",
        "global f\n"
        "extern g\n"
        "section .text\n"
        "f:\n"
        "    call g\n"
        "    mov eax, [abs g]\n"
        "    ret\n",
    ),
    (
        "数据节 64 位重定位",
        "global d\n"
        "extern e\n"
        "section .data\n"
        "d:\n"
        "    dq e\n"
        "    dq 0x1122334455667788\n",
    ),
    (
        "三节 + bss",
        "global t\n"
        "extern u\n"
        "section .text\n"
        "t:\n"
        "    call u\n"
        "    ret\n"
        "section .data\n"
        "    dd 1, 2, 3\n"
        "section .bss\n"
        "    resb 16\n",
    ),
    (
        # 类型声明：tatum 用独立 `type` 指令，NASM 只能写在 global 行上
        # （ADR-0046）。断言的是符号表 Type 字段 0x20 / 0。
        "符号 type（function / object）",
        "global add\n"
        "global counter\n"
        "type add function\n"
        "type counter object\n"
        "section .text\n"
        "add:\n"
        "    ret\n"
        "section .data\n"
        "counter: dq 0\n",
        "global add:function\n"
        "global counter\n"
        "section .text\n"
        "add:\n"
        "    ret\n"
        "section .data\n"
        "counter: dq 0\n",
    ),
    (
        # TC-125 / ADR-0089：NASM 方言的 `global add:function` 直接落
        # COFF Type=0x20；两侧源码相同，只是 tatum 要开 --syntax=nasm。
        "global sym:function（nasm 方言）",
        "global add:function\n"
        "section .text\n"
        "add:\n"
        "    ret\n",
        None,
        ["--syntax=nasm"],
    ),
]


class CoffError(Exception):
    pass


def _cstr(raw: bytes) -> str:
    return raw.split(b"\0", 1)[0].decode("utf-8", "replace")


def parse_coff(data: bytes) -> dict:
    """把 COFF 目标文件解析成可比较的结构（跳过 aux 记录）。"""
    if len(data) < COFF_FILE_HEADER:
        raise CoffError("文件头不完整")
    (machine, nsections, _ts, sym_ptr, nsyms, _opt, _chars) = struct.unpack_from(
        "<HHIIIHH", data, 0
    )
    if machine != 0x8664:
        raise CoffError("Machine 不是 0x8664（AMD64）：0x%04X" % machine)

    sections = []
    off = COFF_FILE_HEADER + _opt
    for _ in range(nsections):
        (name, _vsize, _vaddr, raw_size, raw_ptr, rel_ptr,
         _ln_ptr, nrel, _nln, flags) = struct.unpack_from("<8sIIIIIIHHI", data, off)
        sections.append(
            {
                "name": _cstr(name),
                "raw_size": raw_size,
                "raw_ptr": raw_ptr,
                "rel_ptr": rel_ptr,
                "nrel": nrel,
                "flags": flags,
                "data": data[raw_ptr:raw_ptr + raw_size] if raw_ptr else b"",
            }
        )
        off += COFF_SECTION

    # 符号表：先按 18 字节步进读原始项，再按 aux 数跳过后续项。
    if sym_ptr == 0 or nsyms == 0:
        raise CoffError("没有符号表")
    str_base = sym_ptr + nsyms * COFF_SYM
    str_len = struct.unpack_from("<I", data, str_base)[0] if str_base + 4 <= len(data) else 0

    def sym_name(idx: int) -> str:
        base = sym_ptr + idx * COFF_SYM
        raw = data[base:base + 8]
        if raw[:4] == b"\0\0\0\0":
            noff = struct.unpack_from("<I", raw, 0)[0]
            start = str_base + noff
            end = data.index(b"\0", start)
            return data[start:end].decode("utf-8", "replace")
        return _cstr(raw)

    syms = []
    i = 0
    while i < nsyms:
        base = sym_ptr + i * COFF_SYM
        _nm, value, secnum, typ, klass, naux = struct.unpack_from(
            "<8sIhHBB", data, base
        )
        syms.append(
            {
                "index": i,
                "name": sym_name(i),
                "value": value,
                "section": secnum,
                "type": typ,
                "class": klass,
                "naux": naux,
            }
        )
        i += 1 + naux

    by_index = {s["index"]: s for s in syms}

    def sec_name(secnum: int) -> str | None:
        if 1 <= secnum <= len(sections):
            return sections[secnum - 1]["name"]
        return None

    relocs = []
    for s in sections:
        for k in range(s["nrel"]):
            voff, symidx, rtype = struct.unpack_from(
                "<IIH", data, s["rel_ptr"] + k * COFF_RELOC
            )
            target = by_index.get(symidx)
            relocs.append(
                (
                    s["name"],
                    voff,
                    rtype,
                    target["name"] if target else "<idx %d>" % symidx,
                )
            )

    globals_ = set()
    for s in syms:
        if s["class"] != SYM_CLASS_EXTERNAL:
            continue
        globals_.add((s["name"], sec_name(s["section"]), s["value"], s["type"]))

    return {
        "sections": {s["name"]: s for s in sections},
        "relocs": relocs,
        "globals": globals_,
        "nsyms": len(syms),
        "strtab_len": str_len,
    }


def run(cmd: list[str], cwd: str) -> None:
    # 不用 text=True：NASM 与 tatum 的诊断可能是本地代码页（中文 Windows 是
    # GBK），按 UTF-8 硬解会在报错路径上抛 UnicodeDecodeError，把「工具失败」
    # 变成「脚本崩了」。这里收字节再宽松解码。
    proc = subprocess.run(cmd, cwd=cwd, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE)
    if proc.returncode != 0:
        raw = proc.stderr or proc.stdout or b""
        detail = raw.decode("utf-8", "replace").strip()
        raise CoffError("%s 失败：%s" % (cmd[0], detail))


def compare_case(name: str, src: str, tatum: str, nasm: str, workdir: str,
                 nasm_src: str | None = None,
                 tatum_extra: list[str] | None = None) -> list[str]:
    src_path = os.path.join(workdir, "case.asm")
    with open(src_path, "w", encoding="utf-8", newline="\n") as f:
        f.write(src)
    nasm_src_path = src_path
    if nasm_src is not None:
        nasm_src_path = os.path.join(workdir, "case_nasm.asm")
        with open(nasm_src_path, "w", encoding="utf-8", newline="\n") as f:
            f.write(nasm_src)

    ours_path = os.path.join(workdir, "ours.obj")
    theirs_path = os.path.join(workdir, "theirs.obj")
    for path in (ours_path, theirs_path):
        if os.path.exists(path):
            os.remove(path)

    run([tatum, "--no-config", "-f", "win64",
         *(tatum_extra or []), "-o", ours_path, src_path], workdir)
    run([nasm, "-f", "win64", "-o", theirs_path, nasm_src_path], workdir)

    ours = parse_coff(open(ours_path, "rb").read())
    theirs = parse_coff(open(theirs_path, "rb").read())

    diffs: list[str] = []

    ours_names = set(ours["sections"])
    theirs_names = set(theirs["sections"])
    if ours_names != theirs_names:
        diffs.append("节集合不同：tatum %s，NASM %s"
                     % (sorted(ours_names), sorted(theirs_names)))
    for sec in sorted(ours_names & theirs_names):
        a = ours["sections"][sec]
        b = theirs["sections"][sec]
        if a["data"] != b["data"]:
            diffs.append("节 %s 字节不同：tatum %s，NASM %s"
                         % (sec, a["data"].hex(), b["data"].hex()))
        if sec == ".bss" and a["raw_size"] != b["raw_size"]:
            diffs.append("节 %s 大小不同：tatum %d，NASM %d"
                         % (sec, a["raw_size"], b["raw_size"]))

    if ours["relocs"] != theirs["relocs"]:
        diffs.append("重定位不同：\n  tatum %s\n  NASM  %s"
                     % (ours["relocs"], theirs["relocs"]))

    if ours["globals"] != theirs["globals"]:
        diffs.append("全局符号不同：\n  tatum %s\n  NASM  %s"
                     % (sorted(ours["globals"]), sorted(theirs["globals"])))

    return ["[%s] %s" % (name, d) for d in diffs]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--tatum", required=True, help="tatum 可执行文件")
    ap.add_argument("--nasm", default=None, help="NASM 路径（默认从 PATH 找）")
    args = ap.parse_args()

    nasm = args.nasm or shutil.which("nasm")
    if not nasm:
        print("skip: 未找到 NASM", file=sys.stderr)
        return 77

    tatum = args.tatum
    if not os.path.exists(tatum):
        print("错误：找不到 tatum：%s" % tatum, file=sys.stderr)
        return 1

    failures: list[str] = []
    with tempfile.TemporaryDirectory() as workdir:
        for idx, case in enumerate(CASES):
            name = case[0]
            src = case[1]
            nasm_src = case[2] if len(case) > 2 else None
            tatum_extra = case[3] if len(case) > 3 else []
            # 目录名只用 ASCII：用例名含中文，Windows runner 的 ANSI 代码页是
            # cp1252，NASM 写不出目标文件（unable to open output file）。
            # 与 macho_struct.py / obj32_struct.py 的做法一致。
            case_dir = os.path.join(workdir, "case_%d" % idx)
            os.makedirs(case_dir, exist_ok=True)
            try:
                failures.extend(
                    compare_case(name, src, tatum, nasm, case_dir, nasm_src,
                                 tatum_extra)
                )
            except CoffError as exc:
                failures.append("[%s] 无法比较：%s" % (name, exc))

    if failures:
        print("\n".join(failures), file=sys.stderr)
        print("%d 个差异" % len(failures), file=sys.stderr)
        return 1
    print("OK: %d 个用例的节/重定位/全局符号与 NASM 一致" % len(CASES))
    return 0


if __name__ == "__main__":
    sys.exit(main())
