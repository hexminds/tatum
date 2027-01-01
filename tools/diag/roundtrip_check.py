#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""从 test_lang_asm.c 抽出 asm_ok 的源码串，逐语句做往返诊断。

每条语句的字节取自 `-l` 清单，模式取「能往返的那一个」（真实模式必在
16/32/64 之内，三种都失败才算解码器 bug）。数据伪指令跳过。

字节字段按「≤8 字节一组、组间 2 空格」切分：清单与 `--disasm` 都会在
第 8 字节后换组/换行，按单一空格硬切会把长指令截断（曾把 11 字节的
`vgatherdps` 截成 8 字节，误报成解码失败）。

用法::

    python tools/diag/roundtrip_check.py [--tatum <exe>] [--src <c 文件>] \
        [--out <tsv>] [--work <dir>]

退出码：0 表示没有失败项；1 表示有语句不能往返。本脚本不进 CTest
（全量扫一遍要几千次子进程调用）。
"""
import argparse, os, re, subprocess, sys, pathlib, tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]

ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument("--tatum", default=os.environ.get("TATUM_BIN")
                or str(ROOT / "build" / "bin" / "Debug" / "tatum.exe"),
                help="tatum 可执行文件（默认 build/bin/Debug）")
ap.add_argument("--src", default=str(ROOT / "tests" / "unit" / "test_lang_asm.c"),
                help="含 asm_ok 用例的 C 源文件")
ap.add_argument("--out", default=str(ROOT / "temp" / "rt_fails.tsv"),
                help="失败明细 TSV（默认 temp/rt_fails.tsv）")
ap.add_argument("--work", default=None,
                help="工作目录（默认在 temp/ 下新建独占目录）")
args = ap.parse_args()

WORKROOT = ROOT / "temp"
WORKROOT.mkdir(parents=True, exist_ok=True)
# 每次运行独占一个工作目录：两个扫描并行时曾互踩 temp/rts.bin，
# 把 asm_fail 从 3 抬到 58、bad 从 48 抬到 71。
W = pathlib.Path(args.work) if args.work else pathlib.Path(
    tempfile.mkdtemp(dir=WORKROOT, prefix="rtw-"))
W.mkdir(parents=True, exist_ok=True)

def run(cmd, **kw):
    """统一入口：不让子进程继承 stdin（曾因 tatum 等 stdin 卡死半小时），
    并给每次调用一个超时。"""
    kw.setdefault("capture_output", True)
    kw.setdefault("text", True)
    kw.setdefault("errors", "replace")
    kw.setdefault("stdin", subprocess.DEVNULL)
    kw.setdefault("timeout", 120)
    return subprocess.run(cmd, **kw)


T = args.tatum
SRC = pathlib.Path(args.src).read_text(encoding="utf-8", errors="replace")

# 抓 asm_ok( "..." [, ...] ) 里的第一个字符串实参，拼接相邻字面量。
STR = re.compile(r'asm_ok\(\s*((?:"(?:[^"\\]|\\.)*"\s*)+)', re.S)
CASES = []
for m in STR.finditer(SRC):
    parts = re.findall(r'"((?:[^"\\]|\\.)*)"', m.group(1))
    s = "".join(parts)
    s = (s.replace('\\n', '\n').replace('\\t', '\t').replace('\\"', '"')
          .replace('\\\\', '\\'))
    CASES.append(s)

# 清单的文本列可能带一个或多个标签前缀（`a: .x: db 1`），先剥掉再判
LPFX = re.compile(r"^(?:[.\w$@]+:\s*)+")
DATA = re.compile(r"^(db|dw|dd|dq|resb|resw|resd|resq|float|double|times|align|org|cpu|bits|section|default)\b", re.I)
# 清单行：空格 行号  2+空格 地址 2+空格 字节组 …
LN = re.compile(r'^\s*\d+\s{2,}([0-9A-Fa-f]{8})\s{2,}(.*)$')
# `--disasm` 行：地址 2+空格 字节组 …
DL = re.compile(r'^([0-9A-Fa-f]{8,16})\s{2,}(.*)$')
# 清单的续行：只有字节，没有地址与文本。
CONT = re.compile(r'^\s+((?:[0-9A-Fa-f]{2} ){0,7}[0-9A-Fa-f]{2})\s*$')
# 字节组前缀：≤8 个字节单空格相连，组间 2+ 空格。
BYTES = re.compile(r'^(?:(?:[0-9A-Fa-f]{2} ){0,7}[0-9A-Fa-f]{2})'
                   r'(?:\s{2,}(?:[0-9A-Fa-f]{2} ){0,7}[0-9A-Fa-f]{2})*'
                   r'(?=\s{2,}|\s*$)')

pathlib.Path(str(W / "rte.asm")).parent.mkdir(parents=True, exist_ok=True)


def split_bytes(rest):
    """把「字节组 + 文本」拆开。返回 (raw, text)，raw 内部单空格。"""
    m = BYTES.match(rest)
    if not m:
        return "", rest.strip()
    raw = " ".join(m.group(0).split())
    return raw, rest[m.end():].strip()


ok = bad = skip = asmfail = 0
fails = []
for ncase, src in enumerate(CASES):
    if ncase % 200 == 0:
        print(f"  .. {ncase}/{len(CASES)} ok={ok} bad={bad}", flush=True)
    if not src.strip():
        continue
    pathlib.Path(str(W / "rte.asm")).write_bytes((
        src if src.endswith("\n") else src + "\n").encode("utf-8"))
    p = run([T, "--syntax", "tatum", "-f", "bin", "-o", str(W / "rte.bin"),
                        "-l", "-", str(W / "rte.asm")], capture_output=True, text=True,
                       errors="replace", stdin=subprocess.DEVNULL, timeout=120)
    if p.returncode != 0:
        asmfail += 1
        continue
    lines = p.stdout.splitlines()
    for i, ln in enumerate(lines):
        m = LN.match(ln)
        if not m:
            continue
        raw, text = split_bytes(m.group(2))
        # 续行只补字节，文本仍在首行。
        j = i + 1
        while j < len(lines):
            c = CONT.match(lines[j])
            if not c:
                break
            raw += " " + c.group(1).strip()
            j += 1
        raw = " ".join(raw.split())
        if DATA.match(LPFX.sub("", text)) or not raw:
            skip += 1
            continue
        body = bytes.fromhex(raw.replace(" ", ""))
        pathlib.Path(str(W / "rts.bin")).write_bytes(body)
        good = False
        for mode in (64, 32, 16):
            d = run([T, "--disasm", str(W / "rts.bin"), "--disasm-bits", str(mode)],
                               capture_output=True, text=True, errors="replace")
            dl = [x for x in d.stdout.splitlines() if x.strip()]
            if not dl:
                continue
            # 一条语句可能解成多条指令（`9B D9 30` = fwait + fnstenv），
            # 全部拼回去整体重编才对得上。
            texts, rr, ok_lines = [], False, True
            for one in dl:
                mm = DL.match(one)
                if not mm:
                    ok_lines = False
                    break
                t = split_bytes(mm.group(2))[1].rstrip()
                if "; rip-rel" in t:
                    rr = True
                if t.startswith("db ") or t == "db":
                    # `db` 分解虽然能凑回原字节，但它等于「没认出来」：判失败，
                    # 否则 32 位模式下 `db 0x62` + 残渣会把 EVEX 的失败藏起来。
                    ok_lines = False
                    break
                texts.append(t.replace("; rip-rel", "").strip())
            if not ok_lines or rr:
                continue
            asm = f"bits {mode}\n" + "\n".join(texts) + "\n"
            pathlib.Path(str(W / "rts2.asm")).write_bytes((asm).encode("utf-8"))
            q = run([T, "--syntax", "tatum", "-f", "bin", "-o", str(W / "rts2.bin"),
                                str(W / "rts2.asm")], capture_output=True, text=True,
                               errors="replace", stdin=subprocess.DEVNULL, timeout=120)
            if q.returncode != 0:
                continue
            if pathlib.Path(str(W / "rts2.bin")).read_bytes() == body:
                good = True
                break
        if good:
            ok += 1
        else:
            bad += 1
            fails.append((src.strip().splitlines()[0][:40], raw, text))

print(f"[ALL] cases={len(CASES)} stmt ok={ok} bad={bad} skip(data)={skip} asm_fail={asmfail}")
OUT = pathlib.Path(args.out)
OUT.parent.mkdir(parents=True, exist_ok=True)
OUT.write_text(
    "\n".join(f"{a}\t{b}\t{c}" for a, b, c in fails) + "\n", encoding="utf-8")
for tag in ("62", "c4", "c5"):
    ev = [f for f in fails if f[1].lower().startswith(tag + " ")]
    print(f"{tag} bad: {len(ev)} of {len(fails)}")
    for f in ev[:40]:
        print("  BAD", f[1], "|", f[2])

sys.exit(1 if bad else 0)
