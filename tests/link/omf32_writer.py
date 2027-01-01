#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""32 位 OMF writer 语义对拍（TC-319 / ADR-0224）。

用 `tatum --syntax nasm -f omf` 汇编 `bits 32` 夹具，逐记录校验
SEGDEF/PUBDEF/EXTDEF/LEDATA/LIDATA/FIXUPP/MODEND 的形状与校验和，
再把语义模型与 `nasm -f obj` 的产物比较（节名/类名/use32/长度、
公共符号、外部符号、每节数据、外部目标 FIXUPP）。忽略 ACBP 对齐位、
THEADR 模块名、COMENT、记录分块与 LIDATA 压缩等已登记偏离。
NASM 缺失时只跑结构 Golden，不判失败。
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


def rd32(b, off):
    return struct.unpack_from("<I", b, off)[0]


def run(cmd, cwd=None):
    return subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)


def rd_index(body, pos):
    b = body[pos]
    if b < 0x80:
        return b, pos + 1
    return ((b & 0x7F) << 8) | body[pos + 1], pos + 2


def parse_records(data):
    pos = 0
    recs = []
    while pos < len(data):
        assert pos + 3 <= len(data), "OMF 记录头越过文件尾"
        typ = data[pos]
        rlen = rd16(data, pos + 1)
        assert rlen >= 1 and pos + 3 + rlen <= len(data), "OMF 记录长度越界"
        body = data[pos + 3:pos + 3 + rlen]
        total = typ + (rlen & 0xFF) + ((rlen >> 8) & 0xFF) + sum(body)
        assert total % 256 == 0, "OMF 记录校验和不匹配"
        recs.append((typ, bytes(body[:-1])))
        pos += 3 + rlen
    assert recs and recs[0][0] == 0x80, "OMF 首记录应为 THEADR"
    return recs


class Model:
    def __init__(self):
        self.sections = []
        self.globals = []
        self.externs = []
        self.fixups = []
        self.all_fixups = []
        self.modend = None
        self.names = []


def parse_omf(data):
    recs = parse_records(data)
    m = Model()
    last = None
    extdefs = []
    commons = []

    for typ, body in recs:
        if typ == 0x96:  # LNAMES
            p = 0
            while p < len(body):
                n = body[p]
                p += 1
                m.names.append(body[p:p + n].decode("latin-1"))
                p += n
        elif typ in (0x98, 0x99):  # SEGDEF
            wide = typ == 0x99
            acbp = body[0]
            p = 1
            size = rd32(body, p) if wide else rd16(body, p)
            p += 4 if wide else 2
            seg_name, p = rd_index(body, p)
            seg_class, p = rd_index(body, p)
            _overlay, p = rd_index(body, p)
            m.sections.append({
                "name": m.names[seg_name - 1],
                "cls": m.names[seg_class - 1],
                "use32": bool(acbp & 0x01),
                "size": size,
                "data": bytearray(size),
            })
        elif typ in (0x90, 0x91):  # PUBDEF
            wide = typ == 0x91
            _group, p = rd_index(body, 0)
            seg, p = rd_index(body, p)
            while p < len(body):
                n = body[p]
                p += 1
                name = body[p:p + n].decode("latin-1")
                p += n
                off = rd32(body, p) if wide else rd16(body, p)
                p += 4 if wide else 2
                _tidx, p = rd_index(body, p)
                m.globals.append((name, m.sections[seg - 1]["name"], off))
        elif typ == 0x8C:  # EXTDEF
            p = 0
            while p < len(body):
                n = body[p]
                p += 1
                extdefs.append(body[p:p + n].decode("latin-1"))
                p += n
                _tidx, p = rd_index(body, p)
        elif typ == 0xB0:  # COMDEF
            p = 0
            while p < len(body):
                n = body[p]
                p += 1
                name = body[p:p + n].decode("latin-1")
                p += n
                _tidx, p = rd_index(body, p)
                p += 1  # data type
                size, p = rd_communal(body, p)
                _align, p = rd_communal(body, p)
                commons.append(name)
        elif typ in (0xA0, 0xA1):  # LEDATA
            wide = typ == 0xA1
            seg, p = rd_index(body, 0)
            off = rd32(body, p) if wide else rd16(body, p)
            p += 4 if wide else 2
            chunk = body[p:]
            sec = m.sections[seg - 1]
            sec["data"][off:off + len(chunk)] = chunk
            last = (seg, off, len(chunk))
        elif typ in (0xA2, 0xA3):  # LIDATA
            wide = typ == 0xA3
            seg, p = rd_index(body, 0)
            off = rd32(body, p) if wide else rd16(body, p)
            p += 4 if wide else 2
            repeat = rd32(body, p) if wide else rd16(body, p)
            p += 4 if wide else 2
            blocks = rd16(body, p)
            p += 2
            assert blocks == 0, "只支持平铺字面块的 LIDATA"
            assert p + 1 <= len(body), "LIDATA 缺少 Data Block Count"
            count = body[p]
            p += 1
            assert p + count <= len(body), "LIDATA 数据块越界"
            chunk = bytes(body[p:p + count]) * repeat
            sec = m.sections[seg - 1]
            sec["data"][off:off + len(chunk)] = chunk
            last = (seg, off, len(chunk))
        elif typ in (0x9C, 0x9D):  # FIXUPP
            wide = typ == 0x9D
            assert last is not None, "FIXUPP 缺少前置数据记录"
            p = 0
            while p < len(body):
                b0 = body[p]
                assert b0 & 0x80, "不支持 FIXUP THREAD 子记录"
                mode = (b0 >> 6) & 1
                loc = (b0 >> 2) & 0xF
                doff = ((b0 & 3) << 8) | body[p + 1]
                fixdat = body[p + 2]
                p += 3
                frame_method = (fixdat >> 4) & 7
                target_method = ((fixdat & 4) << 0) | (fixdat & 3)
                has_disp = (target_method & 4) == 0
                method = target_method & 3
                if frame_method in (0, 1):
                    _frame, p = rd_index(body, p)
                targ, p = rd_index(body, p)
                if has_disp:
                    p += 4 if wide else 2
                assert p <= len(body), "FIXUPP 目标位移越过记录尾"
                m.all_fixups.append((m.sections[last[0] - 1]["name"],
                                     last[1] + doff, mode, loc, typ, method,
                                     targ))
                if method == 2:
                    m.fixups.append((m.sections[last[0] - 1]["name"],
                                     last[1] + doff, mode, loc, typ, targ))
        elif typ in (0x8A, 0x8B):  # MODEND
            m.modend = typ
    m.externs = extdefs + commons
    return m


def rd_communal(body, pos):
    b = body[pos]
    if b < 0x80:
        return b, pos + 1
    n = b & 0x7F
    assert n in (1, 4, 8), "COMDEF 长度编码非法"
    width = 2 if n == 1 else (3 if n == 4 else 4)
    v = int.from_bytes(body[pos + 1:pos + 1 + width], "little")
    return v, pos + 1 + width


TATUM_SRC = """\
bits 32
section .text
global start
extern extcall
extern extvar
start:
    call extcall
    mov eax, [extvar]
    ret
section .data
global msg
dd msg
msg: dd 0x11223344
section .big
global bigsym
resb 70000
bigsym: db 1
"""

NASM_SRC = """\
[bits 32]
section .text use32 class=CODE
global start
extern extcall
extern extvar
start:
    call extcall
    mov eax, [extvar]
    ret
section .data use32 class=DATA
global msg
dd msg
msg: dd 0x11223344
section .big use32 class=DATA
global bigsym
resb 70000
bigsym: db 1
"""


def expect_tatum(m):
    secs = {s["name"]: s for s in m.sections}
    assert set(secs) == {".text", ".data", ".big"}, "节集合不符：%r" % list(secs)
    assert secs[".text"]["cls"] == "CODE"
    assert secs[".data"]["cls"] == "DATA"
    assert all(s["use32"] for s in m.sections), "32 位节的 P 位未置位"
    assert secs[".big"]["size"] == 70001
    assert secs[".text"]["size"] == 11
    assert bytes(secs[".text"]["data"]) == bytes(
        [0xE8, 0, 0, 0, 0, 0xA1, 0, 0, 0, 0, 0xC3])
    assert bytes(secs[".data"]["data"]) == bytes(
        [0x04, 0, 0, 0, 0x44, 0x33, 0x22, 0x11])
    assert secs[".big"]["data"][-1] == 1

    assert set(m.globals) == {
        ("start", ".text", 0),
        ("msg", ".data", 4),
        ("bigsym", ".big", 70000),
    }, "公共符号模型不符：%r" % (m.globals,)
    assert sorted(m.externs) == ["extcall", "extvar"]
    assert m.modend == 0x8B

    ext = {}
    for sec, off, mode, loc, typ, targ in m.fixups:
        ext[(sec, off)] = (mode, loc, typ, m.externs[targ - 1])
    assert ext == {
        (".text", 1): (0, 9, 0x9D, "extcall"),
        (".text", 6): (1, 9, 0x9D, "extvar"),
    }, "外部 FIXUPP 不符：%r" % (ext,)


def norm_sec(name):
    """NASM 的 OMF 段名去掉前导点（`.text` → `text`），属已登记偏离。"""
    return name[1:] if name.startswith(".") else name


def compare_with_nasm(t, n):
    assert set(norm_sec(s["name"]) for s in t.sections) == \
        set(norm_sec(s["name"]) for s in n.sections), "节集合与 NASM 不同"
    ts = {norm_sec(s["name"]): s for s in t.sections}
    ns = {norm_sec(s["name"]): s for s in n.sections}
    for name in ts:
        a, b = ts[name], ns[name]
        assert a["use32"] == b["use32"], "%s 的 use32 与 NASM 不同" % name
        assert a["cls"] == b["cls"], "%s 的类名与 NASM 不同" % name
        assert a["size"] == b["size"], "%s 的长度与 NASM 不同" % name
        assert bytes(a["data"]) == bytes(b["data"]), \
            "%s 的数据字节与 NASM 不同" % name
    assert set((g[0], norm_sec(g[1]), g[2]) for g in t.globals) == \
        set((g[0], norm_sec(g[1]), g[2]) for g in n.globals), \
        "公共符号与 NASM 不同"
    assert set(t.externs) == set(n.externs), "外部符号与 NASM 不同"
    assert t.modend == n.modend == 0x8B

    te = {(norm_sec(s), o, m, l, ty, t.externs[x - 1])
          for s, o, m, l, ty, x in t.fixups}
    ne = {(norm_sec(s), o, m, l, ty, n.externs[x - 1])
          for s, o, m, l, ty, x in n.fixups}
    assert te == ne, "外部 FIXUPP 与 NASM 不同：\n%r\n%r" % (te, ne)


def expect_failure(tatum, src, out, code, fmt="omf"):
    p = run([tatum, "--syntax", "nasm", "-f", fmt, "-o", str(out), str(src)])
    assert p.returncode != 0, "预期失败却成功：%s" % src
    text = p.stdout + p.stderr
    assert code in text, "预期诊断 %s，实际：\n%s" % (code, text)


FAR_TATUM_SRC = """\
bits 32
section .text
global start
extern extfn
start:
    call far target
    jmp far extfn
section .data
    db 1,2,3,4
target:
    dd 0
"""

FAR_NASM_SRC = """\
[bits 32]
section .text use32 class=CODE
global start
extern extfn
start:
    call far target
    jmp far extfn
section .data use32 class=DATA
    db 1,2,3,4
target:
    dd 0
"""


def far_canonical(m):
    """把 FIXUPP 归一成「字段位置 + 角色 + 目标」集合（ADR-0229 D7）。

    `LOC=11` 单条等价于 NASM 的 `LOC=9`（同位置）+ `LOC=2`
    （位置 + 4）；`LOC=3` 等价于 `LOC=1` + `LOC=2`（位置 + 2）。
    选择子半条只比较位置：PE32 平坦模型固定写 0，NASM 对外部目标把
    选择子指向当前代码段，二者在目标名上不可比。
    """
    out = set()

    def target_name(method, targ):
        if method == 2:
            return m.externs[targ - 1]
        assert method == 0, "只比较段目标与外部目标"
        return norm_sec(m.sections[targ - 1]["name"])

    for sec, off, _mode, loc, _typ, method, targ in m.all_fixups:
        name = target_name(method, targ)
        if loc == 11:
            out.add((norm_sec(sec), off, "off32", name))
            out.add((norm_sec(sec), off + 4, "sel"))
        elif loc == 3:
            out.add((norm_sec(sec), off, "off16", name))
            out.add((norm_sec(sec), off + 2, "sel"))
        elif loc == 9:
            out.add((norm_sec(sec), off, "off32", name))
        elif loc == 1:
            out.add((norm_sec(sec), off, "off16", name))
        elif loc == 2:
            out.add((norm_sec(sec), off, "sel"))
        else:
            raise AssertionError("未登记的 LOC=%d" % loc)
    return out


def check_far(model, nasm_model=None):
    secs = {s["name"]: s for s in model.sections}
    want_code = bytes([0x9A, 4, 0, 0, 0, 0, 0,
                       0xEA, 0, 0, 0, 0, 0, 0])
    assert bytes(secs[".text"]["data"]) == want_code, \
        "远调用字节不符：%r" % bytes(secs[".text"]["data"])
    want = {
        ("text", 1, "off32", "data"),
        ("text", 5, "sel"),
        ("text", 8, "off32", "extfn"),
        ("text", 12, "sel"),
    }
    got = far_canonical(model)
    assert got == want, "远指针 FIXUPP 不符：\n%r\n%r" % (got, want)
    locs = sorted(f[3] for f in model.all_fixups)
    assert locs == [11, 11], "32 位节应写单条 LOC=11：%r" % locs
    assert all(f[4] == 0x9D for f in model.all_fixups), "应写 FIXUPP32"
    if nasm_model is not None:
        assert bytes(secs[".text"]["data"]) == bytes(
            {s["name"]: s for s in nasm_model.sections}["text"]["data"]), \
            "远调用字节与 NASM 不同"
        assert far_canonical(nasm_model) == got, "远指针语义与 NASM 不同"


SEG32_TATUM_SRC = """\
bits 32
section .text
global start
extern extvar
start:
    dd seg segoff
    dd seg extvar
section .data
segoff:
    dd 0
"""

SEG32_NASM_SRC = """\
[bits 32]
section .text use32 class=CODE
global start
extern extvar
start:
    dd seg segoff
    dd seg extvar
section .data use32 class=DATA
segoff:
    dd 0
"""


def seg32_canonical(m):
    """把 32 位段基址归一成「字段位置 + base + 目标」（ADR-0230）。

    tatum 写单条 `LOC=13`；NASM 3.02 对 4 字节字段仍写 `LOC=2` 零扩展
    （警告 `zext-reloc`）。二者字段值都是 0，按位置与目标比较。
    外部目标只比较位置：NASM 把 `seg extvar` 的 target 写成当前段，
    tatum 写外部符号名（已登记差异，ADR-0230 D5）。
    """
    out = set()

    def target_name(sec, method, targ):
        if method == 2:
            return "?"
        assert method == 0, "只比较段目标与外部目标"
        name = norm_sec(m.sections[targ - 1]["name"])
        # NASM 把外部符号的 `seg` 零扩展成「当前段」目标，按不可比
        # 处理；真正的段目标仍按名字比较。
        return "?" if name == norm_sec(sec) else name

    for sec, off, _mode, loc, _typ, method, targ in m.all_fixups:
        assert loc in (2, 13), "段基址修正只认 LOC=2/13：%d" % loc
        out.add((norm_sec(sec), off, "base",
                 target_name(sec, method, targ)))
    return out


def check_seg32(model, nasm_model=None):
    secs = {s["name"]: s for s in model.sections}
    assert bytes(secs[".text"]["data"]) == b"\x00" * 8, \
        "段基址字段应为 8 字节 0：%r" % bytes(secs[".text"]["data"])
    want = {("text", 0, "base", "data"), ("text", 4, "base", "?")}
    got = seg32_canonical(model)
    assert got == want, "段基址 FIXUPP 不符：\n%r\n%r" % (got, want)
    assert sorted(f[3] for f in model.all_fixups) == [13, 13], \
        "32 位节应写单条 LOC=13：%r" % [f[3] for f in model.all_fixups]
    assert all(f[4] == 0x9D for f in model.all_fixups), "应写 FIXUPP32"
    if nasm_model is not None:
        assert seg32_canonical(nasm_model) == got, "段基址语义与 NASM 不同"
        assert sorted(f[3] for f in nasm_model.all_fixups) == [2, 2], \
            "NASM 应写 LOC=2 零扩展：%r" % [f[3] for f in nasm_model.all_fixups]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--nasm", default=None)
    args = ap.parse_args()

    tatum = args.tatum
    nasm = args.nasm or shutil.which("nasm")
    tmp = Path(tempfile.mkdtemp(prefix="tatum_omf32_"))
    try:
        src = tmp / "t32.asm"
        src.write_text(TATUM_SRC, encoding="ascii")
        obj = tmp / "t32.obj"
        p = run([tatum, "--syntax", "nasm", "-f", "omf", "-o", str(obj),
                 str(src)])
        assert p.returncode == 0, "tatum 汇编失败：\n%s\n%s" % (p.stdout, p.stderr)
        model = parse_omf(obj.read_bytes())
        expect_tatum(model)

        if nasm:
            nsrc = tmp / "n32.asm"
            nsrc.write_text(NASM_SRC, encoding="ascii")
            nobj = tmp / "n32.obj"
            q = run([nasm, "-f", "obj", "-o", str(nobj), str(nsrc)])
            assert q.returncode == 0, "nasm 汇编失败：\n%s\n%s" % (
                q.stdout, q.stderr)
            compare_with_nasm(model, parse_omf(nobj.read_bytes()))
            print("NASM 语义对拍：通过")
        else:
            print("未找到 NASM，跳过语义对拍")

        fsrc = tmp / "far32.asm"
        fsrc.write_text(FAR_TATUM_SRC, encoding="ascii")
        fobj = tmp / "far32.obj"
        fp = run([tatum, "--syntax", "nasm", "-f", "omf", "-o", str(fobj),
                  str(fsrc)])
        assert fp.returncode == 0, "远指针夹具汇编失败：\n%s\n%s" % (
            fp.stdout, fp.stderr)
        fmodel = parse_omf(fobj.read_bytes())
        if nasm:
            fn = tmp / "farn32.asm"
            fn.write_text(FAR_NASM_SRC, encoding="ascii")
            fnobj = tmp / "farn32.obj"
            fq = run([nasm, "-f", "obj", "-o", str(fnobj), str(fn)])
            assert fq.returncode == 0, "nasm 远指针夹具汇编失败：\n%s\n%s" % (
                fq.stdout, fq.stderr)
            check_far(fmodel, parse_omf(fnobj.read_bytes()))
            print("远指针 NASM 语义对拍：通过")
        else:
            check_far(fmodel)

        ssrc = tmp / "seg32.asm"
        ssrc.write_text(SEG32_TATUM_SRC, encoding="ascii")
        sobj = tmp / "seg32.obj"
        sp = run([tatum, "--syntax", "nasm", "-f", "omf", "-o", str(sobj),
                  str(ssrc)])
        assert sp.returncode == 0, "段基址夹具汇编失败：\n%s\n%s" % (
            sp.stdout, sp.stderr)
        smodel = parse_omf(sobj.read_bytes())
        if nasm:
            sn = tmp / "segn32.asm"
            sn.write_text(SEG32_NASM_SRC, encoding="ascii")
            snobj = tmp / "segn32.obj"
            sq = run([nasm, "-f", "obj", "-o", str(snobj), str(sn)])
            assert sq.returncode == 0, "nasm 段基址夹具失败：\n%s\n%s" % (
                sq.stdout, sq.stderr)
            check_seg32(smodel, parse_omf(snobj.read_bytes()))
            print("段基址 NASM 语义对拍：通过")
        else:
            check_seg32(smodel)

        bad = tmp / "bad64.asm"
        bad.write_text("bits 64\nsection .text\nret\n", encoding="ascii")
        expect_failure(tatum, bad, tmp / "bad64.obj", "AS283")

        big16 = tmp / "big16.asm"
        big16.write_text(
            "bits 16\nsection .big\ntimes 70000 db 0\n", encoding="ascii")
        expect_failure(tatum, big16, tmp / "big16.obj", "OB004")

        bad8 = tmp / "bad8.asm"
        bad8.write_text(
            "bits 32\nextern x\nsection .text\ndb x\n", encoding="ascii")
        expect_failure(tatum, bad8, tmp / "bad8.obj", "AS020")

        bad64r = tmp / "bad64r.asm"
        bad64r.write_text(
            "bits 32\nextern x\nsection .text\ndq x\n", encoding="ascii")
        expect_failure(tatum, bad64r, tmp / "bad64r.obj", "AS020")

        badbin = tmp / "farbin.asm"
        badbin.write_text(
            "bits 32\nsection .text\nstart:\n    call far start\n",
            encoding="ascii")
        expect_failure(tatum, badbin, tmp / "farbin.bin", "AS058", fmt="bin")

        badwidth = tmp / "farwidth.asm"
        badwidth.write_text(
            "bits 32\nsection .text\nstart:\n    call far dword start\n",
            encoding="ascii")
        expect_failure(tatum, badwidth, tmp / "farwidth.obj", "AS058")

        badgroup = tmp / "fargroup.asm"
        badgroup.write_text(
            "bits 16\nsection .text\ngroup dgroup .text\n"
            "    jmp far dgroup\n", encoding="ascii")
        expect_failure(tatum, badgroup, tmp / "fargroup.obj", "AS282")
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    print("32 位 OMF writer：全部通过")
    return 0


if __name__ == "__main__":
    sys.exit(main())
