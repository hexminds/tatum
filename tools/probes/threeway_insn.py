# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""MASM / NASM / tatum 三方对拍：同一语句，各产什么字节。

用途：找出「三家在等价编码上各选各的」那一批语句，作为逐字节对拍白名单
的反例来源。**跨家逐字节比较必须以「是否同一 iced 码」为准**，见
`docs/comparison/masm-matching-model-2026-11.md` §5。

用法：

    python tools/probes/threeway_insn.py
    TATUM=build/bin/Debug/tatum.exe python tools/probes/threeway_insn.py

依赖：ml64.exe（`MASM_ML64` 可覆盖）、NASM（`NASM_EXE` 可覆盖）、
已构建的 tatum（默认 `build/bin/Release/tatum.exe`）。
"""
import os
import struct
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ML = os.environ.get("MASM_ML64", (
    r"C:\Program Files\Microsoft Visual Studio\18\Enterprise\VC\Tools\MSVC"
    r"\14.51.36231\bin\Hostx64\x64\ml64.exe"))
NASM = Path(os.environ.get("NASM_EXE", Path.home() / "AppData/Local/Programs/NASM/nasm.exe"))
TATUM = Path(os.environ.get("TATUM", ROOT / "build/bin/Release/tatum.exe")).resolve()
WD = ROOT / "temp" / "probes" / "threeway"
WD.mkdir(parents=True, exist_ok=True)

# (说明, MASM 写法, NASM/tatum 写法)
CASES = [
    ("push 裸内存",          "push [rax]",                     "push [rax]"),
    ("pop 裸内存",           "pop [rax]",                      "pop [rax]"),
    ("call 裸内存",          "call [rax]",                     "call [rax]"),
    ("jmp 裸内存",           "jmp [rax]",                      "jmp [rax]"),
    ("inc 裸内存",           "inc [rax]",                      "inc [rax]"),
    ("setz 裸内存",          "setz [rax]",                     "setz [rax]"),
    ("fld 裸内存",           "fld [rax]",                      "fld [rax]"),
    ("8C 裸内存",            "mov [rax], es",                  "mov [rax], es"),
    ("8C 裸内存 + word",     "mov word ptr [rax], es",         "mov word [rax], es"),
    ("8C 裸内存 + dword",    "mov dword ptr [rax], es",        "mov dword [rax], es"),
    ("8C 裸内存 + qword",    "mov qword ptr [rax], es",        "mov qword [rax], es"),
    ("8C 寄存器 16",         "mov ax, es",                     "mov ax, es"),
    ("8C 寄存器 32",         "mov eax, es",                    "mov eax, es"),
    ("8C 寄存器 64",         "mov rax, es",                    "mov rax, es"),
    ("8E 源 16",             "mov es, ax",                     "mov es, ax"),
    ("8E 源 32",             "mov es, eax",                    "mov es, eax"),
    ("8E 源 64",             "mov es, rax",                    "mov es, rax"),
    ("8E 源内存 + dword",    "mov es, dword ptr [rax]",        "mov es, dword [rax]"),
    ("立即数 1000 (i32)",    "add rax, 1000",                  "add rax, 1000"),
    ("立即数 6 (i8)",        "add rax, 6",                     "add rax, 6"),
    ("push 1000",            "push 1000",                      "push 1000"),
    ("push 128 (i8 边界)",   "push 128",                       "push 128"),
    ("and 255",              "and rax, 255",                   "and rax, 255"),
    ("imul 三操作数 i32",    "imul rax, rbx, 1000",            "imul rax, rbx, 1000"),
    ("mov 立即数",           "mov eax, 1",                     "mov eax, 1"),
    ("test al, 1",           "test al, 1",                     "test al, 1"),
    ("xchg 累计器",          "xchg eax, ecx",                  "xchg eax, ecx"),
    ("mov 寄存器方向",       "mov eax, ebx",                   "mov eax, ebx"),
    ("SSE 唯一宽度",         "movups xmm0, [rax]",             "movups xmm0, [rax]"),
    ("VEX 唯一宽度",         "vpmovsxbw xmm0, qword ptr [rax]", "vpmovsxbw xmm0, qword [rax]"),
    ("VEX 裸内存",           "vpmovsxbw xmm0, [rax]",          "vpmovsxbw xmm0, [rax]"),
    ("EVEX 裸内存",          "vaddps zmm0, zmm1, [rax]",       "vaddps zmm0, zmm1, [rax]"),
]


def coff_text(obj: Path) -> bytes:
    b = obj.read_bytes()
    _m, nsec = struct.unpack_from("<HH", b, 0)
    for i in range(nsec):
        o = 20 + i * 40
        name = b[o:o + 8].rstrip(b"\0").decode("ascii", "replace")
        size, ptr = struct.unpack_from("<II", b, o + 16)
        if name.startswith(".text"):
            return b[ptr:ptr + size]
    return b""


def masm(stmt):
    src, obj = WD / "m.asm", WD / "m.obj"
    src.write_text("_TEXT SEGMENT\n    %s\n_TEXT ENDS\nEND\n" % stmt, encoding="ascii")
    if obj.exists():
        obj.unlink()
    r = subprocess.run([ML, "/c", "/nologo", "/Fo" + str(obj), str(src)],
                       capture_output=True, text=True, errors="replace")
    for ln in ((r.stdout or "") + (r.stderr or "")).splitlines():
        if "error" in ln.lower():
            return "ERR", ln.split(":")[-1].strip()
    data = coff_text(obj)
    return (data.hex(" ").upper() if data else "?", "")


def nasm(stmt):
    src, out = WD / "n.asm", WD / "n.bin"
    src.write_text("bits 64\n    %s\n" % stmt, encoding="ascii")
    r = subprocess.run([str(NASM), "-f", "bin", "-o", str(out), str(src)],
                       capture_output=True, text=True, errors="replace")
    for ln in ((r.stdout or "") + (r.stderr or "")).splitlines():
        if "error" in ln.lower():
            return "ERR", ln.split("error:")[-1].strip()
    return out.read_bytes().hex(" ").upper(), ""


def tatum(stmt):
    src, out = WD / "t.asm", WD / "t.bin"
    src.write_text("bits 64\n    %s\n" % stmt, encoding="ascii")
    r = subprocess.run([str(TATUM), "--syntax", "tatum", "-f", "bin", str(src), "-o", str(out)],
                       capture_output=True, text=True, errors="replace")
    for ln in ((r.stdout or "") + (r.stderr or "")).splitlines():
        if "error" in ln.lower():
            return "ERR", ln.split("error:")[-1].strip()
    return out.read_bytes().hex(" ").upper(), ""


w = max(len(c[0]) for c in CASES)
print(f"{'用例':<{w}} | {'MASM (14.51)':<30} | {'NASM 3.02':<30} | tatum")
print("-" * (w + 2) + "+" + "-" * 32 + "+" + "-" * 32 + "+" + "-" * 26)
for label, m, n in CASES:
    mb, me = masm(m)
    nb, ne = nasm(n)
    tb, te = tatum(n)
    def cell(b, e):
        return (b if b != "ERR" else "ERR") + ("" if not e else f" ({e[:24]})")
    same = "  ←" if (mb == nb == tb) else ""
    print(f"{label:<{w}} | {cell(mb, me):<30} | {cell(nb, ne):<30} | {cell(tb, te)}{same}")
