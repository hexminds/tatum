#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""指令助记符普查：NASM 3.02 vs tatum，bits 16/32/64 逐字节。

用途：回答「tatum 有没有 NASM 认识而自己编不出的助记符」。与
`audit_insn_coverage.py` 的区别：

- 候选全集取 NASM 源码的 `x86/insns.dat`（1996 个助记符），不解析 PDF；
- 模板覆盖无操作数、GPR/MMX/XMM/YMM/ZMM/K/TMM/BND、掩码目的、
  纯立即数、广播与内存宽度，能到达 AVX-512 掩码形式与系统指令；
- 对每个助记符在 16/32/64 三档取 NASM 第一个成功形式，跑
  `tatum --syntax nasm` 并**逐字节比较**，因此能发现「未知无操作数
  助记符被当成标签、输出 0 字节」的静默差异。

只读：不改指令表、不改测试、不补指令。结果写 `--out`（默认
`temp/probes/insn_census.json`）。本脚本不进 CTest。

用法::

    python tools/probes/insn_census.py --only-missing
    python tools/probes/insn_census.py --all --jobs 24
    python tools/probes/insn_census.py --only-missing \\
        --nasm "$LOCALAPPDATA/Programs/NASM/nasm.exe" \\
        --insns "$HOME/github/netwide-assembler/nasm/x86/insns.dat" \\
        --tatum build/bin/Release/tatum.exe
"""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_NASM_INSNS = Path.home() / "github/netwide-assembler/nasm/x86/insns.dat"

# 顺序即优先级：先试最常见的形式，命中即停。
TEMPLATES: tuple[str, ...] = (
    "",
    "al", "ax", "eax", "rax", "bl", "bx", "ebx", "rbx",
    "al, bl", "ax, bx", "eax, ebx", "rax, rbx",
    "al, 1", "ax, 1", "eax, 1", "rax, 1",
    "ax, 0x1234", "eax, 0x12345678",
    "al, [eax]", "ax, [eax]", "eax, [eax]", "rax, [eax]",
    "[eax], al", "[eax], ax", "[eax], eax", "[eax], rax",
    "eax, [ebx+4]", "[ebx+4], eax",
    "eax, ebx, 1", "eax, ebx, ecx", "rax, rbx, 1",
    "ax, es", "eax, es", "es, ax", "es, eax", "es, [eax]", "[eax], es",
    "cr0, eax", "eax, cr0", "dr0, eax", "eax, dr0",
    "xmm0", "xmm0, xmm1", "xmm0, xmm1, xmm2", "xmm0, [eax]",
    "[eax], xmm0", "xmm0, xmm1, 1", "xmm0, xmm1, [eax]", "xmm0, 1",
    "xmm0, xmm1, xmm2, 1", "xmm0, xmm1, [eax], 1", "xmm0, [eax], 1",
    "ymm0, ymm1", "ymm0, ymm1, ymm2", "ymm0, [eax]", "[eax], ymm0",
    "ymm0, ymm1, ymm2, 1",
    "zmm0, zmm1", "zmm0, zmm1, zmm2", "zmm0, [eax]", "[eax], zmm0",
    "zmm0, zmm1, zmm2, 1", "zmm0, zmm1, [eax], 1",
    "zmm0, zmm1, dword [eax]{1to16}", "zmm0, dword [eax]{1to16}",
    "xmm0, k1, xmm1", "zmm0, k1, zmm1", "zmm0, k1, zmm1, zmm2",
    "xmm0{k1}, xmm1, xmm2", "ymm0{k1}, ymm1, ymm2", "zmm0{k1}, zmm1, zmm2",
    "xmm0{k1}{z}, xmm1, xmm2", "zmm0{k1}{z}, zmm1, zmm2",
    "xmm0{k1}, xmm1, [eax]", "zmm0{k1}, zmm1, [eax]",
    "xmm0{k1}{z}, xmm1, [eax]", "zmm0{k1}{z}, zmm1, [eax]",
    "zmm0{k1}, zmm1, zmm2, 1", "zmm0{k1}{z}, zmm1, zmm2, 1",
    "zmm0{k1}, zmm1, [eax], 1",
    "k1", "k1, k2", "k1, k2, k3", "k1, k2, 1",
    "k1, eax", "eax, k1", "k1, [eax]", "[eax], k1",
    "k1, xmm0, xmm1", "k1, ymm0, ymm1", "k1, zmm0, zmm1",
    "k1, xmm0, xmm1, 1", "k1, zmm0, zmm1, 1",
    "k1, xmm0, [eax]", "k1, zmm0, [eax]",
    "k1, xmm0, [eax], 1", "k1, zmm0, [eax], 1",
    "xmm0, k1", "ymm0, k1", "zmm0, k1",
    "eax, xmm0, 1", "rax, xmm0, 1", "xmm0, eax, 1", "xmm0, rax, 1",
    "eax, xmm0", "xmm0, eax", "r8, xmm0, 1",
    "[eax], xmm0, 1",
    "mm0, mm1", "mm0, [eax]", "[eax], mm0", "mm0, eax", "eax, mm0",
    "st0", "st1", "st0, st1", "st0, st(1)", "st0, [eax]",
    "st0, st1, st2", "st0, st1, 1",
    "bnd0, bnd1", "bnd0, [eax]", "[eax], bnd0",
    "tmm0, tmm1", "tmm0, [eax]", "[eax], tmm0",
    "tmm0, tmm1, tmm2", "tmm0, tmm1, [eax]", "tmm0, [eax], 1",
    "tmm0, tmm1, tmm2, tmm3",
    "byte [eax]", "word [eax]", "dword [eax]", "qword [eax]",
    "oword [eax]", "yword [eax]", "zword [eax]",
    "[eax], 1", "qword [eax], 1", "byte [eax], 1", "dword [eax], 1",
    "1", "0x1234", "$",
)

MNEMONIC = re.compile(r"^[A-Z][A-Z0-9_]*$")


def nasm_mnemonics(path: Path) -> set[str]:
    out: set[str] = set()
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        text = line.split(";", 1)[0].strip()
        if not text:
            continue
        token = text.split()[0].upper()
        if MNEMONIC.match(token):
            out.add(token)
    return out


def tatum_mnemonics(path: Path) -> set[str]:
    """解析 tools/insns.dat，展开 `$group` 的成员名。"""
    out: set[str] = set()
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        text = line.split("#", 1)[0].strip()
        if not text:
            continue
        if text.startswith("$group"):
            body = re.search(r"\{(.*)\}", text)
            if body:
                for item in body.group(1).split(","):
                    name = item.split(":", 1)[0].strip()
                    if name:
                        out.add(name.upper())
            continue
        if text.startswith("$"):
            continue
        token = text.split()[0].upper()
        if MNEMONIC.match(token):
            out.add(token)
    return out


def probe_one(job: tuple[str, str, str, str]) -> tuple[str, dict]:
    mnemonic, nasm, tatum, workdir = job
    result: dict[str, dict] = {}
    for bits in (64, 32, 16):
        src = Path(workdir) / f"p_{mnemonic}_{bits}.asm"
        nbin = src.with_suffix(".nbin")
        tbin = src.with_suffix(".tbin")
        for template in TEMPLATES:
            text = f"bits {bits}\n{mnemonic} {template}\n" if template \
                else f"bits {bits}\n{mnemonic}\n"
            src.write_bytes((text).encode("utf-8"))
            rn = subprocess.run([nasm, "-f", "bin", "-o", str(nbin), str(src)],
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            if rn.returncode != 0:
                continue
            rt = subprocess.run([tatum, "--syntax", "nasm", "-f", "bin",
                                 "-o", str(tbin), str(src)],
                                stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
            nbytes = nbin.read_bytes() if nbin.exists() else b""
            tbytes = tbin.read_bytes() if tbin.exists() else b""
            source = f"{mnemonic} {template}".strip()
            if rt.returncode != 0:
                status = "reject"
                diag = _last_diag(rt.stderr, src)
            elif nbytes == tbytes:
                status = "same"
                diag = ""
            else:
                status = "diff"
                diag = f"nasm={nbytes.hex()} tatum={tbytes.hex()}"
            result[str(bits)] = {"source": source, "status": status, "diag": diag}
            break
    return mnemonic, result


def _last_diag(raw: bytes, src: Path) -> str:
    lines = [l.strip() for l in raw.decode("utf-8", "replace").splitlines()
             if "error[" in l or "warning[" in l]
    return (lines[-1] if lines else "").replace(str(src) + ":", "")


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--nasm", default=os.environ.get(
        "NASM_EXE", str(Path.home() / "AppData/Local/Programs/NASM/nasm.exe")))
    ap.add_argument("--insns", default=str(DEFAULT_NASM_INSNS),
                    help="NASM x86/insns.dat")
    ap.add_argument("--tatum", default=str(ROOT / "build/bin/Release/tatum.exe"))
    ap.add_argument("--only-missing", action="store_true",
                    help="只普查 NASM 有、tatum 指令表没有的助记符")
    ap.add_argument("--limit", type=int, default=0)
    ap.add_argument("--jobs", type=int, default=16)
    ap.add_argument("--out", default=str(ROOT / "temp/probes/insn_census.json"))
    args = ap.parse_args(argv)

    nasm_insns = Path(args.insns)
    tatum_insns = ROOT / "tools/insns.dat"
    if not nasm_insns.is_file():
        raise SystemExit(f"NASM insns.dat not found: {nasm_insns}")
    if not Path(args.nasm).is_file():
        raise SystemExit(f"NASM executable not found: {args.nasm}")
    if not Path(args.tatum).is_file():
        raise SystemExit(f"tatum executable not found: {args.tatum}")

    nasm_all = nasm_mnemonics(nasm_insns)
    tatum_all = tatum_mnemonics(tatum_insns)
    todo = sorted(nasm_all - tatum_all) if args.only_missing else sorted(nasm_all)
    if args.limit:
        todo = todo[: args.limit]

    with tempfile.TemporaryDirectory(prefix="tatum-census-") as workdir:
        jobs = [(m, args.nasm, args.tatum, workdir) for m in todo]
        with ThreadPoolExecutor(max_workers=args.jobs) as pool:
            rows = dict(pool.map(probe_one, jobs))

    same, diff, reject, no_accept = [], [], [], []
    for mnemonic, by_bits in rows.items():
        statuses = {v["status"] for v in by_bits.values()}
        if "diff" in statuses:
            diff.append(mnemonic)
        elif "same" in statuses:
            same.append(mnemonic)
        elif "reject" in statuses:
            reject.append(mnemonic)
        else:
            no_accept.append(mnemonic)

    print(f"nasm_mnemonics={len(nasm_all)} tatum_mnemonics={len(tatum_all)} "
          f"probed={len(todo)}")
    print(f"same={len(same)} diff={len(diff)} reject={len(reject)} "
          f"no_accept={len(no_accept)}")
    for label, names in (("diff", diff), ("reject", reject), ("no_accept", no_accept)):
        print(f"\n== {label} ==")
        for mnemonic in names:
            hit = next(((b, v) for b, v in rows[mnemonic].items()
                        if v["status"] == label), None)
            if hit is None:
                print(mnemonic)
                continue
            bits, value = hit
            print(f"{mnemonic}\tbits {bits}\t{value['source']}\t{value['diag']}")

    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps({
        "nasm_mnemonics": len(nasm_all),
        "tatum_mnemonics": len(tatum_all),
        "probed": len(todo),
        "same": same, "diff": diff, "reject": reject, "no_accept": no_accept,
        "rows": rows,
    }, indent=1), encoding="utf-8")
    print(f"\nwrote {out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
