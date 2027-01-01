#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""8086 形式级对拍：tatum 与 NASM 3.02 在 ``bits 16`` + ``cpu 8086`` 下
逐例比字节，用来钉住「哪些写法必须逐字节一致、哪些是已知差异」。

对拍基线是**核对手段，不是设计标准**（``docs/reference/sources.md``
§1.2）：出现字节差时先用 iced-x86 按 16 位解码判责，再决定是修 tatum
还是登记差异（见 ``tracking/bug-log.md`` BUG-015）。

用法::

    python tests/compare_nasm/nasm_diff.py --tatum <path/to/tatum> \
        [--nasm <path/to/nasm>] [--verbose] [--filter SUBSTR]

退出码：0 全部符合预期；1 有用例与登记的期望不符；77 找不到 NASM
（CTest 记为 SKIP，见 ``tests/CMakeLists.txt``）。

用例的期望标签（``EXPECT`` 表，按源码写法索引，未登记的默认 ``same``）：

===========  =====================================================
same         tatum 与 NASM 必须逐字节相同
bytes        两侧都成功、同长度但字节不同（同语义的等价编码）
len          两侧都成功但长度不同（当前无登记项：TC-010 之后长条件
             分支已与 NASM 同形；标签保留给将来的短编码缺口）
tatum_err    NASM 接受而 tatum 报错（**已知缺口**）
nasm_err     tatum 接受而 NASM 报错（**tatum 过宽**）
both_err     两侧都拒绝（写法本身非法，用来锁住门控）
===========  =====================================================

缺口修掉之后，把对应项从「len/tatum_err/nasm_err」改成「same/both_err」
即可；标签与实现对不上，脚本就失败——这是刻意的，防止悄悄漂移。
"""

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from collections import Counter

HEADER = "bits 16\ncpu 8086\n"

# (类别, 源码写法)；类别只用于报告分组。
CASES = [
    # ---- 数据传送 ----
    ("mov", "mov al, bl"), ("mov", "mov al, [bx]"), ("mov", "mov [bx], al"),
    ("mov", "mov ax, bx"), ("mov", "mov ax, [bx]"), ("mov", "mov [bx], ax"),
    ("mov", "mov es, ax"), ("mov", "mov ax, es"), ("mov", "mov ss, ax"),
    ("mov", "mov ax, ss"), ("mov", "mov ds, ax"), ("mov", "mov ax, ds"),
    ("mov", "mov al, 0x12"), ("mov", "mov ax, 0x1234"),
    ("mov", "mov byte [bx], 0x12"), ("mov", "mov word [bx], 0x1234"),
    ("mov", "mov al, [0x1234]"), ("mov", "mov ax, [0x1234]"),
    ("mov", "mov [0x1234], al"), ("mov", "mov [0x1234], ax"),
    # 符号偏移同样走 A0–A3（ADR-0016 / TC-016）：两趟定长，无需重定位。
    ("mov", "mov al, [sym]\nsym: db 0x12"),
    ("mov", "mov ax, [sym]\nsym: dw 0x1234"),
    ("mov", "mov [sym], al\nsym: db 0"),
    ("mov", "mov [sym], ax\nsym: dw 0"),
    ("mov", "mov [bp+si], ax"), ("mov", "mov ax, [bp+di+0x10]"),
    ("mov", "mov ax, [si+0x12]"),
    # disp16 是无符号 16 位字段：0x8000-0xFFFF 合法（BUG-016 / TC-011）
    ("mov", "mov al, cs:[si+0xE876]"), ("mov", "mov al, [di-0x1776]"),
    ("mov", "mov ax, [si+0x8000]"),
    # 32 位地址（ADR-0023）：cpu 8086 下 tatum 拒绝，NASM 照编 67 前缀。
    # 这三条锁住了「0x67 要 386」的门控（EXPECT 标 tatum_err）。
    ("mov", "mov ax, [eax]"), ("mov", "mov eax, [eax]"),
    ("mov", "mov ax, [ecx*4]"),
    ("xchg", "xchg ax, bx"), ("xchg", "xchg bx, ax"),
    ("xchg", "xchg ax, ax"),
    ("xchg", "xchg ax, [bx]"), ("xchg", "xchg [bx], ax"),
    ("xchg", "xchg al, bl"), ("xchg", "xchg al, [bx]"), ("xchg", "xchg [bx], al"),
    ("push", "push ax"), ("push", "push es"), ("push", "push cs"),
    ("push", "push ds"), ("push", "push ss"), ("push", "push word [bx]"),
    ("push", "push sp"), ("push", "push bp"),
    ("pop", "pop ax"), ("pop", "pop es"), ("pop", "pop ds"),
    ("pop", "pop ss"), ("pop", "pop word [bx]"), ("pop", "pop sp"),
    ("pushf", "pushf"), ("popf", "popf"), ("lahf", "lahf"), ("sahf", "sahf"),
    ("in", "in al, 0x60"), ("in", "in ax, 0x60"), ("in", "in al, dx"),
    ("in", "in ax, dx"),
    ("out", "out 0x60, al"), ("out", "out 0x60, ax"), ("out", "out dx, al"),
    ("out", "out dx, ax"),
    ("xlat", "xlat"), ("xlat", "xlatb"),
    ("lea", "lea si, [bx+4]"), ("lea", "lea di, [bp+si]"),
    ("lea", "lea ax, [0x1234]"),
    ("lds", "lds si, [bx]"), ("les", "les di, [bx]"),
    ("lds", "lds ax, [bp+si]"), ("les", "les ax, [0x1234]"),

    # ---- 算术 ----
    ("add", "add al, bl"), ("add", "add al, [bx]"), ("add", "add [bx], al"),
    ("add", "add ax, bx"), ("add", "add ax, [bx]"), ("add", "add [bx], ax"),
    ("add", "add al, 0x12"), ("add", "add ax, 0x1234"),
    ("add", "add byte [bx], 0x12"), ("add", "add word [bx], 0x1234"),
    ("adc", "adc al, bl"), ("adc", "adc ax, bx"), ("adc", "adc al, 0x12"),
    ("adc", "adc ax, 0x1234"), ("adc", "adc word [bx], 0x1234"),
    ("sub", "sub al, bl"), ("sub", "sub ax, bx"), ("sub", "sub al, 0x12"),
    ("sub", "sub ax, 0x1234"), ("sub", "sub word [bx], 0x1234"),
    ("sbb", "sbb al, bl"), ("sbb", "sbb ax, bx"), ("sbb", "sbb al, 0x12"),
    ("sbb", "sbb ax, 0x1234"),
    ("cmp", "cmp al, bl"), ("cmp", "cmp ax, bx"), ("cmp", "cmp al, 0x12"),
    ("cmp", "cmp ax, 0x1234"), ("cmp", "cmp word [bx], 0x1234"),
    ("cmp", "cmp [bx], al"), ("cmp", "cmp [bx], ax"),
    ("inc", "inc al"), ("inc", "inc ax"), ("inc", "inc byte [bx]"),
    ("inc", "inc word [bx]"),
    ("dec", "dec al"), ("dec", "dec ax"), ("dec", "dec byte [bx]"),
    ("dec", "dec word [bx]"),
    ("neg", "neg al"), ("neg", "neg ax"), ("neg", "neg word [bx]"),
    ("mul", "mul bl"), ("mul", "mul bx"), ("mul", "mul word [bx]"),
    ("imul", "imul bl"), ("imul", "imul bx"), ("imul", "imul word [bx]"),
    ("div", "div bl"), ("div", "div bx"), ("div", "div word [bx]"),
    ("idiv", "idiv bl"), ("idiv", "idiv bx"), ("idiv", "idiv word [bx]"),
    ("bcd", "aaa"), ("bcd", "aas"), ("bcd", "daa"), ("bcd", "das"),
    ("bcd", "aam"), ("bcd", "aad"), ("bcd", "aam 10"), ("bcd", "aad 10"),
    ("ext", "cbw"), ("ext", "cwd"),

    # ---- 逻辑与移位 ----
    ("logic", "not al"), ("logic", "not ax"), ("logic", "not word [bx]"),
    ("logic", "and al, bl"), ("logic", "and ax, bx"), ("logic", "and al, 0x12"),
    ("logic", "and ax, 0x1234"), ("logic", "and word [bx], 0x1234"),
    ("logic", "or al, bl"), ("logic", "or ax, bx"), ("logic", "or al, 0x12"),
    ("logic", "or ax, 0x1234"),
    ("logic", "xor al, bl"), ("logic", "xor ax, ax"), ("logic", "xor al, 0x12"),
    ("logic", "xor ax, 0x1234"), ("logic", "xor word [bx], 0x1234"),
    ("logic", "test al, bl"), ("logic", "test ax, bx"), ("logic", "test al, 0x12"),
    ("logic", "test ax, 0x1234"), ("logic", "test word [bx], 0x1234"),
    ("logic", "test byte [bx], 0x12"),
    ("shift", "shl al, 1"), ("shift", "shl ax, 1"), ("shift", "shl al, cl"),
    ("shift", "shl ax, cl"), ("shift", "shl word [bx], 1"),
    ("shift", "sal ax, 1"), ("shift", "sal ax, cl"),
    ("shift", "shr al, 1"), ("shift", "shr ax, cl"),
    ("shift", "shr word [bx], 1"),
    ("shift", "sar ax, 1"), ("shift", "sar ax, cl"),
    ("shift", "rol ax, 1"), ("shift", "rol ax, cl"),
    ("shift", "ror ax, 1"), ("shift", "ror ax, cl"),
    ("shift", "rcl ax, 1"), ("shift", "rcl ax, cl"),
    ("shift", "rcr ax, 1"), ("shift", "rcr ax, cl"),

    # ---- 串操作与前缀 ----
    ("str", "movsb"), ("str", "movsw"), ("str", "cmpsb"), ("str", "cmpsw"),
    ("str", "scasb"), ("str", "scasw"), ("str", "lodsb"), ("str", "lodsw"),
    ("str", "stosb"), ("str", "stosw"),
    ("str", "rep movsb"), ("str", "rep movsw"), ("str", "repe cmpsb"),
    ("str", "repz cmpsw"), ("str", "repne scasb"), ("str", "repnz scasw"),
    ("str", "lock add word [bx], ax"), ("str", "lock inc word [bx]"),
    # 段前缀词（TC-012 / ADR-0013）：隐含内存访问的指令没有方括号可挂段超越。
    # 这里用 16 位宽度的串指令——`cs movsd` 在本矩阵的 `cpu 8086` 下 NASM 会
    # 以「no instruction for this cpu level」拒绝，那是 386 形式门控而非段前缀
    # 问题；`2E 66 A5` 的顺序由单元测试覆盖。
    ("str", "cs xlatb"), ("str", "es xlatb"), ("str", "ss lodsb"),
    ("str", "cs movsb"), ("str", "cs movsw"), ("str", "ds cmpsb"),
    ("str", "cs stosb"),

    # ---- 控制转移 ----
    ("jmp", "jmp 0x7C00"), ("jmp", "jmp short 0x7C02"), ("jmp", "jmp ax"),
    ("jmp", "jmp word [bx]"), ("jmp", "jmp 0x1234:0x5678"),
    ("jmp", "jmp far word [bx]"),
    ("call", "call 0x7C00"), ("call", "call ax"), ("call", "call word [bx]"),
    ("call", "call 0x1234:0x5678"), ("call", "call far word [bx]"),
    ("ret", "ret"), ("ret", "ret 4"), ("ret", "retn"), ("ret", "retn 4"),
    ("ret", "retf"), ("ret", "retf 4"),
    ("ret", "iret"),
    ("jcc", "je 0x7C10"), ("jcc", "jz 0x7C10"), ("jcc", "jne 0x7C10"),
    ("jcc", "jnz 0x7C10"), ("jcc", "ja 0x7C10"), ("jcc", "jnb 0x7C10"),
    ("jcc", "jae 0x7C10"), ("jcc", "jb 0x7C10"), ("jcc", "jnae 0x7C10"),
    ("jcc", "jbe 0x7C10"), ("jcc", "jna 0x7C10"), ("jcc", "jg 0x7C10"),
    ("jcc", "jnle 0x7C10"), ("jcc", "jge 0x7C10"), ("jcc", "jl 0x7C10"),
    ("jcc", "jnge 0x7C10"), ("jcc", "jle 0x7C10"), ("jcc", "jng 0x7C10"),
    ("jcc", "js 0x7C10"), ("jcc", "jns 0x7C10"), ("jcc", "jo 0x7C10"),
    ("jcc", "jno 0x7C10"), ("jcc", "jp 0x7C10"), ("jcc", "jpe 0x7C10"),
    ("jcc", "jnp 0x7C10"), ("jcc", "jpo 0x7C10"),
    ("loop", "loop 0x7C10"), ("loop", "loope 0x7C10"),
    ("loop", "loopz 0x7C10"), ("loop", "loopne 0x7C10"),
    ("loop", "loopnz 0x7C10"), ("loop", "jcxz 0x7C10"),
    ("int", "int 0x10"), ("int", "int 3"), ("int", "into"),
    ("misc", "nop"), ("misc", "hlt"), ("misc", "wait"), ("misc", "cli"),
    ("misc", "sti"), ("misc", "cld"), ("misc", "std"), ("misc", "clc"),
    ("misc", "stc"), ("misc", "cmc"),
    ("misc", "int1"),
    ("misc", "esc 0x1f"),

    # ---- 16 位寻址全组合（SDM 表 2-2） ----
    ("addr", "mov ax, [bx+si]"), ("addr", "mov ax, [bx+di]"),
    ("addr", "mov ax, [bp+si]"), ("addr", "mov ax, [bp+di]"),
    ("addr", "mov ax, [si]"), ("addr", "mov ax, [di]"),
    ("addr", "mov ax, [bp]"), ("addr", "mov ax, [bx]"),
    ("addr", "mov ax, [bx+si+0x12]"), ("addr", "mov ax, [bx+di+0x1234]"),
    ("addr", "mov ax, [bp+si+0x12]"), ("addr", "mov ax, [bp+di+0x1234]"),
    ("addr", "mov ax, [si+0x12]"), ("addr", "mov ax, [di+0x1234]"),
    ("addr", "mov ax, [bp+0x12]"), ("addr", "mov ax, [bx+0x1234]"),
    ("addr", "mov ax, es:[bx]"), ("addr", "mov ax, ss:[bp+si]"),
    ("addr", "mov ax, cs:[0x1234]"), ("addr", "mov ax, ds:[di]"),

    # ---- 186+ 专有形式：cpu 8086 下两侧都应拒绝 ----
    ("gate", "pusha"), ("gate", "popa"), ("gate", "push 0x1234"),
    ("gate", "imul ax, bx, 4"), ("gate", "enter 4, 0"), ("gate", "leave"),
    ("gate", "shl ax, 2"), ("gate", "insb"), ("gate", "outsb"),
    ("gate", "bound ax, [bx]"),
    ("gate", "movzx ax, al"), ("gate", "lar ax, bx"), ("gate", "lgdt [bx]"),
]

# 非默认期望：只登记与 NASM 不一致的写法。默认（未列出）为 same。
EXPECT = {}
# 8 位 xchg 无短形式：两侧都成功、同长度但字节不同（等价编码）。
EXPECT["xchg al, bl"] = "bytes"
# TC-009（G3）修掉的短编码缺口曾登记在此（moffs、xchg ax,r16、inc/dec r16、
# 累加器立即数、loopz/loopnz 别名），现已全部与 NASM 逐字节一致，故不
# 再登记——标签与实现对不上脚本即失败，这是刻意的回归闸门。
# 长条件分支（TC-010）：cpu 8086 无 386 的 `0F 8x`，两侧都展开为
# 「取反的短跳 + jmp rel16」（如 je → 75 03 E9 <rel16>），因此这些
# 写法已回到默认的 same，不再登记。

for _line in (
    # `short` 关键字刻意不支持（ADR-0009：自动分支松弛）
    "jmp short 0x7C02",
    # 目标超出 rel8：NASM 静默截断位移，tatum 报错（更严格，不是缺口）
    "loop 0x7C10", "loope 0x7C10", "loopne 0x7C10", "jcxz 0x7C10",
    "loopz 0x7C10", "loopnz 0x7C10",
):
    EXPECT[_line] = "tatum_err"

for _line in (
    # 0F 映射级门控（TC-010）：8086 没有双字节操作码空间，两侧都拒绝
    "movzx ax, al", "lgdt [bx]",
):
    EXPECT[_line] = "both_err"

# `stos`/`scas` 的目的段固定 ES，段前缀被硬件忽略：NASM 静默编 `2E AA`，
# tatum 拒绝（ADR-0013 §2(3)，刻意更严格，不是缺口）。
EXPECT["cs stosb"] = "tatum_err"

for _line in (
    # 32 位寻址是 386 起才有的（ADR-0023 D5）：NASM 不按 CPU 门控地址尺寸，
    # 在 cpu 8086 下照发 67；tatum 报「requires 80386 or later」，刻意更严。
    "mov ax, [eax]", "mov ax, [ecx*4]",
):
    EXPECT[_line] = "tatum_err"

for _line in (
    # 操作数本身就要 386（eax），两侧都拒：锁住「先报操作数、再报地址」。
    "mov eax, [eax]",
):
    EXPECT[_line] = "both_err"

for _line in (
    # 两侧都拒绝：非法写法，用来锁住门控
    "int1", "esc 0x1f",
    "pusha", "popa", "push 0x1234", "imul ax, bx, 4", "enter 4, 0",
    "leave", "shl ax, 2", "insb", "outsb", "bound ax, [bx]", "lar ax, bx",
):
    EXPECT[_line] = "both_err"


def run(exe, args, src, work, tag):
    path = os.path.join(work, f"case_{tag}.asm")
    out = os.path.join(work, f"case_{tag}.bin")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(src)
    if os.path.exists(out):
        os.remove(out)
    r = subprocess.run([exe] + args + ["-o", out, path],
                       capture_output=True, text=True)
    data = open(out, "rb").read() if os.path.exists(out) else None
    msg = (r.stdout + r.stderr).strip().splitlines()
    return r.returncode, data, (msg[0] if msg else "")


def classify(t_ok, n_ok, tb, nb):
    if t_ok and n_ok:
        if tb == nb:
            return "same"
        return "len" if len(tb) != len(nb) else "bytes"
    if n_ok:
        return "tatum_err"
    if t_ok:
        return "nasm_err"
    return "both_err"


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--tatum", required=True, help="tatum 可执行文件路径")
    ap.add_argument("--nasm", default=None, help="NASM 路径（默认从 PATH 找）")
    ap.add_argument("--verbose", action="store_true", help="逐条打印结果")
    ap.add_argument("--filter", default=None, help="只跑写法包含该子串的用例")
    ap.add_argument("--jobs", type=int, default=8, help="并发数（默认 8）")
    args = ap.parse_args()

    nasm = args.nasm or shutil.which("nasm")
    if not nasm or not os.path.exists(nasm):
        print("SKIP: 未找到 NASM（对拍基线缺失）")
        return 77

    cases = [c for c in CASES if not args.filter or args.filter in c[1]]

    def one(item):
        idx, (cat, line) = item
        src = HEADER + line + "\n"
        trc, tb, tm = run(args.tatum, ["--no-config", "-f", "bin"], src, args.tmp, f"t{idx}")
        nrc, nb, nm = run(nasm, ["-f", "bin"], src, args.tmp, f"n{idx}")
        got = classify(trc == 0 and tb is not None, nrc == 0 and nb is not None,
                       tb, nb)
        want = EXPECT.get(line, "same")
        return (cat, line, got, want, tb, nb, tm, nm)

    args.tmp = tempfile.mkdtemp(prefix="nasm_diff_")
    with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        rows = list(pool.map(one, enumerate(cases)))

    bad = []
    for cat, line, got, want, tb, nb, tm, nm in rows:
        if args.verbose:
            print(f"{'ok ' if got == want else 'BAD'} [{cat:6s}] {line:32s}"
                  f" got={got:9s} want={want:9s}"
                  f" t={(tb.hex() if tb else '-'):20s}"
                  f" n={(nb.hex() if nb else '-'):20s}")
        if got != want:
            bad.append((cat, line, got, want, tb, nb, tm, nm))

    for cat, line, got, want, tb, nb, tm, nm in bad:
        print(f"\nFAIL [{cat}] {line}")
        print(f"  got={got} want={want}")
        print(f"  tatum={(tb.hex() if tb else '-'):24s} {tm if not tb else ''}")
        print(f"  nasm ={(nb.hex() if nb else '-'):24s} {nm if not nb else ''}")

    counts = Counter(r[2] for r in rows)
    print(f"\n===== 8086 对拍（{len(rows)} 例，NASM {os.path.basename(nasm)}）=====")
    for k in ("same", "equiv", "len", "bytes", "tatum_err", "nasm_err",
              "both_err"):
        if counts.get(k):
            print(f"  {k:10s} {counts[k]:4d}")
    print(f"  {'mismatch':10s} {len(bad):4d}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
