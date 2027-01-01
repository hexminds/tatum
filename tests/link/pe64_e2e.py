#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""tatum-link Windows PE32+ 端到端测试（TC-308）。

流程：tatum -f win64 生成 COFF → tatum-link 链接 → 运行并断言退出码。
非 Windows 宿主直接以 77 跳过；不把 SKIP 当通过。
"""

import argparse
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

SKIP = 77


def u16(b, off):
    return struct.unpack_from("<H", b, off)[0]


def u32(b, off):
    return struct.unpack_from("<I", b, off)[0]


def u64(b, off):
    return struct.unpack_from("<Q", b, off)[0]


def rva_to_off(data, opt, optsz, rva):
    nsec = u16(data, opt - 20 + 2)
    sh = opt + optsz
    for i in range(nsec):
        base = sh + i * 40
        va = u32(data, base + 12)
        vs = u32(data, base + 8)
        raw = u32(data, base + 20)
        rawsz = u32(data, base + 16)
        span = max(vs, rawsz)
        if va <= rva < va + span:
            return raw + (rva - va)
    raise AssertionError("RVA 0x%x 不在任何节内" % rva)


def cstr(data, off):
    end = data.index(b"\0", off)
    return data[off:end].decode("ascii", "replace")


def parse_imports(data):
    assert data[:2] == b"MZ"
    pe = u32(data, 0x3C)
    assert data[pe:pe + 4] == b"PE\0\0"
    coff = pe + 4
    nsec = u16(data, coff + 2)
    optsz = u16(data, coff + 16)
    opt = coff + 20
    magic = u16(data, opt)
    assert magic == 0x20B, "期望 PE32+，实际 0x%x" % magic
    dd = opt + 112
    imp_rva = u32(data, dd + 8)
    imp_size = u32(data, dd + 12)
    assert imp_rva and imp_size, "缺少导入目录"
    imp_off = rva_to_off(data, opt, optsz, imp_rva)
    dlls = []
    names = []
    pos = imp_off
    while True:
        desc = data[pos:pos + 20]
        if desc == b"\0" * 20:
            break
        name_rva = u32(desc, 12)
        ilt_rva = u32(desc, 0)
        dlls.append(cstr(data, rva_to_off(data, opt, optsz, name_rva)))
        thunk_rva = ilt_rva
        toff = rva_to_off(data, opt, optsz, thunk_rva)
        while True:
            ent = u64(data, toff)
            if ent == 0:
                break
            if ent & (1 << 63):
                names.append("#%d" % (ent & 0xFFFF))
            else:
                hn = rva_to_off(data, opt, optsz, ent & 0x7FFFFFFFFFFFFFFF)
                names.append(cstr(data, hn + 2))
            toff += 8
        pos += 20
    assert nsec >= 1
    return dlls, names


def run(cmd, cwd=None):
    return subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--link", required=True)
    ap.add_argument("--fixture", default=None)
    args = ap.parse_args()

    if os.name != "nt":
        print("link_pe64_e2e: 非 Windows 宿主，跳过")
        return SKIP
    if not Path(args.tatum).is_file() or not Path(args.link).is_file():
        print("link_pe64_e2e: 缺少 tatum 或 tatum-link，跳过")
        return SKIP

    fixture = Path(args.fixture) if args.fixture else (
        Path(__file__).resolve().parent / "fixtures" / "pe64_exit.asm")
    if not fixture.is_file():
        print("link_pe64_e2e: 找不到夹具 %s" % fixture)
        return 1

    with tempfile.TemporaryDirectory(prefix="tatum-link-") as tmp:
        tmp = Path(tmp)
        obj = tmp / "app.obj"
        exe = tmp / "app.exe"
        p = run([args.tatum, "-f", "win64", "-o", str(obj), str(fixture)])
        if p.returncode != 0:
            print("link_pe64_e2e: 汇编失败\n%s\n%s" % (p.stdout, p.stderr))
            return 1
        p = run([args.link, "-o", str(exe), "-e", "start", "-l", "kernel32",
                 str(obj)])
        if p.returncode != 0:
            print("link_pe64_e2e: 链接失败\n%s\n%s" % (p.stdout, p.stderr))
            return 1
        data = exe.read_bytes()
        dlls, names = parse_imports(data)
        assert "kernel32.dll" in [d.lower() for d in dlls], dlls
        assert "ExitProcess" in names, names
        p = run([str(exe)])
        if p.returncode != 42:
            print("link_pe64_e2e: 退出码 %d，期望 42" % p.returncode)
            return 1

        # 显式 -L 搜索目录命中 <dir>/<name>.dll（BUG-056 回归）。
        sys32 = Path(os.environ.get("SystemRoot", r"C:\Windows")) / "System32"
        exe_l = tmp / "app_L.exe"
        p = run([args.link, "-o", str(exe_l), "-e", "start",
                 "-L", str(sys32), "-l", "kernel32", str(obj)])
        if p.returncode != 0:
            print("link_pe64_e2e: -L 链接失败\n%s\n%s" % (p.stdout, p.stderr))
            return 1
        p = run([str(exe_l)])
        if p.returncode != 42:
            print("link_pe64_e2e: -L 退出码 %d，期望 42" % p.returncode)
            return 1

        # 裸 -l kernel32.dll（带 .dll 后缀，走 System32/-L 搜索，TC-371）。
        exe_dll = tmp / "app_dll.exe"
        p = run([args.link, "-o", str(exe_dll), "-e", "start",
                 "-l", "kernel32.dll", str(obj)])
        if p.returncode != 0:
            print("link_pe64_e2e: -l kernel32.dll 链接失败\n%s\n%s" % (p.stdout, p.stderr))
            return 1
        p = run([str(exe_dll)])
        if p.returncode != 42:
            print("link_pe64_e2e: -l kernel32.dll 退出码 %d，期望 42" % p.returncode)
            return 1

        # SEH 异常目录与运行时 RtlLookupFunctionEntry 验证（P23-M3 / TC-372）。
        seh = tmp / "seh.asm"
        seh.write_text(
            "EXTERN RtlLookupFunctionEntry:PROC\n"
            "EXTERN ExitProcess:PROC\n"
            "PUBLIC my_frame\n"
            ".code\n"
            "my_frame PROC FRAME\n"
            "    push rbx\n"
            "    .pushreg rbx\n"
            "    sub rsp, 32\n"
            "    .allocstack 32\n"
            "    .endprolog\n"
            "    lea rcx, my_frame\n"
            "    lea rdx, [rsp+48]\n"
            "    xor r8, r8\n"
            "    call RtlLookupFunctionEntry\n"
            "    test rax, rax\n"
            "    jz seh_fail\n"
            "    mov ecx, 0\n"
            "    call ExitProcess\n"
            "seh_fail:\n"
            "    mov ecx, 99\n"
            "    call ExitProcess\n"
            "my_frame ENDP\n"
            "END\n",
            encoding="utf-8",
        )
        seh_obj = tmp / "seh.obj"
        seh_exe = tmp / "seh.exe"
        p = run([args.tatum, "--syntax=masm", "-f", "win64", "-o", str(seh_obj), str(seh)])
        if p.returncode != 0:
            print("link_pe64_e2e: SEH 汇编失败\n%s\n%s" % (p.stdout, p.stderr))
            return 1
        p = run([args.link, "-o", str(seh_exe), "-e", "my_frame", "-l", "kernel32",
                 str(seh_obj)])
        if p.returncode != 0:
            print("link_pe64_e2e: SEH 链接失败\n%s\n%s" % (p.stdout, p.stderr))
            return 1
        sdata = seh_exe.read_bytes()
        spe = u32(sdata, 0x3C)
        sopt = spe + 24
        exc_rva = u32(sdata, sopt + 112 + 24)
        exc_size = u32(sdata, sopt + 112 + 28)
        assert exc_rva != 0 and exc_size >= 12, (
            "缺少 PE32+ Exception Directory: rva=0x%x size=%d" % (exc_rva, exc_size))
        p = run([str(seh_exe)])
        if p.returncode != 0:
            print("link_pe64_e2e: RtlLookupFunctionEntry 返回失败 rc=%d" % p.returncode)
            return 1

        # 大栈帧 SEH：.ALLOCSTACK 256 (UWOP_ALLOC_LARGE) + .SAVEREG + .SETFRAME（TC-376）。
        lseh = tmp / "lseh.asm"
        lseh.write_text(
            "EXTERN RtlLookupFunctionEntry:PROC\n"
            "EXTERN ExitProcess:PROC\n"
            "PUBLIC big_frame\n"
            ".code\n"
            "big_frame PROC FRAME\n"
            "    push rbp\n"
            "    .pushreg rbp\n"
            "    sub rsp, 256\n"
            "    .allocstack 256\n"
            "    mov [rsp+240], rbx\n"
            "    .savereg rbx, 240\n"
            "    lea rbp, [rsp+16]\n"
            "    .setframe rbp, 16\n"
            "    .endprolog\n"
            "    lea rcx, big_frame\n"
            "    lea rdx, [rsp+32]\n"
            "    xor r8, r8\n"
            "    call RtlLookupFunctionEntry\n"
            "    test rax, rax\n"
            "    jz lseh_fail\n"
            "    mov ecx, 0\n"
            "    call ExitProcess\n"
            "lseh_fail:\n"
            "    mov ecx, 98\n"
            "    call ExitProcess\n"
            "big_frame ENDP\n"
            "END\n",
            encoding="utf-8",
        )
        lseh_obj = tmp / "lseh.obj"
        lseh_exe = tmp / "lseh.exe"
        assert run([args.tatum, "--syntax=masm", "-f", "win64", "-o", str(lseh_obj),
                    str(lseh)]).returncode == 0
        assert run([args.link, "-o", str(lseh_exe), "-e", "big_frame", "-l", "kernel32",
                    str(lseh_obj)]).returncode == 0
        lsdata = lseh_exe.read_bytes()
        lspe = u32(lsdata, 0x3C)
        lsopt = lspe + 24
        l_exc_rva = u32(lsdata, lsopt + 112 + 24)
        l_sh = lsopt + u16(lsdata, lspe + 20)
        # Find .xdata and check CountOfCodes >= 5 (pushreg=1 + alloc_large=2 + savereg=2 + setframe=1 -> 6) and FrameRegister=5 (RBP), FrameOffset=1 (16/16).
        xdata_rva = None
        for i in range(u16(lsdata, lspe + 6)):
            sec = lsdata[l_sh + i * 40:l_sh + (i + 1) * 40]
            if sec[:6] == b".xdata":
                xdata_rva = u32(sec, 12)
                xoff = u32(sec, 20)
                assert lsdata[xoff + 2] == 6, "期望 CountOfCodes=6，实际 %d" % lsdata[xoff + 2]
                assert lsdata[xoff + 3] == 0x15, "期望 FrameOffset=1/Reg=5 (0x15)，实际 0x%02x" % lsdata[xoff + 3]
        assert l_exc_rva != 0 and xdata_rva is not None
        p = run([str(lseh_exe)])
        if p.returncode != 0:
            print("link_pe64_e2e: 大栈帧 RtlLookupFunctionEntry 失败 rc=%d" % p.returncode)
            return 1

        # P25-M3: multi-function SEH — two PROC FRAME functions must yield two
        # .pdata RUNTIME_FUNCTION entries, both discoverable at runtime.
        mseh = tmp / "mseh.asm"
        mseh.write_text(
            "EXTERN RtlLookupFunctionEntry:PROC\n"
            "EXTERN ExitProcess:PROC\n"
            "PUBLIC frame_a\n"
            "PUBLIC frame_b\n"
            ".code\n"
            "frame_a PROC FRAME\n"
            "    push rbx\n"
            "    .pushreg rbx\n"
            "    sub rsp, 32\n"
            "    .allocstack 32\n"
            "    .endprolog\n"
            "    lea rcx, frame_a\n"
            "    lea rdx, [rsp+48]\n"
            "    xor r8, r8\n"
            "    call RtlLookupFunctionEntry\n"
            "    test rax, rax\n"
            "    jz mseh_fail\n"
            "    lea rcx, frame_b\n"
            "    lea rdx, [rsp+48]\n"
            "    xor r8, r8\n"
            "    call RtlLookupFunctionEntry\n"
            "    test rax, rax\n"
            "    jz mseh_fail\n"
            "    mov ecx, 0\n"
            "    call ExitProcess\n"
            "mseh_fail:\n"
            "    mov ecx, 97\n"
            "    call ExitProcess\n"
            "frame_a ENDP\n"
            "frame_b PROC FRAME\n"
            "    push rbp\n"
            "    .pushreg rbp\n"
            "    sub rsp, 48\n"
            "    .allocstack 48\n"
            "    .endprolog\n"
            "    ret\n"
            "frame_b ENDP\n"
            "END\n",
            encoding="utf-8",
        )
        mseh_obj = tmp / "mseh.obj"
        mseh_exe = tmp / "mseh.exe"
        assert run([args.tatum, "--syntax=masm", "-f", "win64", "-o", str(mseh_obj),
                    str(mseh)]).returncode == 0
        assert run([args.link, "-o", str(mseh_exe), "-e", "frame_a", "-l", "kernel32",
                    str(mseh_obj)]).returncode == 0
        mdata = mseh_exe.read_bytes()
        mpe = u32(mdata, 0x3C)
        mopt = mpe + 24
        m_exc_rva = u32(mdata, mopt + 112 + 24)
        m_exc_sz = u32(mdata, mopt + 112 + 28)
        assert m_exc_rva != 0 and m_exc_sz >= 24, (
            "期望两个 RUNTIME_FUNCTION（>=24 字节），实际 rva=0x%x size=%d"
            % (m_exc_rva, m_exc_sz))
        p = run([str(mseh_exe)])
        if p.returncode != 0:
            print("link_pe64_e2e: multi-function SEH RtlLookupFunctionEntry 失败 rc=%d"
                  % p.returncode)
            return 1

        # 负例：未定义符号。
        bad = tmp / "bad.asm"
        bad.write_text("bits 64\nglobal start\nextern Missing\n"
                       "section .text\nstart:\n    call Missing\n    ret\n",
                       encoding="utf-8")
        badobj = tmp / "bad.obj"
        assert run([args.tatum, "-f", "win64", "-o", str(badobj),
                    str(bad)]).returncode == 0
        p = run([args.link, "-o", str(tmp / "bad.exe"), "-e", "start",
                 "-l", "kernel32", str(badobj)])
        assert p.returncode == 1 and "LK005" in p.stderr, (p.returncode,
                                                           p.stderr)

        # 负例：重复定义。
        dup = tmp / "dup.asm"
        dup.write_text("bits 64\nglobal start\nsection .text\nstart:\n    ret\n",
                       encoding="utf-8")
        dupobj = tmp / "dup.obj"
        assert run([args.tatum, "-f", "win64", "-o", str(dupobj),
                    str(dup)]).returncode == 0
        p = run([args.link, "-o", str(tmp / "dup.exe"), "-e", "start",
                 str(obj), str(dupobj)])
        assert p.returncode == 1 and "LK004" in p.stderr, (p.returncode,
                                                           p.stderr)

        # 负例：入口缺失。
        p = run([args.link, "-o", str(tmp / "noentry.exe"), "-e", "nope",
                 str(dupobj)])
        assert p.returncode == 1 and "LK010" in p.stderr, (p.returncode,
                                                           p.stderr)

        # 负例：选项错误与无输入。
        p = run([args.link, "--definitely-not-an-option"])
        assert p.returncode == 2 and "LK009" in p.stderr, (p.returncode,
                                                           p.stderr)
        p = run([args.link, "-o", str(tmp / "none.exe"), "-e", "start"])
        assert p.returncode == 2 and "LK001" in p.stderr, (p.returncode,
                                                           p.stderr)

        # TC-391 / ADR-0245：边界符号默认生效，无需任何选项。
        bnd = tmp / "bnd.asm"
        bnd.write_text(
            "bits 64\nglobal start\nextern __bss_start\nextern __bss_end\n"
            "section .text\nstart:\n"
            "    dq __bss_start\n    dq __bss_end\n"
            "    ret\nsection .bss\n    resb 16\n", encoding="utf-8")
        bndobj = tmp / "bnd.obj"
        assert run([args.tatum, "-f", "win64", "-o", str(bndobj),
                    str(bnd)]).returncode == 0
        bndexe = tmp / "bnd.exe"
        assert run([args.link, "-o", str(bndexe), "-e", "start",
                    str(bndobj)]).returncode == 0
        bdata = bndexe.read_bytes()
        bpe = u32(bdata, 0x3C)
        bopt = bpe + 24
        boptsz = u16(bdata, bpe + 20)
        bnsec = u16(bdata, bpe + 6)
        bsh = bopt + boptsz
        btext = bbss = None
        for i in range(bnsec):
            b = bsh + i * 40
            nm = bdata[b:b + 8].rstrip(b"\0").decode("ascii", "replace")
            sec = {"rva": u32(bdata, b + 12), "raw": u32(bdata, b + 20),
                   "vsize": u32(bdata, b + 8)}
            if nm == ".text":
                btext = sec
            elif nm == ".bss":
                bbss = sec
        assert btext and bbss, "缺少 .text/.bss"
        bimg = u64(bdata, bopt + 24)
        assert u64(bdata, btext["raw"]) == bimg + bbss["rva"]
        assert u64(bdata, btext["raw"] + 8) == bimg + bbss["rva"] + bbss["vsize"]

        # TC-402 / ADR-0251：静态 PE32+ 下的 reflect 元数据合并与边界符号。
        # PE 节头名字字段只有 8 字节，两节都截断为 ".tatum.s"，按固定顺序
        # （.text → .tatum.symtab → .tatum.strtab → .data）区分。
        rsrc_a = tmp / "refl_a.asm"
        rsrc_a.write_text(
            "bits 64\nglobal start\n"
            "section .text\nstart:\n    nop\nfoo:\n    nop\nfoo_end:\n    ret\n"
            "reflect foo, foo_end\n", encoding="utf-8")
        rsrc_b = tmp / "refl_b.asm"
        rsrc_b.write_text(
            "bits 64\nglobal beta\n"
            "extern __tatum_symtab_start\nextern __tatum_symtab_end\n"
            "extern __tatum_strtab_start\nextern __tatum_strtab_end\n"
            "section .text\nbeta:\n    nop\nbeta_end:\n    nop\n"
            "reflect beta, beta_end\n"
            "section .data\nwalk:\n"
            "    dq __tatum_symtab_start\n    dq __tatum_symtab_end\n"
            "    dq __tatum_strtab_start\n    dq __tatum_strtab_end\n", encoding="utf-8")
        ra_obj = tmp / "refl_a.obj"
        rb_obj = tmp / "refl_b.obj"
        for src, obj in ((rsrc_a, ra_obj), (rsrc_b, rb_obj)):
            p = run([args.tatum, "-f", "win64", "-o", str(obj), str(src)])
            if p.returncode != 0:
                print("link_pe64_e2e: reflect 汇编失败\n%s\n%s" % (p.stdout, p.stderr))
                return 1
        rexe = tmp / "refl.exe"
        p = run([args.link, "-o", str(rexe), "-e", "start", str(ra_obj), str(rb_obj)])
        assert p.returncode == 0, "reflect PE 链接失败\n%s\n%s" % (p.stdout, p.stderr)
        rdata = rexe.read_bytes()
        rpe = u32(rdata, 0x3C)
        ropt = rpe + 24
        roptsz = u16(rdata, rpe + 20)
        rnsec = u16(rdata, rpe + 6)
        rsh = ropt + roptsz
        rimg = u64(rdata, ropt + 24)
        secs = []
        for i in range(rnsec):
            b = rsh + i * 40
            secs.append({
                "name": rdata[b:b + 8].rstrip(b"\0").decode("ascii", "replace"),
                "rva": u32(rdata, b + 12),
                "raw": u32(rdata, b + 20),
                "vsize": u32(rdata, b + 8),
                "chars": u32(rdata, b + 36),
            })
        names = [s["name"] for s in secs]
        assert names == [".text", ".tatum.s", ".tatum.s", ".data"], names
        rtext = secs[0]
        rsym = secs[1]
        rstr = secs[2]
        rdat = secs[3]
        assert rsym["chars"] == 0x40000040 and rstr["chars"] == 0x40000040, \
            (hex(rsym["chars"]), hex(rstr["chars"]))
        assert rsym["vsize"] == 48 and rstr["vsize"] == 9, (rsym["vsize"], rstr["vsize"])
        assert rdata[rstr["raw"]:rstr["raw"] + rstr["vsize"]] == b"foo\x00beta\x00"
        so = rsym["raw"]
        assert u64(rdata, so) == rimg + rtext["rva"] + 1, hex(u64(rdata, so))
        assert u64(rdata, so + 8) == rimg + rtext["rva"] + 2
        assert u32(rdata, so + 16) == 0 and u32(rdata, so + 20) == 0
        assert u64(rdata, so + 24) == rimg + rtext["rva"] + 16, hex(u64(rdata, so + 24))
        assert u64(rdata, so + 32) == rimg + rtext["rva"] + 17
        assert u32(rdata, so + 40) == 4 and u32(rdata, so + 44) == 0
        doff = rdat["raw"]
        assert [u64(rdata, doff + k * 8) for k in range(4)] == [
            rimg + rsym["rva"], rimg + rsym["rva"] + rsym["vsize"],
            rimg + rstr["rva"], rimg + rstr["rva"] + rstr["vsize"]]

    print("link_pe64_e2e: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
