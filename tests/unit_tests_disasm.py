#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""反汇编出口的黑盒测试（ADR-0053 / docs/design-disassembler.md §9）。

两件事：
  1. `tatum --disasm` 的命令行契约：版式、`--base`、`--disasm-bits`、
     与装配选项的互斥、错误路径；
  2. golden 用例的**逐语句往返**：清单里每条语句的字节 → 反汇编 →
     重新汇编 → 字节必须一致。这是反汇编器的根本判据，比单测表更能
     抓到「真实源码」里的组合。

逐语句而不足整段，是因为 golden 里既有 `bits 16`+`bits 64` 的双模式
用例（整段只能在一种模式下解），也有 `db` 数据（数据与代码不可区分）。

用法：
    python tests/unit_tests_disasm.py --exe <path-to-tatum>
"""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
import tempfile
from pathlib import Path

EXE: str | None = None
ROOT = Path(__file__).resolve().parent.parent
CASES_DIR = ROOT / "tests" / "golden" / "cases"

CASES: list = []


def case(fn):
    CASES.append(fn)
    return fn


# ---------------------------------------------------------------- 运行与断言
def run(args: list[str], cwd: Path | None = None) -> subprocess.CompletedProcess:
    assert EXE is not None, "EXE 未初始化"
    return subprocess.run(
        [EXE, *args],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        cwd=str(cwd) if cwd else None,
    )


def expect_rc(proc, want: int) -> None:
    if proc.returncode != want:
        raise AssertionError(
            f"退出码应为 {want}，实际 {proc.returncode}\n"
            f"  stdout:\n{proc.stdout}\n  stderr:\n{proc.stderr}"
        )


def expect_stdout(proc, want: str) -> None:
    if proc.stdout != want:
        raise AssertionError(
            "输出不符\n  期望:\n"
            + "\n".join(f"    {line!r}" for line in want.splitlines())
            + "\n  实际:\n"
            + "\n".join(f"    {line!r}" for line in proc.stdout.splitlines())
            + f"\n  stderr:\n{proc.stderr}"
        )


def expect_stderr_has(proc, *needles: str) -> None:
    for needle in needles:
        if needle not in proc.stderr:
            raise AssertionError(f"stderr 缺少 {needle!r}，实际:\n{proc.stderr}")


# 输出行：`<十六进制地址>  <字节列(23)>  <文本>`，可选 `  ; rip-rel` 尾巴。
ROW_RE = re.compile(r"^([0-9a-f]+)  (\S.*?)?\s{2,}(\S.*?)(  ; rip-rel)?$")


def rows(text: str) -> list[tuple[str, str, str, bool]]:
    out = []
    for line in text.splitlines():
        if not line.strip():
            continue
        m = ROW_RE.match(line)
        if not m:
            raise AssertionError(f"输出行不符版式：{line!r}")
        out.append((m.group(1), (m.group(2) or "").strip(), m.group(3),
                    bool(m.group(4))))
    return out


def write_bin(tmp: Path, data: bytes) -> Path:
    p = tmp / "in.bin"
    p.write_bytes(data)
    return p


# ---------------------------------------------------------------- CLI 契约
@case
def disasm_basic_format() -> None:
    """`--disasm` 按 `地址  字节  文本` 打印，地址列宽随位宽。"""
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        p = write_bin(tmp, bytes.fromhex("b83412cd21"))
        proc = run(["--disasm", str(p), "--disasm-bits", "16"])
        expect_rc(proc, 0)
        # 缺省 base 是 0（不是 0x100）；字节列宽 23 后两空格接文本
        expect_stdout(
            proc,
            "0000  B8 34 12                 mov ax, 0x1234\n"
            "0003  CD 21                    int 0x21\n",
        )


@case
def disasm_base_and_bits() -> None:
    """`--base` 平移地址与分支目标；`--disasm-bits 64` 用 16 位地址列。"""
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        p = write_bin(tmp, bytes.fromhex("ebfe"))
        proc = run(["--disasm", str(p), "--disasm-bits", "16", "--base", "0x100"])
        expect_rc(proc, 0)
        got = rows(proc.stdout)
        assert got[0][0] == "0100", got
        assert got[0][2] == "jmp 0x100", got

        proc = run(["--disasm", str(p), "--disasm-bits", "64"])
        expect_rc(proc, 0)
        got = rows(proc.stdout)
        assert got[0][0] == "0000000000000000", got


@case
def disasm_rip_rel_marker() -> None:
    """64 位 RIP 相对寻址在行尾标 `; rip-rel`。"""
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        p = write_bin(tmp, bytes.fromhex("030534120000"))
        proc = run(["--disasm", str(p), "--disasm-bits", "64"])
        expect_rc(proc, 0)
        got = rows(proc.stdout)
        assert len(got) == 1, got
        assert got[0][3] is True, got


@case
def disasm_unknown_falls_back_to_db() -> None:
    """认不出的字节退化成 `db`，不静默跳过、不报错。"""
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        p = write_bin(tmp, bytes.fromhex("0f"))
        proc = run(["--disasm", str(p), "--disasm-bits", "64"])
        expect_rc(proc, 0)
        got = rows(proc.stdout)
        assert got == [("0" * 16, "0F", "db 0x0F", False)], got


@case
def disasm_empty_file() -> None:
    """空文件不产生输出且退出码 0。"""
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        p = write_bin(tmp, b"")
        proc = run(["--disasm", str(p)])
        expect_rc(proc, 0)
        assert proc.stdout == "", proc.stdout


@case
def disasm_rejects_assembly_options() -> None:
    """`--disasm` 与 -o/--list/--emit-asm/--dump-tokens 互斥。"""
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        p = write_bin(tmp, b"\x90")
        for extra in (["-o", "out.bin"], ["--list", "l.txt"],
                      ["--emit-asm"], ["--dump-tokens"]):
            proc = run(["--disasm", str(p), *extra])
            expect_rc(proc, 2)
            expect_stderr_has(proc, "--disasm does not combine with")


@case
def disasm_option_errors() -> None:
    """非法 `--disasm-bits` / `--base` 与缺输入文件都报错退 2。"""
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        p = write_bin(tmp, b"\x90")
        proc = run(["--disasm", str(p), "--disasm-bits", "8"])
        expect_rc(proc, 2)
        expect_stderr_has(proc, "invalid --disasm-bits")
        proc = run(["--disasm", str(p), "--base", "zz"])
        expect_rc(proc, 2)
        expect_stderr_has(proc, "invalid --base")
        proc = run(["--disasm"])
        expect_rc(proc, 2)
        expect_stderr_has(proc, "--disasm requires an input file")


@case
def disasm_missing_file() -> None:
    """文件不存在时报错退 1，不打印半截结果。"""
    proc = run(["--disasm", "no-such-file.bin"])
    expect_rc(proc, 1)
    expect_stderr_has(proc, "cannot open 'no-such-file.bin'")


@case
def help_lists_disasm_options() -> None:
    """`--help` 里能查到三个反汇编选项。"""
    proc = run(["--help"])
    expect_rc(proc, 0)
    for needle in ("--disasm", "--disasm-bits", "--base"):
        assert needle in proc.stdout, f"帮助缺少 {needle!r}"


# ---------------------------------------------------------------- golden 往返
# 清单行：`<语句号>  <地址8位>  <字节>   <源码>`
LIST_ROW = re.compile(
    r"^\s*(\d+)\s+([0-9A-Fa-f]{8})\s+((?:[0-9A-Fa-f]{2} ?)+?)\s{2,}(\S.*)$"
)
DATA_STMT = re.compile(r"^(db|dw|dd|dq|resb|resw|resd|resq|times|align)\b", re.I)

# 已知不能往返的语句：`<用例名>:<地址>` → 原因。空集合是目标；一旦某条
# 真的无法往返，必须在这里写清原因，而不是让测试静默跳过。
KNOWN_NON_ROUNDTRIP: dict[str, str] = {}


def listing(exe_case: Path, tmp: Path) -> str:
    proc = run(["--syntax", "tatum", "-f", "bin", "-o", str(tmp / "l.bin"),
                "-l", "-", str(exe_case)])
    if proc.returncode != 0:
        raise AssertionError(f"清单生成失败 {exe_case.name}：{proc.stderr}")
    return proc.stdout


def disasm_one(data: bytes, bits: int, tmp: Path) -> str:
    p = write_bin(tmp, data)
    proc = run(["--disasm", str(p), "--disasm-bits", str(bits)])
    if proc.returncode != 0:
        raise AssertionError(f"--disasm 失败：{proc.stderr}")
    got = rows(proc.stdout)
    if len(got) != 1:
        raise AssertionError(
            f"{len(data)} 字节解出 {len(got)} 条：{data.hex()} ({bits} 位)"
            f"\n{proc.stdout}"
        )
    return got[0][2]


@case
def golden_statements_roundtrip() -> None:
    """golden 用例的每条指令语句：反汇编文本能重新汇编回同样的字节。"""
    checked = 0
    skipped = 0
    failures: list[str] = []
    assert CASES_DIR.is_dir(), f"找不到 {CASES_DIR}"

    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        # 只看 lang 前端的用例：`cases/` 里还有 % 预处理器用例，它们不走
        # 指令编码路径，与反汇编无关。
        for src in sorted(
            [*CASES_DIR.glob("lang_*.asm"), *CASES_DIR.glob("lang_*.ttm")]
        ):
            text = src.read_text(encoding="utf-8", errors="replace")
            if re.search(r"^\s*section\b", text, re.M):
                continue  # 多节用例的地址与 org 语义不同，不在此判据内
            try:
                text_lines = listing(src, tmp).splitlines()
            except AssertionError:
                # `lang_dump_tokens.ttm` 一类用例是给 --dump-tokens 用的，
                # 本身就不可装配；清单失败就跳过整个文件。
                skipped += 1
                continue
            # 没有 `bits` 前导行的用例按 -f bin 的缺省走：64 位
            # （asm_init 里 `bits = fmt_is_obj32 ? 32 : 64`，bin 取 64）。
            bits = 64
            for line in text_lines:
                # 模式切换以清单里的 `bits N` 行为准（双模式用例只有这样才能对上）
                mb = re.match(r"^\s*\d+\s+[0-9A-Fa-f]{8}\s{2,}bits\s+(\d+)\s*$", line)
                if mb:
                    bits = int(mb.group(1))
                    continue
                m = LIST_ROW.match(line)
                if not m:
                    continue
                addr, raw, stmt = m.group(2), m.group(3).strip(), m.group(4).strip()
                if not raw:
                    continue
                if DATA_STMT.match(stmt):
                    skipped += 1
                    continue
                body = bytes.fromhex(raw.replace(" ", ""))
                key = f"{src.name}:{addr}"
                try:
                    txt = disasm_one(body, bits, tmp)
                    asm = tmp / f"rt_{checked}.asm"
                    out = tmp / f"b_{checked}.bin"
                    asm.write_bytes((f"bits {bits}\n{txt}\n").encode("utf-8"))
                    proc = run(["-f", "bin", "-o", str(out), str(asm)])
                    if proc.returncode != 0:
                        raise AssertionError(f"重汇编失败：{proc.stderr}")
                    got = out.read_bytes()
                    if got != body:
                        raise AssertionError(
                            f"字节不符：{body.hex()} → {txt!r} → {got.hex()}"
                        )
                except AssertionError as exc:
                    if key in KNOWN_NON_ROUNDTRIP:
                        skipped += 1
                    else:
                        failures.append(f"  {key}  {stmt}\n    {exc}")
                else:
                    checked += 1

    assert checked >= 60, f"只检查了 {checked} 条语句，清单解析可能坏了"
    if failures:
        raise AssertionError(
            f"{len(failures)} 条语句不能往返（checked={checked} skipped={skipped}）：\n"
            + "\n".join(failures[:20])
        )


# ---------------------------------------------------------------- 主流程
def main() -> int:
    global EXE
    ap = argparse.ArgumentParser(description="反汇编出口黑盒测试")
    ap.add_argument("--exe", required=True, help="tatum 可执行文件路径")
    ap.add_argument("-k", dest="filter", default=None, help="按用例名正则过滤")
    args = ap.parse_args()
    EXE = args.exe
    if not Path(EXE).is_file():
        sys.stderr.write(f"找不到可执行文件：{EXE}\n")
        return 1
    EXE = str(Path(EXE).resolve())

    rx = re.compile(args.filter) if args.filter else None
    selected = [c for c in CASES if not rx or rx.search(c.__name__)]
    failures = 0
    for fn in selected:
        try:
            fn()
        except AssertionError as exc:
            failures += 1
            sys.stdout.write(f"FAIL {fn.__name__}\n{exc}\n")
        except Exception as exc:  # noqa: BLE001 - 任何异常都算用例失败
            failures += 1
            sys.stdout.write(f"ERROR {fn.__name__}: {exc!r}\n")
        else:
            sys.stdout.write(f"ok   {fn.__name__}\n")

    sys.stdout.write(f"\n{len(selected) - failures}/{len(selected)} passed\n")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
