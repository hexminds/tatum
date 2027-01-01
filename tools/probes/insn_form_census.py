#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""形式级缺口审计：NASM 每个操作数签名 vs tatum，bits 32/64 逐字节。

与 `insn_census.py`（助记符级、模板命中即停）互补：本脚本按 NASM
`x86/insns.dat` 的**每个操作数签名**生成具体源码，只审计 tatum 已
支持的助记符，回答「已支持助记符里还有哪些形式缺失或字节不一致」。

只读：不改指令表、测试或产品代码；结果写 `--out`（默认
`temp/probes/insn_form_census.json`）。本脚本不进 CTest。

判据与未定桶：

- NASM 生成源码失败 → 未定（`nasm_fail`）；
- 操作数 token 无法映射（`$bwdq` 宽度组、`spec4`、`ignore`、
  `reg64:reg64`、`imm:imm`、`tr` 寄存器等）→ 未定（`unmapped`）；
- tatum 拒收 → 候选缺口（`gap_reject`）；
- 两侧都通过但字节不同 → 候选缺口（`gap_diff`）；
- 逐字节相同 → `same`。

用法::

    python tools/probes/insn_form_census.py --limit 20
    python tools/probes/insn_form_census.py --mnemonic vfmaddps
    python tools/probes/insn_form_census.py --jobs 24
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

MNEMONIC = re.compile(r"^[A-Z][A-Z0-9_]*$")

# 直接分支的布局/松弛语义由各自的对拍用例覆盖，形式级审计只比编码。
SKIP_MNEMONICS = {
    "JMP", "CALL", "LOOP", "LOOPE", "LOOPNE", "LOOPNZ", "LOOPZ",
    "JCXZ", "JECXZ", "JRCXZ", "JMPE",
    "JA", "JAE", "JB", "JBE", "JC", "JCXZ", "JE", "JG", "JGE", "JL",
    "JLE", "JNA", "JNAE", "JNB", "JNBE", "JNC", "JNE", "JNG", "JNGE",
    "JNL", "JNLE", "JNO", "JNP", "JNS", "JNZ", "JO", "JP", "JPE",
    "JPO", "JS", "JZ",
}

REG_ONLY = {
    "reg8": "al", "reg16": "ax", "reg32": "eax", "reg64": "rax",
    "reg_al": "al", "reg_ax": "ax", "reg_eax": "eax", "reg_rax": "rax",
    "reg_bl": "bl", "reg_bx": "bx", "reg_ebx": "ebx", "reg_rbx": "rbx",
    "reg_cl": "cl", "reg_cx": "cx", "reg_ecx": "ecx", "reg_rcx": "rcx",
    "reg_dl": "dl", "reg_dx": "dx", "reg_edx": "edx", "reg_rdx": "rdx",
    "reg32na": "ecx",
    "reg_sreg": "es", "reg_cs": "cs", "reg_ds": "ds", "reg_es": "es",
    "reg_fs": "fs", "reg_gs": "gs", "reg_ss": "ss",
    "reg_creg": "cr0", "reg_dreg": "dr0",
    "xmmreg": "xmm0", "ymmreg": "ymm0", "zmmreg": "zmm0", "xmm0": "xmm0",
    "mmxreg": "mm0", "kreg": "k1", "bndreg": "bnd0",
    "fpureg": "st1", "fpu0": "st0", "tmmreg": "tmm0",
}

MEM_ONLY = {
    "mem": "[eax]", "mem8": "byte [eax]", "mem16": "word [eax]",
    "mem32": "dword [eax]", "mem64": "qword [eax]", "mem80": "tword [eax]",
    # 向量宽度不写尺寸词：tatum 的 NASM 方言只认 byte/word/dword/qword/tword
    # （oword/yword/zword 是另一处语法缺口，见报告「副作用发现」）。
    "mem128": "[eax]", "mem256": "[eax]", "mem512": "[eax]",
    "xmem32": "dword [eax]", "xmem64": "qword [eax]",
    "ymem32": "dword [eax]", "ymem64": "qword [eax]",
    "zmem32": "dword [eax]", "zmem64": "qword [eax]",
}

RM_REG = {
    "rm8": "bl", "rm16": "bx", "rm32": "ebx", "rm64": "rbx",
    "xmmrm": "xmm1", "xmmrm8": "xmm1", "xmmrm16": "xmm1",
    "xmmrm32": "xmm1", "xmmrm64": "xmm1", "xmmrm128": "xmm1",
    "ymmrm256": "ymm1", "zmmrm512": "zmm1",
    "mmxrm": "mm1", "mmxrm64": "mm1",
}

RM_MEM = {
    "rm8": "byte [eax]", "rm16": "word [eax]", "rm32": "dword [eax]",
    "rm64": "qword [eax]",
    "xmmrm": "[eax]", "xmmrm8": "[eax]",
    "xmmrm16": "[eax]", "xmmrm32": "[eax]",
    "xmmrm64": "[eax]", "xmmrm128": "[eax]",
    "ymmrm256": "[eax]", "zmmrm512": "[eax]",
    "mmxrm": "qword [eax]", "mmxrm64": "qword [eax]",
}

IMM = {
    "imm": "1", "imm8": "1", "imm16": "0x1234", "imm32": "0x12345678",
    "imm64": "0x123456789", "sdword64": "1", "udword64": "1",
}

UNMAPPED = {
    "spec4", "ignore", "reg64:reg64", "imm:imm", "reg_treg", "reg_tr",
}

# NASM 会错误地在 bits 32 接受这些 64 位 GPR 写法（实测 `vpextrq rbx,...`
# 返回 0），这类行只跑 bits 64，避免把 NASM 的宽松当成 tatum 缺口。
GPR64_TOKENS = {
    "reg64", "rm64", "reg_rax", "reg_rbx", "reg_rcx", "reg_rdx",
    "reg_rsp", "reg_rbp", "reg_rsi", "reg_rdi",
    "reg_r8", "reg_r9", "reg_r10", "reg_r11", "reg_r12", "reg_r13",
    "reg_r14", "reg_r15",
}


def tatum_mnemonics(path: Path) -> set[str]:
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


def parse_forms(path: Path, supported: set[str]):
    """返回 [(mnemonic, [operand tokens], lineno, encoding)]。"""
    forms = []
    for lineno, line in enumerate(
            path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
        text = line.split(";", 1)[0].strip()
        if not text or text.startswith("$"):
            continue
        parts = text.split(None, 3)
        if len(parts) < 2:
            continue
        mnemonic = parts[0].upper()
        if not MNEMONIC.match(mnemonic) or mnemonic not in supported:
            continue
        enc = " ".join(parts[2:]) if len(parts) > 2 else ""
        ops_field = parts[1]
        if ops_field in ("", "void"):
            forms.append((mnemonic, [], lineno, enc))
            continue
        ops = [o.strip() for o in ops_field.split(",") if o.strip()]
        forms.append((mnemonic, ops, lineno, enc))
    return forms


def base_token(tok: str) -> str:
    # NASM 3.02 在操作数 token 上挂可选标记与装饰符：`xmmreg*`、
    # `xmmreg|mask|z`、`rm64|er`、`mem64|b64` 等。形式审计只生成不带
    # 可选标记/装饰符的源码，备选取第一个。
    return tok.strip().replace("*", "").split("|", 1)[0].strip()


def build_variants(ops: list[str]):
    """为一个签名生成具体源码变体；返回 (sources, unmapped_reason)。"""
    sources: list[str] = []
    optional = [i for i, o in enumerate(ops) if "*" in o]

    if len(optional) > 1:
        return [], "multiple optional operands"

    tokens = [base_token(o) for o in ops]

    def one(rm_mem_at: int | None, omit_optional: bool) -> str | None:
        parts = []
        for i, tok in enumerate(tokens):
            if omit_optional and i in optional:
                continue
            if tok in REG_ONLY:
                parts.append(REG_ONLY[tok])
            elif tok in MEM_ONLY:
                parts.append(MEM_ONLY[tok])
            elif tok in RM_REG:
                if rm_mem_at == i:
                    parts.append(RM_MEM[tok])
                else:
                    parts.append(RM_REG[tok])
            elif tok in IMM:
                parts.append(IMM[tok])
            else:
                return None
        return ", ".join(parts)

    # 无法映射的 token 先判掉，避免生成半截源码。
    for tok in tokens:
        if tok in UNMAPPED or tok.startswith("$"):
            return [], f"unmapped token '{tok}'"
        if (tok not in REG_ONLY and tok not in MEM_ONLY and
                tok not in RM_REG and tok not in IMM):
            return [], f"unknown token '{tok}'"

    rm_positions = [i for i, t in enumerate(tokens) if t in RM_REG]
    reg_src = one(None, False)
    if reg_src is not None:
        sources.append(reg_src)
    for pos in rm_positions:
        mem_src = one(pos, False)
        if mem_src is not None and mem_src not in sources:
            sources.append(mem_src)
    if optional:
        omit = one(rm_positions[0] if rm_positions else None, True)
        if omit is not None and omit not in sources:
            sources.append(omit)
    return sources, None


def last_diag(raw: bytes, src: Path) -> str:
    lines = [l.strip() for l in raw.decode("utf-8", "replace").splitlines()
             if "error[" in l or "warning[" in l]
    return (lines[-1] if lines else "").replace(str(src) + ":", "")


def probe_one(job):
    idx, mnemonic, lineno, source, bits, nasm, tatum, workdir = job
    if not source:
        return {"mnemonic": mnemonic, "bits": bits, "source": mnemonic,
                "form_line": lineno, "status": "ok", "diag": ""}
    src = Path(workdir) / f"f{idx}.asm"
    nbin = Path(workdir) / f"f{idx}.nbin"
    tbin = Path(workdir) / f"f{idx}.tbin"
    # 64 位用 rax 作为基址，避免 ENQCMD/MOVDIR64B 这类强制 64 位地址的
    # 形式被 67 前缀挡掉（32 位继续用 eax）。
    if bits == 64:
        source = source.replace("[eax]", "[rax]")
    text = f"bits {bits}\n{mnemonic} {source}\n"
    src.write_bytes((text).encode("utf-8"))
    rn = subprocess.run([nasm, "-f", "bin", "-o", str(nbin), str(src)],
                        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if rn.returncode != 0:
        return {"mnemonic": mnemonic, "bits": bits, "source": source,
                "form_line": lineno, "status": "nasm_fail", "diag": ""}
    rt = subprocess.run([tatum, "--syntax", "nasm", "-f", "bin",
                         "-o", str(tbin), str(src)],
                        stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    nbytes = nbin.read_bytes() if nbin.exists() else b""
    tbytes = tbin.read_bytes() if tbin.exists() else b""
    row = {"mnemonic": mnemonic, "bits": bits, "source": source,
           "form_line": lineno}
    if rt.returncode != 0:
        row["status"] = "gap_reject"
        row["diag"] = last_diag(rt.stderr, src)
    elif nbytes != tbytes:
        row["status"] = "gap_diff"
        row["diag"] = f"nasm={nbytes.hex()} tatum={tbytes.hex()}"
    else:
        row["status"] = "same"
        row["diag"] = ""
    return row


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--nasm", default=os.environ.get(
        "NASM_EXE", str(Path.home() / "AppData/Local/Programs/NASM/nasm.exe")))
    ap.add_argument("--insns", default=str(DEFAULT_NASM_INSNS))
    ap.add_argument("--tatum", default=str(ROOT / "build/bin/Release/tatum.exe"))
    ap.add_argument("--mnemonic", default=None,
                    help="只审计该助记符（大小写不敏感）")
    ap.add_argument("--limit", type=int, default=0,
                    help="只审计前 N 个助记符（按字母序）")
    ap.add_argument("--jobs", type=int, default=16)
    ap.add_argument("--out", default=str(ROOT / "temp/probes/insn_form_census.json"))
    args = ap.parse_args(argv)

    nasm_insns = Path(args.insns)
    tatum_insns = ROOT / "tools/insns.dat"
    if not nasm_insns.is_file():
        raise SystemExit(f"NASM insns.dat not found: {nasm_insns}")
    if not Path(args.nasm).is_file():
        raise SystemExit(f"NASM executable not found: {args.nasm}")
    if not Path(args.tatum).is_file():
        raise SystemExit(f"tatum executable not found: {args.tatum}")

    supported = tatum_mnemonics(tatum_insns)
    forms = parse_forms(nasm_insns, supported)
    forms = [f for f in forms if f[0] not in SKIP_MNEMONICS]
    if args.mnemonic:
        forms = [f for f in forms if f[0] == args.mnemonic.upper()]
    if args.limit:
        keep = sorted({f[0] for f in forms})[: args.limit]
        forms = [f for f in forms if f[0] in keep]

    jobs = []
    unmapped = []
    idx = 0
    for mnemonic, ops, lineno, enc in forms:
        if not ops:
            variants, reason = [""], None
        else:
            variants, reason = build_variants(ops)
        if reason:
            unmapped.append({"mnemonic": mnemonic, "form_line": lineno,
                             "form": ",".join(ops), "reason": reason})
            continue
        gpr64 = any(base_token(o) in GPR64_TOKENS for o in ops)
        # 本仓把 EVEX 编码限定在 64 位模式（`bits 32` 报 AS234），
        # 这类形式只跑 bits 64。
        evex_only = "evex" in enc.lower()
        bits_list = (64,) if (gpr64 or evex_only) else (64, 32)
        for source in variants:
            for bits in bits_list:
                idx += 1
                jobs.append((idx, mnemonic, lineno, source, bits,
                             args.nasm, args.tatum, None))

    with tempfile.TemporaryDirectory(prefix="tatum-form-census-") as workdir:
        jobs = [(i, m, ln, s, b, n, t, workdir)
                for (i, m, ln, s, b, n, t, _) in jobs]
        with ThreadPoolExecutor(max_workers=args.jobs) as pool:
            rows = list(pool.map(probe_one, jobs))

    counts = {}
    for row in rows:
        counts[row["status"]] = counts.get(row["status"], 0) + 1
    gaps = [r for r in rows if r["status"].startswith("gap_")]

    print(f"supported mnemonics={len(supported)} forms={len(forms)} "
          f"variants={len(rows)} unmapped_forms={len(unmapped)}")
    print(" ".join(f"{k}={counts.get(k, 0)}" for k in
                   ("same", "gap_reject", "gap_diff", "nasm_fail")))
    by_mnemonic = {}
    for row in gaps:
        by_mnemonic.setdefault(row["mnemonic"], []).append(row)
    print(f"mnemonics with gaps: {len(by_mnemonic)}")
    for mnemonic in sorted(by_mnemonic)[:30]:
        items = by_mnemonic[mnemonic]
        kinds = sorted({r["status"] for r in items})
        bits = sorted({r["bits"] for r in items})
        print(f"  {mnemonic}: {len(items)} variant(s) {kinds} bits {bits}")

    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps({
        "supported_mnemonics": len(supported),
        "forms": len(forms),
        "variants": len(rows),
        "counts": counts,
        "unmapped": unmapped,
        "rows": rows,
    }, indent=1), encoding="utf-8")
    print(f"wrote {out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
