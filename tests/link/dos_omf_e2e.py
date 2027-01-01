#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""tatum-link DOS OMF/MZ 端到端测试（TC-312 / ADR-0223）。

所有宿主做结构 Golden：tatum -f omf 产出的记录序列与校验和、tatum-link
读 OMF 后的 MZ 头（MZ、页数、minalloc、SS:SP、CS:IP）、镜像中的 16 位
偏移与近调用回填，以及 .COM 的装入偏移。没有 DOS 运行环境，不设
运行断言。找到 NASM 时追加互操作子项：用 nasm -f obj 汇编同一夹具，
再由 tatum-link 链接；缺失 NASM 时只跳过该子项。
"""

import argparse
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path


def rd16(b, off):
    return struct.unpack_from("<H", b, off)[0]


def run(cmd, cwd=None):
    return subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)


def parse_omf(data):
    """校验记录长度/校验和并返回 (types, 记录体列表)。"""
    pos = 0
    types = []
    payloads = []
    while pos < len(data):
        assert pos + 3 <= len(data), "OMF 记录头越过文件尾"
        typ = data[pos]
        rlen = rd16(data, pos + 1)
        assert typ & 0x80, "OMF 记录类型最高位未置位"
        assert rlen >= 1 and pos + 3 + rlen <= len(data), "OMF 记录长度越界"
        body = data[pos + 3:pos + 3 + rlen]
        total = typ + (rlen & 0xFF) + ((rlen >> 8) & 0xFF) + sum(body)
        assert total % 256 == 0, "OMF 记录校验和不匹配"
        types.append(typ)
        payloads.append(bytes(body[:-1]))
        pos += 3 + rlen
    assert types and types[0] == 0x80, "OMF 首记录应为 THEADR"
    assert types[-1] == 0x8A, "OMF 末记录应为 MODEND"
    return types, payloads


def parse_mz(data):
    assert data[:2] == b"MZ", "缺少 MZ 签名"
    h = {
        "cblp": rd16(data, 2),
        "cp": rd16(data, 4),
        "crlc": rd16(data, 6),
        "cparhdr": rd16(data, 8),
        "minalloc": rd16(data, 10),
        "maxalloc": rd16(data, 12),
        "ss": rd16(data, 14),
        "sp": rd16(data, 16),
        "csum": rd16(data, 18),
        "ip": rd16(data, 20),
        "cs": rd16(data, 22),
        "lfarlc": rd16(data, 24),
        "ovno": rd16(data, 26),
    }
    return h


def assemble(tatum, src, out, fmt="omf", syntax=None):
    cmd = [tatum, "-f", fmt, "-o", str(out)]
    if syntax:
        cmd += ["--syntax", syntax]
    cmd.append(str(src))
    p = run(cmd)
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


def _ar_hdr(name, size):
    return (name.ljust(16) + "0".ljust(12) + "0".ljust(6) + "0".ljust(6) +
            "0".ljust(8) + str(size).ljust(10) + "`\n").encode("ascii")


def _ar_pad(data):
    return data if len(data) % 2 == 0 else data + b"\n"


def build_ms_lib(members):
    """按 Microsoft Library 格式打包 [(名, 数据, [符号])]（ADR-0223 D14）。"""
    longnames = b""
    long_off = []
    for name, _data, _syms in members:
        if len(name) > 15:
            long_off.append(len(longnames))
            longnames += name.encode("ascii") + b"\0"
        else:
            long_off.append(None)
    nsym = sum(len(syms) for _n, _d, syms in members)
    names_len = sum(len(s) + 1 for _n, _d, syms in members for s in syms)
    first_len = 4 + 4 * nsym + names_len
    second_len = 4 + 4 * len(members) + 4 + 2 * nsym + names_len
    long_len = len(longnames)

    off = 8
    off += 60 + first_len + (first_len & 1)
    off += 60 + second_len + (second_len & 1)
    if long_len:
        off += 60 + long_len + (long_len & 1)
    member_offs = []
    for _n, data, _s in members:
        member_offs.append(off)
        off += 60 + len(data) + (len(data) & 1)

    out = bytearray(b"!<arch>\n")
    first = bytearray(struct.pack(">I", nsym))
    for i, (_n, _d, syms) in enumerate(members):
        for _s in syms:
            first += struct.pack(">I", member_offs[i])
    for _n, _d, syms in members:
        for sym in syms:
            first += sym.encode("ascii") + b"\0"
    out += _ar_hdr("/", first_len) + _ar_pad(bytes(first))

    second = bytearray(struct.pack("<I", len(members)))
    for moff in member_offs:
        second += struct.pack("<I", moff)
    second += struct.pack("<I", nsym)
    for i, (_n, _d, syms) in enumerate(members):
        for _s in syms:
            second += struct.pack("<H", i + 1)
    for _n, _d, syms in members:
        for sym in syms:
            second += sym.encode("ascii") + b"\0"
    out += _ar_hdr("/", second_len) + _ar_pad(bytes(second))

    if long_len:
        out += _ar_hdr("//", long_len) + _ar_pad(longnames)

    for i, (name, data, _syms) in enumerate(members):
        fld = "/%d" % long_off[i] if long_off[i] is not None else name
        out += _ar_hdr(fld, len(data)) + _ar_pad(data)
    return bytes(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--link", required=True)
    args = ap.parse_args()

    if not Path(args.tatum).is_file() or not Path(args.link).is_file():
        print("dos_omf_e2e: 缺少 tatum 或 tatum-link")
        return 1

    here = Path(__file__).resolve().parent / "fixtures"
    app_asm = here / "omf16_app.asm"
    lib_asm = here / "omf16_lib.asm"
    com_asm = here / "omf16_com.asm"
    seg_asm = here / "omf16_seg.asm"
    group_asm = here / "omf16_group.asm"
    group_lib_asm = here / "omf16_group_lib.asm"
    common_asm = here / "omf16_common.asm"
    common_lib_asm = here / "omf16_common_lib.asm"
    group_common_asm = here / "omf16_group_common.asm"
    lidata_asm = here / "omf16_lidata.asm"
    far_asm = here / "omf16_far.asm"
    for p in (app_asm, lib_asm, com_asm, seg_asm, group_asm, group_lib_asm,
              common_asm, common_lib_asm, group_common_asm, lidata_asm,
              far_asm):
        if not p.is_file():
            print("dos_omf_e2e: 找不到夹具 %s" % p)
            return 1

    try:
        with tempfile.TemporaryDirectory(prefix="tatum-link-omf-") as tmp:
            tmp = Path(tmp)
            app_obj = tmp / "app.obj"
            lib_obj = tmp / "lib.obj"
            com_obj = tmp / "com.obj"
            assemble(args.tatum, app_asm, app_obj)
            assemble(args.tatum, lib_asm, lib_obj)
            assemble(args.tatum, com_asm, com_obj)

            # OMF 记录结构：THEADR → LNAMES → SEGDEF → PUBDEF → EXTDEF →
            # LEDATA/FIXUPP → MODEND。
            types, payloads = parse_omf(app_obj.read_bytes())
            for t in (0x80, 0x96, 0x98, 0x90, 0x8C, 0xA0, 0x9C, 0x8A):
                assert t in types, "OMF 缺少记录类型 0x%02X" % t
            # 记录顺序：首个 PUBDEF 在首个 LEDATA 之前。
            assert types.index(0x90) < types.index(0xA0), "PUBDEF 应在 LEDATA 之前"
            assert types.index(0x8C) < types.index(0xA0), "EXTDEF 应在 LEDATA 之前"

            # MZ 链接。
            exe = tmp / "app.exe"
            p = link(args.link, [app_obj, lib_obj], exe)
            assert p.returncode == 0, "MZ 链接失败：\n%s\n%s" % (p.stdout, p.stderr)
            data = exe.read_bytes()
            h = parse_mz(data)
            assert h["cparhdr"] == 0x20, "头段数应为 0x20"
            assert h["minalloc"] == 0x100 and h["maxalloc"] == 0xFFFF
            assert h["sp"] == 0x1000, "合成栈 SP 应为 0x1000"
            assert h["crlc"] == 0 and h["csum"] == 0
            assert h["lfarlc"] == 0x1C and h["ovno"] == 0
            image = data[0x200:]
            assert len(image) == 50, "镜像应为 50 字节（.text 17 + 对齐 + .data 18）"
            assert h["ss"] == (len(image) + 15) // 16, "SS 应为镜像末段 + 1"
            assert h["cs"] == 0 and h["ip"] == 0, "入口应为 start (CS:IP = 0:0)"
            assert h["cblp"] == len(data) % 512 and h["cp"] == (len(data) + 511) // 512

            # .text：call other 指向 lib 的 .text（段内偏移 16），
            # mov dx,msg / mov ax,[msg] 写 msg 在其数据段内的 16 位偏移 16。
            code = bytes.fromhex("B8 00 4C E8 0A 00 BA 10 00 A1 10 00 CD 21 CB")
            assert image[:len(code)] == code, "MZ 入口代码或回填结果不符"
            assert image[16] == 0xCB, "lib 的 .text 应从段内偏移 16 开始"
            assert image[32:34] == bytes.fromhex("34 12"), "app 的 .data 偏移不符"
            assert image[48:50] == bytes.fromhex("78 56"), "lib 的 .data 偏移不符"

            # .COM：文件即装入映像，DOS 负责装到 PSP:0x100。
            com = tmp / "app.com"
            p = link(args.link, [com_obj], com)
            assert p.returncode == 0, ".COM 链接失败：\n%s\n%s" % (p.stdout, p.stderr)
            cdata = com.read_bytes()
            assert len(cdata) == 5, ".COM 长度应为 5（无 0x100 前缀）"
            assert cdata == bytes.fromhex("B8 00 4C CD 21"), ".COM 代码不符"

            # 批次 2：SEG 段基址修正 + MZ 重定位表。
            seg_obj = tmp / "seg.obj"
            assemble(args.tatum, seg_asm, seg_obj, syntax="nasm")
            seg_types, _ = parse_omf(seg_obj.read_bytes())
            assert 0x9C in seg_types, "SEG 汇编未产生 FIXUPP"
            sexe = tmp / "seg.exe"
            p = link(args.link, [seg_obj, lib_obj], sexe)
            assert p.returncode == 0, "SEG 链接失败：\n%s\n%s" % (
                p.stdout, p.stderr)
            sdata = sexe.read_bytes()
            sh = parse_mz(sdata)
            assert sh["crlc"] == 2, "应有 2 条段基址重定位"
            assert sh["lfarlc"] == 0x1C
            assert rd16(sdata, 0x1C) == 1 and rd16(sdata, 0x1E) == 0, \
                "本地段重定位表项不符"
            assert rd16(sdata, 0x20) == 6 and rd16(sdata, 0x22) == 0, \
                "外部段重定位表项不符"
            simage = sdata[0x200:]
            assert simage[1:3] == bytes.fromhex("03 00"), "本地段号回填不符"
            assert simage[6:8] == bytes.fromhex("00 00"), "外部段号回填不符"
            assert simage[8:11] == bytes.fromhex("E8 15 00"), "near 调用回填不符"

            # 远指针（ADR-0229）：16 位 `call far target` 写单条 LOC=3，
            # 链接后偏移/选择子由目标 frame 决定，选择子字段进入 MZ
            # 重定位表；NASM 的 LOC=1 + LOC=2 拆条应得到相同映像。
            far_obj = tmp / "far16.obj"
            assemble(args.tatum, far_asm, far_obj, syntax="nasm")
            ftypes, _ = parse_omf(far_obj.read_bytes())
            assert 0x9C in ftypes, "远指针汇编未产生 FIXUPP"
            fexe = tmp / "far16.exe"
            p = link(args.link, [far_obj, lib_obj], fexe)
            assert p.returncode == 0, "远指针链接失败：\n%s\n%s" % (
                p.stdout, p.stderr)
            fdata = fexe.read_bytes()
            fh = parse_mz(fdata)
            assert fh["crlc"] == 2, "两条选择子字段都应有 MZ 重定位"
            assert (rd16(fdata, 0x1C), rd16(fdata, 0x1E)) == (3, 0)
            assert (rd16(fdata, 0x20), rd16(fdata, 0x22)) == (8, 0)
            fimage = fdata[0x200:]
            assert fimage[:10] == bytes.fromhex(
                "9A 04 00 02 00 EA 10 00 00 00"), "远指针偏移/选择子回填不符"

            # 批次 3：组（GRPDEF/DGROUP）。.data 非首个节，组基址 = .data
            # 的 rva；组内偏移以组为 frame（ADR-0223 D9）。
            grp_obj = tmp / "group.obj"
            grp_lib_obj = tmp / "group_lib.obj"
            assemble(args.tatum, group_asm, grp_obj, syntax="nasm")
            assemble(args.tatum, group_lib_asm, grp_lib_obj, syntax="nasm")
            gtypes, gpayloads = parse_omf(grp_obj.read_bytes())
            assert 0x9A in gtypes, "组汇编未产生 GRPDEF"
            gp = gpayloads[gtypes.index(0x9A)]
            assert gp[1] == 0xFF and gp[3] == 0xFF, "GRPDEF 成员分量不符"
            assert any(b"dgroup" in p for p in gpayloads), "LNAMES 缺少组名"
            ltypes, lpayloads = parse_omf(grp_lib_obj.read_bytes())
            lpub = lpayloads[ltypes.index(0x90)]
            assert lpub[0] == 1, "组内 PUBDEF 的 group 字段应为 1"

            gexe = tmp / "group.exe"
            p = link(args.link, [grp_obj, grp_lib_obj], gexe)
            assert p.returncode == 0, "组链接失败：\n%s\n%s" % (
                p.stdout, p.stderr)
            gdata = gexe.read_bytes()
            gh = parse_mz(gdata)
            assert gh["crlc"] == 3, "组目标仍应产生 3 条段基址重定位"
            gimage = gdata[0x200:]
            assert len(gimage) == 68, "组镜像长度应为 68"
            gcode = bytes.fromhex(
                "B8 02 00 8E D8 BA 20 00 B8 02 00 "
                "BA 10 00 B8 02 00 B8 00 4C CD 21 CB")
            assert gimage[:len(gcode)] == gcode, "组内偏移/段值回填不符"
            assert gimage[32:34] == bytes.fromhex("34 12")
            assert gimage[48:50] == bytes.fromhex("78 56")

            # 批次 5：COMDEF 公共符号（ADR-0223 D11）。app 声明
            # common buf 16:2；链接器把它放进专用 .common 节。
            common_obj = tmp / "common.obj"
            common_lib_obj = tmp / "common_lib.obj"
            assemble(args.tatum, common_asm, common_obj, syntax="nasm")
            assemble(args.tatum, common_lib_asm, common_lib_obj,
                     syntax="nasm")
            ctypes, cpayloads = parse_omf(common_obj.read_bytes())
            assert 0xB0 in ctypes, "common 汇编未产生 COMDEF"
            cdef = cpayloads[ctypes.index(0xB0)]
            assert (b"\x03buf\x00\x61" in cdef), "COMDEF 字段不符"
            assert ctypes.index(0xB0) < ctypes.index(0xA0), \
                "COMDEF 应在 LEDATA 之前"

            cexe = tmp / "common.exe"
            p = link(args.link, [common_obj, common_lib_obj], cexe)
            assert p.returncode == 0, "公共符号链接失败：\n%s\n%s" % (
                p.stdout, p.stderr)
            cdata2 = cexe.read_bytes()
            ch = parse_mz(cdata2)
            assert ch["crlc"] == 1, "SEG 公共符号应产生 1 条重定位"
            assert rd16(cdata2, 0x1C) == 1 and rd16(cdata2, 0x1E) == 0
            cimage = cdata2[0x200:]
            assert len(cimage) == 48, "公共镜像长度应为 48"
            ccode = bytes.fromhex(
                "B8 02 00 8E D8 BA 00 00 E8 05 00 B8 00 4C CD 21")
            assert cimage[:len(ccode)] == ccode, "公共符号段值/偏移回填不符"
            assert cimage[16] == 0xC3, "lib 的 .text 应在偏移 16（近返回 ret）"
            assert cimage[32:48] == b"\x00" * 16, ".common 应为 16 字节 BSS"

            # 批次 6：唯一组时公共符号并入组（ADR-0223 D12）。.common
            # 成为 dgroup 最后成员，偏移与 SEG 以组基址 16 为 frame。
            gc_obj = tmp / "group_common.obj"
            assemble(args.tatum, group_common_asm, gc_obj, syntax="nasm")
            gctypes, _ = parse_omf(gc_obj.read_bytes())
            assert 0x9A in gctypes and 0xB0 in gctypes, \
                "组 + 公共夹具应同时产生 GRPDEF 与 COMDEF"
            gcexe = tmp / "group_common.exe"
            p = link(args.link, [gc_obj], gcexe)
            assert p.returncode == 0, "组 + 公共链接失败：\n%s\n%s" % (
                p.stdout, p.stderr)
            gcdata = gcexe.read_bytes()
            gch = parse_mz(gcdata)
            assert gch["crlc"] == 2, "dgroup 与 SEG buf 各应产生 1 条重定位"
            assert rd16(gcdata, 0x1C) == 1 and rd16(gcdata, 0x1E) == 0
            assert rd16(gcdata, 0x20) == 9 and rd16(gcdata, 0x22) == 0
            gcimage = gcdata[0x200:]
            assert len(gcimage) == 64, "组 + 公共镜像长度应为 64"
            gccode = bytes.fromhex(
                "B8 01 00 8E D8 BA 20 00 B8 01 00 B8 00 4C CD 21")
            assert gcimage[:len(gccode)] == gccode, \
                "公共符号在组内的偏移/段值回填不符"
            assert gcimage[16:18] == bytes.fromhex("34 12")
            assert gcimage[32:64] == b"\x00" * 32, \
                ".bss 与 .common 应为零填充"

            # 批次 7：LIDATA 读写（ADR-0223 D13）。重复串写 0xA2，
            # 链接后段数据与逐字节 LEDATA 完全相同。
            lid_obj = tmp / "lidata.obj"
            assemble(args.tatum, lidata_asm, lid_obj)
            ltypes, lpayloads = parse_omf(lid_obj.read_bytes())
            assert ltypes.count(0xA2) == 2, "应有 2 条 LIDATA（单字节/双字节周期）"
            l0 = lpayloads[ltypes.index(0xA2)]
            assert l0 == bytes.fromhex("02 00 00 C8 00 00 00 01 AA"), \
                "单字节周期 LIDATA 记录体不符"
            l1 = lpayloads[ltypes.index(0xA2) + 1]
            assert l1 == bytes.fromhex("02 C8 00 32 00 00 00 02 34 12"), \
                "双字节周期 LIDATA 记录体不符"

            lexe = tmp / "lidata.exe"
            p = link(args.link, [lid_obj], lexe)
            assert p.returncode == 0, "LIDATA 链接失败：\n%s\n%s" % (
                p.stdout, p.stderr)
            ldata = lexe.read_bytes()
            lh = parse_mz(ldata)
            assert lh["cparhdr"] == 0x20 and lh["crlc"] == 0
            limage = ldata[0x200:]
            assert len(limage) == 319, "LIDATA 镜像长度应为 319"
            assert limage[:5] == bytes.fromhex("B8 00 4C CD 21")
            assert limage[16:216] == b"\xAA" * 200, "单字节周期展开不符"
            assert limage[216:316] == bytes.fromhex("34 12") * 50, \
                "双字节周期展开不符"
            assert limage[316:319] == b"\xAB" * 3, "尾部 LEDATA 不符"

            # 批次 8：Microsoft Library 按需拉取（ADR-0223 D14）。
            extra_src = tmp / "extra.asm"
            extra_src.write_text(
                "bits 16\n\nsection .text\nglobal unused\nunused:\n    retf\n")
            extra_obj = tmp / "extra.obj"
            assemble(args.tatum, extra_src, extra_obj)
            lib_path = tmp / "omfapp.lib"
            lib_path.write_bytes(build_ms_lib([
                ("a_long_library_member_name.obj", lib_obj.read_bytes(),
                 ["other", "msg"]),
                ("extra.obj", extra_obj.read_bytes(), ["unused"]),
            ]))
            lib_exe = tmp / "lib_app.exe"
            p = link(args.link, [app_obj], lib_exe, libs=[str(lib_path)])
            assert p.returncode == 0, "库链接失败：\n%s\n%s" % (
                p.stdout, p.stderr)
            assert lib_exe.read_bytes() == exe.read_bytes(), \
                "按需拉取的 MZ 应与直接链接多个 .obj 逐字节相同"

            lib_dir = tmp / "libdir"
            lib_dir.mkdir()
            (lib_dir / "omfapp.lib").write_bytes(lib_path.read_bytes())
            lib_exe2 = tmp / "lib_search.exe"
            p = link(args.link, [app_obj], lib_exe2, libs=["omfapp"],
                     libdirs=[str(lib_dir)])
            assert p.returncode == 0, "-l 搜索失败：\n%s\n%s" % (
                p.stdout, p.stderr)
            assert lib_exe2.read_bytes() == exe.read_bytes(), \
                "-L 目录搜索应按名找到 .lib"

            # 负例：损坏库、非 OMF 成员、找不到库。
            bad_lib = tmp / "bad.lib"
            bad_lib.write_bytes(b"!<arch>\nnot-a-member")
            p = link(args.link, [app_obj], tmp / "badlib.exe",
                     libs=[str(bad_lib)])
            assert p.returncode != 0 and "LK029" in p.stderr, \
                "损坏库应报 LK029"
            junk_lib = tmp / "junk.lib"
            junk_lib.write_bytes(build_ms_lib([
                ("junk.obj", b"not-omf", ["other", "msg"]),
            ]))
            p = link(args.link, [app_obj], tmp / "junk.exe",
                     libs=[str(junk_lib)])
            assert p.returncode != 0 and "LK030" in p.stderr, \
                "非 OMF 成员应报 LK030"
            p = link(args.link, [app_obj], tmp / "nofind.exe", libs=["nosuch"])
            assert p.returncode != 0 and "LK029" in p.stderr, \
                "找不到库应报 LK029"

            # AS285：common 只接受 nasm+omf；非法 size/align。
            bad_common = tmp / "common_bad.asm"
            bad_common.write_text("common x 4\n")
            p = run([args.tatum, "-f", "omf", "-o", str(tmp / "bad.obj"),
                     str(bad_common)])
            assert p.returncode != 0 and "AS285" in p.stderr, \
                "非 nasm 的 common 应报 AS285"
            bad_common.write_text("bits 16\ncommon x 4:3\n")
            p = run([args.tatum, "--syntax", "nasm", "-f", "omf", "-o",
                     str(tmp / "bad.obj"), str(bad_common)])
            assert p.returncode != 0 and "AS285" in p.stderr, \
                "非 2 的幂对齐应报 AS285"

            # AS284：非 nasm+omf、成员未知。
            bad_src = tmp / "group_bad.asm"
            bad_src.write_text("group dgroup .text\n")
            p = run([args.tatum, "-f", "omf", "-o", str(tmp / "bad.obj"),
                     str(bad_src)])
            assert p.returncode != 0 and "AS284" in p.stderr, \
                "非 nasm+omf 的 group 应报 AS284"
            bad_src.write_text("bits 16\nsection .text\ngroup g nosuch\n")
            p = run([args.tatum, "--syntax", "nasm", "-f", "omf", "-o",
                     str(tmp / "bad.obj"), str(bad_src)])
            assert p.returncode != 0 and "AS284" in p.stderr, \
                "未知组成员的 group 应报 AS284"

            # 负例：入口缺失、未定义符号、多段 .COM、损坏记录。
            p = link(args.link, [app_obj, lib_obj], tmp / "noentry.exe", entry="nope")
            assert p.returncode != 0 and "LK010" in p.stderr, "入口缺失应报 LK010"
            p = link(args.link, [app_obj], tmp / "undef.exe")
            assert p.returncode != 0 and "LK005" in p.stderr, "未定义符号应报 LK005"
            p = link(args.link, [app_obj, lib_obj], tmp / "bad.com")
            assert p.returncode != 0 and "LK028" in p.stderr, "多段 .COM 应报 LK028"
            p = link(args.link, [common_obj], tmp / "common.com")
            assert p.returncode != 0 and "LK028" in p.stderr, \
                "含公共符号的 .COM 应报 LK028"
            corrupt = tmp / "corrupt.obj"
            bad = bytearray(app_obj.read_bytes())
            bad[-1] ^= 0xFF
            corrupt.write_bytes(bad)
            p = link(args.link, [corrupt, lib_obj], tmp / "corrupt.exe")
            assert p.returncode != 0 and "LK024" in p.stderr, "损坏记录应报 LK024"

            # NASM 互操作（有则做，无则只跳过该子项）。
            nasm = shutil.which("nasm")
            if not nasm:
                print("dos_omf_e2e: 未找到 NASM，跳过 OMF 互操作子项")
            else:
                nasm_app = tmp / "nasm_app.obj"
                nasm_lib = tmp / "nasm_lib.obj"
                p = run([nasm, "-f", "obj", "-o", str(nasm_app), str(app_asm)])
                assert p.returncode == 0, "NASM 汇编 app 失败：\n%s\n%s" % (
                    p.stdout, p.stderr)
                p = run([nasm, "-f", "obj", "-o", str(nasm_lib), str(lib_asm)])
                assert p.returncode == 0, "NASM 汇编 lib 失败：\n%s\n%s" % (
                    p.stdout, p.stderr)
                nex = tmp / "nasm_app.exe"
                p = link(args.link, [nasm_app, nasm_lib], nex)
                assert p.returncode == 0, "链接 NASM OMF 失败：\n%s\n%s" % (
                    p.stdout, p.stderr)
                nh = parse_mz(nex.read_bytes())
                assert nh["cparhdr"] == 0x20 and nh["sp"] == 0x1000

                # 公共符号：NASM 的 COMDEF 也要能被 tatum-link 合并。
                nasm_c = tmp / "nasm_common.obj"
                nasm_cl = tmp / "nasm_common_lib.obj"
                p = run([nasm, "-f", "obj", "-o", str(nasm_c),
                         str(common_asm)])
                assert p.returncode == 0, "NASM 汇编 common 失败：\n%s\n%s" % (
                    p.stdout, p.stderr)
                p = run([nasm, "-f", "obj", "-o", str(nasm_cl),
                         str(common_lib_asm)])
                assert p.returncode == 0, "NASM 汇编 common_lib 失败：\n%s\n%s" % (
                    p.stdout, p.stderr)
                ncex = tmp / "nasm_common.exe"
                p = link(args.link, [nasm_c, nasm_cl], ncex)
                assert p.returncode == 0, "链接 NASM COMDEF 失败：\n%s\n%s" % (
                    p.stdout, p.stderr)
                nch = parse_mz(ncex.read_bytes())
                assert nch["crlc"] == 1, "NASM COMDEF 应产生 1 条段重定位"
                ncimage = ncex.read_bytes()[0x200:]
                assert len(ncimage) == 48, "NASM COMDEF 镜像长度应为 48"
                assert ncimage[:len(ccode)] == ccode, "NASM COMDEF 回填不符"

                # 远指针：NASM 写 LOC=1 + LOC=2，链接结果应与 tatum 的
                # 单条 LOC=3 逐字节相同（夹具显式 align=16 对齐 ACBP）。
                nfa = tmp / "nfa.asm"
                nfl = tmp / "nfl.asm"
                nfa.write_text(
                    "bits 16\nsection .text class=CODE align=16\n"
                    "global start\nextern other\nstart:\n"
                    "    call far target\n    jmp far other\n"
                    "section .data class=DATA align=16\n"
                    "    db 1,2,3,4\ntarget:\n    dw 0\n")
                nfl.write_text(
                    "bits 16\nsection .text class=CODE align=16\n"
                    "global other\nother:\n    retf\n"
                    "section .data class=DATA align=16\n"
                    "global msg\nmsg: dw 0x5678\n")
                nfao = tmp / "nfa.obj"
                nflo = tmp / "nfl.obj"
                for src, obj in ((nfa, nfao), (nfl, nflo)):
                    q = run([nasm, "-f", "obj", "-o", str(obj), str(src)])
                    assert q.returncode == 0, "NASM 远指针夹具失败：\n%s\n%s" % (
                        q.stdout, q.stderr)
                nfex = tmp / "nfar16.exe"
                p = link(args.link, [nfao, nflo], nfex)
                assert p.returncode == 0, "NASM 远指针链接失败：\n%s\n%s" % (
                    p.stdout, p.stderr)
                assert nfex.read_bytes() == fdata, \
                    "单条 LOC=3 与 NASM 拆条应链接出相同 MZ"
    except AssertionError as exc:
        print("dos_omf_e2e: %s" % exc)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
