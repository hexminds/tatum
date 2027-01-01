#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""快速单条诊断：给字节与模式，打印反汇编文本并尝试重编。

用法::

    python tools/diag/disasm_one.py "48 0F B6 00" [bits]

默认用 build/bin/Debug/tatum.exe，可用环境变量 TATUM_BIN 覆盖。
"""
import os
import pathlib
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
T = os.environ.get("TATUM_BIN") or str(ROOT / "build" / "bin" / "Debug" / "tatum.exe")


def show(hexs, bits=64):
    body = bytes.fromhex(hexs.replace(" ", ""))
    with tempfile.TemporaryDirectory(prefix="disasm-one-") as work:
        raw = pathlib.Path(work, "d1.bin")
        asm = pathlib.Path(work, "d1.asm")
        out = pathlib.Path(work, "d1.out")
        raw.write_bytes(body)
        d = subprocess.run([T, "--disasm", str(raw), "--disasm-bits", str(bits)],
                           capture_output=True, text=True, errors="replace")
        line = (d.stdout.strip().splitlines() or [""])[0]
        print(f"{bits:>2}  {hexs:<24} -> {line}")
        # 取文本部分（跳过地址与字节列）
        toks = line.split()
        k = 1
        while k < len(toks) and len(toks[k]) == 2:
            k += 1
        text = " ".join(toks[k:])
        if not text:
            return
        asm.write_bytes((f"bits {bits}\n{text}\n").encode("utf-8"))
        q = subprocess.run([T, "--syntax", "tatum", "-f", "bin", "-o", str(out),
                            str(asm)], capture_output=True, text=True, errors="replace")
        if q.returncode != 0:
            err = (q.stderr.strip().splitlines() or [""])[-1]
            print(f"    重编失败: {err}")
            return
        got = out.read_bytes()
        same = "OK " if got == body else "BAD"
        print(f"    {same} 重编 {got.hex(' ')}")


if __name__ == "__main__":
    hx = sys.argv[1]
    bt = int(sys.argv[2]) if len(sys.argv) > 2 else 64
    show(hx, bt)
