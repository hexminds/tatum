# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""生成 NASM 遍数/展开代价基准的大体积源文件（不落仓库，只写 temp/probes/）。

三份生成源分别代表三种形态，仓库里只保留生成器：

- ``plain.asm``  30 万条裸指令，无宏、无条件、无前向引用；
- ``mac.asm``    6 万次单行宏调用（每次展开成 4 条指令），宏密集；
- ``jumps.asm``  2000 组「前向 jmp + 130 字节填充」，逼优化遍反复收敛。

手写的小源（``tiny.asm`` / ``rep.asm`` / ``heavy.asm``）直接放在本目录，
它们是判据本身，不该由生成器造出来。
"""

import io
import os

# 仓库根：tools/probes/nasm_passes/gen.py -> 上溯三级
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
DEFAULT_OUT = os.path.join(REPO, "temp", "probes", "nasm_passes")

PLAIN_LINES = 300000
MAC_CALLS = 60000
JUMP_PAIRS = 2000
JUMP_FILL = 130


def _write(path, lines):
    with io.open(path, "w", encoding="utf-8", newline="\n") as f:
        for line in lines:
            f.write(line + "\n")


def write_plain(path):
    lines = ["bits 32"]
    lines.extend(["    mov eax, 1"] * PLAIN_LINES)
    _write(path, lines)


def write_mac(path):
    lines = [
        "bits 32",
        "%macro M 1",
        "    add eax, %1",
        "    xor ebx, %1",
        "    or  ecx, %1",
        "    and edx, %1",
        "%endmacro",
    ]
    lines.extend(["    M %d" % (i % 251) for i in range(MAC_CALLS)])
    _write(path, lines)


def write_jumps(path):
    lines = ["bits 32"]
    for i in range(JUMP_PAIRS):
        lines.append("    jmp lbl%d" % i)
        lines.append("    times %d db 0" % JUMP_FILL)
        lines.append("lbl%d:" % i)
    _write(path, lines)


GENERATORS = {
    "plain.asm": write_plain,
    "mac.asm": write_mac,
    "jumps.asm": write_jumps,
}


def generate(out_dir=DEFAULT_OUT, force=False):
    """把生成源写到 out_dir，返回 {文件名: 路径}；已存在且未 force 时跳过。"""
    if not os.path.isdir(out_dir):
        os.makedirs(out_dir)
    paths = {}
    for name, fn in GENERATORS.items():
        path = os.path.join(out_dir, name)
        if force or not os.path.exists(path):
            fn(path)
        paths[name] = path
    return paths


if __name__ == "__main__":
    for name, path in sorted(generate().items()):
        print("%-12s %9d bytes  %s" % (name, os.path.getsize(path), path))
