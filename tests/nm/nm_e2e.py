#!/usr/bin/env python
"""tatum-nm ELF64 符号表列印端到端测试（TC-416 / ADR-0262 Phase 1）。

用 tatum -f elf64 现场汇编夹具 tests/nm/fixtures/nm_basic.asm，然后调用
tatum-nm 列印符号表，逐字节比对 GNU nm 兼容的 `address [size] type name`
布局。夹具覆盖 Phase 1 需要验证的全部符号类别：

  exported_func / hidden_helper  —— .text 全局/本地函数（T/t）
  exported_data / local_data     —— .data 全局/本地数据（D/d）
  exported_ro   / ro_const       —— .rodata 全局/本地只读（R/r）
  exported_bss  / bss_buf        —— .bss 全局/本地零段（B/b）
  unresolved                     —— 未定义外部符号（U）

断言五种模式：默认（按名字典序）、-n（按地址升序、未定义殿后）、-g
（仅全局/外部）、-u（仅未定义）、-S（追加大小列，仅已定义符号打印，
未定义符号无大小、行与默认一致）。退出码契约：成功 0；输入文件不存在
或不可读为运行期错误，退出码 1 且 stderr 非空。
"""

import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

SKIP = 77
WIDTH = 16  # ELF64 地址/大小字段宽度

# 名字典序（默认）的完整符号表。字段：地址(十六进制字符串或 None)、类型、名字。
DEFAULT = [
    ("0000000000000008", "b", "bss_buf"),
    ("0000000000000000", "B", "exported_bss"),
    ("0000000000000000", "D", "exported_data"),
    ("0000000000000000", "T", "exported_func"),
    ("0000000000000000", "R", "exported_ro"),
    ("0000000000000001", "t", "hidden_helper"),
    ("0000000000000008", "d", "local_data"),
    ("0000000000000002", "r", "ro_const"),
    (None, "U", "unresolved"),
]


def line(addr, typ, name, size=None):
    addr = addr if addr is not None else " " * WIDTH
    if size is not None:
        return "%s %s %s %s" % (addr, size, typ, name)
    return "%s %s %s" % (addr, typ, name)


def run(cmd):
    return subprocess.run(cmd, capture_output=True, text=True)


def expect(rows, with_size=False):
    out = []
    for addr, typ, name in rows:
        size = ("%0*x" % (WIDTH, 0)) if with_size and addr is not None else None
        out.append(line(addr, typ, name, size))
    return "\n".join(out) + "\n"


def check_nm_link_set(root):
    """TC-420 build-graph assertion: the tatum-nm target must compile the
    ELF reader and the shared image primitives only; it must not pull in the
    linker merge policy or the PE writer."""
    cmake = root / "src" / "CMakeLists.txt"
    if not cmake.is_file():
        print("nm_e2e: cannot find src/CMakeLists.txt for the link-set check")
        return False
    text = cmake.read_text(encoding="utf-8")
    start = text.find("add_executable(tatum-nm")
    if start < 0:
        print("nm_e2e: tatum-nm target not found in src/CMakeLists.txt")
        return False
    end = text.find(")", start)
    block = text[start:end]
    for forbidden in ("link/link_pe.c", "link/link_merge.c"):
        if forbidden in block:
            print("nm_e2e: tatum-nm target still compiles %s" % forbidden)
            return False
    if "link/link_elf.c" not in block:
        print("nm_e2e: tatum-nm target no longer compiles link/link_elf.c")
        return False
    return True


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--nm", required=True)
    args = ap.parse_args()

    if not Path(args.tatum).is_file() or not Path(args.nm).is_file():
        print("nm_e2e: 缺少 tatum 或 tatum-nm，跳过")
        return SKIP

    here = Path(__file__).resolve().parent
    if not check_nm_link_set(here.parents[1]):
        return 1
    asm = here / "fixtures" / "nm_basic.asm"
    if not asm.is_file():
        print("nm_e2e: 找不到夹具")
        return 1

    with tempfile.TemporaryDirectory(prefix="tatum-nm-") as tmp:
        tmp = Path(tmp)
        obj = tmp / "nm_basic.o"
        p = run([args.tatum, "-f", "elf64", "-o", str(obj), str(asm)])
        if p.returncode != 0:
            print("nm_e2e: 汇编失败\n%s\n%s" % (p.stdout, p.stderr))
            return 1

        cases = [
            ("default", [], expect(DEFAULT)),
            ("-n", ["-n"], expect([
                ("0000000000000000", "B", "exported_bss"),
                ("0000000000000000", "D", "exported_data"),
                ("0000000000000000", "T", "exported_func"),
                ("0000000000000000", "R", "exported_ro"),
                ("0000000000000001", "t", "hidden_helper"),
                ("0000000000000002", "r", "ro_const"),
                ("0000000000000008", "b", "bss_buf"),
                ("0000000000000008", "d", "local_data"),
                (None, "U", "unresolved"),
            ])),
            ("-g", ["-g"], expect([
                ("0000000000000000", "B", "exported_bss"),
                ("0000000000000000", "D", "exported_data"),
                ("0000000000000000", "T", "exported_func"),
                ("0000000000000000", "R", "exported_ro"),
                (None, "U", "unresolved"),
            ])),
            ("-u", ["-u"], expect([(None, "U", "unresolved")])),
            ("-S", ["-S"], expect(DEFAULT, with_size=True)),
        ]

        for label, flags, want in cases:
            p = run([args.nm] + flags + [str(obj)])
            if p.returncode != 0:
                print("nm_e2e: %s 退出码 %d（应为 0）\n%s" % (
                    label, p.returncode, p.stderr))
                return 1
            if p.stdout != want:
                print("nm_e2e: %s 输出不符\n--- 期望 ---\n%s--- 实际 ---\n%s"
                      % (label, want, p.stdout))
                return 1

        # 运行期错误：不存在的输入 → 退出码 1，stderr 非空。
        p = run([args.nm, str(tmp / "missing.o")])
        if p.returncode != 1 or not p.stderr.strip():
            print("nm_e2e: 缺失输入应退出码 1 且 stderr 非空，实际退出码 %d"
                  % p.returncode)
            return 1

    print("nm_e2e: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
