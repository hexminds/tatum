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
import struct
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


def coff_fixture(machine):
    """Construct standard COFF records without using the assembler or linker."""
    sections = [
        (b".text", 0x60000020), (b".data", 0xC0000040),
        (b".bss", 0xC0000080), (b".rdata", 0x40000040),
    ]
    strings = bytearray(b"\0\0\0\0")
    records = bytearray()

    def symbol(name, value, section, storage, aux=0):
        name = name.encode("ascii")
        if len(name) > 8:
            raw = struct.pack("<II", 0, len(strings))
            strings.extend(name + b"\0")
        else:
            raw = name.ljust(8, b"\0")
        records.extend(struct.pack("<8sIhHBB", raw, value, section, 0, storage, aux))
        records.extend(bytes(18 * aux))

    symbol(".text", 0, 1, 3, 1)  # Section record and auxiliary record.
    symbol("code", 2, 1, 2)
    symbol("local_fn", 1, 1, 3)
    symbol("data", 3, 2, 2)
    symbol("zero", 4, 3, 2)
    symbol("long_readonly_name", 5, 4, 2)
    symbol("absolute", 9, -1, 2)
    symbol("common", 16, 0, 2)
    symbol("missing", 0, 0, 2)
    symbol("weak_ref", 0, 0, 105, 1)
    struct.pack_into("<I", strings, 0, len(strings))
    symoff = 20 + 40 * len(sections)
    header = struct.pack("<HHIIIHH", machine, len(sections), 0, symoff,
                         len(records) // 18, 0, 0)
    sec = b"".join(struct.pack("<8sIIIIIIHHI", name, 0, 0, 0, 0, 0, 0, 0, 0, flags)
                   for name, flags in sections)
    return header + sec + records + strings


def check_coff(nm, tmp):
    rows = [
        (9, "A", "absolute"), (2, "T", "code"), (16, "C", "common"),
        (3, "D", "data"), (1, "t", "local_fn"), (5, "R", "long_readonly_name"),
        (None, "U", "missing"), (None, "w", "weak_ref"), (4, "B", "zero"),
    ]
    for machine, width in ((0x14C, 8), (0x8664, 16)):
        path = tmp / ("coff_%x.obj" % machine)
        data = coff_fixture(machine)
        path.write_bytes(data)
        for flags in ([], ["-S"], ["-g"], ["-u"], ["-n"], ["-Sun"]):
            selected = [r for r in rows if not ("-g" in flags and r[2] == "local_fn")
                        and not (any("u" in f[1:] for f in flags) and r[0] is not None)]
            if any("n" in f[1:] for f in flags):
                selected.sort(key=lambda r: (r[0] is None, r[0] or 0, r[2]))
            expected = ""
            for addr, typ, name in selected:
                field = " " * width if addr is None else f"{addr:0{width}x}"
                if any("S" in f[1:] for f in flags) and addr is not None:
                    field += " " + "0" * width
                expected += f"{field} {typ} {name}\n"
            p = run([nm] + flags + [str(path)])
            if p.returncode or p.stderr or p.stdout != expected:
                print("nm_e2e: COFF %x %s mismatch (rc=%d)\n%s\n%s" %
                      (machine, flags, p.returncode, p.stdout, p.stderr))
                return False
        symoff = struct.unpack_from("<I", data, 8)[0]
        bad_name = bytearray(data)
        struct.pack_into("<II", bad_name, symoff, 0, 0xFFFFFFFF)
        bad_aux = bytearray(data)
        bad_aux[symoff + 17] = 255
        bad_section = bytearray(data)
        struct.pack_into("<h", bad_section, symoff + 12, 100)
        for bad in (data[:25], data[:-1], data[:12] + b"\xff\xff\xff\xff" + data[16:],
                    bad_name, bad_aux, bad_section):
            broken = tmp / "bad.obj"
            broken.write_bytes(bad)
            p = run([nm, str(broken), str(path)])
            if p.returncode != 1 or not p.stderr or not p.stdout:
                print("nm_e2e: malformed COFF must fail and continue")
                return False
    return True


def archive_record(name, data):
    """Build a GNU ar member with deterministic metadata."""
    header = f"{name:<16}{0:<12}{0:<6}{0:<6}{0:<8}{len(data):<10}`\n"
    assert len(header) == 60
    return header.encode("ascii") + data + (b"\n" if len(data) & 1 else b"")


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
        if not check_coff(args.nm, tmp):
            return 1
        obj = tmp / "nm_basic.o"
        p = run([args.tatum, "-f", "elf64", "-o", str(obj), str(asm)])
        if p.returncode != 0:
            print("nm_e2e: 汇编失败\n%s\n%s" % (p.stdout, p.stderr))
            return 1

        for fmt, bits, width in (("win32", 32, 8), ("win64", 64, 16)):
            source = tmp / (fmt + ".asm")
            source.write_text(asm.read_text(encoding="utf-8").replace("bits 64", f"bits {bits}"),
                              encoding="utf-8")
            coff = tmp / (fmt + ".obj")
            p = run([args.tatum, "-f", fmt, "-o", str(coff), str(source)])
            if p.returncode:
                print("nm_e2e: COFF assembly failed\n%s" % p.stderr)
                return 1
            want = ""
            for addr, typ, name in DEFAULT:
                field = " " * width if addr is None else f"{int(addr, 16):0{width}x}"
                want += f"{field} {typ} {name}\n"
            p = run([args.nm, str(coff)])
            if p.returncode or p.stderr or p.stdout != want:
                print("nm_e2e: %s object listing mismatch\n%s\n%s" % (fmt, p.stdout, p.stderr))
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

        # Archive order, long names, independent filters and duplicate symbols.
        archive = tmp / "symbols.a"
        long_name = "a_very_long_member_name.o"
        archive.write_bytes(
            b"!<arch>\n"
            + archive_record("//", (long_name + "/\n").encode("ascii"))
            + archive_record("first.o/", obj.read_bytes())
            + archive_record("/0", obj.read_bytes())
        )
        for flags, rows in (([], expect(DEFAULT)), (["-u"], expect([(None, "U", "unresolved")]))):
            p = run([args.nm] + flags + [str(archive)])
            want = "first.o:\n" + rows + long_name + ":\n" + rows
            if p.returncode or p.stdout != want or p.stderr:
                print("nm_e2e: archive listing mismatch\n%s\n%s" % (p.stdout, p.stderr))
                return 1
        p = run([args.nm, str(archive), str(obj)])
        want = f"{archive}:first.o:\n" + expect(DEFAULT) + f"{archive}:{long_name}:\n" + expect(DEFAULT)
        if p.returncode or p.stdout != want + expect(DEFAULT):
            print("nm_e2e: multiple input archive headers mismatch\n%s" % p.stderr)
            return 1
        empty = tmp / "empty.a"
        empty.write_bytes(b"!<arch>\n")
        p = run([args.nm, str(empty)])
        if p.returncode or p.stdout or p.stderr:
            print("nm_e2e: empty archive must produce no output")
            return 1
        bad_member = tmp / "bad-member.a"
        bad_member.write_bytes(b"!<arch>\n" + archive_record("bad.o/", b"invalid"))
        p = run([args.nm, str(bad_member), str(obj)])
        if p.returncode != 1 or not p.stderr or p.stdout != expect(DEFAULT):
            print("nm_e2e: unsupported member must fail and continue with next input")
            return 1
        broken = tmp / "broken.a"
        broken.write_bytes(b"!<arch>\ntruncated")
        p = run([args.nm, str(broken)])
        if p.returncode != 1 or not p.stderr:
            print("nm_e2e: malformed archive must fail")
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
