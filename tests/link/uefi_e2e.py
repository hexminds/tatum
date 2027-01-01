#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""tatum-link PE UEFI subsystem end-to-end test (TC-499 / ADR-0299).

Assembles a minimal win64 COFF object with `tatum -f win64`, links it with
`tatum-link --subsystem efi_*` and no `-l`, and checks the PE header fields
from the Microsoft PE Format specification: Machine 0x8664, PE32+ magic
0x020B, Subsystem 10/11/12, entry RVA in .text, zero import/IAT directories,
no .idata section and the RELOCS_STRIPPED bit. A second link with --reloc
checks the DIR64 .reloc table. Structural assertions run on every host; no
output is executed.
"""

import argparse
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

SKIP = 77
IMAGE_FILE_RELOCS_STRIPPED = 0x0001
IMAGE_SUBSYSTEM_WINDOWS_GUI = 2
IMAGE_SUBSYSTEM_WINDOWS_CUI = 3
IMAGE_SUBSYSTEM_EFI_APPLICATION = 10
IMAGE_SUBSYSTEM_EFI_BOOT_SERVICE_DRIVER = 11
IMAGE_SUBSYSTEM_EFI_RUNTIME_DRIVER = 12

ASM = (
    "bits 64\n"
    "global EfiMain\n"
    "section .text\n"
    "EfiMain:\n"
    "    mov rax, EfiMain\n"
    "    ret\n"
)


def u16(b, off):
    return struct.unpack_from("<H", b, off)[0]


def u32(b, off):
    return struct.unpack_from("<I", b, off)[0]


def u64(b, off):
    return struct.unpack_from("<Q", b, off)[0]


def run(cmd):
    return subprocess.run(cmd, capture_output=True, text=True)


def parse_pe(data):
    assert data[:2] == b"MZ", "missing MZ signature"
    pe = u32(data, 0x3C)
    assert data[pe:pe + 4] == b"PE\0\0", "missing PE signature"
    coff = pe + 4
    nsec = u16(data, coff + 2)
    optsz = u16(data, coff + 16)
    opt = coff + 20
    magic = u16(data, opt)
    assert magic == 0x20B, "expected PE32+ magic 0x20B, got 0x%x" % magic
    assert optsz == 0xF0, "expected optional header size 0xF0, got 0x%x" % optsz
    dirs = [(u32(data, opt + 112 + 8 * i), u32(data, opt + 112 + 8 * i + 4))
            for i in range(16)]
    sh = opt + optsz
    secs = []
    for i in range(nsec):
        b = sh + 40 * i
        secs.append({
            "name": data[b:b + 8].rstrip(b"\0").decode("ascii", "replace"),
            "vsize": u32(data, b + 8),
            "rva": u32(data, b + 12),
            "rawsize": u32(data, b + 16),
            "rawptr": u32(data, b + 20),
            "chars": u32(data, b + 36),
        })
    return {
        "machine": u16(data, coff),
        "chars": u16(data, coff + 18),
        "magic": magic,
        "entry": u32(data, opt + 16),
        "image_base": u64(data, opt + 24),
        "subsystem": u16(data, opt + 68),
        "dirs": dirs,
        "secs": secs,
    }


def section(pe, name):
    for s in pe["secs"]:
        if s["name"] == name:
            return s
    return None


def link(link_exe, out, obj, *extra):
    return run([link_exe, "-o", str(out), "-e", "EfiMain"] + list(extra) + [str(obj)])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", required=True)
    ap.add_argument("--link", required=True)
    args = ap.parse_args()

    if not Path(args.tatum).is_file() or not Path(args.link).is_file():
        print("uefi_e2e: missing tatum or tatum-link, skipping")
        return SKIP

    with tempfile.TemporaryDirectory(prefix="tatum-uefi-") as tmp:
        tmp = Path(tmp)
        src = tmp / "efi.asm"
        obj = tmp / "efi.obj"
        src.write_text(ASM, encoding="utf-8")
        p = run([args.tatum, "-f", "win64", "-o", str(obj), str(src)])
        if p.returncode != 0:
            print("uefi_e2e: assembly failed\n%s\n%s" % (p.stdout, p.stderr))
            return 1

        # Three EFI subsystem names with no -l libraries: PE32+ header only.
        for name, code in (("efi_application", IMAGE_SUBSYSTEM_EFI_APPLICATION),
                           ("efi_boot_service_driver", IMAGE_SUBSYSTEM_EFI_BOOT_SERVICE_DRIVER),
                           ("efi_runtime_driver", IMAGE_SUBSYSTEM_EFI_RUNTIME_DRIVER)):
            out = tmp / (name + ".efi")
            p = link(args.link, out, obj, "--subsystem", name)
            assert p.returncode == 0, (name, p.returncode, p.stdout, p.stderr)
            data = out.read_bytes()
            pe = parse_pe(data)
            assert pe["machine"] == 0x8664, hex(pe["machine"])
            assert pe["subsystem"] == code, (name, pe["subsystem"], code)
            text = section(pe, ".text")
            assert text is not None, "missing .text"
            assert pe["entry"] == text["rva"], (hex(pe["entry"]), hex(text["rva"]))
            assert pe["dirs"][1] == (0, 0), "import directory must be zero: %r" % (pe["dirs"][1],)
            assert pe["dirs"][12] == (0, 0), "IAT directory must be zero: %r" % (pe["dirs"][12],)
            assert section(pe, ".idata") is None, "unexpected .idata section"
            assert section(pe, ".reloc") is None, "unexpected .reloc section without --reloc"
            assert pe["dirs"][5] == (0, 0), "reloc directory must be zero: %r" % (pe["dirs"][5],)
            assert pe["chars"] & IMAGE_FILE_RELOCS_STRIPPED, hex(pe["chars"])
            assert [s["name"] for s in pe["secs"]] == [".text"], [s["name"] for s in pe["secs"]]
            # mov rax, imm64 (48 B8 + 8-byte absolute VA) + ret (C3).
            code_bytes = data[text["rawptr"]:text["rawptr"] + 11]
            assert code_bytes[:2] == b"\x48\xb8" and code_bytes[10] == 0xC3, code_bytes.hex()
            assert u64(code_bytes, 2) == 0x140000000 + text["rva"], hex(u64(code_bytes, 2))

        # Existing names and the default are unchanged.
        for extra, code in (([], IMAGE_SUBSYSTEM_WINDOWS_CUI),
                            (["--subsystem", "console"], IMAGE_SUBSYSTEM_WINDOWS_CUI),
                            (["--subsystem", "windows"], IMAGE_SUBSYSTEM_WINDOWS_GUI)):
            out = tmp / ("legacy_%d.exe" % code)
            p = link(args.link, out, obj, *extra)
            assert p.returncode == 0, (extra, p.returncode, p.stdout, p.stderr)
            pe = parse_pe(out.read_bytes())
            assert pe["subsystem"] == code, (extra, pe["subsystem"], code)

        # --reloc on an EFI image: DIR64 entry at .text+2 and RELOCS_STRIPPED clear.
        rout = tmp / "efi_reloc.efi"
        p = link(args.link, rout, obj, "--subsystem", "efi_application", "--reloc")
        assert p.returncode == 0, (p.returncode, p.stdout, p.stderr)
        rdata = rout.read_bytes()
        rpe = parse_pe(rdata)
        assert rpe["subsystem"] == IMAGE_SUBSYSTEM_EFI_APPLICATION
        assert not (rpe["chars"] & IMAGE_FILE_RELOCS_STRIPPED), hex(rpe["chars"])
        reloc = section(rpe, ".reloc")
        assert reloc is not None, "missing .reloc section"
        assert rpe["dirs"][5] == (reloc["rva"], reloc["vsize"]), (
            rpe["dirs"][5], reloc["rva"], reloc["vsize"])
        rbytes = rdata[reloc["rawptr"]:reloc["rawptr"] + reloc["vsize"]]
        # Page 0x1000, block size 0x0C, one DIR64 (0xA) entry at offset 0x002.
        assert rbytes == bytes.fromhex("001000000c00000002a00000"), rbytes.hex()
        rtext = section(rpe, ".text")
        assert rpe["entry"] == rtext["rva"]
        assert u64(rdata, rtext["rawptr"] + 2) == rpe["image_base"] + rtext["rva"]

        # Negative: unknown subsystem name.
        p = link(args.link, tmp / "bad.efi", obj, "--subsystem", "efi_unknown")
        assert p.returncode == 2 and "LK009" in p.stderr, (p.returncode, p.stderr)
        assert "unknown subsystem 'efi_unknown'" in p.stderr, p.stderr

        # Negative: the new names stay PE-only (ELF64 input reports LK009).
        esrc = tmp / "efi64.asm"
        eobj = tmp / "efi64.o"
        esrc.write_text(ASM, encoding="utf-8")
        p = run([args.tatum, "-f", "elf64", "-o", str(eobj), str(esrc)])
        if p.returncode != 0:
            print("uefi_e2e: ELF64 assembly failed\n%s\n%s" % (p.stdout, p.stderr))
            return 1
        p = link(args.link, tmp / "bad_elf", eobj, "--subsystem", "efi_application")
        assert p.returncode == 2 and "LK009" in p.stderr, (p.returncode, p.stderr)

    print("uefi_e2e: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
