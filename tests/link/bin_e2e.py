#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""tatum-link 平二进制输出端到端测试（TC-392 / ADR-0246）。

所有宿主做结构/字节 Golden，不涉及宿主运行：用 tatum -f elf64 现场汇编夹具，
tatum-link --oformat=binary 链接为平镜像，逐字节核对 .text/.rodata/.data 的
布局顺序、对齐填充、绝对重定位回填与 .bss 省略；再以 --section-first .multiboot
把 Multiboot2 magic 顶到文件偏移 0；最后核对 --oformat=binary 的负例门禁
（-l/--dynamic-linker/--subsystem/--lma-base/Mach-O/OMF 以 LK009 退出码 2，
缺失的 --section-first 节以 LK009 退出码 1）。

另含 P29-M2 / TC-396 的下游消费护栏：把 matum 真实引导链接的多个特征合并成一个
夹具——多 .o + 高半核基址 + .multiboot 顶置 + 边界符号（_end）与跨模块符号（_start）
回填——逐字节锁定布局与 .bss 省略。
"""

import argparse
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

SKIP = 77


def le64(v):
    return struct.pack("<Q", v)


def run(cmd):
    return subprocess.run(cmd, capture_output=True, text=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--link", required=True)
    args = ap.parse_args()

    if not Path(args.tatum).is_file() or not Path(args.link).is_file():
        print("bin_e2e: 缺少 tatum 或 tatum-link，跳过")
        return SKIP

    with tempfile.TemporaryDirectory(prefix="tatum-link-bin-") as tmp:
        tmp = Path(tmp)

        def asm(name, text):
            path = tmp / name
            path.write_text(text, encoding="utf-8")
            obj = tmp / (name + ".o")
            p = run([args.tatum, "-f", "elf64", "-o", str(obj), str(path)])
            assert p.returncode == 0, "汇编 %s 失败\n%s\n%s" % (name, p.stdout, p.stderr)
            return obj

        def link(out, *extra, objs):
            cmd = [args.link, "--oformat=binary", "-o", str(out), *extra]
            cmd += [str(o) for o in objs]
            return run(cmd)

        def coff(name, source):
            path = tmp / (name + ".asm")
            path.write_text(source, encoding="utf-8")
            obj = tmp / (name + ".obj")
            p = run([args.tatum, "-f", "win64", "-o", str(obj), str(path)])
            assert p.returncode == 0, p.stderr
            return obj

        code = coff("kex_code", "bits 64\nsection .text\nglobal _start\n"
                    "extern worker\nextern message\n_start:\n"
                    "call worker\nlea rax, [rel message]\nret\n")
        data = coff("kex_data", "bits 64\nsection .text\nglobal worker\nworker: ret\n"
                    "section .rdata\nglobal message\nmessage: db 42\n"
                    "section .data\ndb 7\nsection .bss\nresb 32\n")
        kex = tmp / "test.kex"
        cmd = [args.link, "--target=kex", "--image-base=0x400000", "-e", "_start",
               "-o", str(kex), str(code), str(data)]
        p = run(cmd)
        assert p.returncode == 0, p.stderr
        image = kex.read_bytes()
        magic, major, minor, arch, kind, flags, entry, so, count, stride, do, dc, ds, base, shift, crc = (
            struct.unpack_from("<IHHHHIQQIIQIIQII", image))
        assert (magic, major, minor, arch, kind, flags) == (0x58454B7F, 2, 0, 1, 1, 0x32)
        assert (base, shift, so, stride, dc, ds) == (0x400000, 12, 72, 48, 0, 24)
        assert zlib.crc32(image[:68] + b"\0" * 4) == crc
        segments = [struct.unpack_from("<IIQQQQQ", image, so + i * stride) for i in range(count)]
        assert [s[1] for s in segments] == [5, 1, 3]
        assert all(s[0] == 1 and s[2] % 4096 == 0 and s[3] % 4096 == 0
                   and s[4] <= s[5] and s[6] == 4096 for s in segments)
        text_seg, ro_seg, rw_seg = segments
        assert entry == text_seg[3]
        text = image[text_seg[2]:text_seg[2] + text_seg[4]]
        assert text[0] == 0xE8 and 5 + struct.unpack_from("<i", text, 1)[0] == 16
        assert text[16] == 0xC3
        assert text[5:8] == b"\x48\x8d\x05"
        assert entry + 12 + struct.unpack_from("<i", text, 8)[0] == ro_seg[3]
        assert image[ro_seg[2]] == 42 and image[rw_seg[2]] == 7
        assert rw_seg[5] >= rw_seg[4] + 32
        assert run(cmd).returncode == 0 and kex.read_bytes() == image
        p = run(cmd[:-1])
        assert p.returncode == 1 and p.stderr
        p = run(cmd + ["-l", "missing"])
        assert p.returncode != 0 and p.stderr
        absolute = coff("kex_absolute", "bits 64\nextern _start\nsection .data\ndq _start\n")
        p = run(cmd + [str(absolute)])
        assert p.returncode != 0 and "RIP-relative" in p.stderr
        wx = tmp / "wx.obj"
        raw = bytearray(code.read_bytes())
        nsections = struct.unpack_from("<H", raw, 2)[0]
        optsize = struct.unpack_from("<H", raw, 16)[0]
        for i in range(nsections):
            off = 20 + optsize + 40 * i
            if raw[off:off + 5] == b".text":
                flags = struct.unpack_from("<I", raw, off + 36)[0]
                struct.pack_into("<I", raw, off + 36, flags | 0x80000000)
                break
        else:
            raise AssertionError("missing .text section")
        wx.write_bytes(raw)
        p = run(cmd[:-2] + [str(wx), str(data)])
        assert p.returncode != 0 and "writable and executable" in p.stderr

        # 两个模块：a.o 只有 .text；b.o 有 .rodata/.data/.bss 且以绝对地址
        # 引用 _start（跨模块重定位）。合并后布局应为
        #   .text(1B) @0 → pad 7 → .rodata(3B) @8 → pad 5 → .data(8B) @16
        # 其中 .data 回填 image_base + rva(_start)=0；.bss(16B) 只占内存。
        a = asm("a.asm", "bits 64\nsection .text\nglobal _start\n_start:\n    ret\n")
        b = asm(
            "b.asm",
            "bits 64\nextern _start\n"
            "section .rodata\nconst: db 0xAA, 0xBB, 0xCC\n"
            "section .data\nptr: dq _start\n"
            "section .bss\nbuf: resb 16\n",
        )

        # 低半核 0x100000：绝对地址回填为 0x100000。
        lo = tmp / "lo.bin"
        p = link(lo, "--image-base", "0x100000", objs=[a, b])
        assert p.returncode == 0, "低半核链接失败\n%s\n%s" % (p.stdout, p.stderr)
        data = lo.read_bytes()
        want = (b"\xC3" + b"\x00" * 7 + b"\xAA\xBB\xCC" + b"\x00" * 5
                + le64(0x100000))
        assert data == want, "低半核镜像不符：%s" % data.hex()
        # .bss 不写文件：镜像长度止于 .data 结尾（24），不含 16B 的 .bss。
        assert len(data) == 24, "镜像应不含 .bss 字节，实际 %d" % len(data)

        # 高半核 0xFFFFFFFF80100000：布局不变，仅 .data 绝对地址不同。
        hi = tmp / "hi.bin"
        p = link(hi, "--image-base", "0xFFFFFFFF80100000", objs=[a, b])
        assert p.returncode == 0, "高半核链接失败\n%s\n%s" % (p.stdout, p.stderr)
        hdata = hi.read_bytes()
        hwant = (b"\xC3" + b"\x00" * 7 + b"\xAA\xBB\xCC" + b"\x00" * 5
                 + le64(0xFFFFFFFF80100000))
        assert hdata == hwant, "高半核镜像不符：%s" % hdata.hex()

        # 可复现：同一输入两次链接逐字节一致。
        lo2 = tmp / "lo2.bin"
        p = link(lo2, "--image-base", "0x100000", objs=[a, b])
        assert p.returncode == 0
        assert lo.read_bytes() == lo2.read_bytes(), "两次链接产物不一致"

        # --section-first .multiboot：magic 0xE85250D6 位于文件偏移 0。
        # 布局：.multiboot(4B) @0 → pad 12（.text 对齐 16）→ .text(1B) @16
        # → pad 7 → .data(8B) @24，其中 .data 回填 _end = image_base+32。
        mb = asm(
            "mb.asm",
            "bits 64\nextern _end\n"
            "section .multiboot\nmb_magic: dd 0xE85250D6\n"
            "section .text\nglobal _start\n_start:\n    ret\n"
            "section .data\npend: dq _end\n",
        )
        mbin = tmp / "mb.bin"
        p = link(mbin, "--image-base", "0x100000", "--section-first",
                 ".multiboot", objs=[mb])
        assert p.returncode == 0, "section-first 链接失败\n%s\n%s" % (p.stdout, p.stderr)
        mdata = mbin.read_bytes()
        assert mdata[:4] == b"\xD6\x50\x52\xE8", \
            "Multiboot2 magic 应在偏移 0：%s" % mdata[:4].hex()
        mwant = (b"\xD6\x50\x52\xE8" + b"\x00" * 12 + b"\xC3" + b"\x00" * 7
                 + le64(0x100020))
        assert mdata == mwant, "section-first 镜像不符：%s" % mdata.hex()
        assert len(mdata) == 32, "section-first 镜像长度应为 32，实际 %d" % len(mdata)

        # TC-396 / P29-M2：下游消费护栏——多 .o + 高半核 + .multiboot 顶置 +
        # 边界符号的唯一组合（matum 真实引导链接形态）。boot.o 提供 .multiboot 与
        # _start，kern.o 提供 kmain 与以 _end/_start 绝对地址回填的 .data；两个
        # .text 输入各自按 16 对齐，.bss 只占内存不写文件。按 ADR-0246 D3 手工推导：
        #   .multiboot(4B)@0 → pad → .text@16(boot C3) → .text@32(kern C3)
        #   → pad → .data@40(dq _end, dq _start) → .bss@56(16B，仅内存)
        # 故 _end = base+72 = 0x...0048，_start = base+16 = 0x...0010，文件长 56。
        kbase = "0xFFFFFFFF80100000"
        boot = asm(
            "boot.asm",
            "bits 64\nglobal _start\n"
            "section .multiboot\nmb_magic: dd 0xE85250D6\n"
            "section .text\n_start:\n    ret\n",
        )
        kern = asm(
            "kern.asm",
            "bits 64\nglobal kmain\nextern _end\nextern _start\n"
            "section .text\nkmain:\n    ret\n"
            "section .data\nendptr: dq _end\nstartptr: dq _start\n"
            "section .bss\n    resb 16\n",
        )
        kbin = tmp / "kernel.bin"
        p = link(kbin, "--image-base", kbase, "--section-first",
                 ".multiboot", objs=[boot, kern])
        assert p.returncode == 0, "合并形态链接失败\n%s\n%s" % (p.stdout, p.stderr)
        kdata = kbin.read_bytes()
        assert kdata[:4] == b"\xD6\x50\x52\xE8", \
            "Multiboot2 magic 应在偏移 0：%s" % kdata[:4].hex()
        kwant = (b"\xD6\x50\x52\xE8" + b"\x00" * 12
                 + b"\xC3" + b"\x00" * 15
                 + b"\xC3" + b"\x00" * 7
                 + le64(0xFFFFFFFF80100000 + 72)
                 + le64(0xFFFFFFFF80100000 + 16))
        assert kdata == kwant, "合并形态镜像不符：%s" % kdata.hex()
        # .bss（16B）不写文件：文件止于 .data 结尾（56）。
        assert len(kdata) == 56, "合并形态镜像应止于 .data（56B），实际 %d" % len(kdata)

        # 负例：-l 库、--dynamic-linker、--subsystem、--lma-base → LK009/2。
        for label, extra in (
            ("-l", ["-l", "nosuchlib"]),
            ("--dynamic-linker", ["--dynamic-linker", "/x"]),
            ("--subsystem", ["--subsystem", "console"]),
            ("--lma-base", ["--lma-base", "0x1000"]),
        ):
            p = link(tmp / "neg.bin", *extra, objs=[a])
            assert p.returncode == 2 and "LK009" in p.stderr, \
                "%s 应报 LK009/2：rc=%d %s" % (label, p.returncode, p.stderr)

        # 负例：Mach-O / OMF 输入被拒 → LK009/2。
        mo = tmp / "mo.asm"
        mo.write_text("bits 64\nglobal _start\nsection .text\n_start:\n    ret\n",
                      encoding="utf-8")
        moobj = tmp / "mo.o"
        p = run([args.tatum, "-f", "macho64", "-o", str(moobj), str(mo)])
        assert p.returncode == 0
        p = link(tmp / "mo.bin", objs=[moobj])
        assert p.returncode == 2 and "LK009" in p.stderr, \
            "Mach-O 输入应报 LK009/2：rc=%d %s" % (p.returncode, p.stderr)

        oo = tmp / "omf.asm"
        oo.write_text("bits 16\nsection .text\nglobal start\nstart:\n    ret\n",
                      encoding="utf-8")
        ooobj = tmp / "omf.o"
        p = run([args.tatum, "-f", "omf", "-o", str(ooobj), str(oo)])
        assert p.returncode == 0
        p = link(tmp / "omf.bin", objs=[ooobj])
        assert p.returncode == 2 and "LK009" in p.stderr, \
            "OMF 输入应报 LK009/2：rc=%d %s" % (p.returncode, p.stderr)

        # 负例：--section-first 名字未命中任何节 → LK009（语义错误，退出码 1）。
        p = link(tmp / "miss.bin", "--section-first", ".nope", objs=[a])
        assert p.returncode == 1 and "LK009" in p.stderr, \
            "缺失 --section-first 节应报 LK009/1：rc=%d %s" % (p.returncode, p.stderr)

        # -e 对 binary 可选：不带 -e 已在上文正例通过；带 -e 也能解析。
        p = run([args.link, "--oformat=binary", "-o", str(tmp / "entry.bin"),
                 "-e", "_start", str(a)])
        assert p.returncode == 0, "-e 应可解析入口：%s" % p.stderr

        # 未带 --oformat=binary 时 --section-first 被拒 → LK009/2。
        p = run([args.link, "-o", str(tmp / "nosf.bin"), "-e", "_start",
                 "--section-first", ".text", str(a)])
        assert p.returncode == 2 and "LK009" in p.stderr, \
            "无 --oformat=binary 的 --section-first 应报 LK009/2：rc=%d %s" % (
                p.returncode, p.stderr)

        # TC-402 / ADR-0251：reflect 元数据在平二进制下的整镜像 Golden。
        # obj1：.text = C3 90 C3（_start@0, alpha@1, alpha_end@2）；obj2：.text =
        # 90 90（beta@0, beta_end@1，按 16 对齐到合并 .text 偏移 16），.data
        # 四个 qword 引用边界符号。合并布局：.text@0(18B) → pad 6 →
        # .tatum.symtab@24(2×24B) → .tatum.strtab@72(11B) → pad 5 →
        # .data@88(32B)，镜像共 120 字节。
        ra = asm(
            "refl_a.asm",
            "bits 64\nglobal _start\n"
            "section .text\n_start:\n    ret\nalpha:\n    nop\nalpha_end:\n    ret\n"
            "reflect alpha, alpha_end\n",
        )
        rb = asm(
            "refl_b.asm",
            "bits 64\nglobal beta\n"
            "extern __tatum_symtab_start\nextern __tatum_symtab_end\n"
            "extern __tatum_strtab_start\nextern __tatum_strtab_end\n"
            "section .text\nbeta:\n    nop\nbeta_end:\n    nop\n"
            "reflect beta, beta_end\n"
            "section .data\nwalk:\n"
            "    dq __tatum_symtab_start\n    dq __tatum_symtab_end\n"
            "    dq __tatum_strtab_start\n    dq __tatum_strtab_end\n",
        )
        refl_bin = tmp / "refl.bin"
        p = link(refl_bin, objs=[ra, rb])
        assert p.returncode == 0, "reflect 链接失败\n%s\n%s" % (p.stdout, p.stderr)
        rdata = refl_bin.read_bytes()
        rwant = (b"\xC3\x90\xC3" + b"\x00" * 13 + b"\x90\x90" + b"\x00" * 6
                 + le64(1) + le64(2) + struct.pack("<II", 0, 0)
                 + le64(16) + le64(17) + struct.pack("<II", 6, 0)
                 + b"alpha\x00beta\x00" + b"\x00" * 5
                 + le64(24) + le64(72) + le64(72) + le64(83))
        assert rdata == rwant, "reflect 镜像不符：%s" % rdata.hex()
        assert len(rdata) == 120, "reflect 镜像应为 120 字节，实际 %d" % len(rdata)

        # 负例：畸形 reflect 元数据（name_off 越界）→ LK008（退出码 1）。
        bad = bytearray(ra.read_bytes())
        bshoff = struct.unpack_from("<Q", bad, 40)[0]
        bshnum = struct.unpack_from("<H", bad, 60)[0]
        bshstr = struct.unpack_from("<H", bad, 62)[0]
        bsh = [struct.unpack_from("<IIQQQQIIQQ", bad, bshoff + i * 64)
               for i in range(bshnum)]
        btab = bsh[bshstr][4]
        for s in bsh:
            nm_end = bad.index(b"\0", btab + s[0])
            if bad[btab + s[0]:nm_end] == b".tatum.symtab":
                struct.pack_into("<I", bad, s[4] + 16, 0xFFFF)
        badobj = tmp / "refl_bad.o"
        badobj.write_bytes(bytes(bad))
        p = link(tmp / "refl_bad.bin", objs=[badobj, rb])
        assert p.returncode == 1 and "LK008" in p.stderr, (p.returncode, p.stderr)

    print("bin_e2e: 平二进制正例与负例全部通过")
    return 0


if __name__ == "__main__":
    sys.exit(main())
