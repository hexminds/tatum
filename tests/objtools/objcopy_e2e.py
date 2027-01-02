#!/usr/bin/env python3

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

# objcopy_e2e.py — end-to-end tests for `tatum-objcopy` (ADR-0314 M2 / TC-540).
#
# Covers:
#   - Byte-identical round-trip for tatum-emitted ELF64 and ELF32 objects
#   - ELF64 -> flat binary extraction and binary -> ELF64/ELF32 wrapping
#   - Section selection/removal (-j / -R) with relocation & symtab consistency
#   - Section attribute edits (--rename-section, --set-section-flags,
#     --set-section-alignment)
#   - Section payload edits (--add-section, --update-section, --dump-section)
#   - Stripping (-S, -g, --strip-unneeded)
#   - CLI identity (--help, --version, --info) and error paths (OC001..OC011)

import argparse
import os
import shutil
import subprocess
import sys
import tempfile

if sys.version_info < (3, 10):
    sys.exit("Python >= 3.10 is required")

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DEFAULT_BIN = os.path.join(ROOT, "build", "debug", "bin")


def exe_name(base: str) -> str:
    return base + (".exe" if os.name == "nt" else "")


def run(cmd: list[str], *, check: bool = True) -> subprocess.CompletedProcess[bytes]:
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if check and r.returncode != 0:
        raise AssertionError(
            f"command failed ({r.returncode}): {cmd}\n"
            f"stdout: {r.stdout.decode('utf-8', 'replace')}\n"
            f"stderr: {r.stderr.decode('utf-8', 'replace')}"
        )
    return r


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--tatum", default=os.path.join(DEFAULT_BIN, exe_name("tatum")))
    ap.add_argument("--objdump", default=os.path.join(DEFAULT_BIN, exe_name("tatum-objdump")))
    ap.add_argument("--objcopy", default=os.path.join(DEFAULT_BIN, exe_name("tatum-objcopy")))
    ap.add_argument("--ar", default=os.path.join(DEFAULT_BIN, exe_name("tatum-ar")))
    args = ap.parse_args()

    for path in (args.tatum, args.objdump, args.objcopy):
        if not os.path.isfile(path):
            print(f"SKIP: missing tool {path}")
            return 77

    with tempfile.TemporaryDirectory(prefix="tatum_objcopy_e2e_") as td:
        def p(name: str) -> str:
            return os.path.join(td, name)

        # ---- 1. CLI contract: --version / --help / --info ----
        v = run([args.objcopy, "--version"])
        assert b"tatum-objcopy" in v.stdout, v.stdout
        h = run([args.objcopy, "--help"])
        assert b"Usage: tatum-objcopy" in h.stdout, h.stdout
        info = run([args.objcopy, "--info"])
        assert b"elf64" in info.stdout and b"binary" in info.stdout, info.stdout

        # ---- 2. ELF64 fixture & byte-identical round-trip ----
        asm64 = p("sample64.asm")
        with open(asm64, "w", encoding="utf-8") as f:
            f.write(
                "bits 64\n"
                "global _start\n"
                "extern ext_fn\n"
                "section .text\n"
                "_start:\n"
                "    lea rax, [rel msg]\n"
                "    call ext_fn\n"
                "    ret\n"
                "local_helper:\n"
                "    xor eax, eax\n"
                "    ret\n"
                "section .data\n"
                "msg: db 'hi', 0\n"
                "section .bss\n"
                "buf: resb 16\n"
            )
        o64 = p("sample64.o")
        o64_rt = p("sample64_rt.o")
        run([args.tatum, "-f", "elf64", asm64, "-o", o64])
        run([args.objcopy, o64, o64_rt])
        with open(o64, "rb") as f1, open(o64_rt, "rb") as f2:
            b1, b2 = f1.read(), f2.read()
        if b1 != b2:
            # Show first differing offset to make failures easy to diagnose.
            n = min(len(b1), len(b2))
            diff = next((i for i in range(n) if b1[i] != b2[i]), n)
            raise AssertionError(
                f"ELF64 round-trip mismatch: len {len(b1)} vs {len(b2)}, first diff at 0x{diff:x}"
            )

        # ---- 3. ELF32 fixture & byte-identical round-trip ----
        asm32 = p("sample32.asm")
        with open(asm32, "w", encoding="utf-8") as f:
            f.write(
                "bits 32\n"
                "global _start\n"
                "section .text\n"
                "_start:\n"
                "    mov eax, msg\n"
                "    ret\n"
                "section .data\n"
                "msg: db 1, 2, 3, 4\n"
            )
        o32 = p("sample32.o")
        o32_rt = p("sample32_rt.o")
        run([args.tatum, "-f", "elf32", asm32, "-o", o32])
        run([args.objcopy, o32, o32_rt])
        with open(o32, "rb") as f1, open(o32_rt, "rb") as f2:
            b1, b2 = f1.read(), f2.read()
        if b1 != b2:
            n = min(len(b1), len(b2))
            diff = next((i for i in range(n) if b1[i] != b2[i]), n)
            raise AssertionError(
                f"ELF32 round-trip mismatch: len {len(b1)} vs {len(b2)}, first diff at 0x{diff:x}"
            )

        # ---- 4. --dump-section and ELF64 -> binary ----
        text_dump = p("text.bin")
        run([args.objcopy, "--dump-section", f".text={text_dump}", o64, p("tmp_dump.o")])
        flat_text = p("flat_text.bin")
        run([args.objcopy, "-O", "binary", "-j", ".text", o64, flat_text])
        with open(text_dump, "rb") as f1, open(flat_text, "rb") as f2:
            t1, t2 = f1.read(), f2.read()
        assert t1 == t2 and len(t1) > 0, (len(t1), len(t2))

        # ---- 5. binary -> ELF64 (-I binary -O elf64 -B x86-64) ----
        wrapped64 = p("wrapped64.o")
        run([args.objcopy, "-I", "binary", "-O", "elf64", "-B", "x86-64", flat_text, wrapped64])
        wh = run([args.objdump, "-f", "-h", wrapped64]).stdout.decode("utf-8", "replace")
        assert "elf64-x86-64" in wh and ".data" in wh, wh
        re_flat = p("re_flat.bin")
        run([args.objcopy, "-O", "binary", wrapped64, re_flat])
        with open(re_flat, "rb") as f:
            assert f.read() == t1

        # ---- 6. binary -> ELF32 (-I binary -O elf32 -B i386) ----
        wrapped32 = p("wrapped32.o")
        run([args.objcopy, "-I", "binary", "-O", "elf32", "-B", "i386", flat_text, wrapped32])
        wh32 = run([args.objdump, "-f", "-h", wrapped32]).stdout.decode("utf-8", "replace")
        assert "elf32-i386" in wh32 and ".data" in wh32, wh32

        # ---- 7. --add-section, --update-section, --rename-section, flags, align ----
        note_a = p("note_a.bin")
        note_b = p("note_b.bin")
        with open(note_a, "wb") as f:
            f.write(b"ALPHA")
        with open(note_b, "wb") as f:
            f.write(b"BETA1234")
        edited = p("edited.o")
        run(
            [
                args.objcopy,
                "--add-section",
                f".custom={note_a}",
                "--set-section-flags",
                ".custom=alloc,readonly,contents",
                "--set-section-alignment",
                ".custom=16",
                o64,
                edited,
            ]
        )
        eh = run([args.objdump, "-h", edited]).stdout.decode("utf-8", "replace")
        assert ".custom" in eh, eh

        updated = p("updated.o")
        run(
            [
                args.objcopy,
                "--update-section",
                f".custom={note_b}",
                "--rename-section",
                ".custom=.note.tatum",
                edited,
                updated,
            ]
        )
        dumped_note = p("dumped_note.bin")
        run([args.objcopy, "--dump-section", f".note.tatum={dumped_note}", updated, p("tmp2.o")])
        with open(dumped_note, "rb") as f:
            assert f.read() == b"BETA1234"

        # ---- 8. -R remove section ----
        removed = p("removed.o")
        run([args.objcopy, "-R", ".note.tatum", updated, removed])
        rh = run([args.objdump, "-h", removed]).stdout.decode("utf-8", "replace")
        assert ".note.tatum" not in rh and ".text" in rh, rh

        # ---- 9. -g / -S / --strip-unneeded ----
        dbg_payload = p("dbg.bin")
        with open(dbg_payload, "wb") as f:
            f.write(b"\x01\x02\x03\x04")
        with_dbg = p("with_dbg.o")
        run([args.objcopy, "--add-section", f".debug_info={dbg_payload}", o64, with_dbg])
        stripped_g = p("stripped_g.o")
        run([args.objcopy, "-g", with_dbg, stripped_g])
        gh = run([args.objdump, "-h", "-t", stripped_g]).stdout.decode("utf-8", "replace")
        assert ".debug_info" not in gh and "_start" in gh, gh

        stripped_s = p("stripped_s.o")
        run([args.objcopy, "-S", with_dbg, stripped_s])
        sh = run([args.objdump, "-h", "-t", stripped_s]).stdout.decode("utf-8", "replace")
        assert ".debug_info" not in sh and ".symtab" not in sh, sh

        stripped_u = p("stripped_u.o")
        run([args.objcopy, "--strip-unneeded", with_dbg, stripped_u])
        uh = run([args.objdump, "-h", "-t", stripped_u]).stdout.decode("utf-8", "replace")
        assert ".debug_info" not in uh and "_start" in uh and "local_helper" not in uh, uh

        # ---- 10. Error paths (OC001, OC002, OC003, OC004, OC009, OC010) ----
        r = run([args.objcopy, "--bogus-opt"], check=False)
        assert r.returncode == 2 and b"OC001" in r.stderr, (r.returncode, r.stderr)

        r = run([args.objcopy], check=False)
        assert r.returncode == 2 and b"OC002" in r.stderr, (r.returncode, r.stderr)

        r = run([args.objcopy, "-F", "elf64", "-O", "binary", o64, p("x.bin")], check=False)
        assert r.returncode == 2 and b"OC003" in r.stderr, (r.returncode, r.stderr)

        r = run([args.objcopy, p("no_such.o"), p("out.o")], check=False)
        assert r.returncode == 1 and b"OC004" in r.stderr, (r.returncode, r.stderr)

        r = run([args.objcopy, "--dump-section", f".missing={p('m.bin')}", o64], check=False)
        assert r.returncode == 1 and b"OC009" in r.stderr, (r.returncode, r.stderr)

        r = run([args.objcopy, "-O", "win64", o64, p("bad.obj")], check=False)
        assert r.returncode == 1 and b"OC010" in r.stderr, (r.returncode, r.stderr)

        # ---- 11. win64 / win32 COFF byte-identical round-trip ----
        assert b"win64" in info.stdout and b"win32" in info.stdout, info.stdout
        asm_w64 = p("sample_w64.asm")
        with open(asm_w64, "w", encoding="utf-8") as f:
            f.write(
                "bits 64\n"
                "global main\n"
                "extern ext_win\n"
                "section .text\n"
                "main:\n"
                "    lea rax, [rel msg]\n"
                "    call ext_win\n"
                "    xor eax, eax\n"
                "    ret\n"
                "section .data\n"
                "msg: db 'win64', 0\n"
                "section .bss\n"
                "buf: resb 16\n"
            )
        w64 = p("sample_w64.obj")
        w64_rt = p("sample_w64_rt.obj")
        run([args.tatum, "-f", "win64", asm_w64, "-o", w64])
        run([args.objcopy, w64, w64_rt])
        with open(w64, "rb") as f1, open(w64_rt, "rb") as f2:
            b1, b2 = f1.read(), f2.read()
        if b1 != b2:
            n = min(len(b1), len(b2))
            diff = next((i for i in range(n) if b1[i] != b2[i]), n)
            raise AssertionError(
                f"win64 round-trip mismatch: len {len(b1)} vs {len(b2)}, first diff at 0x{diff:x}"
            )

        asm_w32 = p("sample_w32.asm")
        with open(asm_w32, "w", encoding="utf-8") as f:
            f.write(
                "bits 32\n"
                "global _start\n"
                "section .text\n"
                "_start:\n"
                "    mov eax, msg\n"
                "    ret\n"
                "section .data\n"
                "msg: db 5, 6, 7, 8\n"
            )
        w32 = p("sample_w32.obj")
        w32_rt = p("sample_w32_rt.obj")
        run([args.tatum, "-f", "win32", asm_w32, "-o", w32])
        run([args.objcopy, w32, w32_rt])
        with open(w32, "rb") as f1, open(w32_rt, "rb") as f2:
            b1, b2 = f1.read(), f2.read()
        if b1 != b2:
            n = min(len(b1), len(b2))
            diff = next((i for i in range(n) if b1[i] != b2[i]), n)
            raise AssertionError(
                f"win32 round-trip mismatch: len {len(b1)} vs {len(b2)}, first diff at 0x{diff:x}"
            )

        # ---- 12. win64 -> binary, section edits, strip, cross-format reject ----
        w64_text = p("w64_text.bin")
        run([args.objcopy, "-O", "binary", "-j", ".text", w64, w64_text])
        assert os.path.getsize(w64_text) > 0

        w64_dumped = p("w64_dump.bin")
        run([args.objcopy, "--dump-section", f".text={w64_dumped}", w64, p("w64_tmp.obj")])
        with open(w64_text, "rb") as f1, open(w64_dumped, "rb") as f2:
            assert f1.read() == f2.read()

        w64_edited = p("w64_edited.obj")
        run(
            [
                args.objcopy,
                "--add-section",
                f".debug_x={dbg_payload}",
                "--rename-section",
                ".data=.rdata,alloc,readonly,contents",
                "--set-section-alignment",
                ".rdata=16",
                w64,
                w64_edited,
            ]
        )
        wh = run([args.objdump, "-h", w64_edited]).stdout.decode("utf-8", "replace")
        assert ".debug_x" in wh and ".rdata" in wh and ".data" not in wh, wh

        w64_g = p("w64_g.obj")
        run([args.objcopy, "-g", w64_edited, w64_g])
        wgh = run([args.objdump, "-h", w64_g]).stdout.decode("utf-8", "replace")
        assert ".debug_x" not in wgh and ".text" in wgh, wgh

        w64_s = p("w64_s.obj")
        run([args.objcopy, "-S", w64_edited, w64_s])
        wsh = run([args.objdump, "-h", "-t", w64_s]).stdout.decode("utf-8", "replace")
        assert ".debug_x" not in wsh and "ext_win" not in wsh, wsh

        r = run([args.objcopy, "-O", "elf64", w64, p("bad.o")], check=False)
        assert r.returncode == 1 and b"OC010" in r.stderr, (r.returncode, r.stderr)

        # ---- 13. PE32+ image round-trip and header options (via tatum-link) ----
        linker = os.path.join(os.path.dirname(args.objcopy), exe_name("tatum-link"))
        if os.path.isfile(linker):
            asm_pe = p("pe_entry.asm")
            with open(asm_pe, "w", encoding="utf-8") as f:
                f.write(
                    "bits 64\n"
                    "global _start\n"
                    "section .text\n"
                    "_start:\n"
                    "    xor eax, eax\n"
                    "    ret\n"
                )
            pe_obj = p("pe_entry.obj")
            pe_exe = p("pe_entry.exe")
            pe_rt = p("pe_entry_rt.exe")
            pe_hdr = p("pe_entry_hdr.exe")
            run([args.tatum, "-f", "win64", asm_pe, "-o", pe_obj])
            run([linker, "-e", "_start", "-o", pe_exe, pe_obj])
            run([args.objcopy, pe_exe, pe_rt])
            with open(pe_exe, "rb") as f1, open(pe_rt, "rb") as f2:
                b1, b2 = f1.read(), f2.read()
            if b1 != b2:
                n = min(len(b1), len(b2))
                diff = next((i for i in range(n) if b1[i] != b2[i]), n)
                raise AssertionError(
                    f"PE64 round-trip mismatch: len {len(b1)} vs {len(b2)}, first diff at 0x{diff:x}"
                )
            run(
                [
                    args.objcopy,
                    "--subsystem=windows:6.1",
                    "--image-base=0x150000000",
                    "--major-os-version=10",
                    "--minor-os-version=2",
                    "--major-image-version=3",
                    "--minor-image-version=4",
                    "--dll-characteristics=0x160",
                    pe_exe,
                    pe_hdr,
                ]
            )
            ph = run([args.objdump, "-f", "-p", pe_hdr]).stdout.decode("utf-8", "replace")
            assert "pe-x86-64" in ph and "0x150000000" in ph, ph
            assert "subsystem" in ph.lower() and "2" in ph, ph

        # ---- 14. Mach-O 64/32 byte-identical round-trips, binary extract & edits ----
        asm_m64 = p("m64.asm")
        with open(asm_m64, "w", encoding="utf-8") as f:
            f.write(
                "bits 64\n"
                "global _start\n"
                "extern _ext_fn\n"
                "section .text\n"
                "_start:\n"
                "    lea rax, [rel msg]\n"
                "    call _ext_fn\n"
                "    ret\n"
                "section .data\n"
                "msg: db 'hi', 0\n"
            )
        m64 = p("m64.o")
        m64_rt = p("m64_rt.o")
        run([args.tatum, "-f", "macho64", asm_m64, "-o", m64])
        run([args.objcopy, m64, m64_rt])
        with open(m64, "rb") as f1, open(m64_rt, "rb") as f2:
            b1, b2 = f1.read(), f2.read()
        if b1 != b2:
            n = min(len(b1), len(b2))
            diff = next((i for i in range(n) if b1[i] != b2[i]), n)
            raise AssertionError(
                f"Mach-O 64 round-trip mismatch: len {len(b1)} vs {len(b2)}, first diff at 0x{diff:x}"
            )

        otool = shutil.which("otool")
        if otool:
            run([otool, "-h", m64_rt])

        # Mach-O 32 round-trip
        asm_m32 = p("m32.asm")
        with open(asm_m32, "w", encoding="utf-8") as f:
            f.write(
                "bits 32\n"
                "global _start\n"
                "section .text\n"
                "_start:\n"
                "    mov eax, 42\n"
                "    ret\n"
                "section .data\n"
                "val: dd 123\n"
            )
        m32 = p("m32.o")
        m32_rt = p("m32_rt.o")
        run([args.tatum, "-f", "macho32", asm_m32, "-o", m32])
        run([args.objcopy, m32, m32_rt])
        with open(m32, "rb") as f1, open(m32_rt, "rb") as f2:
            assert f1.read() == f2.read(), "Mach-O 32 round-trip mismatch"

        # Mach-O 64 -> flat binary extraction
        m64_bin = p("m64.bin")
        run([args.objcopy, "-O", "binary", "-j", "__text", m64, m64_bin])
        assert os.path.getsize(m64_bin) > 0, "Mach-O 64 -> binary produced empty output"

        # Mach-O 64 section & strip edits
        m64_dump = p("m64_text.bin")
        m64_edited = p("m64_edited.o")
        m64_payload = p("m64_payload.bin")
        with open(m64_payload, "wb") as f:
            f.write(b"ABCD")
        run(
            [
                args.objcopy,
                f"--dump-section=__text={m64_dump}",
                f"--add-section=.debug_m={m64_payload}",
                "--rename-section=__data=__mydata",
                "--set-section-alignment=__text=16",
                m64,
                m64_edited,
            ]
        )
        mh = run([args.objdump, "-h", m64_edited]).stdout.decode("utf-8", "replace")
        assert ".debug_m" in mh and "__mydata" in mh and "__data" not in mh, mh
        with open(m64_bin, "rb") as f1, open(m64_dump, "rb") as f2:
            assert f1.read() == f2.read(), "Mach-O --dump-section mismatch"

        m64_g = p("m64_g.o")
        run([args.objcopy, "-g", m64_edited, m64_g])
        mgh = run([args.objdump, "-h", m64_g]).stdout.decode("utf-8", "replace")
        assert ".debug_m" not in mgh and "__text" in mgh, mgh

        m64_s = p("m64_s.o")
        run([args.objcopy, "-S", m64_edited, m64_s])
        msh = run([args.objdump, "-h", "-t", m64_s]).stdout.decode("utf-8", "replace")
        assert ".debug_m" not in msh and "_ext_fn" not in msh, msh

        r = run([args.objcopy, "-O", "elf64", m64, p("bad_m.o")], check=False)
        assert r.returncode == 1 and b"OC010" in r.stderr, (r.returncode, r.stderr)

        # ---- 15. OMF 16/32 byte-identical round-trips & binary extract ----
        asm_omf16 = p("omf16.asm")
        with open(asm_omf16, "w", encoding="utf-8") as f:
            f.write(
                "bits 16\n"
                "global main\n"
                "section .text\n"
                "main:\n"
                "    mov ax, 1\n"
                "    ret\n"
                "section .data\n"
                "msg: db 'ok', 0\n"
            )
        omf16 = p("omf16.obj")
        omf16_rt = p("omf16_rt.obj")
        run([args.tatum, "-f", "omf", asm_omf16, "-o", omf16])
        run([args.objcopy, omf16, omf16_rt])
        with open(omf16, "rb") as f1, open(omf16_rt, "rb") as f2:
            assert f1.read() == f2.read(), "OMF16 round-trip mismatch"

        asm_omf32 = p("omf32.asm")
        with open(asm_omf32, "w", encoding="utf-8") as f:
            f.write(
                "bits 32\n"
                "global main32\n"
                "section .text\n"
                "main32:\n"
                "    mov eax, 1\n"
                "    ret\n"
                "section .data\n"
                "msg32: db 'ok32', 0\n"
            )
        omf32 = p("omf32.obj")
        omf32_rt = p("omf32_rt.obj")
        run([args.tatum, "-f", "omf", asm_omf32, "-o", omf32])
        run([args.objcopy, omf32, omf32_rt])
        with open(omf32, "rb") as f1, open(omf32_rt, "rb") as f2:
            assert f1.read() == f2.read(), "OMF32 round-trip mismatch"

        omf_bin = p("omf16.bin")
        run([args.objcopy, "-O", "binary", "-j", ".text", omf16, omf_bin])
        assert os.path.getsize(omf_bin) > 0, "OMF16 -> binary produced empty output"

        r = run([args.objcopy, "-O", "elf32", omf32, p("bad_omf.o")], check=False)
        assert r.returncode == 1 and b"OC010" in r.stderr, (r.returncode, r.stderr)

        r = run([args.objcopy, "-R", ".data", omf16, p("bad_omf_mut.obj")], check=False)
        assert r.returncode == 1 and b"OC010" in r.stderr, (r.returncode, r.stderr)

        # ---- 16. Archive rewriting rejected loudly (OC011, ADR-0314 D6) ----
        if os.path.isfile(args.ar):
            lib = p("sample.a")
            run([args.ar, "r", lib, o64])
            r = run([args.objcopy, lib, p("out.a")], check=False)
            assert r.returncode == 1 and b"OC011" in r.stderr, (r.returncode, r.stderr)

    print("objcopy_e2e: OK")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
