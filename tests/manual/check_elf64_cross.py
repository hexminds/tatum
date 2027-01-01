#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""tatum vs NASM ELF64 交叉核对（人工步骤，不进 CTest）。

对等价源码分别用 tatum -f elf64 与 NASM -f elf64（default rel）汇编，
再用 MSYS2 readelf 对比节（名/类型/旗标/对齐）、符号（名/类型/绑定/
shndx/值）与重定位（类型/加数）的语义一致性。

用法:
    python tests/manual/check_elf64_cross.py <case.asm>
    python tests/manual/check_elf64_cross.py <tatum.asm> --nasm-src <nasm.asm>

    --nasm-src 用于「两侧语法不同」的用例（目前只有 `type` 指令：
    tatum 写 `type f function`，NASM 只能写 `global f:function`），
    缺省时两侧共用同一份源。

    tatum 可执行文件默认取 `build/bin/Debug/tatum.exe`（operations §2
    的通用路径）；本机开发树可用环境变量 `TATUM_EXE` 覆盖，例如
    `TATUM_EXE=temp/build-v2/bin/Debug/tatum.exe`。

用例源码须为两方言的公共子集：节用裸名 `section .text` 等（tatum 按
D5 公认默认赋属性，与 NASM 默认属性一致），不写注释（`//` 为 tatum
注释但 NASM 不识，`;` 为 NASM 注释但 tatum 视作语句分隔符）。

输出：
1. 每个目标文件的归一化 readelf -S/-s/-r 转储（剔除地址/偏移/链接/
   序号列，保留上述语义字段；重定位行同时保留目标符号名供人工核对）。
2. 按语义字段排序的两侧差异清单（multiset 差集；重定位比较键为
   类型+加数——目标符号的"具名符号 vs 节符号"表示差异见下）。

已知并有意保留的差异（逐项人工核对，依据 docs/design-object-files.md）：
- 节布局顺序与文件偏移（§1、§5：文件布局不必逐字节相同）；
- 用户节 sh_addralign 默认 1，NASM 默认 .text=16/.data=4（D5/§3.2）；
- NASM 多出 STT_FILE 符号（§5 的符号集不含 FILE 符号）；
- 重定位目标符号表示：tatum 对已定义符号用具名符号，NASM 用节符号
  + 符号偏移（链接语义等价）；
- 直接 call/jmp/jcc 的类型：tatum 恒 PLT32（§3.3 表 B），NASM 3.x
  默认 PC32、本地目标直接消解；
- 本地 call 不消解（§3.3 表 B：本地标签同样产生重定位），NASM 直接
  消解为位移。
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
from collections import Counter

# 相对脚本位置定位（Windows CreateProcess 不接受正斜杠路径，用
# os.path.join 生成原生分隔符的绝对路径）。
HERE = os.path.dirname(os.path.abspath(__file__))
TATUM = os.environ.get("TATUM_EXE") or os.path.join(
    HERE, "..", "..", "build", "bin", "Debug", "tatum.exe")
# 外部工具：优先环境变量，其次 PATH，最后按家目录下的常见检出位置兜底。
# 路径一律不写死用户名，换机器只需设 NASM_EXE / READELF。
NASM = (os.environ.get("NASM_EXE") or shutil.which("nasm")
        or os.path.join(os.path.expanduser("~"), "github", "netwide-assembler",
                        "nasm", "build", "Release", "nasm.exe"))
READELF = (os.environ.get("READELF") or shutil.which("readelf")
           or os.path.join(os.path.expanduser("~"), "Tools", "msys64", "usr",
                           "bin", "readelf.exe"))


def norm(lines):
    """把 readelf -S/-s/-r 输出归一化为可比较的行集。

    保留语义字段：节 名/类型/旗标/对齐；符号 名/类型/绑定/shndx/值；
    重定位 类型/目标符号/加数。其余行（表头、图例、NULL 项）剔除。
    """
    out = []
    i = 0
    n = len(lines)
    while i < n:
        ln = lines[i].rstrip()
        # 节表：首行 "[Nr] 名 类型 地址 偏移"，次行 "大小 表项长 旗标
        # Link Info 对齐"。两行配对；NULL 节无名不匹配，双方恒同故剔除。
        m = re.match(r"^\s*\[\s*\d+\]\s+(\S+)\s+(\S+)\s+"
                     r"[0-9a-f]+\s+[0-9a-f]+$", ln)
        if m and i + 1 < n:
            name, typ = m.group(1), m.group(2)
            m2 = re.match(r"^\s*[0-9a-f]+\s+[0-9a-f]+\s+(\S*)\s+"
                          r"\d+\s+\d+\s+(\d+)$", lines[i + 1].rstrip())
            if m2:
                out.append(f"sec {name} {typ} {m2.group(1)} {m2.group(2)}")
                i += 2
                continue
        # 符号表行："Num: 值 大小 类型 绑定 可见性 Ndx 名"
        m = re.match(r"^\s*(\d+):\s+([0-9a-f]+)\s+(\d+)\s+(\S+)\s+"
                     r"(\S+)\s+(\S+)\s+(\S+)\s*(.*)$", ln)
        if m:
            num, val, size, typ, bind, vis, ndx, name = m.groups()
            if num != "0":  # NULL 符号双方恒同，剔除
                out.append(f"sym {name} {typ} {bind} {ndx} {val}")
            i += 1
            continue
        # 重定位行："偏移 Info 类型 符号值 符号名 + 加数"（具名符号
        # 加数为十进制，节符号目标为十六进制偏移，如 ".text + 3b"）
        m = re.match(r"^\s*[0-9a-f]+\s+[0-9a-f]+\s+(\S+)\s+[0-9a-f]+\s+"
                     r"(\S+)\s+([+-])\s+([0-9a-f]+)$", ln)
        if m:
            typ, sym, sign, add = m.groups()
            out.append(f"rel {typ} {sym} {sign}{add}")
            i += 1
            continue
        i += 1
    return out


def rel_key(line):
    """重定位语义比较键：类型 + 加数（目标符号表示见模块 docstring）。"""
    parts = line.split()
    return f"{parts[0]} {parts[1]} {parts[3]}"


def diff_sorted(a, b, key=None):
    """排序 multiset 差集：返回 (仅在 a 的行, 仅在 b 的行)。"""
    fa = key if key else (lambda x: x)
    ca = Counter(fa(x) for x in a)
    cb = Counter(fa(x) for x in b)
    only_a = sorted((ca - cb).elements())
    only_b = sorted((cb - ca).elements())
    return only_a, only_b


def main():
    args = [a for a in sys.argv[1:]]
    nasm_src_path = None
    if "--nasm-src" in args:
        k = args.index("--nasm-src")
        if k + 1 >= len(args):
            print(__doc__)
            return 2
        nasm_src_path = args[k + 1]
        del args[k:k + 2]
    if len(args) != 1:
        print(__doc__)
        return 2
    src = open(args[0], encoding="utf-8").read()
    # NASM 侧写 default rel（本汇编器 elf64 默认 RIP-relative）
    nasm_src = "default rel\n" + (
        open(nasm_src_path, encoding="utf-8").read() if nasm_src_path else src)
    with tempfile.TemporaryDirectory() as d:
        to = d + "/t.o"
        no = d + "/n.o"
        subprocess.run([TATUM, "--format=elf64",
                        "-o", to, args[0]], check=True)
        with open(d + "/n.asm", "w", encoding="utf-8") as f:
            f.write(nasm_src)
        subprocess.run([NASM, "-f", "elf64", "-o", no, d + "/n.asm"],
                       check=True)
        dumps = {}
        for tag, obj in (("tatum", to), ("nasm", no)):
            lines = []
            # -W：-s 不截断符号名（FILE 符号全名）、-r 单行稳定格式；
            # -S 保持默认两行格式（-W 会换成单行异序布局）。
            for args in (["-S"], ["-s", "-W"], ["-r", "-W"]):
                r = subprocess.run([READELF, *args, obj],
                                   capture_output=True, text=True)
                if r.returncode != 0:
                    print(r.stderr)
                    return 1
                lines += norm(r.stdout.splitlines())
            dumps[tag] = lines
            print(f"===== {tag} 归一化输出（readelf -S/-s/-r）=====")
            for ln in lines:
                print(ln)
        print("===== 语义差异清单（排序 multiset 差集）=====")
        for cat, key in (("sec", None), ("sym", None), ("rel", rel_key)):
            only_t, only_n = diff_sorted(
                [x for x in dumps["tatum"] if x.startswith(cat + " ")],
                [x for x in dumps["nasm"] if x.startswith(cat + " ")],
                key)
            print(f"--- {cat}: 仅 tatum {len(only_t)} 行 / 仅 nasm "
                  f"{len(only_n)} 行 ---")
            for ln in only_t:
                print("  <", ln)
            for ln in only_n:
                print("  >", ln)
    return 0


if __name__ == "__main__":
    sys.exit(main())
