#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""tatum-ar 端到端测试（TC-321 / ADR-0226，TC-322 / ADR-0227）。

用 tatum -f omf 汇编 16/32 位夹具，tatum-ar r 打包后由 tatum-link -l
链接；归档产物与直接传多个 .obj 的链接结果逐字节比较。另核对归档结构
（全局头、两个链接成员、成员偏移、符号名）、t 的成员清单、x 的还原
字节、长名表与可复现性，以及 AR001/002/004/005/006/008 负例。

增量段（ADR-0227）：分批 r 合并、同名成员原位替换、d 删除、删空归档与
失败不改写归档；负例补 AR003/AR004（合并读旧归档）。
"""

import argparse
import struct
import subprocess
import sys
import tempfile
from pathlib import Path


def run(cmd, cwd=None):
    return subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)


def assemble(tatum, src, out):
    p = run([tatum, "-f", "omf", "-o", str(out), str(src)])
    assert p.returncode == 0, "汇编失败：\n%s\n%s" % (p.stdout, p.stderr)


def link(lk, objs, out, entry="start", libs=(), libdirs=()):
    cmd = [lk, "-o", str(out)]
    if entry:
        cmd += ["-e", entry]
    for d in libdirs:
        cmd += ["-L", str(d)]
    for lib in libs:
        cmd += ["-l", str(lib)]
    cmd += [str(o) for o in objs]
    return run(cmd)


def ar(ar_tool, args, cwd=None):
    return run([ar_tool] + [str(a) for a in args], cwd=cwd)


def _name(field):
    return field.rstrip(b" ").decode("ascii")


def parse_archive(data):
    """返回 (链接成员体列表, [(成员名, 数据, 成员头偏移)])。"""
    assert data[:8] == b"!<arch>\n", "缺少归档全局头"
    pos = 8
    specials = []
    raw = []
    longdata = b""
    while pos < len(data):
        assert pos + 60 <= len(data), "成员头越过文件尾"
        h = data[pos:pos + 60]
        assert h[58:60] == b"`\n", "成员头结束符不符"
        name = _name(h[:16])
        size = int(h[48:58].decode("ascii").strip())
        assert pos + 60 + size <= len(data), "成员数据越过文件尾"
        body = data[pos + 60:pos + 60 + size]
        if name == "/":
            specials.append(body)
        elif name == "//":
            longdata = body
        else:
            raw.append((name, body, pos))
        pos += 60 + size + (size & 1)
    assert pos == len(data), "归档尾部有多余字节"

    members = []
    for name, body, off in raw:
        if name.startswith("/") and name[1:].isdigit():
            noff = int(name[1:])
            assert noff < len(longdata), "长名偏移越界"
            end_nul = longdata.find(b"\0", noff)
            end_gnu = longdata.find(b"/\n", noff)
            cands = [e for e in (end_nul, end_gnu) if e >= 0]
            assert cands, "长名缺少结束符"
            name = longdata[noff:min(cands)].decode("ascii")
        elif name.endswith("/"):
            name = name[:-1]
        members.append((name, body, off))
    return specials, members


def parse_first_linker(body):
    assert len(body) >= 4, "第一链接成员截断"
    count = struct.unpack_from(">I", body, 0)[0]
    offs = list(struct.unpack_from(">%dI" % count, body, 4))
    names = body[4 + 4 * count:].split(b"\0")
    assert names and names[-1] == b"", "符号名串缺少结束符"
    return count, offs, [n.decode("ascii") for n in names[:-1]]


def parse_second_linker(body):
    assert len(body) >= 4, "第二链接成员截断"
    nmemb = struct.unpack_from("<I", body, 0)[0]
    offs = list(struct.unpack_from("<%dI" % nmemb, body, 4))
    pos = 4 + 4 * nmemb
    nsym = struct.unpack_from("<I", body, pos)[0]
    pos += 4
    idx = list(struct.unpack_from("<%dH" % nsym, body, pos))
    pos += 2 * nsym
    names = body[pos:].split(b"\0")
    assert names and names[-1] == b"", "符号名串缺少结束符"
    return nmemb, offs, nsym, idx, [n.decode("ascii") for n in names[:-1]]


def special_offsets(data):
    """返回 [(名字, 数据偏移, 长度)]，仅限 '/' 与 '//' 链接成员。"""
    out = []
    pos = 8
    while pos < len(data):
        h = data[pos:pos + 60]
        assert h[58:60] == b"`\n", "成员头结束符不符"
        name = _name(h[:16])
        size = int(h[48:58].decode("ascii").strip())
        if name in ("/", "//"):
            out.append((name, pos + 60, size))
        pos += 60 + size + (size & 1)
    return out


def build_simple_archive(members):
    """手拼 Microsoft Library：两个空链接成员 + 普通成员（成员体任意）。"""
    out = bytearray(b"!<arch>\n")

    def add(name, body):
        hdr = (name.ljust(16) + "0".ljust(12) + "0".ljust(6) + "0".ljust(6) +
               "0".ljust(8) + str(len(body)).ljust(10) + "`\n")
        out.extend(hdr.encode("ascii"))
        out.extend(body)
        if len(body) & 1:
            out.extend(b"\n")

    add("/", b"\0\0\0\0")
    add("/", b"\0\0\0\0")
    for name, body in members:
        add(name, body)
    return bytes(out)


def parse_bsd_archive(data):
    """解析规范 Darwin/BSD 归档，返回 (index, [(name, data, hdr_off)])。"""
    assert data[:8] == b"!<arch>\n", "缺少归档全局头"
    pos = 8
    index = None
    members = []
    while pos < len(data):
        assert pos % 8 == 0, "成员头偏移未按 8 字节对齐：%d" % pos
        assert pos + 60 <= len(data), "成员头越过文件尾"
        h = data[pos:pos + 60]
        assert h[58:60] == b"`\n", "成员头结束符不符"
        for a, b, what in ((16, 28, "time"), (28, 34, "uid"), (34, 40, "gid"),
                           (40, 48, "mode")):
            assert h[a:b].decode("ascii").strip() == "0", "%s 字段应为 0" % what
        name = _name(h[:16])
        size = int(h[48:58].decode("ascii").strip())
        body = data[pos + 60:pos + 60 + size]
        assert len(body) == size, "成员数据越过文件尾"
        if name.startswith("#1/"):
            nlen = int(name[3:])
            assert nlen <= size, "#1/ 名称长度越界"
            raw_name = body[:nlen].split(b"\0", 1)[0]
            real = raw_name.decode("ascii")
            body = body[nlen:]
        else:
            real = name
        if real == "__.SYMDEF SORTED":
            assert pos == 8, "符号索引必须是第一个成员"
            rl_size = struct.unpack_from("<I", body, 0)[0]
            assert rl_size % 8 == 0 and 4 + rl_size <= len(body)
            entries = []
            for k in range(0, rl_size, 8):
                strx, off = struct.unpack_from("<II", body, 4 + k)
                entries.append((strx, off))
            spos = 4 + rl_size
            st_size = struct.unpack_from("<I", body, spos)[0]
            st = body[spos + 4:spos + 4 + st_size]
            assert len(st) == st_size, "符号字符串表截断"
            names = []
            for strx, off in entries:
                assert strx < len(st), "strx 越界"
                names.append(st[strx:st.index(b"\0", strx)].decode("ascii"))
            index = {"entries": entries, "names": names, "strtab": st}
        else:
            members.append((real, body, pos))
        end = pos + 60 + size
        pad = (8 - (end % 8)) % 8
        assert data[end:end + pad] == b"\n" * pad, "成员填充应为换行"
        pos = end + pad
    assert pos == len(data), "归档尾部有多余字节"
    return index, members


def expect_error(p, code, rc=1):
    assert p.returncode == rc, "期望退出码 %d，实际 %d：\n%s\n%s" % (
        rc, p.returncode, p.stdout, p.stderr)
    assert code in p.stderr, "期望诊断 %s，实际：\n%s" % (code, p.stderr)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--link", required=True)
    ap.add_argument("--ar", required=True)
    args = ap.parse_args()

    for p in (args.tatum, args.link, args.ar):
        if not Path(p).is_file():
            print("ar_e2e: 缺少 tatum / tatum-link / tatum-ar")
            return 1

    here = Path(__file__).resolve().parent / "fixtures"
    app_asm = here / "omf16_app.asm"
    lib_asm = here / "omf16_lib.asm"
    app32_asm = here / "omf32_app.asm"
    lib32_asm = here / "omf32_lib.asm"
    for p in (app_asm, lib_asm, app32_asm, lib32_asm):
        if not p.is_file():
            print("ar_e2e: 找不到夹具 %s" % p)
            return 1

    try:
        with tempfile.TemporaryDirectory(prefix="tatum-ar-") as tmp:
            tmp = Path(tmp)
            app_obj = tmp / "app.obj"
            lib_obj = tmp / "lib.obj"
            assemble(args.tatum, app_asm, app_obj)
            assemble(args.tatum, lib_asm, lib_obj)

            lib = tmp / "omf16.lib"
            p = ar(args.ar, ["r", lib, app_obj, lib_obj])
            assert p.returncode == 0, "归档失败：\n%s\n%s" % (p.stdout, p.stderr)
            data = lib.read_bytes()
            specials, members = parse_archive(data)
            assert len(specials) == 2, "应有两个链接成员"
            assert [m[0] for m in members] == ["app.obj", "lib.obj"], \
                "成员顺序应与命令行一致"

            count, offs, syms = parse_first_linker(specials[0])
            assert count == 3, "符号数应为 3（start/other/msg）"
            assert syms == ["start", "other", "msg"], "符号名或顺序不符：%r" % syms
            assert offs == [members[0][2], members[1][2], members[1][2]], \
                "第一链接成员的偏移应指向各自成员头起点"

            nmemb, nmoffs, nsym, idx, nsyms = parse_second_linker(specials[1])
            assert nmemb == 2, "第二链接成员应记录 2 个成员"
            assert nmoffs == [members[0][2], members[1][2]], "成员偏移不符"
            assert nsym == 3 and nsyms == syms, "第二链接成员的符号不符"
            assert idx == [1, 2, 2], "符号到成员的序号不符：%r" % idx

            # 可复现：同一批输入再打包逐字节相同。
            lib2 = tmp / "omf16_again.lib"
            p = ar(args.ar, ["r", lib2, app_obj, lib_obj])
            assert p.returncode == 0, "二次归档失败"
            assert lib2.read_bytes() == data, "两次归档应逐字节相同"

            # t：每行一个成员，不含链接成员与长名表。
            p = ar(args.ar, ["t", lib])
            assert p.returncode == 0, "t 失败：\n%s" % p.stderr
            assert p.stdout.splitlines() == ["app.obj", "lib.obj"], \
                "t 输出不符：%r" % p.stdout
            assert p.stdout == "app.obj\nlib.obj\n"

            # x：还原字节与源对象相同；指定成员只提取该成员。
            exdir = tmp / "extract"
            exdir.mkdir()
            p = ar(args.ar, ["x", lib], cwd=exdir)
            assert p.returncode == 0, "x 失败：\n%s" % p.stderr
            assert (exdir / "app.obj").read_bytes() == app_obj.read_bytes()
            assert (exdir / "lib.obj").read_bytes() == lib_obj.read_bytes()

            one = tmp / "one"
            one.mkdir()
            p = ar(args.ar, ["x", lib, "lib.obj"], cwd=one)
            assert p.returncode == 0, "x 指定成员失败：\n%s" % p.stderr
            assert (one / "lib.obj").is_file() and not (one / "app.obj").exists()
            assert (one / "lib.obj").read_bytes() == lib_obj.read_bytes()

            # 链接：直接用 .obj 与经 -l 拉取归档成员必须逐字节相同。
            direct = tmp / "direct.exe"
            p = link(args.link, [app_obj, lib_obj], direct)
            assert p.returncode == 0, "直接链接失败：\n%s\n%s" % (
                p.stdout, p.stderr)
            via_lib = tmp / "via_lib.exe"
            p = link(args.link, [app_obj], via_lib, libs=[lib])
            assert p.returncode == 0, "经归档链接失败：\n%s\n%s" % (
                p.stdout, p.stderr)
            assert direct.read_bytes() == via_lib.read_bytes(), \
                "归档链接结果应与直接链接逐字节相同"

            # 长成员名：>15 字节走 // 长名表，t/x 与应用链接都能还原。
            long_obj = tmp / "long_member_name.obj"
            long_obj.write_bytes(lib_obj.read_bytes())
            long_lib = tmp / "long.lib"
            p = ar(args.ar, ["r", long_lib, app_obj, long_obj])
            assert p.returncode == 0, "长名归档失败：\n%s" % p.stderr
            lspecials, lmembers = parse_archive(long_lib.read_bytes())
            assert [m[0] for m in lmembers] == ["app.obj", "long_member_name.obj"]
            p = ar(args.ar, ["t", long_lib])
            assert p.stdout.splitlines() == ["app.obj", "long_member_name.obj"]
            ldir = tmp / "longx"
            ldir.mkdir()
            p = ar(args.ar, ["x", long_lib], cwd=ldir)
            assert p.returncode == 0, "长名提取失败：\n%s" % p.stderr
            assert (ldir / "long_member_name.obj").read_bytes() == \
                lib_obj.read_bytes()

            # 16/32 位成员可放在同一归档；容器不做位宽约束。
            app32_obj = tmp / "app32.obj"
            lib32_obj = tmp / "lib32.obj"
            assemble(args.tatum, app32_asm, app32_obj)
            assemble(args.tatum, lib32_asm, lib32_obj)
            mixed = tmp / "mixed.lib"
            p = ar(args.ar, ["r", mixed, app_obj, lib32_obj])
            assert p.returncode == 0, "混位宽归档失败：\n%s" % p.stderr
            p = ar(args.ar, ["t", mixed])
            assert p.stdout.splitlines() == ["app.obj", "lib32.obj"]

            # 32 位归档 → PE32：与直接链接逐字节相同。
            app32 = tmp / "app32.asm"
            app32.write_text(
                "bits 32\n\nsection .text\nglobal start\nextern other\n\n"
                "start:\n    call other\n    ret\n")
            app32_obj2 = tmp / "use32_app.obj"
            assemble(args.tatum, app32, app32_obj2)
            lib32 = tmp / "omf32.lib"
            p = ar(args.ar, ["r", lib32, lib32_obj])
            assert p.returncode == 0, "32 位归档失败：\n%s" % p.stderr
            direct32 = tmp / "direct32.exe"
            p = link(args.link, [app32_obj2, lib32_obj], direct32)
            assert p.returncode == 0, "32 位直接链接失败：\n%s\n%s" % (
                p.stdout, p.stderr)
            via32 = tmp / "via32.exe"
            p = link(args.link, [app32_obj2], via32, libs=[lib32])
            assert p.returncode == 0, "32 位归档链接失败：\n%s\n%s" % (
                p.stdout, p.stderr)
            assert via32.read_bytes() == direct32.read_bytes(), \
                "32 位归档链接结果应与直接链接逐字节相同"
            pe = via32.read_bytes()
            assert pe[:2] == b"MZ", "32 位输出应为 PE32"
            lfanew = struct.unpack_from("<I", pe, 0x3C)[0]
            assert struct.unpack_from("<H", pe, lfanew + 4)[0] == 0x14C, \
                "PE32 机器类型应为 i386"

            # 增量（ADR-0227）：r 合并既有归档、同名成员原位替换、d 删除。
            inc_main_asm = tmp / "inc_main.asm"
            inc_main_asm.write_text(
                "bits 16\n\nsection .text\nglobal start\nextern extra\n\n"
                "start:\n    call extra\n    ret\n")
            inc_extra_asm = tmp / "inc_extra.asm"
            inc_extra_asm.write_text(
                "bits 16\n\nsection .text\nglobal extra\n\n"
                "extra:\n    mov ax, 0x1234\n    ret\n")
            inc_main_obj = tmp / "inc_main.obj"
            inc_extra_obj = tmp / "inc_extra.obj"
            assemble(args.tatum, inc_main_asm, inc_main_obj)
            assemble(args.tatum, inc_extra_asm, inc_extra_obj)

            inc_lib = tmp / "inc.lib"
            p = ar(args.ar, ["r", inc_lib, inc_main_obj])
            assert p.returncode == 0, "首次归档失败：\n%s" % p.stderr
            p = ar(args.ar, ["r", inc_lib, inc_extra_obj])
            assert p.returncode == 0, "合并归档失败：\n%s" % p.stderr
            _, inc_members = parse_archive(inc_lib.read_bytes())
            assert [m[0] for m in inc_members] == \
                ["inc_main.obj", "inc_extra.obj"], "合并后的成员顺序不符"

            direct_inc = tmp / "inc_direct.exe"
            p = link(args.link, [inc_main_obj, inc_extra_obj], direct_inc)
            assert p.returncode == 0, "增量直接链接失败：\n%s" % p.stderr
            via_inc = tmp / "inc_via.exe"
            p = link(args.link, [inc_main_obj], via_inc, libs=[inc_lib])
            assert p.returncode == 0, "合并归档链接失败：\n%s" % p.stderr
            assert via_inc.read_bytes() == direct_inc.read_bytes(), \
                "合并归档的链接结果应与直接链接逐字节相同"

            # 同名替换：v2/inc_extra.obj 内容不同，成员位置不变、数据更新。
            v2 = tmp / "v2"
            v2.mkdir()
            inc_extra2_asm = v2 / "inc_extra.asm"
            inc_extra2_asm.write_text(
                "bits 16\n\nsection .text\nglobal extra\n\n"
                "extra:\n    mov ax, 0x5678\n    ret\n")
            inc_extra2_obj = v2 / "inc_extra.obj"
            assemble(args.tatum, inc_extra2_asm, inc_extra2_obj)
            p = ar(args.ar, ["r", inc_lib, inc_extra2_obj])
            assert p.returncode == 0, "替换成员失败：\n%s" % p.stderr
            _, inc_members = parse_archive(inc_lib.read_bytes())
            assert [m[0] for m in inc_members] == \
                ["inc_main.obj", "inc_extra.obj"], "替换应保持成员位置"
            assert inc_members[1][1] == inc_extra2_obj.read_bytes(), \
                "替换后成员数据应为新文件"
            direct2 = tmp / "inc_direct2.exe"
            p = link(args.link, [inc_main_obj, inc_extra2_obj], direct2)
            assert p.returncode == 0, "替换后直接链接失败：\n%s" % p.stderr
            via2 = tmp / "inc_via2.exe"
            p = link(args.link, [inc_main_obj], via2, libs=[inc_lib])
            assert p.returncode == 0, "替换后归档链接失败：\n%s" % p.stderr
            assert via2.read_bytes() == direct2.read_bytes(), \
                "替换后归档的链接结果应与直接链接逐字节相同"
            assert via2.read_bytes() != direct_inc.read_bytes(), \
                "替换应改变链接结果"

            # 可复现：同一批成员再合并一次，字节不变。
            before = inc_lib.read_bytes()
            p = ar(args.ar, ["r", inc_lib, inc_main_obj, inc_extra2_obj])
            assert p.returncode == 0, "重复合并失败：\n%s" % p.stderr
            assert inc_lib.read_bytes() == before, "重复合并应逐字节相同"

            # d 删除：成员清单更新，缺 extra 时链接报 LK005。
            p = ar(args.ar, ["d", inc_lib, "inc_extra.obj"])
            assert p.returncode == 0, "删除成员失败：\n%s" % p.stderr
            p = ar(args.ar, ["t", inc_lib])
            assert p.stdout == "inc_main.obj\n", "删除后成员清单不符：%r" % p.stdout
            p = link(args.link, [inc_main_obj], tmp / "missing.exe",
                     libs=[inc_lib])
            assert p.returncode != 0, "缺少 extra 时链接应失败"
            assert "LK005" in p.stderr, "缺少 extra 应报 LK005：\n%s" % p.stderr

            # 删除不存在的成员：报 AR008 且不改写归档。
            before = inc_lib.read_bytes()
            expect_error(ar(args.ar, ["d", inc_lib, "nosuch.obj"]), "AR008")
            assert inc_lib.read_bytes() == before, "删除失败不应改写归档"

            # 删空：只剩两个链接成员（140 字节），t 无输出，可再次合并。
            p = ar(args.ar, ["d", inc_lib, "inc_main.obj"])
            assert p.returncode == 0, "删空失败：\n%s" % p.stderr
            p = ar(args.ar, ["t", inc_lib])
            assert p.stdout == "", "空归档的 t 应无输出：%r" % p.stdout
            empty_specials, empty_members = parse_archive(inc_lib.read_bytes())
            assert len(empty_specials) == 2 and empty_members == [], \
                "空归档应只有两个链接成员"
            assert len(inc_lib.read_bytes()) == 140, "空归档应为 140 字节"

            p = ar(args.ar, ["r", inc_lib, inc_main_obj, inc_extra_obj])
            assert p.returncode == 0, "空归档再合并失败：\n%s" % p.stderr
            p = ar(args.ar, ["t", inc_lib])
            assert p.stdout.splitlines() == ["inc_main.obj", "inc_extra.obj"]
            via3 = tmp / "inc_via3.exe"
            p = link(args.link, [inc_main_obj], via3, libs=[inc_lib])
            assert p.returncode == 0, "再合并后链接失败：\n%s" % p.stderr
            assert via3.read_bytes() == direct_inc.read_bytes(), \
                "再合并后链接结果应与直接链接逐字节相同"

            # 合并导致的跨成员重复符号：AR006。
            sym_a_asm = tmp / "sym_a.asm"
            sym_a_asm.write_text(
                "bits 16\n\nsection .text\nglobal shared\n\nshared:\n    ret\n")
            sym_b_asm = tmp / "sym_b.asm"
            sym_b_asm.write_text(
                "bits 16\n\nsection .text\nglobal shared\n\nshared:\n    ret\n")
            sym_a_obj = tmp / "sym_a.obj"
            sym_b_obj = tmp / "sym_b.obj"
            assemble(args.tatum, sym_a_asm, sym_a_obj)
            assemble(args.tatum, sym_b_asm, sym_b_obj)
            sym_lib = tmp / "sym.lib"
            p = ar(args.ar, ["r", sym_lib, sym_a_obj])
            assert p.returncode == 0, "符号归档失败：\n%s" % p.stderr
            expect_error(ar(args.ar, ["r", sym_lib, sym_b_obj]), "AR006")

            # ELF64 静态归档（ADR-0248）：tatum -f elf64 → tatum-ar r →
            # tatum-link -L -l，拉取结果与直接链接逐字节相同。
            e_main_asm = tmp / "e_main.asm"
            e_main_asm.write_text(
                "bits 64\nglobal _start\nextern fa\nsection .text\n"
                "_start:\n    call fa\n    ret\n", encoding="utf-8")
            e_liba_asm = tmp / "e_liba.asm"
            e_liba_asm.write_text(
                "bits 64\nglobal fa\nsection .text\n"
                "fa:\n    mov eax, 42\n    ret\n", encoding="utf-8")
            e_libb_asm = tmp / "e_libb.asm"
            e_libb_asm.write_text(
                "bits 64\nglobal fb\nsection .text\n"
                "fb:\n    mov eax, 7\n    ret\n", encoding="utf-8")
            e_main_obj = tmp / "e_main.o"
            e_liba_obj = tmp / "e_liba.o"
            e_libb_obj = tmp / "e_libb.o"
            for src, obj in ((e_main_asm, e_main_obj), (e_liba_asm, e_liba_obj),
                             (e_libb_asm, e_libb_obj)):
                p = run([args.tatum, "-f", "elf64", "-o", str(obj), str(src)])
                assert p.returncode == 0, "ELF64 汇编失败：\n%s\n%s" % (p.stdout, p.stderr)

            elf_lib = tmp / "libuser.a"
            p = ar(args.ar, ["r", elf_lib, e_liba_obj, e_libb_obj])
            assert p.returncode == 0, "ELF 归档失败：\n%s\n%s" % (p.stdout, p.stderr)
            edata = elf_lib.read_bytes()
            especials, emembers = parse_archive(edata)
            assert len(especials) == 1, "GNU 归档应只有一个 '/' 符号索引成员"
            assert [m[0] for m in emembers] == ["e_liba.o", "e_libb.o"], \
                "ELF 成员名不符：%r" % [m[0] for m in emembers]
            ecount, eoffs, esyms = parse_first_linker(especials[0])
            assert ecount == 2 and esyms == ["fa", "fb"], (ecount, esyms)
            assert eoffs == [emembers[0][2], emembers[1][2]], eoffs
            assert edata.find(b"e_liba.o/") >= 0, "成员名字段应以 '/' 结束"
            p = ar(args.ar, ["r", tmp / "libuser_again.a", e_liba_obj, e_libb_obj])
            assert p.returncode == 0
            assert (tmp / "libuser_again.a").read_bytes() == edata, \
                "两次 ELF 归档应逐字节相同"
            p = ar(args.ar, ["t", elf_lib])
            assert p.stdout == "e_liba.o\ne_libb.o\n", repr(p.stdout)
            edir = tmp / "elfx"
            edir.mkdir()
            p = ar(args.ar, ["x", elf_lib], cwd=edir)
            assert p.returncode == 0, p.stderr
            assert (edir / "e_liba.o").read_bytes() == e_liba_obj.read_bytes()

            e_direct = tmp / "e_direct.elf"
            p = run([args.link, "-o", str(e_direct), "-e", "_start",
                     str(e_main_obj), str(e_liba_obj)])
            assert p.returncode == 0, "ELF 直接链接失败：\n%s\n%s" % (p.stdout, p.stderr)
            e_via = tmp / "e_via.elf"
            p = run([args.link, "-o", str(e_via), "-e", "_start", "-L", str(tmp),
                     "-l", "user", str(e_main_obj)])
            assert p.returncode == 0, "ELF 归档链接失败：\n%s\n%s" % (p.stdout, p.stderr)
            assert e_via.read_bytes() == e_direct.read_bytes(), \
                "ELF 归档按需拉取结果应与直接链接逐字节相同（未引用成员不得拉取）"

            # 删除成员后重新链接：缺 fa 时靠 lib 内 e_liba.o 仍可解析；
            # 删掉 e_liba.o 后报 LK005。
            p = ar(args.ar, ["d", elf_lib, "e_libb.o"])
            assert p.returncode == 0, p.stderr
            p = ar(args.ar, ["t", elf_lib])
            assert p.stdout == "e_liba.o\n", repr(p.stdout)
            e_via2 = tmp / "e_via2.elf"
            p = run([args.link, "-o", str(e_via2), "-e", "_start", "-L", str(tmp),
                     "-l", "user", str(e_main_obj)])
            assert p.returncode == 0 and e_via2.read_bytes() == e_via.read_bytes()
            p = ar(args.ar, ["d", elf_lib, "e_liba.o"])
            assert p.returncode == 0, p.stderr
            p = run([args.link, "-o", str(tmp / "e_missing.elf"), "-e", "_start",
                     "-L", str(tmp), "-l", "user", str(e_main_obj)])
            assert p.returncode != 0 and "LK005" in p.stderr, p.stderr

            # 成员体损坏（非 ELF）：被引用时拉取报 LK030。
            bad_ar = bytearray(edata)
            _, bmembers = parse_archive(edata)
            boff = bmembers[0][2]
            blen = len(bmembers[0][1])
            bad_ar[boff + 60:boff + 60 + blen] = b"\xAA" * blen
            baddir = tmp / "baddir"
            baddir.mkdir()
            (baddir / "libbad.a").write_bytes(bytes(bad_ar))
            p = run([args.link, "-o", str(tmp / "e_bad.elf"), "-e", "_start",
                     "-L", str(baddir), "-l", "bad", str(e_main_obj)])
            assert p.returncode != 0 and "LK030" in p.stderr, p.stderr

            # ELF 与 OMF 混放报 AR008 且不改写原归档。
            p = ar(args.ar, ["r", tmp / "libuser_again.a", e_liba_obj])
            assert p.returncode == 0
            before_e = (tmp / "libuser_again.a").read_bytes()
            expect_error(ar(args.ar, ["r", tmp / "libuser_again.a", app_obj]),
                         "AR008")
            assert (tmp / "libuser_again.a").read_bytes() == before_e

            # q/s（ADR-0254）：q 追加、同名报错；s 重建符号索引。
            q_lib = tmp / "q.lib"
            p = ar(args.ar, ["q", q_lib, inc_main_obj, inc_extra_obj])
            assert p.returncode == 0, "q 归档失败：\n%s" % p.stderr
            r_lib = tmp / "r_same.lib"
            p = ar(args.ar, ["r", r_lib, inc_main_obj, inc_extra_obj])
            assert p.returncode == 0, "r 归档失败：\n%s" % p.stderr
            assert q_lib.read_bytes() == r_lib.read_bytes(), \
                "q 与 r 对同批无重名输入应逐字节相同"

            # q 分批追加不同名成员：追加到末尾、不覆盖。
            q2 = tmp / "q2.lib"
            p = ar(args.ar, ["q", q2, inc_main_obj])
            assert p.returncode == 0, "q 首次归档失败：\n%s" % p.stderr
            p = ar(args.ar, ["q", q2, inc_extra_obj])
            assert p.returncode == 0, "q 追加失败：\n%s" % p.stderr
            _, q2_members = parse_archive(q2.read_bytes())
            assert [m[0] for m in q2_members] == ["inc_main.obj", "inc_extra.obj"], \
                "q 追加后的成员顺序不符"

            # q 与既有成员同名：AR005 且不改写归档。
            q_before = q2.read_bytes()
            expect_error(ar(args.ar, ["q", q2, inc_main_obj]), "AR005")
            assert q2.read_bytes() == q_before, "q 同名失败不应改写归档"

            # q 命令行内重名 basename：AR005（与 r 一致）。
            qd1 = tmp / "qd1"
            qd2 = tmp / "qd2"
            qd1.mkdir()
            qd2.mkdir()
            (qd1 / "same.obj").write_bytes(inc_main_obj.read_bytes())
            (qd2 / "same.obj").write_bytes(inc_extra_obj.read_bytes())
            expect_error(ar(args.ar, ["q", tmp / "qdup.lib",
                                      qd1 / "same.obj", qd2 / "same.obj"]),
                         "AR005")

            # s：篡改符号索引后重建为规范字节（等于重新 r 打包）。
            s_lib = tmp / "s.lib"
            p = ar(args.ar, ["r", s_lib, inc_main_obj, inc_extra_obj])
            assert p.returncode == 0, "s 归档准备失败：\n%s" % p.stderr
            canonical = s_lib.read_bytes()
            s_offs = special_offsets(canonical)
            assert s_offs and s_offs[0][0] == "/", "应存在 '/' 链接成员"
            tampered = bytearray(canonical)
            soff, sln = s_offs[0][1], s_offs[0][2]
            tampered[soff:soff + sln] = b"\x00" * sln
            s_repair = tmp / "s_repair.lib"
            s_repair.write_bytes(bytes(tampered))
            p = ar(args.ar, ["s", s_repair])
            assert p.returncode == 0, "s 重建失败：\n%s" % p.stderr
            assert s_repair.read_bytes() == canonical, \
                "s 重建后应与规范字节一致"

            # s：GNU 归档篡改索引后重建为规范字节。
            gs_lib = tmp / "gs.a"
            p = ar(args.ar, ["r", gs_lib, e_liba_obj])
            assert p.returncode == 0, p.stderr
            g_canonical = gs_lib.read_bytes()
            g_offs = special_offsets(g_canonical)
            assert g_offs and g_offs[0][0] == "/", "GNU 应存在 '/' 索引成员"
            gtampered = bytearray(g_canonical)
            goff, gln = g_offs[0][1], g_offs[0][2]
            gtampered[goff:goff + gln] = b"\x00" * gln
            g_repair = tmp / "gs_repair.a"
            g_repair.write_bytes(bytes(gtampered))
            p = ar(args.ar, ["s", g_repair])
            assert p.returncode == 0, "GNU s 重建失败：\n%s" % p.stderr
            assert g_repair.read_bytes() == g_canonical, \
                "GNU s 重建后应与规范字节一致"

            # s 保持空归档布局：Microsoft 双链接成员、GNU 单 '/' 索引。
            ms_empty = tmp / "ms_empty.lib"
            p = ar(args.ar, ["r", ms_empty, inc_main_obj])
            assert p.returncode == 0, p.stderr
            p = ar(args.ar, ["d", ms_empty, "inc_main.obj"])
            assert p.returncode == 0, p.stderr
            ms_empty_before = ms_empty.read_bytes()
            assert len(ms_empty_before) == 140, "空 Microsoft 归档应为 140 字节"
            p = ar(args.ar, ["s", ms_empty])
            assert p.returncode == 0, "空 MS 归档 s 失败：\n%s" % p.stderr
            assert ms_empty.read_bytes() == ms_empty_before, \
                "s 应保持空 Microsoft 归档布局不变"

            gnu_empty = tmp / "gnu_empty.a"
            p = ar(args.ar, ["r", gnu_empty, e_liba_obj])
            assert p.returncode == 0, p.stderr
            p = ar(args.ar, ["d", gnu_empty, "e_liba.o"])
            assert p.returncode == 0, p.stderr
            gspecials, gmembers = parse_archive(gnu_empty.read_bytes())
            assert len(gspecials) == 1 and gmembers == [], "空 GNU 归档应只有单 '/' 索引"
            gnu_empty_before = gnu_empty.read_bytes()
            p = ar(args.ar, ["s", gnu_empty])
            assert p.returncode == 0, "空 GNU 归档 s 失败：\n%s" % p.stderr
            assert gnu_empty.read_bytes() == gnu_empty_before, \
                "s 应保持空 GNU 归档布局不变"

            # q/s 负例：q 无对象 → AR001/2；s 无归档 → AR001/2；s 归档缺失 → AR004/1。
            expect_error(ar(args.ar, ["q", tmp / "noarg.lib"]), "AR001", rc=2)
            expect_error(ar(args.ar, ["s"]), "AR001", rc=2)
            expect_error(ar(args.ar, ["s", tmp / "nosuch_s.lib"]), "AR004")

            # 负例：用法（2）与运行期（1）分开。
            expect_error(ar(args.ar, []), "AR001", rc=2)
            expect_error(ar(args.ar, ["r", tmp / "empty.lib"]), "AR001", rc=2)
            expect_error(ar(args.ar, ["z", lib]), "AR001", rc=2)
            expect_error(ar(args.ar, ["t"]), "AR001", rc=2)

            not_omf = tmp / "not_omf.bin"
            not_omf.write_bytes(b"hello\n")
            expect_error(ar(args.ar, ["r", tmp / "bad.lib", not_omf]), "AR002")
            expect_error(ar(args.ar, ["t", not_omf]), "AR004")

            d1 = tmp / "d1"
            d2 = tmp / "d2"
            d1.mkdir()
            d2.mkdir()
            (d1 / "same.obj").write_bytes(app_obj.read_bytes())
            (d2 / "same.obj").write_bytes(lib_obj.read_bytes())
            expect_error(ar(args.ar, ["r", tmp / "dupname.lib",
                                      d1 / "same.obj", d2 / "same.obj"]),
                         "AR005")

            lib_dup = tmp / "lib_dup.obj"
            lib_dup.write_bytes(lib_obj.read_bytes())
            expect_error(ar(args.ar, ["r", tmp / "dupsym.lib", lib_obj,
                                      lib_dup]), "AR006")

            expect_error(ar(args.ar, ["x", lib, "nosuch.obj"]), "AR008")

            # 增量路径的负例（ADR-0227）。
            expect_error(ar(args.ar, ["d", inc_lib]), "AR001", rc=2)
            expect_error(ar(args.ar, ["d", tmp / "nosuch.lib", "x.obj"]),
                         "AR004")

            corrupt = tmp / "corrupt.lib"
            corrupt.write_bytes(b"hello\n")
            expect_error(ar(args.ar, ["r", corrupt, app_obj]), "AR004")

            foreign = tmp / "foreign.lib"
            foreign.write_bytes(
                build_simple_archive([("junk.obj", b"hello\n")]))
            expect_error(ar(args.ar, ["r", foreign, inc_main_obj]), "AR002")
            expect_error(ar(args.ar, ["d", foreign, "junk.obj"]), "AR002")

            # 输入缺失：校验在读归档之后、写文件之前，归档保持原样。
            before = inc_lib.read_bytes()
            expect_error(ar(args.ar, ["r", inc_lib, tmp / "nosuch.obj"]),
                         "AR002")
            assert inc_lib.read_bytes() == before, "输入缺失不应改写归档"

            # 写归档失败：父目录不存在，临时文件打不开。
            expect_error(ar(args.ar, ["r", tmp / "nodir" / "x.lib", app_obj]),
                         "AR003")

            # COFF64 归档：tatum -f win64 -> tatum-ar r -> tatum-link -l（ADR-0238 / TC-374）。
            c_fn = tmp / "c_fn.asm"
            c_fn.write_text("bits 64\nglobal add_ten\nsection .text\n"
                            "add_ten:\n    lea eax, [rcx + 10]\n    ret\n",
                            encoding="utf-8")
            c_fn_obj = tmp / "c_fn.obj"
            assert run([args.tatum, "-f", "win64", "-o", str(c_fn_obj),
                        str(c_fn)]).returncode == 0
            c_lib = tmp / "calc.lib"
            assert ar(args.ar, ["r", c_lib, c_fn_obj]).returncode == 0
            p_t = ar(args.ar, ["t", c_lib])
            assert p_t.returncode == 0 and "c_fn.obj" in p_t.stdout, p_t.stdout

            # OMF 与 COFF 混放必须报 AR008 且不改写原归档。
            before_c = c_lib.read_bytes()
            expect_error(ar(args.ar, ["r", c_lib, app_obj]), "AR008")
            assert c_lib.read_bytes() == before_c, "AR008 不应改写原归档"

            if sys.platform == "win32":
                c_main = tmp / "c_main.asm"
                c_main.write_text(
                    "bits 64\nglobal start\nextern add_ten\nextern ExitProcess\n"
                    "section .text\nstart:\n    sub rsp, 40\n    mov ecx, 32\n"
                    "    call add_ten\n    mov ecx, eax\n    call ExitProcess\n",
                    encoding="utf-8")
                c_main_obj = tmp / "c_main.obj"
                assert run([args.tatum, "-f", "win64", "-o", str(c_main_obj),
                            str(c_main)]).returncode == 0
                c_exe = tmp / "c_app.exe"
                p_lk = run([args.link, "-o", str(c_exe), "-e", "start",
                            "-L", str(tmp), "-l", "calc", "-l", "kernel32",
                            str(c_main_obj)])
                assert p_lk.returncode == 0, p_lk.stderr
                p_run = run([str(c_exe)])
                assert p_run.returncode == 42, p_run.returncode

            # Darwin/BSD Mach-O 归档（TC-466 / ADR-0283 Slice C）。
            def asm_mo(name, text, fmt):
                src = tmp / (name + ".asm")
                src.write_text(text, encoding="utf-8")
                obj = tmp / (name + ".o")
                p = run([args.tatum, "-f", fmt, "-o", str(obj), str(src)])
                assert p.returncode == 0, "Mach-O 汇编失败：\n%s\n%s" % (
                    p.stdout, p.stderr)
                return obj

            mo_a = asm_mo("mo_a", "bits 64\nglobal _foo\nsection .text\n"
                                   "_foo:\n    mov eax, 1\n    ret\n", "macho64")
            mo_b = asm_mo("mo_b", "bits 64\nglobal _bar\nsection .text\n"
                                   "_bar:\n    mov eax, 2\n    ret\n", "macho64")
            mo_lib = tmp / "macho.a"
            p = ar(args.ar, ["r", mo_lib, mo_a, mo_b])
            assert p.returncode == 0, "Mach-O 归档失败：\n%s\n%s" % (
                p.stdout, p.stderr)
            mdata = mo_lib.read_bytes()
            mindex, mmembers = parse_bsd_archive(mdata)
            assert mindex is not None, "缺少 __.SYMDEF SORTED 索引成员"
            assert [m[0] for m in mmembers] == ["mo_a.o", "mo_b.o"], mmembers
            assert mindex["names"] == ["_bar", "_foo"], mindex["names"]
            assert [e[1] for e in mindex["entries"]] == \
                [mmembers[1][2], mmembers[0][2]], "ranlib 偏移应指向成员头"
            assert mindex["strtab"] == b"_bar\0_foo\0", mindex["strtab"]
            p = ar(args.ar, ["t", mo_lib])
            assert p.stdout == "mo_a.o\nmo_b.o\n", repr(p.stdout)
            mdir = tmp / "machox"
            mdir.mkdir()
            p = ar(args.ar, ["x", mo_lib], cwd=mdir)
            assert p.returncode == 0, p.stderr
            assert (mdir / "mo_a.o").read_bytes() == mo_a.read_bytes()
            assert (mdir / "mo_b.o").read_bytes() == mo_b.read_bytes()
            # 可复现：同批输入再打包逐字节相同。
            p = ar(args.ar, ["r", tmp / "macho_again.a", mo_a, mo_b])
            assert p.returncode == 0
            assert (tmp / "macho_again.a").read_bytes() == mdata

            # 长成员名走 #1/<len>，名字字节前置在成员数据前。
            mo_long_src = asm_mo("mo_long_src",
                                 "bits 64\nglobal _longsym\nsection .text\n"
                                 "_longsym:\n    ret\n", "macho64")
            mo_long = tmp / "very_long_macho_member_name.o"
            mo_long.write_bytes(mo_long_src.read_bytes())
            ml_lib = tmp / "macho_long.a"
            p = ar(args.ar, ["r", ml_lib, mo_a, mo_long])
            assert p.returncode == 0, p.stderr
            ml_data = ml_lib.read_bytes()
            _, ml_members = parse_bsd_archive(ml_data)
            assert [m[0] for m in ml_members] == \
                ["mo_a.o", "very_long_macho_member_name.o"], ml_members
            assert ml_data.find(b"#1/29") >= 0, "长名应使用 #1/<len>"
            assert ml_members[1][1] == mo_long.read_bytes()
            p = ar(args.ar, ["t", ml_lib])
            assert p.stdout == "mo_a.o\nvery_long_macho_member_name.o\n", \
                repr(p.stdout)

            # s：篡改索引后重建为规范字节。
            m_offs = mindex["entries"][0][1]
            tampered = bytearray(mdata)
            tampered[8 + 60 + 4:8 + 60 + 4 + 8] = b"\x00" * 8
            ms_repair = tmp / "macho_s.a"
            ms_repair.write_bytes(bytes(tampered))
            p = ar(args.ar, ["s", ms_repair])
            assert p.returncode == 0, "Mach-O s 失败：\n%s" % p.stderr
            assert ms_repair.read_bytes() == mdata, "s 应重建规范 Mach-O 归档"

            # d：删除成员并重建索引。
            p = ar(args.ar, ["d", mo_lib, "mo_b.o"])
            assert p.returncode == 0, p.stderr
            dindex, dmembers = parse_bsd_archive(mo_lib.read_bytes())
            assert [m[0] for m in dmembers] == ["mo_a.o"]
            assert dindex["names"] == ["_foo"], dindex["names"]
            p = ar(args.ar, ["t", mo_lib])
            assert p.stdout == "mo_a.o\n", repr(p.stdout)

            # 删空后保留 Darwin 布局，仍可再次 r 合并。
            p = ar(args.ar, ["d", mo_lib, "mo_a.o"])
            assert p.returncode == 0, p.stderr
            eindex, emembers = parse_bsd_archive(mo_lib.read_bytes())
            assert emembers == [] and eindex["names"] == []
            assert mo_lib.read_bytes().find(b"__.SYMDEF SORTED") >= 0
            p = ar(args.ar, ["r", mo_lib, mo_a, mo_b])
            assert p.returncode == 0, p.stderr
            assert mo_lib.read_bytes() == mdata, "空 Darwin 归档重建应保持布局"

            # q：追加到末尾。
            mq_lib = tmp / "macho_q.a"
            p = ar(args.ar, ["q", mq_lib, mo_a])
            assert p.returncode == 0, p.stderr
            p = ar(args.ar, ["q", mq_lib, mo_b])
            assert p.returncode == 0, p.stderr
            assert mq_lib.read_bytes() == mdata

            # 32 位 Mach-O 成员与 64 位同容器。
            mo32 = asm_mo("mo32", "bits 32\nglobal _baz\nsection .text\n"
                                   "_baz:\n    ret\n", "macho32")
            m32_lib = tmp / "macho32.a"
            p = ar(args.ar, ["r", m32_lib, mo32])
            assert p.returncode == 0, p.stderr
            i32, mem32 = parse_bsd_archive(m32_lib.read_bytes())
            assert [m[0] for m in mem32] == ["mo32.o"]
            assert i32["names"] == ["_baz"], i32["names"]
            p = ar(args.ar, ["t", m32_lib])
            assert p.stdout == "mo32.o\n", repr(p.stdout)

            # 外部 BSD 工具写法：#1/ 索引成员与 NUL 填充的名字也能读。
            ext_data = bytearray(b"!<arch>\n")
            idx_name = b"__.SYMDEF SORTED"
            idx_body = idx_name + struct.pack("<II", 0, 0)
            ext_data += (("#1/16").ljust(16) + "0".ljust(12) + "0".ljust(6) +
                         "0".ljust(6) + "0".ljust(8) +
                         str(len(idx_body)).ljust(10) + "`\n").encode("ascii")
            ext_data += idx_body
            ext_data += b"\n" * ((8 - (len(ext_data) % 8)) % 8)
            payload = mo_a.read_bytes()
            ext_name = b"ext.o\0\0\0"
            ext_body = ext_name + payload
            ext_data += (("#1/8").ljust(16) + "0".ljust(12) + "0".ljust(6) +
                         "0".ljust(6) + "0".ljust(8) +
                         str(len(ext_body)).ljust(10) + "`\n").encode("ascii")
            ext_data += ext_body
            ext_data += b"\n" * ((8 - (len(ext_data) % 8)) % 8)
            ext_lib = tmp / "ext_macho.a"
            ext_lib.write_bytes(bytes(ext_data))
            p = ar(args.ar, ["t", ext_lib])
            assert p.returncode == 0 and p.stdout == "ext.o\n", \
                (p.stdout, p.stderr)
            edir2 = tmp / "extx"
            edir2.mkdir()
            p = ar(args.ar, ["x", ext_lib], cwd=edir2)
            assert p.returncode == 0, p.stderr
            assert (edir2 / "ext.o").read_bytes() == payload

            # 混放与畸形：AR008 / AR002。
            p = ar(args.ar, ["r", tmp / "macho_mix.a", mo_a])
            assert p.returncode == 0
            before_m = (tmp / "macho_mix.a").read_bytes()
            expect_error(ar(args.ar, ["r", tmp / "macho_mix.a", e_liba_obj]),
                         "AR008")
            assert (tmp / "macho_mix.a").read_bytes() == before_m
            bad_mo = tmp / "bad_macho.o"
            bad_mo.write_bytes(struct.pack("<I", 0xFEEDFACF) + b"\0" * 4)
            expect_error(ar(args.ar, ["r", tmp / "bad_macho.a", bad_mo]),
                         "AR002")

        print("ar_e2e: PASS")
        return 0
    except AssertionError as e:
        print("ar_e2e: FAIL: %s" % e)
        return 1


if __name__ == "__main__":
    sys.exit(main())
