#!/usr/bin/env python
"""tatum-ar 端到端测试（TC-321 / ADR-0226）。

用 tatum -f omf 汇编 16/32 位夹具，tatum-ar r 打包后由 tatum-link -l
链接；归档产物与直接传多个 .obj 的链接结果逐字节比较。另核对归档结构
（全局头、两个链接成员、成员偏移、符号名）、t 的成员清单、x 的还原
字节、长名表与可复现性，以及 AR001/002/004/005/006/008 负例。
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
            end = longdata.find(b"\0", noff)
            assert end >= 0, "长名缺少结束符"
            name = longdata[noff:end].decode("ascii")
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

        print("ar_e2e: PASS")
        return 0
    except AssertionError as e:
        print("ar_e2e: FAIL: %s" % e)
        return 1


if __name__ == "__main__":
    sys.exit(main())
