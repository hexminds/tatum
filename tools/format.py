#!/usr/bin/env python3

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""C 源码格式化与静态检查的统一入口。

格式化以仓库根的 .clang-format 为唯一依据（style=file），
规范正文见 docs/c-coding-style.md §5 与 §9。

用法：
    python tools/format.py                 # 就地格式化全部受管 C/H 文件
    python tools/format.py --check         # 只检查，不改文件（有差异则退出码 1）
    python tools/format.py --check --staged  # 只检查已暂存的文件（pre-commit 用）
    python tools/format.py --tidy          # 对受管文件跑 clang-tidy（需 compile_commands.json）

受管范围：src/**/*.c、src/**/*.h、include/tatum/**/*.h 中已被 git 跟踪的文件。
排除项见 EXCLUDE——生成物与逐字内嵌的第三方原文不允许被重排。
"""

from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
from pathlib import Path

import env_config  # noqa: F401

ROOT = Path(__file__).resolve().parent.parent

# 生成物：由 tools/ 下的生成器逐字节产出，重排会让生成器 --check 变红。
# nasm_use_pkgs.h：逐字内嵌 NASM 3.02 的 macros/*.mac 原文，格式必须保持原样。
EXCLUDE = {
    "src/diag_codes_table.h",  # tests/gen_diag_codes.py
    "src/lang_cpu_tables.h",  # tools/gen_cpu_tables.py
    "src/lang_cpu_tables.c",  # tools/gen_cpu_tables.py
    "src/lang_insn_tables.h",  # tools/gen_insn_tables.py
    "src/lang_insn_tables.c",  # tools/gen_insn_tables.py
    "src/lang_asm_reserved.h",  # tools/gen_nasm_unimplemented.py
    "src/nasm_use_pkgs.h",  # 逐字内嵌的 NASM 宏包
}

SOURCES = ("src", "include/tatum")


def find_clang_format() -> str | None:
    for name in ("clang-format", "clang-format.exe"):
        found = shutil.which(name)
        if found:
            return found
    return None


def find_clang_tidy() -> str | None:
    for name in ("clang-tidy", "clang-tidy.exe"):
        found = shutil.which(name)
        if found:
            return found
    return None


def tracked_files() -> list[str]:
    """返回受管且已被 git 跟踪的 C/H 文件（相对仓库根，正斜杠）。"""
    try:
        out = subprocess.run(
            ["git", "ls-files", "--", *SOURCES],
            cwd=ROOT,
            capture_output=True,
            text=True,
            check=True,
        ).stdout
    except (OSError, subprocess.CalledProcessError) as exc:
        print(f"format: 无法列出 git 跟踪文件：{exc}", file=sys.stderr)
        return []
    files = []
    for line in out.splitlines():
        line = line.strip()
        if not line or line in EXCLUDE:
            continue
        if line.endswith((".c", ".h")):
            files.append(line)
    return files


def staged_files() -> list[str]:
    """返回已暂存（新增/修改/改名）的受管 C/H 文件。"""
    try:
        out = subprocess.run(
            ["git", "diff", "--cached", "--name-only", "--diff-filter=ACMR", "--", *SOURCES],
            cwd=ROOT,
            capture_output=True,
            text=True,
            check=True,
        ).stdout
    except (OSError, subprocess.CalledProcessError) as exc:
        print(f"format: 无法列出暂存文件：{exc}", file=sys.stderr)
        return []
    files = []
    for line in out.splitlines():
        line = line.strip()
        if not line or line in EXCLUDE:
            continue
        if line.endswith((".c", ".h")):
            files.append(line)
    return files


def check(files: list[str], tool: str) -> int:
    bad = []
    for rel in files:
        res = subprocess.run(
            [tool, "--dry-run", "-Werror", f"--style=file:{ROOT / '.clang-format'}", rel],
            cwd=ROOT,
            capture_output=True,
            text=True,
        )
        if res.returncode != 0:
            bad.append(rel)
    if not bad:
        print(f"✓ clang-format（{len(files)} 个文件）")
        return 0
    print(f"✗ clang-format：{len(bad)} 个文件不符合 .clang-format", file=sys.stderr)
    for rel in bad:
        print(f"  {rel}", file=sys.stderr)
    print("", file=sys.stderr)
    print("修复：python tools/format.py（会自动重排上面这些文件）", file=sys.stderr)
    print("规则：docs/c-coding-style.md §5、§9；不得用 --no-verify 绕过。", file=sys.stderr)
    return 1


def format_in_place(files: list[str], tool: str) -> int:
    changed = []
    for rel in files:
        path = ROOT / rel
        before = path.read_bytes()
        res = subprocess.run(
            [tool, "-i", f"--style=file:{ROOT / '.clang-format'}", rel],
            cwd=ROOT,
            capture_output=True,
            text=True,
        )
        if res.returncode != 0:
            print(f"✗ clang-format 失败：{rel}", file=sys.stderr)
            if res.stderr:
                print(res.stderr.rstrip(), file=sys.stderr)
            return 1
        if path.read_bytes() != before:
            changed.append(rel)
    print(f"clang-format：扫描 {len(files)} 个文件，重排 {len(changed)} 个")
    for rel in changed:
        print(f"  {rel}")
    return 0


def run_tidy(files: list[str], tool: str) -> int:
    build_dir = ROOT / "build"
    compdb = build_dir / "compile_commands.json"
    if not compdb.is_file():
        print(
            "format: 缺少 build/compile_commands.json；先配置一次 "
            "cmake -S . -B build -DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
            file=sys.stderr,
        )
        return 2
    bad = 0
    for rel in files:
        res = subprocess.run(
            [tool, "-p", str(build_dir), "--quiet", rel],
            cwd=ROOT,
            capture_output=True,
            text=True,
        )
        if res.returncode != 0:
            bad += 1
            print(f"✗ clang-tidy：{rel}", file=sys.stderr)
            if res.stdout:
                print(res.stdout.rstrip(), file=sys.stderr)
    if bad:
        print(f"clang-tidy：{bad} 个文件有告警", file=sys.stderr)
        return 1
    print(f"✓ clang-tidy（{len(files)} 个文件）")
    return 0


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description="C 源码格式化与静态检查")
    ap.add_argument("--check", action="store_true", help="只检查，不改文件")
    ap.add_argument("--staged", action="store_true", help="只处理已暂存的文件")
    ap.add_argument("--tidy", action="store_true", help="跑 clang-tidy 而不是 clang-format")
    ap.add_argument("files", nargs="*", help="可选：限定文件（相对仓库根）")
    args = ap.parse_args(argv)

    if args.files:
        files = [f for f in args.files if f not in EXCLUDE and f.endswith((".c", ".h"))]
    elif args.staged:
        files = staged_files()
    else:
        files = tracked_files()

    if not files:
        print("✓ 没有需要处理的文件")
        return 0

    tool = find_clang_tidy() if args.tidy else find_clang_format()
    if not tool:
        name = "clang-tidy" if args.tidy else "clang-format"
        print(f"format: 未找到 {name}；安装 LLVM 后重试", file=sys.stderr)
        return 2

    if args.tidy:
        return run_tidy(files, tool)
    if args.check:
        return check(files, tool)
    return format_in_place(files, tool)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
