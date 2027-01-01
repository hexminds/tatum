#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""生成 NASM 未实现助记符保留表。

数据源：
  - NASM 3.02 源码 ``x86/insns.dat``（外部文件，不在本仓）；
  - 本仓 ``tools/insns.dat``（展开 ``$group`` 后取成员名）。

求差集「NASM 认识、tatum 指令表没有」，产出两个生成物：

  - ``tools/nasm_unimplemented.dat``：一行一个助记符，便于审阅；
  - ``src/lang_asm_reserved.h``：排序后的 C 名字数组，供
    ``src/lang_asm_symbol.c`` 的 ``nasm_opens_stmt()`` 判定「语句头」。

用法::

    python tools/gen_nasm_unimplemented.py            # 重新生成
    python tools/gen_nasm_unimplemented.py --check    # 只比对，不写盘

``--check`` 在 NASM 源缺失时以 77 退出（CTest SKIP_RETURN_CODE）；
生成物与数据源不一致时以 1 退出。生成结果使用 LF 换行。
"""

from __future__ import annotations

import argparse
import os
import re
import sys
from pathlib import Path

import env_config  # noqa: F401

TOOLS_DIR = Path(__file__).resolve().parent
ROOT = TOOLS_DIR.parent
TATUM_DAT = TOOLS_DIR / "insns.dat"
DAT_OUT = TOOLS_DIR / "nasm_unimplemented.dat"
HEADER_OUT = ROOT / "src" / "lang_asm_reserved.h"

DEFAULT_NASM_INSNS = (
    Path.home() / "github" / "netwide-assembler" / "nasm" / "x86" / "insns.dat"
)

# NASM 的助记符字段：纯字母、数字与下划线。小写化后再判，避免大小写差异。
NASM_MNEMONIC = re.compile(r"^[a-z][a-z0-9_]*$")


def nasm_mnemonics(path: Path) -> set[str]:
    """NASM ``insns.dat`` 的助记符集合（小写）。注释以 `;` 起始。

    真实助记符在 NASM 表里全大写；``Jcc``/``SETcc``/``SETccZU`` 是条件占位
    模板，``$group`` 一类是生成器指令。它们混合大小写、NASM 汇编时按普通
    标识符（无冒号标签）处理，因此必须排除——否则会把 NASM 合法接受的
    标签写法误判成「未实现指令」。
    """
    out: set[str] = set()
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        text = line.split(";", 1)[0].strip()
        if not text:
            continue
        token = text.split()[0]
        if token != token.upper():
            continue
        token = token.lower()
        if NASM_MNEMONIC.match(token):
            out.add(token)
    return out


def tatum_mnemonics(path: Path) -> set[str]:
    """``tools/insns.dat`` 的助记符集合（小写），展开 ``$group`` 成员。"""
    out: set[str] = set()
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        text = line.split("#", 1)[0].strip()
        if not text:
            continue
        if text.startswith("$group"):
            body = re.search(r"\{(.*)\}", text)
            if body:
                for item in body.group(1).split(","):
                    name = item.split(":", 1)[0].strip().lower()
                    if name:
                        out.add(name)
            continue
        if text.startswith("$"):
            continue
        token = text.split()[0].lower()
        if NASM_MNEMONIC.match(token):
            out.add(token)
    return out


def render_dat(missing: list[str], nasm_n: int, tatum_n: int) -> str:
    lines = [
        "# tools/nasm_unimplemented.dat — NASM 未实现助记符保留表",
        "#",
        "# 生成物，勿手改。生成器：tools/gen_nasm_unimplemented.py",
        "# 数据源：NASM 3.02 x86/insns.dat 与 tools/insns.dat",
        "# NASM 认识而 tatum 指令表没有的助记符；--syntax nasm 下它们是",
        "# 语句头，不再被当作无冒号标签静默吞掉（报 AS121）。",
        "# 已排除 NASM 的 Jcc/SETcc/SETccZU 条件占位模板（NASM 视其为普通标识符）。",
        "#",
        "# nasm_mnemonics=%d tatum_mnemonics=%d missing=%d"
        % (nasm_n, tatum_n, len(missing)),
        "",
    ]
    lines.extend(missing)
    return "\n".join(lines) + "\n"


def render_header(missing: list[str], nasm_n: int, tatum_n: int) -> str:
    lines = [
        "/* src/lang_asm_reserved.h — NASM 未实现助记符保留表",
        " *",
        " * 生成物，勿手改。生成器：tools/gen_nasm_unimplemented.py",
        " * 数据源：NASM 3.02 x86/insns.dat 与 tools/insns.dat。",
        " * 已排除 NASM 的 Jcc/SETcc/SETccZU 条件占位模板（NASM 视为普通标识符）。",
        " * nasm_mnemonics=%d tatum_mnemonics=%d missing=%d。"
        % (nasm_n, tatum_n, len(missing)),
        " *",
        " * 全小写、按 strcmp 序排列；查询用大小写不敏感的二分查找",
        " * （见 src/lang_asm_symbol.c 的 nasm_reserved_mnemonic()）。",
        " */",
        "#ifndef TATUM_LANG_ASM_RESERVED_H",
        "#define TATUM_LANG_ASM_RESERVED_H",
        "",
        "#include <stddef.h>",
        "",
        "static const char *const lang_asm_reserved[] = {",
    ]
    for name in missing:
        lines.append('    "%s",' % name)
    lines.extend([
        "};",
        "",
        "#define LANG_ASM_RESERVED_COUNT \\",
        "    (sizeof(lang_asm_reserved) / sizeof(lang_asm_reserved[0]))",
        "",
        "#endif /* TATUM_LANG_ASM_RESERVED_H */",
        "",
    ])
    return "\n".join(lines)


def check_file(path: Path, expected: str) -> bool:
    if not path.is_file():
        print("missing generated file: %s" % path.as_posix(), file=sys.stderr)
        return False
    actual = path.read_text(encoding="utf-8")
    if actual != expected:
        print("generated file out of date: %s" % path.as_posix(),
              file=sys.stderr)
        return False
    return True


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument(
        "--nasm-insns",
        default=os.environ.get("TATUM_NASM_INSNS", str(DEFAULT_NASM_INSNS)),
        help="NASM x86/insns.dat（外部文件）",
    )
    ap.add_argument("--tatum-dat", default=str(TATUM_DAT),
                    help="本仓 tools/insns.dat")
    ap.add_argument("--dat-out", default=str(DAT_OUT))
    ap.add_argument("--header-out", default=str(HEADER_OUT))
    ap.add_argument("--check", action="store_true", help="只比对，不写盘")
    args = ap.parse_args(argv)

    nasm_path = Path(args.nasm_insns)
    if not nasm_path.is_file():
        if args.check:
            print("skip: NASM insns.dat not found: %s" % nasm_path.as_posix())
            return 77
        print("NASM insns.dat not found: %s" % nasm_path.as_posix(),
              file=sys.stderr)
        return 1

    nasm_all = nasm_mnemonics(nasm_path)
    tatum_all = tatum_mnemonics(Path(args.tatum_dat))
    missing = sorted(nasm_all - tatum_all)

    dat_text = render_dat(missing, len(nasm_all), len(tatum_all))
    header_text = render_header(missing, len(nasm_all), len(tatum_all))

    if args.check:
        ok = check_file(Path(args.dat_out), dat_text)
        ok = check_file(Path(args.header_out), header_text) and ok
        if not ok:
            print("run: python tools/gen_nasm_unimplemented.py",
                  file=sys.stderr)
            return 1
        print("gen_nasm_unimplemented: OK (%d missing)" % len(missing))
        return 0

    Path(args.dat_out).write_bytes((dat_text).encode("utf-8"))
    Path(args.header_out).write_bytes((header_text).encode("utf-8"))
    print("generated %s and %s: %d missing"
          % (Path(args.dat_out).as_posix(), Path(args.header_out).as_posix(),
             len(missing)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
