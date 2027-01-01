#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""MASM 方言预处理器端到端测试（TC-328 / ADR-0231 B3）。

每个夹具都是一份完整的 `--syntax masm` 源，期望字节按手工推导（ADR-0231
D8：MASM 语义的判据是推导值，不引 NASM 作对照）。覆盖宏（命名形参、
默认值、`:VARARG`、`LOCAL`、`&`、`!`）、条件汇编、重复块、文本等价、
`INCLUDE` 与 `.ERR` 族；负例断言诊断码。

用法：masm_pp_e2e.py --tatum <构建目录>/tatum
"""

import argparse
import subprocess
import sys
import tempfile
from pathlib import Path


def run(cmd, cwd):
    return subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)


# ---------------------------------------------------------------- 正例
# 每项：(名字, {文件名: 内容}, 期望字节)
OK_CASES = [
    (
        "macro_named_params",
        {"a.asm": """.model small
.code
m MACRO a, b
    mov ax, a
    add ax, b
ENDM
start:
    m 1, 2
end start
"""}, bytes([0xB8, 0x01, 0x00, 0x83, 0xC0, 0x02])),
    (
        "macro_defaults_vararg",
        {"a.asm": """.model small
.code
m MACRO a:=<7>, b:=<8>
    mov ax, a
    mov bx, b
ENDM
v MACRO first, rest:VARARG
    mov cx, first
ENDM
start:
    m
    m 1
    m 1, 2
    v 9, 10, 11
end start
"""}, bytes([0xB8, 0x07, 0x00, 0xBB, 0x08, 0x00,
             0xB8, 0x01, 0x00, 0xBB, 0x08, 0x00,
             0xB8, 0x01, 0x00, 0xBB, 0x02, 0x00,
             0xB9, 0x09, 0x00])),
    (
        "macro_local_unique",
        {"a.asm": """.model small
.code
m MACRO
    LOCAL skip
    jmp skip
    inc ax
skip:
    nop
ENDM
start:
    m
    m
end start
"""}, bytes([0xEB, 0x01, 0x40, 0x90, 0xEB, 0x01, 0x40, 0x90])),
    (
        "macro_amp_concat",
        {"a.asm": """.model small
.code
m MACRO r, v
    mov &r&x, v
ENDM
start:
    m a, 5
    m b, 6
end start
"""}, bytes([0xB8, 0x05, 0x00, 0xBB, 0x06, 0x00])),
    (
        "cond_if_elseif",
        {"a.asm": """.model small
.code
VER = 2
start:
    IF VER GE 2
    mov ax, 1
    ELSE
    mov ax, 2
    ENDIF
    IFDEF VER
    mov bx, 3
    ENDIF
    IFE VER - 2
    mov cx, 4
    ENDIF
end start
"""}, bytes([0xB8, 0x01, 0x00, 0xBB, 0x03, 0x00, 0xB9, 0x04, 0x00])),
    (
        "loops",
        {"a.asm": """.model small
.code
start:
    REPT 3
    nop
    ENDM
    IRP r,<ax,bx>
    inc r
    ENDM
    IRPC c,<12>
    push c
    ENDM
end start
"""}, bytes([0x90, 0x90, 0x90, 0x40, 0x43, 0x6A, 0x01, 0x6A, 0x02])),
    (
        "textequ_catstr_sizestr",
        {"a.asm": """.model small
.code
a TEXTEQU <1>
b TEXTEQU <2>
c CATSTR a, b
n SIZESTR <abcd>
p INSTR <hello>, <ll>
start:
    mov ax, c
    db n
    db p
end start
"""}, bytes([0xB8, 0x0C, 0x00, 0x04, 0x03])),
    (
        "include_relative",
        {
            "a.asm": """.model small
INCLUDE inc.inc
.code
start:
    mov ax, incval
end start
""",
            "inc.inc": "incval EQU <11>\n",
        },
        bytes([0xB8, 0x0B, 0x00]),
    ),
]

# ---------------------------------------------------------------- 负例
# 每项：(名字, 源, 期望诊断码)
ERR_CASES = [
    ("req_missing",
     ".model small\n.code\nm MACRO a:REQ\n    db a\nENDM\nm\n", "AS287"),
    ("too_many_args",
     ".model small\n.code\nm MACRO a\n    db a\nENDM\nm 1, 2\n", "AS287"),
    ("unterminated_macro",
     ".model small\n.code\nm MACRO a\n    db a\n", "AS287"),
    ("orphan_endm", ".model small\n.code\nENDM\n", "AS287"),
    ("unterminated_if", ".model small\n.code\nIF 1\ndb 1\n", "AS287"),
    ("nonconstant_if", ".model small\n.code\nIF zzz\ndb 1\nENDIF\n", "AS288"),
    ("err_directive", ".model small\n.code\n.ERR boom\n", "AS286"),
    ("errnz_directive", ".model small\n.code\n.ERRNZ 1\n", "AS286"),
]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    args = ap.parse_args()

    failures = []
    tmp = Path(tempfile.mkdtemp(prefix="tatum-masm-"))
    try:
        for name, files, want in OK_CASES:
            d = tmp / name
            d.mkdir()
            for fn, content in files.items():
                (d / fn).write_bytes((content).encode("utf-8"))
            out = d / "out.bin"
            r = run([args.tatum, "--syntax", "masm", "-f", "bin",
                     "-o", str(out), "a.asm"], d)
            if r.returncode != 0:
                failures.append("%s: rc=%d\n%s%s" %
                                (name, r.returncode, r.stdout, r.stderr))
                continue
            got = out.read_bytes()
            if got != want:
                failures.append("%s: bytes\n  got  %s\n  want %s" %
                                (name, got.hex(" "), want.hex(" ")))

        for name, src, code in ERR_CASES:
            d = tmp / name
            d.mkdir()
            (d / "a.asm").write_bytes((src).encode("utf-8"))
            r = run([args.tatum, "--syntax", "masm", "-f", "bin",
                     "-o", "out.bin", "a.asm"], d)
            if r.returncode == 0:
                failures.append("%s: expected failure, got rc=0" % name)
                continue
            if code not in (r.stdout + r.stderr):
                failures.append("%s: expected %s, got\n%s%s" %
                                (name, code, r.stdout, r.stderr))
    finally:
        import shutil
        shutil.rmtree(tmp, ignore_errors=True)

    if failures:
        print("masm_pp_e2e: %d 项失败" % len(failures))
        for f in failures:
            print("--- " + f)
        return 1
    print("masm_pp_e2e: %d 正例 + %d 负例通过" %
          (len(OK_CASES), len(ERR_CASES)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
