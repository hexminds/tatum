# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""MASM（ml64）行为探针：真汇编后读 COFF `.text$mn` 的原始字节。

为什么不用 `/Fl` 清单：清单把立即数按「一个字段」显示（`000003E8`），
不能逐字节读；只有目标文件的节数据才是真字节。节名是 `.text$mn`，
不是 `.text`，所以按前缀匹配。

用法：

    python tools/probes/masm_probe.py            # 全部用例
    python tools/probes/masm_probe.py inc        # 只跑名字含 inc 的
    MASM_ML64="D:/.../ml64.exe" python tools/probes/masm_probe.py

依赖：ml64.exe（VS 2026 自带，默认路径见 ML_DEFAULT）、Python 3。
Windows 下用 Git Bash 调 ml64 时必须 `MSYS2_ARG_CONV_EXCL='*'`——否则
`/c` 会被 MSYS 改写成 `C:/`，报 `fatal error A1000:cannot open file : C:/`。
本脚本走 `subprocess` 传参，不受这条影响。
"""
import os
import re
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ML_DEFAULT = (r"C:\Program Files\Microsoft Visual Studio\18\Enterprise\VC\Tools\MSVC"
              r"\14.51.36231\bin\Hostx64\x64\ml64.exe")
ML = os.environ.get("MASM_ML64", ML_DEFAULT)
WD = ROOT / "temp" / "probes" / "masm"
WD.mkdir(parents=True, exist_ok=True)

# 两批用例：第一批查「宽度从哪来」，第二批查「哪些写法它坚持要你写」。
CASES = [
    # 无宽度内存：size 从哪来？
    "push [rax]", "pop [rax]", "call [rax]", "jmp [rax]",
    "inc [rax]", "neg [rax]", "not [rax]", "mul [rax]",
    "add [rax], 1", "and [rax], 1", "test [rax], 1", "mov [rax], 1",
    "mov [rax], es", "mov [rax], eax", "mov [rax], ax", "mov [rax], al",
    # 段寄存器两侧
    "mov eax, es", "mov rax, es", "mov ax, es", "mov al, es",
    "mov es, eax", "mov es, rax", "mov es, ax",
    "mov es, word ptr [rax]", "mov es, dword ptr [rax]",
    "mov word ptr [rax], es", "mov dword ptr [rax], es",
    "mov qword ptr [rax], es", "mov [rax], ds", "mov [rax], fs",
    # 立即数择优
    "add rax, 6", "add rax, 1000", "add rax, -1", "cmp rax, 6",
    "imul rax, rbx, 6", "imul rax, rbx, 1000", "and rax, 255",
    "push 6", "push 1000", "push -1", "push 128", "push -129",
    # 等价 / 短形式
    "xor eax, eax", "mov al, al", "xchg eax, eax", "xchg rax, rax",
    "test eax, eax", "nop", "mov eax, dword ptr [rbx]", "mov eax, [rbx]",
    # 向量内存宽度来源
    "movsd xmm0, qword ptr [rax]", "movsd xmm0, [rax]",
    "movups xmm0, [rax]", "vpmovsxbw xmm0, qword ptr [rax]",
    "vpmovsxbw xmm0, [rax]", "vmovdqu ymm0, ymmword ptr [rax]",
    "vmovdqu ymm0, [rax]", "vaddps zmm0, zmm1, [rax]",
    # 第二批：推断边界（x87、SSE、单宽度助记符、值域）
    "movq xmm0, [rax]", "movq [rax], xmm0", "movd xmm0, [rax]", "movd [rax], xmm0",
    "fld [rax]", "fstp [rax]", "fadd [rax]", "fild [rax]", "fadd st, st(1)",
    "shl [rax], 1", "imul [rax]", "setz [rax]", "cmpxchg [rax], eax",
    "lea rax, [rbx]", "movsxd rax, [rbx]", "mov al, [rbx]", "mov dr0, rax",
    "lodsb", "movs byte ptr [rdi], byte ptr [rsi]",
    "push dword ptr [rax]", "push 0FFFFFFFFh", "and eax, 0FFFFFFFFh",
    # APX/EGPR（14.51 已支持 r16-r31）
    "add r16, r17", "push r16", "mov r17, r18",
]


def text_bytes(obj: Path) -> bytes:
    b = obj.read_bytes()
    _mach, nsec = struct.unpack_from("<HH", b, 0)
    for i in range(nsec):
        off = 20 + i * 40
        name = b[off:off + 8].rstrip(b"\0").decode("ascii", "replace")
        size, ptr = struct.unpack_from("<II", b, off + 16)
        if name.startswith(".text"):
            return b[ptr:ptr + size]
    return b""


def run(stmt: str):
    src, obj = WD / "p.asm", WD / "p.obj"
    src.write_text("_TEXT SEGMENT\n    %s\n_TEXT ENDS\nEND\n" % stmt, encoding="ascii")
    if obj.exists():
        obj.unlink()
    r = subprocess.run([ML, "/c", "/nologo", "/Fo" + str(obj), str(src)],
                       capture_output=True, text=True, errors="replace")
    for ln in ((r.stdout or "") + (r.stderr or "")).splitlines():
        if "error" in ln.lower():
            m = re.search(r"(error A\d+:[^\r\n]*)", ln)
            return None, (m.group(1) if m else ln.strip())
    data = text_bytes(obj)
    return (data.hex(" ").upper() if data else "(空)"), None


key = sys.argv[1] if len(sys.argv) > 1 else ""
picked = [c for c in CASES if key in c]
if not picked:
    sys.exit(f"没有匹配 {key!r} 的用例（共 {len(CASES)} 条）")
rows = [(c, run(c)) for c in picked]
w = max(len(c) for c, _ in rows)
print(f"{'语句':<{w}} | 结果")
print("-" * (w + 2) + "+" + "-" * 44)
for c, (b, e) in rows:
    print(f"{c:<{w}} | {b if b else 'ERR ' + (e or '')}")
