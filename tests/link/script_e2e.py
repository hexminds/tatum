#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""tatum-link linker script and --keep-section end-to-end test (TC-463 / ADR-0279).

All expectations are derived by hand from the ADR-0279 script semantics and the
section/symbol sizes of the assembled input objects; no external linker is used
as an oracle. Runs on every host with structural/byte assertions only.
"""

import argparse
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

SKIP = 77
PT_LOAD = 1
PT_GNU_STACK = 0x6474E551


def u16(b, off):
    return struct.unpack_from("<H", b, off)[0]


def u32(b, off):
    return struct.unpack_from("<I", b, off)[0]


def u64(b, off):
    return struct.unpack_from("<Q", b, off)[0]


def run(cmd):
    return subprocess.run(cmd, capture_output=True, text=True)


def elf_sections(data):
    """Return (is32, sections) for an ET_REL ELF32/ELF64 object."""
    assert data[:4] == b"\x7fELF", "missing ELF magic"
    is32 = data[4] == 1
    if is32:
        shoff = u32(data, 32)
        shentsize = u16(data, 46)
        shnum = u16(data, 48)
        shstrndx = u16(data, 50)
    else:
        shoff = u64(data, 40)
        shentsize = u16(data, 58)
        shnum = u16(data, 60)
        shstrndx = u16(data, 62)
    raw = []
    for i in range(shnum):
        base = shoff + i * shentsize
        if is32:
            raw.append({
                "name_off": u32(data, base),
                "type": u32(data, base + 4),
                "flags": u32(data, base + 8),
                "addr": u32(data, base + 12),
                "offset": u32(data, base + 16),
                "size": u32(data, base + 20),
                "link": u32(data, base + 24),
                "align": u32(data, base + 32),
                "entsize": u32(data, base + 36),
            })
        else:
            raw.append({
                "name_off": u32(data, base),
                "type": u32(data, base + 4),
                "flags": u64(data, base + 8),
                "addr": u64(data, base + 16),
                "offset": u64(data, base + 24),
                "size": u64(data, base + 32),
                "link": u32(data, base + 40),
                "align": u64(data, base + 48),
                "entsize": u64(data, base + 56),
            })
    shstr = raw[shstrndx]
    strtab = data[shstr["offset"]:shstr["offset"] + shstr["size"]]

    def cstr(off):
        end = strtab.index(b"\0", off)
        return strtab[off:end].decode("ascii", "replace")

    secs = []
    for sh in raw:
        sh = dict(sh)
        sh["name"] = cstr(sh["name_off"]) if sh["name_off"] < len(strtab) else ""
        secs.append(sh)
    return is32, secs


def elf_symbols(data):
    """Return {name: (shndx, value)} for an ET_REL ELF32/ELF64 object."""
    _, secs = elf_sections(data)
    symtab = next(s for s in secs if s["type"] == 2)
    strsec = secs[symtab["link"]]
    strtab = data[strsec["offset"]:strsec["offset"] + strsec["size"]]
    is32 = data[4] == 1
    entsize = 16 if is32 else 24
    out = {}
    for off in range(symtab["offset"], symtab["offset"] + symtab["size"], entsize):
        name_off = u32(data, off)
        end = strtab.index(b"\0", name_off)
        name = strtab[name_off:end].decode("ascii", "replace")
        shndx = u16(data, off + (12 if is32 else 16))
        value = u32(data, off + (8 if is32 else 8))
        if not is32:
            value = u64(data, off + 8)
        if name:
            out[name] = (shndx, value)
    return out


def align_up(v, a):
    return (v + a - 1) // a * a


def max_align(*vals):
    a = 1
    for v in vals:
        if v and v > a:
            a = v
    return a


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--link", required=True)
    args = ap.parse_args()

    if not Path(args.tatum).is_file() or not Path(args.link).is_file():
        print("link_script_e2e: missing tatum or tatum-link, skipping")
        return SKIP

    with tempfile.TemporaryDirectory(prefix="tatum-link-script-") as tmp:
        tmp = Path(tmp)

        def asm(name, text, fmt="elf64"):
            src = tmp / (name + ".asm")
            src.write_text(text, encoding="utf-8")
            obj = tmp / (name + ".o")
            p = run([args.tatum, "-f", fmt, "-o", str(obj), str(src)])
            assert p.returncode == 0, "assemble %s failed\n%s\n%s" % (name, p.stdout, p.stderr)
            return obj

        def script(name, text):
            path = tmp / (name + ".ld")
            path.write_text(text, encoding="utf-8")
            return path

        def link(out, *extra, objs, expect_rc=0, expect_code=None):
            cmd = [args.link, "-o", str(out), *extra, *[str(o) for o in objs]]
            p = run(cmd)
            assert p.returncode == expect_rc, "link failed: %s\n%s\n%s" % (
                " ".join(cmd), p.stdout, p.stderr)
            if expect_code:
                assert expect_code in p.stderr, "expected %s in: %s" % (expect_code, p.stderr)
            return p

        # ------------------------------------------------------------------
        # 1. ELF64 script: high-half VMA, low LMA, symbol assignments,
        #    relocations, per-section PT_LOAD, exact file offsets.
        # ------------------------------------------------------------------
        a_obj = asm("s_a", """bits 64
section .text
global _start
extern stack_top
extern data_val
_start:
    mov rax, stack_top
    mov rbx, data_val
    lea rcx, [rel _start]
    ret
section .rodata
db 0x11, 0x22, 0x33, 0x44
""")
        b_obj = asm("s_b", """bits 64
section .data
global data_val
data_val: dq 0x1122334455667788
section .bss
resb 16
""")
        a_bytes = a_obj.read_bytes()
        b_bytes = b_obj.read_bytes()
        _, a_secs = elf_sections(a_bytes)
        _, b_secs = elf_sections(b_bytes)
        a_text = next(s for s in a_secs if s["name"] == ".text")
        a_ro = next(s for s in a_secs if s["name"] == ".rodata")
        b_data = next(s for s in b_secs if s["name"] == ".data")
        b_bss = next(s for s in b_secs if s["name"] == ".bss")

        text_vma = 0xFFFFFFFF80001000
        stack_top = text_vma + a_text["size"] + 0x2000
        ro_vma = align_up(text_vma + a_text["size"], max_align(a_ro["align"]))
        data_vma = align_up(ro_vma + a_ro["size"], max_align(b_data["align"]))
        data_lma = 0x100000
        bss_vma = align_up(data_vma + b_data["size"], max_align(b_bss["align"]))
        expected = [
            (".text", text_vma, text_vma, a_text["size"], False, 6),
            (".rodata", ro_vma, ro_vma, a_ro["size"], False, 2),
            (".data", data_vma, data_lma, b_data["size"], False, 3),
            (".bss", bss_vma, bss_vma, b_bss["size"], True, 3),
        ]
        ld = script("elf64", """/* comment */
ENTRY(_start)
SECTIONS {
  . = 0xFFFFFFFF80000000;
  .text 0xFFFFFFFF80001000 : { *(.text) }
  stack_top = . + 0x2000;
  .rodata : { *(.rodata) }
  .data AT(0x100000) : { *(.data) }
  .bss : { *(.bss) }
}
""")
        out64 = tmp / "elf64.img"
        link(out64, "-T", str(ld), objs=[a_obj, b_obj])
        img = out64.read_bytes()
        assert run([args.link, "-o", str(out64), "-T", str(ld), str(a_obj), str(b_obj)]).returncode == 0
        assert out64.read_bytes() == img, "ELF64 script output is not reproducible"
        assert img[:4] == b"\x7fELF" and img[4] == 2
        assert u16(img, 16) == 2 and u16(img, 18) == 62
        assert u64(img, 24) == text_vma, "e_entry must be ENTRY(_start) VMA"
        phoff, shoff = u64(img, 32), u64(img, 40)
        phnum, phentsize = u16(img, 56), u16(img, 54)
        shnum, shentsize, shstrndx = u16(img, 60), u16(img, 58), u16(img, 62)
        phdrs = [struct.unpack_from("<IIQQQQQQ", img, phoff + i * phentsize) for i in range(phnum)]
        loads = [p for p in phdrs if p[0] == PT_LOAD]
        assert len(loads) == 4 and phdrs[-1][0] == PT_GNU_STACK, "one PT_LOAD per section + GNU_STACK"
        raw_sh = []
        for i in range(shnum):
            base = shoff + i * shentsize
            raw_sh.append({
                "name_off": u32(img, base), "type": u32(img, base + 4), "flags": u64(img, base + 8),
                "addr": u64(img, base + 16), "offset": u64(img, base + 24),
                "size": u64(img, base + 32), "align": u64(img, base + 48),
            })
        shstr = raw_sh[shstrndx]
        strtab = img[shstr["offset"]:shstr["offset"] + shstr["size"]]

        def shname(off):
            return strtab[off:strtab.index(b"\0", off)].decode("ascii")

        names = [shname(s["name_off"]) for s in raw_sh]
        assert names[0] == "" and names[-1] == ".shstrtab"
        assert names[1:-1] == [e[0] for e in expected], "section headers must follow script order"
        file_cursor = 64 + phnum * phentsize
        for idx, (name, vma, lma, size, nobits, flags) in enumerate(expected):
            sh = raw_sh[idx + 1]
            ph = loads[idx]
            p_align_eff = sh["align"] or 1
            if nobits:
                file_off = align_up(file_cursor, p_align_eff)
            elif p_align_eff > 0x1000:
                file_off = align_up(file_cursor, max(p_align_eff, 0x1000))
            else:
                file_off = align_up(file_cursor, 0x1000) + (vma & 0xFFF)
                file_cursor = file_off + size
            assert sh["addr"] == vma and sh["size"] == size and sh["offset"] == file_off, name
            assert sh["flags"] == flags, name
            assert sh["type"] == (8 if nobits else 1), name
            assert ph[2] == file_off and ph[3] == vma and ph[4] == lma, name
            assert ph[5] == (0 if nobits else size) and ph[6] == size and ph[7] == 0x1000, name
            assert ph[1] == (4 | (2 if flags & 1 else 0) | (1 if flags & 4 else 0)), name
            if name == ".text":
                # Relocated immediate fields are asserted separately below.
                obj_text = a_bytes[a_text["offset"]:a_text["offset"] + a_text["size"]]
                out_text = img[file_off:file_off + size]
                assert out_text[:2] == obj_text[:2]
                assert out_text[10:12] == obj_text[10:12]
                assert out_text[20:23] == obj_text[20:23]
                assert out_text[27:] == obj_text[27:]
            elif name == ".rodata":
                assert img[file_off:file_off + size] == a_bytes[
                    a_ro["offset"]:a_ro["offset"] + a_ro["size"]], name
            elif name == ".data":
                assert img[file_off:file_off + size] == b_bytes[
                    b_data["offset"]:b_data["offset"] + b_data["size"]], name
        text_off = loads[0][2]
        assert u64(img, text_off + 2) == stack_top, "mov rax, stack_top immediate"
        assert u64(img, text_off + 12) == data_vma, "mov rbx, data_val immediate"
        assert struct.unpack_from("<i", img, text_off + 23)[0] == -27, "lea rcx, [rel _start]"

        # ------------------------------------------------------------------
        # 2. ELF32 script.
        # ------------------------------------------------------------------
        e32 = asm("s32", """bits 32
section .text
global _start
_start:
    mov eax, marker
    ret
section .data
global marker
marker: dd 0x12345678
""", fmt="elf32")
        e32_bytes = e32.read_bytes()
        _, e32_secs = elf_sections(e32_bytes)
        t32 = next(s for s in e32_secs if s["name"] == ".text")
        d32 = next(s for s in e32_secs if s["name"] == ".data")
        ld32 = script("elf32", """ENTRY(_start)
SECTIONS {
  .text 0x08048000 : { *(.text) }
  .data 0x08049000 AT(0x1000) : { *(.data) }
}
""")
        out32 = tmp / "elf32.img"
        link(out32, "-T", str(ld32), objs=[e32])
        img = out32.read_bytes()
        assert img[4] == 1 and u16(img, 16) == 2 and u16(img, 18) == 3
        assert u32(img, 24) == 0x08048000
        phoff, shoff = u32(img, 28), u32(img, 32)
        phnum = u16(img, 44)
        loads = [struct.unpack_from("<IIIIIIII", img, phoff + i * 32)
                 for i in range(phnum) if u32(img, phoff + i * 32) == PT_LOAD]
        assert len(loads) == 2
        assert (loads[0][2], loads[0][3], loads[0][4]) == (0x08048000, 0x08048000, t32["size"])
        assert (loads[1][2], loads[1][3], loads[1][4]) == (0x08049000, 0x1000, d32["size"])
        assert u32(img, loads[0][1] + 1) == 0x08049000

        # ------------------------------------------------------------------
        # 3. Flat binary script with AT(LMA) gap and VMA-based relocations.
        # ------------------------------------------------------------------
        ld_bin = script("bin", """ENTRY(_start)
SECTIONS {
  . = 0x1000;
  .text : { *(.text) }
  stack_top = . + 0x2000;
  .rodata : { *(.rodata) }
  .data AT(0x2000) : { *(.data) }
  .bss : { *(.bss) }
}
""")
        outbin = tmp / "bin.img"
        link(outbin, "--oformat=binary", "-T", str(ld_bin), objs=[a_obj, b_obj])
        raw = outbin.read_bytes()
        bin_ro_vma = align_up(0x1000 + a_text["size"], max_align(a_ro["align"]))
        bin_data_vma = align_up(bin_ro_vma + a_ro["size"], max_align(b_data["align"]))
        bin_stack_top = 0x1000 + a_text["size"] + 0x2000
        assert len(raw) == 0x1000 + b_data["size"], "binary LMA gap is zero-filled"
        obj_text = a_bytes[a_text["offset"]:a_text["offset"] + a_text["size"]]
        assert raw[:2] == obj_text[:2]
        assert raw[10:12] == obj_text[10:12]
        assert raw[20:23] == obj_text[20:23]
        assert raw[27:a_text["size"]] == obj_text[27:a_text["size"]]
        assert u64(raw, 2) == bin_stack_top, "binary script VMA relocation"
        assert u64(raw, 12) == bin_data_vma, "binary relocation uses VMA, not LMA"
        assert raw[0x1000:0x1000 + b_data["size"]] == b_bytes[
            b_data["offset"]:b_data["offset"] + b_data["size"]]

        # ------------------------------------------------------------------
        # 4. --keep-section without -T: real name + __start_/__stop_ symbols.
        # ------------------------------------------------------------------
        k_obj = asm("keep", """bits 64
section .text
global _start
extern __start_drivers
extern __stop_drivers
_start:
    mov rax, __start_drivers
    mov rbx, __stop_drivers
    ret
section .drivers
db 0xAA, 0xBB, 0xCC, 0xDD
""")
        k_bytes = k_obj.read_bytes()
        _, k_secs = elf_sections(k_bytes)
        k_text = next(s for s in k_secs if s["name"] == ".text")
        k_drv = next(s for s in k_secs if s["name"] == ".drivers")
        k_out = tmp / "keep.bin"
        link(k_out, "--oformat=binary", "--keep-section", ".drivers",
             "-e", "_start", objs=[k_obj])
        kraw = k_out.read_bytes()
        drv_off = align_up(k_text["size"], max_align(k_drv["align"]))
        assert len(kraw) == drv_off + k_drv["size"]
        assert kraw[drv_off:] == k_bytes[k_drv["offset"]:k_drv["offset"] + k_drv["size"]]
        assert u64(kraw, 2) == drv_off, "__start_drivers"
        assert u64(kraw, 12) == drv_off + k_drv["size"], "__stop_drivers"

        k_elf = tmp / "keep.elf"
        link(k_elf, "--keep-section", ".drivers", "-e", "_start", objs=[k_obj])
        kimg = k_elf.read_bytes()
        kshoff, kshnum, kshentsize, kshstrndx = (u64(kimg, 40), u16(kimg, 60),
                                                 u16(kimg, 58), u16(kimg, 62))
        kraw_sh = []
        for i in range(kshnum):
            base = kshoff + i * kshentsize
            kraw_sh.append({"name_off": u32(kimg, base), "addr": u64(kimg, base + 16),
                            "size": u64(kimg, base + 32)})
        shstr_off = kshoff + kshstrndx * kshentsize
        kstr_off, kstr_size = u64(kimg, shstr_off + 24), u64(kimg, shstr_off + 32)
        kstrtab = kimg[kstr_off:kstr_off + kstr_size]
        knames = [kstrtab[s["name_off"]:kstrtab.index(b"\0", s["name_off"])].decode("ascii")
                  for s in kraw_sh]
        assert ".drivers" in knames, "kept section must keep its real name in ELF"
        kidx = knames.index(".drivers")
        drv_addr = kraw_sh[kidx]["addr"]
        # Read the relocated immediates using the .text file offset.
        tsh = kraw_sh[knames.index(".text")]
        tsh_base = kshoff + knames.index(".text") * kshentsize
        text_file_off = u64(kimg, tsh_base + 24)
        assert u64(kimg, text_file_off + 2) == drv_addr, "__start_drivers in ELF"
        assert u64(kimg, text_file_off + 12) == drv_addr + kraw_sh[kidx]["size"], "__stop_drivers"

        # --keep-section combined with -T: same-named output section required.
        ld_keep = script("keep_ld", """ENTRY(_start)
SECTIONS {
  .text 0x1000 : { *(.text) }
  .drivers 0x2000 : { *(.drivers) }
}
""")
        out_both = tmp / "keep_ld.bin"
        link(out_both, "--oformat=binary", "-T", str(ld_keep),
             "--keep-section", ".drivers", objs=[k_obj])
        assert u64(out_both.read_bytes(), 2) == 0x2000
        assert u64(out_both.read_bytes(), 12) == 0x2000 + k_drv["size"]

        # ------------------------------------------------------------------
        # 5. Negative paths: LK031, LK032, LK033, LK008, LK009, LK010, LK004.
        #    Each case routes every input section so the intended check fires.
        # ------------------------------------------------------------------
        t_obj = asm("t_only", """bits 64
section .text
global _start
_start: ret
""")
        full_tail = """  .rodata : { *(.rodata) }
  .data : { *(.data) }
  .bss : { *(.bss) }
}
"""

        def expect_fail(out, code, *extra, objs, rc=1):
            link(out, *extra, objs=objs, expect_rc=rc, expect_code=code)

        bad = tmp / "bad.out"
        expect_fail(bad, "LK031", "-T", str(script("syntax", "SECTIONS { .text : { *(.text) }")),
                    objs=[t_obj])
        expect_fail(bad, "LK031", "-T", str(tmp / "missing.ld"), objs=[t_obj])
        expect_fail(bad, "LK032", "-T", str(script("orphan", """ENTRY(_start)
SECTIONS { .text 0x1000 : { *(.text) } }
""")), objs=[a_obj, b_obj])
        expect_fail(bad, "LK032", "-T", str(script("dup", """ENTRY(_start)
SECTIONS {
  .text 0x1000 : { *(.text) }
  .text 0x2000 : { *(.rodata) }
}
""")), objs=[a_obj, b_obj])
        expect_fail(bad, "LK032", "-T", str(script("mix", """ENTRY(_start)
SECTIONS {
  .all 0x1000 : { *(.text .bss) }
""" + full_tail)), objs=[a_obj, b_obj])
        expect_fail(bad, "LK032", "--oformat=binary", "--keep-section", ".drivers",
                    "--keep-section", "drivers", "-e", "_start", objs=[k_obj])
        expect_fail(bad, "LK032", "-T", str(script("keep_bad", """ENTRY(_start)
SECTIONS {
  .text 0x1000 : { *(.text) }
  .drivers 0x2000 : { *(.text) }
}
""")), "--keep-section", ".drivers", objs=[k_obj])
        expect_fail(bad, "LK033", "-T", str(script("misalign", """ENTRY(_start)
SECTIONS { .text 0x1001 : { *(.text) } }
""")), objs=[t_obj])
        expect_fail(bad, "LK033", "-T", str(script("vma_overlap", """ENTRY(_start)
SECTIONS {
  .text 0x1000 : { *(.text) }
""" + full_tail.replace("  .rodata :", "  .rodata 0x1000 :"))), objs=[a_obj, b_obj])
        expect_fail(bad, "LK033", "-T", str(script("lma_overlap", """ENTRY(_start)
SECTIONS {
  .text 0x1000 : { *(.text) }
""" + full_tail.replace("  .rodata :", "  .rodata 0x2000 AT(0x1000) :"))), objs=[a_obj, b_obj])
        expect_fail(bad, "LK033", "-T", str(script("backwards", """ENTRY(_start)
SECTIONS {
  .text 0x1000 : { *(.text) . = 0x0800; }
}
""")), objs=[t_obj])
        expect_fail(bad, "LK008", "-T", str(script("overflow32", """ENTRY(_start)
SECTIONS {
  .text 0xFFFFFFF0 : { *(.text) }
  .data ALIGN(16) : { *(.data) }
}
""")), "-e", "_start", objs=[e32])
        expect_fail(bad, "LK009", "-T", str(ld), "-T", str(ld), objs=[a_obj, b_obj], rc=2)
        expect_fail(bad, "LK009", "-T", str(ld), "--lma-base=0x1000", objs=[a_obj, b_obj], rc=2)
        expect_fail(bad, "LK009", "-T", str(ld), "-g", objs=[a_obj, b_obj], rc=2)
        expect_fail(bad, "LK009", "-T", str(ld), "--section-first", ".text",
                    "--oformat=binary", objs=[a_obj, b_obj], rc=2)
        expect_fail(bad, "LK009", "--keep-section", "", objs=[k_obj], rc=2)
        expect_fail(bad, "LK009", "-T", str(script("noentry", """SECTIONS {
  .text 0x1000 : { *(.text) }
}
""")), objs=[t_obj], rc=2)
        expect_fail(bad, "LK010", "-T", str(script("undefentry", """ENTRY(no_such_symbol)
SECTIONS { .text 0x1000 : { *(.text) } }
""")), objs=[t_obj])
        expect_fail(bad, "LK004", "-T", str(script("dupstrong", """ENTRY(_start)
SECTIONS {
  .text 0x1000 : { *(.text) }
  _start = 0x2000;
}
""")), objs=[t_obj])
        c_obj = asm("s_coff", """bits 64
section .text
global _start
_start: ret
""", fmt="win64")
        expect_fail(bad, "LK009", "-T", str(ld), "-e", "_start", objs=[c_obj], rc=2)
        expect_fail(bad, "LK009", "--keep-section", ".text", "-e", "_start",
                    objs=[c_obj], rc=2)

    print("link_script_e2e: all cases passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
