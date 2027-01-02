#!/usr/bin/env python3

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""Optional black-box differential harness: tatum-dbg vs local Bochs (ADR-0324 M1).

Assembles small 16-bit real-mode snippets with ``tatum``, runs them in both
``tatum-dbg`` and a local Bochs binary (nogui + internal debugger), and
compares final GPRs (AX/BX/CX/DX/SI/DI/BP/IP) and arithmetic status flags
(CF/PF/AF/ZF/SF/OF, mask 0x08D5).

Returns exit code 77 (CTest SKIP) when Bochs or its BIOS images are absent,
keeping fresh clones and CI dependency-free (INV-05). On any discrepancy,
the Intel SDM is authoritative.
"""

from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

SKIP_CODE = 77
ORG = 0x7C00
ARITH_FLAG_MASK = 0x08D5  # CF(0) | PF(2) | AF(4) | ZF(6) | SF(7) | OF(11)
COMPARE_REGS = ("AX", "BX", "CX", "DX", "BP", "SI", "DI", "IP")

# (name, instruction lines, flag_mask)
# SDM Vol.2 leaves SF/ZF/AF/PF undefined after MUL/IMUL/DIV; compare only the
# defined flags for those snippets.
CASES: list[tuple[str, list[str], int]] = [
    ("alu_add_sub", ["mov ax, 0x1234", "add ax, 0x0005", "sub ax, 0x0009"], ARITH_FLAG_MASK),
    ("alu_flags_cf_of", ["mov ax, 0x7fff", "add ax, 1", "mov bx, 0xffff", "add bx, 1"], ARITH_FLAG_MASK),
    ("bitwise_logic", ["mov ax, 0x0ff0", "xor ax, 0xaaaa", "and ax, 0xff00", "or ax, 0x0055"], ARITH_FLAG_MASK),
    ("shift_rotate", ["mov ax, 0x8001", "shl ax, 1", "mov bx, 0x8001", "ror bx, 1"], ARITH_FLAG_MASK),
    ("mul_div_16", ["mov ax, 100", "mov cx, 7", "mul cx", "mov bx, 13", "div bx"], 0x0000),
    ("adc_sbb_flags", ["stc", "mov ax, 0x1000", "adc ax, 0x2000", "sbb ax, 0x0500"], ARITH_FLAG_MASK),
    ("imul_16", ["mov ax, 0xfffe", "mov cx, 0x0005", "imul cx"], 0x0801),
    ("neg_not", ["mov ax, 0x0042", "neg ax", "mov bx, 0x00ff", "not bx"], ARITH_FLAG_MASK),
]

# 32-bit protected-mode snippets compared against Bochs after entering CR0.PE=1 (ADR-0324 M2b).
PM32_CASES: list[tuple[str, list[str], int]] = [
    ("pm32_alu_add_sub", ["mov eax, 0x12345678", "add eax, 0x00001111", "sub eax, 0x00000222"], ARITH_FLAG_MASK),
    ("pm32_flags_cf_of", ["mov eax, 0x7fffffff", "add eax, 1", "mov ebx, 0xffffffff", "add ebx, 1"], ARITH_FLAG_MASK),
    ("pm32_logic_shift", ["mov eax, 0xf0f00f0f", "xor eax, 0xaaaaaaaa", "shl eax, 1", "mov ebx, 0x80000001", "ror ebx, 1"], ARITH_FLAG_MASK),
]


def find_bochs_and_bios(bochs_arg: str | None) -> tuple[str, Path, Path] | None:
    bochs = bochs_arg or shutil.which("bochs") or shutil.which("bochs.exe")
    if not bochs:
        return None
    bochs_path = Path(bochs).resolve()
    search_dirs = [bochs_path.parent]
    bxshare = os.environ.get("BXSHARE")
    if bxshare:
        search_dirs.insert(0, Path(bxshare))
    for d in search_dirs:
        bios = d / "BIOS-bochs-latest"
        vga = d / "VGABIOS-lgpl-latest.bin"
        if bios.is_file() and vga.is_file():
            return str(bochs_path), bios, vga
    return None


PROLOGUE = [
    "xor ax, ax",
    "mov bx, ax",
    "mov cx, ax",
    "mov dx, ax",
    "mov bp, ax",
    "mov si, ax",
    "mov di, ax",
    "push ax",
    "popf",
]


def assemble_snippet(tatum: str, insns: list[str], work: Path, name: str) -> bytes:
    src = work / f"{name}.asm"
    out = work / f"{name}.bin"
    lines = ["bits 16", f"org 0x{ORG:x}", *PROLOGUE, *insns, "hlt"]
    src.write_text("\n".join(lines) + "\n", encoding="utf-8")
    proc = subprocess.run(
        [tatum, "--syntax=nasm", "-f", "bin", "-o", str(out), str(src)],
        capture_output=True,
        text=True,
    )
    if proc.returncode != 0:
        raise RuntimeError(f"tatum failed on {name}: {proc.stderr.strip()}")
    return out.read_bytes()


def run_tatum_dbg(tatum_dbg: str, insns: list[str]) -> tuple[dict[str, int], int]:
    all_insns = [*PROLOGUE, *insns]
    script = "\n".join(["a", *all_insns, "hlt", "", f"t {len(all_insns)}", "r", "q", ""])
    proc = subprocess.run(
        [tatum_dbg, "-b", "16", "-o", f"0x{ORG:x}", "--color", "never"],
        input=script,
        capture_output=True,
        text=True,
        timeout=15,
    )
    if proc.returncode != 0:
        raise RuntimeError(f"tatum-dbg failed (rc={proc.returncode}): {proc.stderr.strip()}")
    # Parse final register line from `r`
    reg_lines = [ln for ln in proc.stdout.splitlines() if ln.startswith("AX=")]
    if not reg_lines:
        raise RuntimeError(f"tatum-dbg output missing register dump:\n{proc.stdout}")
    kv = dict(re.findall(r"([A-Z]+)=([0-9A-Fa-f]+)", reg_lines[-1]))
    regs = {r: int(kv[r], 16) for r in COMPARE_REGS}
    flags = int(kv["FLAGS"], 16)
    return regs, flags


def parse_bochs_flags(eflags_line: str) -> int:
    # Bochs prints "eflags: 0x00000246: ..." or "eflags 0x00000246: ..."
    m = re.search(r"eflags:?\s+0x([0-9A-Fa-f]+)", eflags_line, re.IGNORECASE)
    if m:
        return int(m.group(1), 16) & 0xFFFF
    raise RuntimeError(f"cannot parse Bochs eflags from: {eflags_line!r}")


def run_bochs(
    bochs: str,
    bios: Path,
    vga: Path,
    code: bytes,
    n_insns: int,
    work: Path,
    name: str,
) -> tuple[dict[str, int], int]:
    if len(code) > 510:
        raise RuntimeError(f"{name}: snippet exceeds boot sector ({len(code)} bytes)")
    img = work / f"{name}.img"
    sector = bytearray(1474560)
    sector[: len(code)] = code
    sector[510] = 0x55
    sector[511] = 0xAA
    img.write_bytes(sector)

    log_sink = "NUL" if os.name == "nt" else "/dev/null"
    cfg_path = work / f"{name}.bochsrc"
    cfg_lines = [
        "megs: 32",
        "display_library: nogui",
        f'romimage: file="{bios}"',
        f'vgaromimage: file="{vga}"',
        f'floppya: 1_44="{img}", status=inserted',
        "boot: floppy",
        f"log: {log_sink}",
    ]
    cfg_path.write_text("\n".join(cfg_lines) + "\n", encoding="ascii")

    end_addr = ORG + len(code) - 1  # right at trailing `hlt`
    rc_path = work / f"{name}.rc"
    rc_lines = [
        f"vb 0x0000:0x{end_addr:x}",
        "c",
        "r",
        "q",
    ]
    rc_path.write_text("\n".join(rc_lines) + "\n", encoding="ascii")

    cmd = [bochs, "-q", "-f", str(cfg_path), "-debugger", "-rc", str(rc_path)]
    proc = subprocess.run(cmd, input="\n", capture_output=True, text=True, timeout=30)
    out = proc.stdout + "\n" + proc.stderr

    # Parse final register block emitted by `r`
    # Bochs 3.1 x86-64/32 format:
    #   rax: 00000000_00001239 ... or eax: 0x00001239 ...
    #   rip: 00000000_00007c06 ... or eip: 0x00007c06 ...
    def grab(names: tuple[str, ...]) -> int | None:
        for nm in names:
            hits = re.findall(
                rf"\b{nm}:\s*(?:0x)?([0-9A-Fa-f_]+)", out, flags=re.IGNORECASE
            )
            if hits:
                return int(hits[-1].replace("_", ""), 16) & 0xFFFF
        return None

    ax = grab(("rax", "eax", "ax"))
    bx = grab(("rbx", "ebx", "bx"))
    cx = grab(("rcx", "ecx", "cx"))
    dx = grab(("rdx", "edx", "dx"))
    bp = grab(("rbp", "ebp", "bp"))
    si = grab(("rsi", "esi", "si"))
    di = grab(("rdi", "edi", "di"))
    ip = grab(("rip", "eip", "ip"))
    eflags_hits = re.findall(r"eflags:?\s+0x[0-9A-Fa-f]+", out, flags=re.IGNORECASE)

    if None in (ax, bx, cx, dx, bp, si, di, ip) or not eflags_hits:
        raise RuntimeError(
            f"failed to parse Bochs register dump for {name} "
            f"(expected stop near 0x{end_addr:x}):\n{out[-1200:]}"
        )

    regs = {
        "AX": ax,
        "BX": bx,
        "CX": cx,
        "DX": dx,
        "BP": bp,
        "SI": si,
        "DI": di,
        "IP": ip,
    }
    flags = parse_bochs_flags(eflags_hits[-1])
    return regs, flags


def run_tatum_dbg_32(tatum_dbg: str, insns: list[str]) -> tuple[dict[str, int], int]:
    prologue32 = [
        "xor eax, eax",
        "mov ebx, eax",
        "mov ecx, eax",
        "mov edx, eax",
        "mov ebp, eax",
        "mov esi, eax",
        "mov edi, eax",
        "push eax",
        "popfd",
    ]
    all_insns = [*prologue32, *insns]
    script = "\n".join(["a", *all_insns, "hlt", "", f"t {len(all_insns)}", "r", "q", ""])
    proc = subprocess.run(
        [tatum_dbg, "-b", "32", "-o", f"0x{ORG:x}", "--color", "never"],
        input=script,
        capture_output=True,
        text=True,
        timeout=15,
    )
    if proc.returncode != 0:
        raise RuntimeError(f"tatum-dbg (32) failed (rc={proc.returncode}): {proc.stderr.strip()}")
    reg_lines = [ln for ln in proc.stdout.splitlines() if ln.startswith("EAX=")]
    if not reg_lines:
        raise RuntimeError(f"tatum-dbg (32) output missing register dump:\n{proc.stdout}")
    kv = dict(re.findall(r"([A-Z]+)=([0-9A-Fa-f]+)", reg_lines[-1]))
    regs = {
        "EAX": int(kv["EAX"], 16),
        "EBX": int(kv["EBX"], 16),
        "ECX": int(kv["ECX"], 16),
        "EDX": int(kv["EDX"], 16),
        "EBP": int(kv["EBP"], 16),
        "ESI": int(kv["ESI"], 16),
        "EDI": int(kv["EDI"], 16),
    }
    flags = int(kv["EFLAGS"], 16)
    return regs, flags


def assemble_pm32_boot(tatum: str, insns: list[str], work: Path, name: str) -> bytes:
    src = work / f"{name}.asm"
    out = work / f"{name}.bin"
    lines = [
        "bits 16",
        f"org 0x{ORG:x}",
        "cli",
        "xor ax, ax",
        "mov ds, ax",
        "mov es, ax",
        "mov ss, ax",
        "mov sp, 0x7000",
        "lgdt [gdt_desc]",
        "mov eax, cr0",
        "or eax, 1",
        "mov cr0, eax",
        "jmp dword 0x08:pm32_entry",
        "align 8",
        "gdt_start:",
        "  dq 0",
        "  dq 0x00CF9A000000FFFF",  # 0x08: ring-0 32-bit flat code
        "  dq 0x00CF92000000FFFF",  # 0x10: ring-0 32-bit flat data
        "gdt_end:",
        "gdt_desc:",
        "  dw gdt_end - gdt_start - 1",
        "  dd gdt_start",
        "bits 32",
        "pm32_entry:",
        "  mov ax, 0x10",
        "  mov ds, ax",
        "  mov es, ax",
        "  mov ss, ax",
        "  mov esp, 0x7000",
        "  xor eax, eax",
        "  mov ebx, eax",
        "  mov ecx, eax",
        "  mov edx, eax",
        "  mov ebp, eax",
        "  mov esi, eax",
        "  mov edi, eax",
        "  push eax",
        "  popfd",
        *[f"  {ln}" for ln in insns],
        "  hlt",
    ]
    src.write_text("\n".join(lines) + "\n", encoding="utf-8")
    proc = subprocess.run(
        [tatum, "--syntax=nasm", "-f", "bin", "-o", str(out), str(src)],
        capture_output=True,
        text=True,
    )
    if proc.returncode != 0:
        raise RuntimeError(f"tatum failed on {name}: {proc.stderr.strip()}")
    return out.read_bytes()


def run_bochs_pm32(
    bochs: str, bios: Path, vga: Path, code: bytes, work: Path, name: str
) -> tuple[dict[str, int], int]:
    if len(code) > 510:
        raise RuntimeError(f"{name}: snippet exceeds boot sector ({len(code)} bytes)")
    img = work / f"{name}.img"
    sector = bytearray(1474560)
    sector[: len(code)] = code
    sector[510] = 0x55
    sector[511] = 0xAA
    img.write_bytes(sector)

    log_sink = "NUL" if os.name == "nt" else "/dev/null"
    cfg_path = work / f"{name}.bochsrc"
    cfg_path.write_text(
        "\n".join(
            [
                "megs: 32",
                "display_library: nogui",
                f'romimage: file="{bios}"',
                f'vgaromimage: file="{vga}"',
                f'floppya: 1_44="{img}", status=inserted',
                "boot: floppy",
                f"log: {log_sink}",
            ]
        )
        + "\n",
        encoding="ascii",
    )
    end_addr = ORG + len(code) - 1
    rc_path = work / f"{name}.rc"
    rc_path.write_text(f"lb 0x{end_addr:x}\nc\nr\nq\n", encoding="ascii")
    proc = subprocess.run(
        [bochs, "-q", "-f", str(cfg_path), "-debugger", "-rc", str(rc_path)],
        input="\n",
        capture_output=True,
        text=True,
        timeout=30,
    )
    out = proc.stdout + "\n" + proc.stderr

    def grab32(names: tuple[str, ...]) -> int | None:
        for nm in names:
            hits = re.findall(rf"\b{nm}:\s*(?:0x)?([0-9A-Fa-f_]+)", out, flags=re.IGNORECASE)
            if hits:
                return int(hits[-1].replace("_", ""), 16) & 0xFFFFFFFF
        return None

    regs = {
        "EAX": grab32(("rax", "eax")),
        "EBX": grab32(("rbx", "ebx")),
        "ECX": grab32(("rcx", "ecx")),
        "EDX": grab32(("rdx", "edx")),
        "EBP": grab32(("rbp", "ebp")),
        "ESI": grab32(("rsi", "esi")),
        "EDI": grab32(("rdi", "edi")),
    }
    eflags_hits = re.findall(r"eflags:?\s+0x[0-9A-Fa-f]+", out, flags=re.IGNORECASE)
    if any(v is None for v in regs.values()) or not eflags_hits:
        raise RuntimeError(
            f"failed to parse Bochs 32-bit dump for {name} (stop near 0x{end_addr:x}):\n{out[-1200:]}"
        )
    return {k: int(v) for k, v in regs.items() if v is not None}, parse_bochs_flags(eflags_hits[-1])


def main() -> int:
    ap = argparse.ArgumentParser(description="Black-box diff: tatum-dbg vs Bochs")
    ap.add_argument("--tatum", required=True, help="path to tatum executable")
    ap.add_argument("--tatum-dbg", required=True, help="path to tatum-dbg executable")
    ap.add_argument("--bochs", default=None, help="path to bochs executable")
    args = ap.parse_args()

    found = find_bochs_and_bios(args.bochs)
    if found is None:
        print("SKIP: bochs binary or BIOS images not found (ADR-0324 M1)")
        return SKIP_CODE
    bochs, bios, vga = found

    failed = 0
    with tempfile.TemporaryDirectory(prefix="tatum_bochs_diff_") as tmp:
        work = Path(tmp)
        for name, insns, flag_mask in CASES:
            code = assemble_snippet(args.tatum, insns, work, name)
            t_regs, t_flags = run_tatum_dbg(args.tatum_dbg, insns)
            b_regs, b_flags = run_bochs(bochs, bios, vga, code, len(insns), work, name)

            diffs: list[str] = []
            for r in COMPARE_REGS:
                if t_regs[r] != b_regs[r]:
                    diffs.append(f"{r}: tatum={t_regs[r]:04X} bochs={b_regs[r]:04X}")
            tf = t_flags & flag_mask
            bf = b_flags & flag_mask
            if tf != bf:
                diffs.append(f"FLAGS(0x{flag_mask:04X}): tatum={tf:04X} bochs={bf:04X}")

            if diffs:
                failed += 1
                print(f"FAIL {name}: " + ", ".join(diffs), file=sys.stderr)
            else:
                print(f"PASS {name}")

        for name, insns, flag_mask in PM32_CASES:
            code = assemble_pm32_boot(args.tatum, insns, work, name)
            t_regs, t_flags = run_tatum_dbg_32(args.tatum_dbg, insns)
            b_regs, b_flags = run_bochs_pm32(bochs, bios, vga, code, work, name)

            diffs = []
            for r in ("EAX", "EBX", "ECX", "EDX", "EBP", "ESI", "EDI"):
                if t_regs[r] != b_regs[r]:
                    diffs.append(f"{r}: tatum={t_regs[r]:08X} bochs={b_regs[r]:08X}")
            tf = t_flags & flag_mask
            bf = b_flags & flag_mask
            if tf != bf:
                diffs.append(f"EFLAGS(0x{flag_mask:04X}): tatum={tf:04X} bochs={bf:04X}")

            if diffs:
                failed += 1
                print(f"FAIL {name}: " + ", ".join(diffs), file=sys.stderr)
            else:
                print(f"PASS {name}")

    total = len(CASES) + len(PM32_CASES)
    if failed:
        print(f"bochs_diff: {failed}/{total} cases failed", file=sys.stderr)
        return 1
    print(f"bochs_diff: {total}/{total} cases matched Bochs")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
