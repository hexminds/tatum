#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""从本机 NASM 源码的 macros/*.mac 生成 src/nasm_use_pkgs.h。

只读 NASM 源码，只在 tatum 内写一个头文件；生成物不得手改（INV-02）。
覆盖 NASM 3.02 的六个标准宏包：altreg / smartalign / fp / ifunc / masm / vtern。

用法::

    python tools/gen_nasm_use_pkgs.py \
        [--nasm-macros <nasm>/macros] [--out src/nasm_use_pkgs.h]
"""
import argparse
from pathlib import Path

import env_config  # noqa: F401

PKGS = ["altreg", "smartalign", "fp", "ifunc", "masm", "vtern"]
ROOT = Path(__file__).resolve().parents[1]

ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument(
    "--nasm-macros",
    default=str(Path.home() / "github" / "netwide-assembler" / "nasm" / "macros"),
    help="NASM 源码的 macros 目录")
ap.add_argument("--out", default=str(ROOT / "src" / "nasm_use_pkgs.h"),
                help="输出头文件")
args = ap.parse_args()

NASM = Path(args.nasm_macros)
OUT = Path(args.out)


def cstr(s: str) -> str:
    return s.replace("\\", "\\\\").replace('"', '\\"')


def lines_for(pkg: str):
    raw = (NASM / f"{pkg}.mac").read_text(encoding="utf-8")
    out = [
        f"%define __?USE_{pkg.upper()}?__",
        f"%defalias __USE_{pkg.upper()}__ __?USE{pkg.upper()}?__",
    ]
    physical = raw.splitlines()
    i = 0
    while i < len(physical):
        line = physical[i]
        i += 1
        stripped = line.strip()
        if not stripped or stripped.startswith(";") or stripped.startswith("USE:"):
            continue
        while line.rstrip().endswith("\\") and i < len(physical):
            line = line.rstrip()[:-1] + physical[i].lstrip()
            i += 1
        out.append(line.rstrip())
    return out


parts = [
    "/* NASM standard macro package sources, embedded for %use.",
    " *",
    " * Copied verbatim (comments and USE: markers removed) from NASM 3.02",
    " * macros/*.mac; the two leading __?USE...?__ lines reproduce macros.pl.",
    " *",
    " * SPDX-License-Identifier: BSD-2-Clause",
    " * Copyright 1996-2025 The NASM Authors - All Rights Reserved",
    " * Redistribution and use in source and binary forms, with or without",
    " * modification, are permitted provided that the above copyright notice,",
    " * this list of conditions and the following disclaimer are retained.",
    " * THIS SOFTWARE IS PROVIDED AS IS, WITHOUT WARRANTY OF ANY KIND.",
    " */",
    "#ifndef TATUM_NASM_USE_PKGS_H",
    "#define TATUM_NASM_USE_PKGS_H",
    "",
]
for pkg in PKGS:
    name = f"TATUM_USEMAC_{pkg.upper()}"
    parts.append(f"static const char *const {name}[] = {{")
    for line in lines_for(pkg):
        parts.append(f'    "{cstr(line)}",')
    parts.extend(["    NULL", "};", ""])
parts.extend(["#endif /* TATUM_NASM_USE_PKGS_H */", ""])
OUT.write_bytes(("\n".join(parts)).encode("utf-8"))
print(f"wrote {OUT} ({OUT.stat().st_size} bytes)")
