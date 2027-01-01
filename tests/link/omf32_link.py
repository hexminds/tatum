# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""tatum-link 32 位 OMF → PE32 端到端测试（TC-320 / ADR-0225）。

所有宿主做结构 Golden：`tatum -f omf` 产出 OMF-386（P 位、0x9D、
0x8B），`tatum-link` 读入后写 PE32（机器类型、入口、镜像基址、节表、
导入描述符、4 字节 IAT 槽与 `FF 25` 绝对桩）；再用 Python 构造的
最小 PE32 DLL 校验 `-l` 后缀识别与导入路径。Windows 宿主追加
kernel32 真实导入并运行断言退出码；NASM 存在时追加 `nasm -f obj`
互操作（`use32` 节），缺失时只跳过互操作子项。
"""

import argparse
import os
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


def assemble(tatum, src, out, syntax=None):
    cmd = [tatum, "-f", "omf", "-o", str(out)]
    if syntax:
        cmd += ["--syntax", syntax]
    cmd.append(str(src))
    return run(cmd)


def link(lk, objs, out, entry="start", libs=(), libdirs=(), extra=()):
    cmd = [lk, "-o", str(out)]
    if entry:
        cmd += ["-e", entry]
    for d in libdirs:
        cmd += ["-L", str(d)]
    for lib in libs:
        cmd += ["-l", str(lib)]
    cmd += list(extra)
    cmd += [str(o) for o in objs]
    return run(cmd)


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
    assert types[-1] in (0x8A, 0x8B), "OMF 末记录应为 MODEND"
    return types, payloads


def segdef_use32(body):
    return bool(body[0] & 0x01)


def build_omf_mixed(path):
    """手写一个 16 位与 32 位段并存的 OMF，用于 LK025 负例。"""
    out = bytearray()

    def rec(typ, body):
        rlen = len(body) + 1
        chk = (0x100 - ((typ + (rlen & 0xFF) + (rlen >> 8) +
                         sum(body)) & 0xFF)) & 0xFF
        out.append(typ)
        out.extend(struct.pack("<H", rlen))
        out.extend(body)
        out.append(chk)

    rec(0x80, b"\x01a")
    lnames = b"\x00" + b"\x04text" + b"\x04CODE"
    rec(0x96, lnames)
    rec(0x98, bytes([0x28]) + struct.pack("<H", 1) + bytes([1, 2, 1]))
    rec(0x98, bytes([0x69]) + struct.pack("<H", 1) + bytes([1, 2, 1]))
    rec(0x8B, b"\x00")
    path.write_bytes(bytes(out))


def build_fake_dll(path, export="ExitProcess", code_rva=0x1028):
    """最小 PE32 DLL：一个 .rdata 节，导出 `export` 指向可执行字节。"""
    data = bytearray(0x400)
    data[0:2] = b"MZ"
    struct.pack_into("<I", data, 0x3C, 0x40)
    pe = 0x40
    data[pe:pe + 4] = b"PE\0\0"
    coff = pe + 4
    struct.pack_into("<HHIIIHH", data, coff, 0x014C, 1, 0, 0, 0, 0xE0, 0x2102)
    opt = pe + 24
    struct.pack_into("<H", data, opt, 0x10B)
    data[opt + 2] = 1
    struct.pack_into("<I", data, opt + 4, 0x200)   # SizeOfCode
    struct.pack_into("<I", data, opt + 8, 0x200)   # SizeOfInitializedData
    struct.pack_into("<I", data, opt + 16, 0)      # AddressOfEntryPoint
    struct.pack_into("<I", data, opt + 20, 0x1000)  # BaseOfCode
    struct.pack_into("<I", data, opt + 24, 0x1000)  # BaseOfData
    struct.pack_into("<I", data, opt + 28, 0x10000000)
    struct.pack_into("<I", data, opt + 32, 0x1000)
    struct.pack_into("<I", data, opt + 36, 0x200)
    struct.pack_into("<HHHHH", data, opt + 40, 4, 0, 0, 0, 4)
    struct.pack_into("<I", data, opt + 56, 0x2000)  # SizeOfImage
    struct.pack_into("<I", data, opt + 60, 0x200)   # SizeOfHeaders
    struct.pack_into("<H", data, opt + 68, 3)       # Subsystem
    struct.pack_into("<I", data, opt + 72, 0x100000)
    struct.pack_into("<I", data, opt + 76, 0x1000)
    struct.pack_into("<I", data, opt + 80, 0x100000)
    struct.pack_into("<I", data, opt + 84, 0x1000)
    struct.pack_into("<I", data, opt + 92, 16)
    struct.pack_into("<II", data, opt + 96, 0x1000, 0x80)  # 导出表
    sec = opt + 0xE0
    data[sec:sec + 8] = b".rdata\0\0"
    struct.pack_into("<I", data, sec + 8, 0x200)
    struct.pack_into("<I", data, sec + 12, 0x1000)
    struct.pack_into("<I", data, sec + 16, 0x200)
    struct.pack_into("<I", data, sec + 20, 0x200)
    struct.pack_into("<I", data, sec + 36, 0x40000040)
    raw = 0x200
    body = bytearray(0x200)
    struct.pack_into("<IIHHIIIIIII", body, 0, 0, 0, 0, 0, 0x1080, 1, 1, 1,
                     0x1088, 0x108C, 0x1090)
    body[0x28:0x2E] = bytes.fromhex("B82A000000C3")
    body[0x80:0x89] = b"fake.dll\0"
    struct.pack_into("<I", body, 0x88, code_rva)
    struct.pack_into("<I", body, 0x8C, 0x1094)
    struct.pack_into("<H", body, 0x90, 0)
    body[0x94:0x94 + len(export) + 1] = export.encode("ascii") + b"\0"
    data[raw:raw + 0x200] = body
    path.write_bytes(bytes(data))


class Pe32:
    def __init__(self, data):
        self.data = data
        assert data[:2] == b"MZ", "缺少 MZ 签名"
        self.pe = rd32(data, 0x3C)
        assert data[self.pe:self.pe + 4] == b"PE\0\0", "缺少 PE 签名"
        coff = self.pe + 4
        self.machine = rd16(data, coff)
        self.nsec = rd16(data, coff + 2)
        self.opt = coff + 20
        self.optsz = rd16(data, coff + 16)
        self.magic = rd16(data, self.opt)
        self.entry = rd32(data, self.opt + 16)
        self.image_base = rd32(data, self.opt + 28)
        self.subsystem = rd16(data, self.opt + 68)
        self.dirs = []
        for i in range(16):
            self.dirs.append((rd32(data, self.opt + 96 + i * 8),
                              rd32(data, self.opt + 100 + i * 8)))
        self.sections = []
        st = self.opt + self.optsz
        for i in range(self.nsec):
            s = st + i * 40
            name = data[s:s + 8].rstrip(b"\0").decode("latin-1")
            self.sections.append({
                "name": name,
                "vsize": rd32(data, s + 8),
                "rva": rd32(data, s + 12),
                "rawsize": rd32(data, s + 16),
                "raw": rd32(data, s + 20),
                "flags": rd32(data, s + 36),
            })

    def sec(self, name):
        key = name.lstrip(".")
        for s in self.sections:
            if s["name"].lstrip(".") == key:
                return s
        return None

    def rva_to_off(self, rva):
        for s in self.sections:
            if s["rva"] <= rva < s["rva"] + max(s["vsize"], s["rawsize"]):
                return s["raw"] + (rva - s["rva"])
        raise AssertionError("RVA 0x%X 不在任何节内" % rva)

    def cstr(self, rva):
        off = self.rva_to_off(rva)
        end = self.data.index(b"\0", off)
        return self.data[off:end].decode("latin-1")

    def imports(self):
        rva, size = self.dirs[1]
        if not rva:
            return []
        out = []
        off = self.rva_to_off(rva)
        while True:
            desc = self.data[off:off + 20]
            if len(desc) < 20 or desc == b"\0" * 20:
                break
            oft, _ts, _fwd, name_rva, ft = struct.unpack("<IIIII", desc)
            thunk_rva = oft or ft
            thunks = []
            while True:
                t = rd32(self.data, self.rva_to_off(thunk_rva + len(thunks) * 4))
                if t == 0:
                    break
                assert t & 0x80000000 == 0, "PE32 IAT 槽不应置高位"
                thunks.append(t)
            out.append((self.cstr(name_rva), ft, thunks))
            off += 20
        return out


def expect_fail(p, code, what):
    assert p.returncode != 0, "%s 应失败" % what
    text = p.stdout + p.stderr
    assert code in text, "%s 应报 %s，实际：\n%s" % (what, code, text)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--link", required=True)
    ap.add_argument("--nasm", default=None)
    args = ap.parse_args()

    if not Path(args.tatum).is_file() or not Path(args.link).is_file():
        print("omf32_link: 缺少 tatum 或 tatum-link")
        return 1

    here = Path(__file__).resolve().parent / "fixtures"
    app_asm = here / "omf32_app.asm"
    lib_asm = here / "omf32_lib.asm"
    for p in (app_asm, lib_asm):
        if not p.is_file():
            print("omf32_link: 找不到夹具 %s" % p)
            return 1

    nasm = args.nasm or shutil.which("nasm")
    windows = os.name == "nt"

    try:
        with tempfile.TemporaryDirectory(prefix="tatum-link-omf32-") as tmp:
            tmp = Path(tmp)
            app_obj = tmp / "app.obj"
            lib_obj = tmp / "lib.obj"
            p = assemble(args.tatum, app_asm, app_obj)
            assert p.returncode == 0, "tatum 汇编失败：\n%s\n%s" % (
                p.stdout, p.stderr)
            p = assemble(args.tatum, lib_asm, lib_obj)
            assert p.returncode == 0, "tatum 汇编失败：\n%s\n%s" % (
                p.stdout, p.stderr)

            # OMF-386 结构：P 位、MODEND32、FIXUPP32。
            types, payloads = parse_omf(app_obj.read_bytes())
            for t in (0x98, 0x9D, 0x8B):
                assert t in types, "OMF-386 缺少记录类型 0x%02X" % t
            for typ, body in zip(types, payloads):
                if typ in (0x98, 0x99):
                    assert segdef_use32(body), "32 位节的 P 位未置位"
            assert types[-1] == 0x8B, "末记录应为 MODEND32"

            fake = tmp / "fake.dll"
            build_fake_dll(fake)

            # 结构：tatum OMF-386 → PE32 + 导入表。
            exe = tmp / "app.exe"
            p = link(args.link, [app_obj], exe, libs=[str(fake)])
            assert p.returncode == 0, "PE32 链接失败：\n%s\n%s" % (
                p.stdout, p.stderr)
            pe = Pe32(exe.read_bytes())
            assert pe.machine == 0x014C, "机器类型应为 i386"
            assert pe.magic == 0x10B, "可选头应为 PE32"
            assert pe.entry == 0x1000, "入口 RVA 应为 0x1000"
            assert pe.image_base == 0x400000, "默认镜像基址应为 0x400000"
            assert pe.subsystem == 3, "默认子系统应为 console"
            assert pe.sec("text") and pe.sec("data") and pe.sec("idata"), \
                "PE32 应包含 .text/.data/.idata：%r" % [
                    s["name"] for s in pe.sections]
            imps = pe.imports()
            assert [i[0].lower() for i in imps] == ["fake.dll"], \
                "导入 DLL 名不符：%r" % imps
            name, ft, thunks = imps[0]
            assert len(thunks) == 1, "应导入 1 个符号"
            assert pe.cstr(thunks[0] + 2) == "ExitProcess", "导入名不符"
            slot_va = pe.image_base + ft
            text = pe.data[pe.sec("text")["raw"]:
                           pe.sec("text")["raw"] + pe.sec("text")["rawsize"]]
            assert b"\xFF\x25" + struct.pack("<I", slot_va) in text, \
                "缺少 FF 25 绝对导入桩"

            # 可复现：同一输入两次链接逐字节相同。
            exe2 = tmp / "app2.exe"
            p = link(args.link, [app_obj], exe2, libs=[str(fake)])
            assert p.returncode == 0 and exe.read_bytes() == exe2.read_bytes(), \
                "两次链接应逐字节相同"

            # 远指针（ADR-0229）：tatum 写单条 LOC=11，NASM 写
            # LOC=9 + LOC=2；链接出的 PE32 应逐字节相同，偏移写 VA、
            # 选择子写 0。
            far_app = tmp / "far_app.asm"
            far_app.write_text(
                "bits 32\n\nsection .text\nglobal start\nextern extfn\n\n"
                "start:\n    call far target\n    jmp far extfn\n\n"
                "section .data\n    db 1,2,3,4\ntarget:\n    dd 0\n")
            far_def = tmp / "far_def.asm"
            far_def.write_text(
                "bits 32\n\nsection .text\nglobal extfn\nextfn:\n    ret\n")
            fa = tmp / "far_app.obj"
            fd = tmp / "far_def.obj"
            for src, obj in ((far_app, fa), (far_def, fd)):
                p = assemble(args.tatum, src, obj)
                assert p.returncode == 0, "远指针夹具汇编失败：\n%s\n%s" % (
                    p.stdout, p.stderr)
            far_exe = tmp / "far.exe"
            p = link(args.link, [fa, fd], far_exe)
            assert p.returncode == 0, "远指针链接失败：\n%s\n%s" % (
                p.stdout, p.stderr)
            fpe = Pe32(far_exe.read_bytes())
            ftext = fpe.data[fpe.sec("text")["raw"]:
                             fpe.sec("text")["raw"] +
                             fpe.sec("text")["rawsize"]]
            tsec = fpe.sec("text")
            dsec = fpe.sec("data")
            assert ftext[0] == 0x9A and ftext[7] == 0xEA, "远调用操作码不符"
            assert struct.unpack_from("<I", ftext, 1)[0] == \
                fpe.image_base + dsec["rva"] + 4, "远指针偏移应为目标 VA"
            assert ftext[5:7] == b"\x00\x00", "远指针选择子应为 0"
            ext_va = struct.unpack_from("<I", ftext, 8)[0]
            assert tsec["rva"] + fpe.image_base <= ext_va < \
                tsec["rva"] + fpe.image_base + tsec["vsize"], \
                "外部远指针应落在 .text 内：0x%x" % ext_va
            assert ftext[12:14] == b"\x00\x00", "外部远指针选择子应为 0"

            if nasm:
                # NASM 夹具显式 align=16，对齐 tatum 的 paragraph ACBP
                # （已登记偏离），否则跨段合并的填充不同。
                napp = tmp / "nfar_app.asm"
                napp.write_text(
                    "bits 32\n"
                    "section .text use32 class=CODE align=16\n"
                    "global start\nextern extfn\n\n"
                    "start:\n    call far target\n    jmp far extfn\n"
                    "section .data use32 class=DATA align=16\n"
                    "    db 1,2,3,4\ntarget:\n    dd 0\n")
                ndef = tmp / "nfar_def.asm"
                ndef.write_text(
                    "bits 32\n"
                    "section .text use32 class=CODE align=16\n"
                    "global extfn\nextfn:\n    ret\n")
                na = tmp / "nfar_app.obj"
                nd = tmp / "nfar_def.obj"
                for src, obj in ((napp, na), (ndef, nd)):
                    q = run([nasm, "-f", "obj", "-o", str(obj), str(src)])
                    assert q.returncode == 0, "NASM 远指针夹具失败：\n%s\n%s" % (
                        q.stdout, q.stderr)
                nfar = tmp / "nfar.exe"
                p = link(args.link, [na, nd], nfar)
                assert p.returncode == 0, "NASM 远指针链接失败：\n%s\n%s" % (
                    p.stdout, p.stderr)
                assert far_exe.read_bytes() == nfar.read_bytes(), \
                    "单条 LOC=11 与 NASM 拆条应链接出相同 PE32"

            # 32 位段基址（ADR-0230）：tatum 的 LOC=13 与 NASM 的
            # LOC=2 零扩展链接成同一平坦 PE32，字段全 0。
            seg_app = tmp / "seg32_app.asm"
            seg_app.write_text(
                "bits 32\n\nsection .text\nglobal start\nextern extvar\n"
                "extern ExitProcess\n\nstart:\n    dd seg segoff\n"
                "    dd seg extvar\n    call ExitProcess\n"
                "section .data\nsegoff:\n    dd 1234\n")
            seg_def = tmp / "seg32_def.asm"
            seg_def.write_text(
                "bits 32\n\nsection .data\nglobal extvar\nextvar:\n"
                "    dd 0x11223344\n")
            seg_app_obj = tmp / "seg32_app.obj"
            seg_def_obj = tmp / "seg32_def.obj"
            for src, obj in ((seg_app, seg_app_obj), (seg_def, seg_def_obj)):
                p = assemble(args.tatum, src, obj, syntax="nasm")
                assert p.returncode == 0, \
                    "段基址夹具汇编失败：\n%s\n%s" % (p.stdout, p.stderr)
            seg_exe = tmp / "seg32.exe"
            p = link(args.link, [seg_app_obj, seg_def_obj], seg_exe,
                     libs=[str(fake)])
            assert p.returncode == 0, "段基址链接失败：\n%s\n%s" % (
                p.stdout, p.stderr)
            spe = Pe32(seg_exe.read_bytes())
            stext = spe.data[spe.sec("text")["raw"]:
                             spe.sec("text")["raw"] +
                             spe.sec("text")["rawsize"]]
            assert stext[:8] == b"\x00" * 8, "段基址字段应写 0"

            if nasm:
                nseg_app = tmp / "nseg32_app.asm"
                nseg_app.write_text(
                    "bits 32\n"
                    "section .text use32 class=CODE align=16\n"
                    "global start\nextern extvar\nextern ExitProcess\n\n"
                    "start:\n    dd seg segoff\n    dd seg extvar\n"
                    "    call ExitProcess\n"
                    "section .data use32 class=DATA align=16\n"
                    "segoff:\n    dd 1234\n")
                nseg_def = tmp / "nseg32_def.asm"
                nseg_def.write_text(
                    "bits 32\n"
                    "section .data use32 class=DATA align=16\n"
                    "global extvar\nextvar:\n    dd 0x11223344\n")
                nsa = tmp / "nseg32_app.obj"
                nsd = tmp / "nseg32_def.obj"
                for src, obj in ((nseg_app, nsa), (nseg_def, nsd)):
                    q = run([nasm, "-f", "obj", "-o", str(obj), str(src)])
                    assert q.returncode == 0, \
                        "NASM 段基址夹具失败：\n%s\n%s" % (q.stdout, q.stderr)
                nseg_exe = tmp / "nseg32.exe"
                p = link(args.link, [nsa, nsd], nseg_exe, libs=[str(fake)])
                assert p.returncode == 0, \
                    "NASM 段基址链接失败：\n%s\n%s" % (p.stdout, p.stderr)
                assert seg_exe.read_bytes() == nseg_exe.read_bytes(), \
                    "LOC=13 与 NASM 的 LOC=2 零扩展应链接出相同 PE32"

            # 静态库：-l 无 .dll 后缀走 Microsoft Library。
            lib_path = tmp / "omf32lib.lib"
            lib_path.write_bytes(build_ms_lib([
                ("omf32_lib.obj", lib_obj.read_bytes(), ["other"]),
            ]))
            lib_app = tmp / "lib_app.asm"
            lib_app.write_text(
                "bits 32\n\nsection .text\nglobal start\n"
                "extern other\nextern ExitProcess\n\nstart:\n"
                "    call other\n    push eax\n    call ExitProcess\n")
            lib_app_obj = tmp / "lib_app.obj"
            p = assemble(args.tatum, lib_app, lib_app_obj)
            assert p.returncode == 0, "静态库应用汇编失败：\n%s\n%s" % (
                p.stdout, p.stderr)
            lib_exe = tmp / "lib_app.exe"
            p = link(args.link, [lib_app_obj], lib_exe,
                     libs=[str(lib_path), str(fake)])
            assert p.returncode == 0, "静态库链接失败：\n%s\n%s" % (
                p.stdout, p.stderr)
            lpe = Pe32(lib_exe.read_bytes())
            text = lpe.data[lpe.sec("text")["raw"]:
                            lpe.sec("text")["raw"] + lpe.sec("text")["rawsize"]]
            call = text.index(b"\xE8")
            rel = struct.unpack_from("<i", text, call + 1)[0]
            target = 0x1000 + call + 5 + rel
            sec = lpe.sec("text")
            assert sec["rva"] <= target < sec["rva"] + sec["vsize"], \
                "call 目标应落在 .text 内"

            # NASM 互操作：use32 节的 OMF-386 同样可链接。
            if nasm:
                nsrc = tmp / "napp.asm"
                nsrc.write_text(
                    "bits 32\n"
                    "section .text use32 class=CODE\n"
                    "global start\n"
                    "extern ExitProcess\n"
                    "start:\n"
                    "    push dword [msg]\n"
                    "    call ExitProcess\n"
                    "section .data use32 class=DATA\n"
                    "msg: dd 1234\n")
                nobj = tmp / "napp.obj"
                p = run([nasm, "-f", "obj", "-o", str(nobj), str(nsrc)])
                assert p.returncode == 0, "NASM 汇编失败：\n%s\n%s" % (
                    p.stdout, p.stderr)
                nex = tmp / "napp.exe"
                p = link(args.link, [nobj], nex, libs=[str(fake)])
                assert p.returncode == 0, "NASM OMF-386 链接失败：\n%s\n%s" % (
                    p.stdout, p.stderr)
                npe = Pe32(nex.read_bytes())
                assert npe.machine == 0x014C and npe.entry == 0x1000
                assert [i[0].lower() for i in npe.imports()] == ["fake.dll"]

            # Windows：真实 kernel32 导入并运行。
            if windows:
                kex = tmp / "kapp.exe"
                p = link(args.link, [app_obj], kex, libs=["kernel32.dll"])
                assert p.returncode == 0, "kernel32 链接失败：\n%s\n%s" % (
                    p.stdout, p.stderr)
                assert b"kernel32.dll" in kex.read_bytes().lower()
                r = subprocess.run([str(kex)], capture_output=True)
                assert r.returncode == 1234, \
                    "运行退出码应为 1234，实际 %d" % r.returncode
                klib = tmp / "klib.exe"
                p = link(args.link, [lib_app_obj], klib,
                         libs=[str(lib_path), "kernel32.dll"])
                assert p.returncode == 0
                r = subprocess.run([str(klib)], capture_output=True)
                assert r.returncode == 7, \
                    "静态库应用退出码应为 7，实际 %d" % r.returncode
                if nasm:
                    nkex = tmp / "nkapp.exe"
                    p = link(args.link, [nobj], nkex, libs=["kernel32.dll"])
                    assert p.returncode == 0
                    r = subprocess.run([str(nkex)], capture_output=True)
                    assert r.returncode == 1234, \
                        "NASM 应用退出码应为 1234，实际 %d" % r.returncode

            # 负例：.com / --dynamic-linker / 混位宽 / LOC=1 / 库缺失。
            p = link(args.link, [app_obj], tmp / "bad.com",
                     libs=[str(fake)])
            expect_fail(p, "LK009", "32 位 OMF 的 .com 输出")
            p = link(args.link, [app_obj], tmp / "bad.exe",
                     extra=["--dynamic-linker", "/lib/ld.so"])
            expect_fail(p, "LK009", "--dynamic-linker")

            mix16 = tmp / "mix16.asm"
            mix16.write_text(
                "bits 16\n\nsection .text\nglobal start16\nstart16:\n"
                "    ret\n")
            mix16_obj = tmp / "mix16.obj"
            p = assemble(args.tatum, mix16, mix16_obj)
            assert p.returncode == 0
            p = link(args.link, [mix16_obj, app_obj], tmp / "mixed.exe",
                     libs=[str(fake)])
            expect_fail(p, "LK023", "16/32 位 OMF 混链")

            mixed_omf = tmp / "mixed_sec.obj"
            build_omf_mixed(mixed_omf)
            p = link(args.link, [mixed_omf], tmp / "mixed_sec.exe")
            expect_fail(p, "LK025", "同模块 16/32 混位宽节")

            loc1 = tmp / "loc1.asm"
            loc1.write_text(
                "bits 32\n\nsection .text\nglobal start\nextern extvar\n"
                "start:\n    dw extvar\n")
            loc1_obj = tmp / "loc1.obj"
            p = assemble(args.tatum, loc1, loc1_obj)
            assert p.returncode == 0
            p = link(args.link, [loc1_obj], tmp / "loc1.exe")
            expect_fail(p, "LK025", "32 位模块的 LOC=1")

            p = link(args.link, [app_obj], tmp / "nolib.exe",
                     libs=["nosuchlib"])
            expect_fail(p, "LK029", "找不到静态库")
            p = link(args.link, [app_obj], tmp / "nodll.exe",
                     libs=["nosuchlib.dll"])
            expect_fail(p, "LK006", "找不到导入 DLL")
            p = link(args.link, [app_obj], tmp / "noentry.exe", entry="nope",
                     libs=[str(fake)])
            expect_fail(p, "LK010", "入口缺失")
    except AssertionError as e:
        print("omf32_link: FAIL: %s" % e)
        return 1

    print("omf32_link: PASS (nasm=%s, run=%s)" % (
        "yes" if nasm else "skip", "yes" if windows else "skip"))
    return 0


def build_ms_lib(members):
    """按 Microsoft Library 格式打包 [(名, 数据, [符号])]（ADR-0223 D14）。"""

    def ar_hdr(name, size):
        return (name.ljust(16) + "0".ljust(12) + "0".ljust(6) +
                "0".ljust(6) + "0".ljust(8) + str(size).ljust(10) +
                "`\n").encode("ascii")

    def pad(data):
        return data if len(data) % 2 == 0 else data + b"\n"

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
    out += ar_hdr("/", first_len) + pad(bytes(first))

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
    out += ar_hdr("/", second_len) + pad(bytes(second))

    if long_len:
        out += ar_hdr("//", long_len) + pad(longnames)

    for i, (name, data, _syms) in enumerate(members):
        fld = "/%d" % long_off[i] if long_off[i] is not None else name
        out += ar_hdr(fld, len(data)) + pad(data)
    return bytes(out)


if __name__ == "__main__":
    sys.exit(main())
