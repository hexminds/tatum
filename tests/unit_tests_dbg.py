#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""tatum-dbg（交互式汇编前端）的黑盒测试。

经 stdin 送入命令序列，逐行比对 stdout，断言 stderr 与退出码。
用例与期望值的出处见 ADR-0052 与 TC-061 的「测试计划」。

用法：
    python tests/unit_tests_dbg.py --exe <path-to-tatum-dbg>
    python tests/unit_tests_dbg.py --exe <path> -k assemble

契约要点（ADR-0052 §2）：
  - stdin 不是终端时**不打印提示符**，输出是纯结果；
  - 汇编模式每提交一行，回显 `地址  字节  源码`；地址列宽 16 位模式为 4、
    其余为 8；字节每行最多 8 个，十六进制列宽 23，其后两空格与源码；
  - 错误行回滚：诊断走 stderr，形如 `<dbg>:<会话语句序号>:<列>: error[ASxxx]: ...`；
    工具级消息（启动参数、命令参数、写文件失败）没有会话坐标，形如
    `tatum-dbg: error[DBxxx]: ...`（ADR-0058 D6）；
  - 退出码：正常 0（含 stdin 结束），命令行用法错误 2。诊断不驱动退出码。
"""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

EXE: str | None = None
BANNER_RE = re.compile(r"^tatum-dbg \S+ \(bits (16|32|64), org 0x[0-9A-F]+\)$")

CASES: list = []


def case(fn):
    CASES.append(fn)
    return fn


# ---------------------------------------------------------------- 期望值构造
def row(addr: int, data: list[int], src: str | None = None, width: int = 4) -> str:
    """汇编模式的一行回显：`地址  字节(宽 23)  源码`。"""
    hx = " ".join(f"{b:02X}" for b in data)
    line = f"{addr:0{width}X}  "
    if src is None:
        return line + hx
    return line + hx.ljust(23) + "  " + src


def drow(addr: int, data: list[int], width: int = 4) -> str:
    """转储的一行：`地址  字节(宽 47)  ASCII`。"""
    hx = " ".join(f"{b:02X}" for b in data)
    txt = "".join(chr(b) if 32 <= b < 127 else "." for b in data)
    return f"{addr:0{width}X}  " + hx.ljust(47) + "  " + txt


# ---------------------------------------------------------------- 运行与断言
def run(script: str, args: tuple[str, ...] = ()) -> subprocess.CompletedProcess:
    assert EXE is not None, "EXE 未初始化"
    # 主题文件与用例无关：默认不读，避免工作目录里恰好有
    # tatum-theme.jsonc 时污染既有断言（TC-142）。用例自己给了
    # --theme 时不再追加（两者互斥）。
    base = () if any(a.startswith("--theme") for a in args) else ("--no-theme",)
    return subprocess.run(
        [EXE, *base, *args],
        input=script,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )


def body_lines(proc: subprocess.CompletedProcess, bits: int = 16,
               org: int = 0x100) -> list[str]:
    """校验 banner 并返回其后的输出行。"""
    lines = proc.stdout.splitlines()
    if not lines:
        raise AssertionError(f"stdout 为空，stderr:\n{proc.stderr}")
    m = BANNER_RE.match(lines[0])
    if not m:
        raise AssertionError(f"banner 不合契约：{lines[0]!r}")
    if int(m.group(1)) != bits:
        raise AssertionError(f"banner 位宽应为 {bits}：{lines[0]!r}")
    if not lines[0].endswith(f"org 0x{org:X})"):
        raise AssertionError(f"banner 起点应为 0x{org:X}：{lines[0]!r}")
    return lines[1:]


def expect_lines(proc, want: list[str], bits: int = 16,
                 org: int = 0x100) -> None:
    got = body_lines(proc, bits, org)
    if got != want:
        raise AssertionError(
            "输出不符\n  期望:\n"
            + "\n".join(f"    {line!r}" for line in want)
            + "\n  实际:\n"
            + "\n".join(f"    {line!r}" for line in got)
            + f"\n  stderr:\n{proc.stderr}"
        )


def expect_rc(proc, want: int) -> None:
    if proc.returncode != want:
        raise AssertionError(
            f"退出码应为 {want}，实际 {proc.returncode}\n"
            f"  stdout:\n{proc.stdout}\n  stderr:\n{proc.stderr}"
        )


def expect_stderr_has(proc, *needles: str) -> None:
    for needle in needles:
        if needle not in proc.stderr:
            raise AssertionError(
                f"stderr 缺少 {needle!r}，实际:\n{proc.stderr}"
            )


# ---------------------------------------------------------------- 用例
@case
def banner_then_quit() -> None:
    """命令态启动打印一行 banner；q 直接退出且 rc 为 0。"""
    proc = run("q\n")
    expect_rc(proc, 0)
    lines = proc.stdout.splitlines()
    assert len(lines) == 1, f"banner 之外不应有输出：{lines}"
    assert BANNER_RE.match(lines[0]), lines[0]


@case
def assemble_bits16() -> None:
    """A 模式在 bits 16 / org 0x100 下逐行回显地址、字节与源码。"""
    proc = run("a\nmov ax, 0x1234\nint 0x21\n\nq\n")
    expect_rc(proc, 0)
    expect_lines(proc, [
        row(0x100, [0xB8, 0x34, 0x12], "mov ax, 0x1234"),
        row(0x103, [0xCD, 0x21], "int 0x21"),
    ])


@case
def assemble_bits64() -> None:
    """B 64 之后地址列变 8 位，64 位编码正确回显。"""
    proc = run("b 64\na\nmov rax, 1\nret\n\nq\n")
    expect_rc(proc, 0)
    # banner 打印的是启动时的状态，会话内 B 命令不改写它（下方有 bits 64 回显）
    expect_lines(proc, [
        "bits 64",
        row(0x100, [0xB8, 0x01, 0x00, 0x00, 0x00], "mov rax, 1", width=8),
        row(0x105, [0xC3], "ret", width=8),
    ])


@case
def backward_label_relaxation() -> None:
    """跨行标签向后引用成立，分支自动取最短形式；只回显本行新增语句。"""
    proc = run("a\nl1: nop\njmp l1\n\nq\n")
    expect_rc(proc, 0)
    expect_lines(proc, [
        row(0x100, [0x90], "l1: nop"),
        row(0x101, [0xEB, 0xFD], "jmp l1"),
    ])


@case
def same_line_forward_reference() -> None:
    """同一行内（分号分隔）的前向引用成立：整行一起解析与松弛。

    跨行的前向引用不成立（提交时目标还不存在，与 DOS DEBUG 一致），
    所以这里刻意把 `l1:` 与 `jmp` 写在同一行。"""
    proc = run("a\njmp l1; l1: ret\n\nq\n")
    expect_rc(proc, 0)
    expect_lines(proc, [
        row(0x100, [0xEB, 0x00], "jmp l1; l1: ret"),
        row(0x102, [0xC3]),
    ])


@case
def forward_reference_rejected_across_lines() -> None:
    """跨行前向引用报未定义符号并回滚，后续语句不受影响。"""
    proc = run("a\njmp l1\nl1: ret\n\nq\n")
    expect_rc(proc, 0)
    expect_lines(proc, [row(0x100, [0xC3], "l1: ret")])
    expect_stderr_has(proc, "<dbg>:1:", "undefined symbol 'l1'")


@case
def same_line_multiple_statements() -> None:
    """一行里多条语句用分号分隔，各自回显（源码只出现在第一条）。"""
    proc = run("a\nnop; ret\n\nq\n")
    expect_rc(proc, 0)
    expect_lines(proc, [
        row(0x100, [0x90], "nop; ret"),
        row(0x101, [0xC3]),
    ])


@case
def error_rolls_back() -> None:
    """出错的行从会话里撤回，诊断指向会话语句序号，后续行照常汇编。"""
    proc = run("a\nmov ax, 0x12345\nmov bx, 1\n\nq\n")
    expect_rc(proc, 0)
    expect_lines(proc, [row(0x100, [0xBB, 0x01, 0x00], "mov bx, 1")])
    expect_stderr_has(proc, "<dbg>:1:", "out of range for mov")


@case
def directives_rejected_in_assemble_mode() -> None:
    """bits / org / section 不能在汇编模式里写，各自给一条指向命令的提示。"""
    proc = run("a\nbits 32\norg 0\nsection .data\nnop\n\nq\n")
    expect_rc(proc, 0)
    expect_lines(proc, [row(0x100, [0x90], "nop")])
    expect_stderr_has(proc, "'bits' is not allowed here",
                      "'org' is not allowed here",
                      "'section' is not allowed here")


@case
def dump_whole_image() -> None:
    """D 默认从 org 转到镜像末尾，带 ASCII 列。"""
    proc = run("a\nmov ax, 1\nret\n\nd\nq\n")
    expect_rc(proc, 0)
    expect_lines(proc, [
        row(0x100, [0xB8, 0x01, 0x00], "mov ax, 1"),
        row(0x103, [0xC3], "ret"),
        drow(0x100, [0xB8, 0x01, 0x00, 0xC3]),
    ])


@case
def dump_range() -> None:
    """D addr len 只转储指定范围。"""
    proc = run("a\nnop\nnop\nnop\n\nd 100 2\nq\n")
    expect_rc(proc, 0)
    expect_lines(proc, [
        row(0x100, [0x90], "nop"),
        row(0x101, [0x90], "nop"),
        row(0x102, [0x90], "nop"),
        drow(0x100, [0x90, 0x90]),
    ])


@case
def dump_out_of_range() -> None:
    """D 的地址超出 64 KiB 执行镜像时报错，会话不退出。

    ADR-0113：显式地址放宽到整个 64 KiB（原来只到 org+image.len），
    因此用 0x10000 而不是 0x500 验证真正的越界。
    """
    proc = run("a\nnop\n\nd 10000\nq\n")
    expect_rc(proc, 0)
    expect_stderr_has(proc, "outside the image")


@case
def origin_switch() -> None:
    """O 改起点：后续地址与转储都跟着走。"""
    proc = run("o 200\na\nnop\n\nd\nq\n")
    expect_rc(proc, 0)
    expect_lines(proc, [
        "org 0x200",
        row(0x200, [0x90], "nop"),
        drow(0x200, [0x90]),
    ])


@case
def bits_show_and_reject() -> None:
    """B 无参数回显当前位宽；非法位宽拒绝且保持原值。"""
    proc = run("b\nb 99\nb\nq\n")
    expect_rc(proc, 0)
    expect_lines(proc, ["bits 16", "bits 16"])
    expect_stderr_has(proc, "invalid bit width '99'")


@case
def write_binary() -> None:
    """W 把镜像按 flat binary 落盘，报告字节数。"""
    with tempfile.TemporaryDirectory(prefix="tatum-dbg-") as tmp:
        out = Path(tmp) / "img.bin"
        proc = run(f"a\nnop\nret\n\nw {out}\nq\n")
        expect_rc(proc, 0)
        expect_lines(proc, [
            row(0x100, [0x90], "nop"),
            row(0x101, [0xC3], "ret"),
            f"wrote 2 bytes to {out}",
        ])
        data = out.read_bytes()
        if data != b"\x90\xC3":
            raise AssertionError(f"W 写出的字节不符：{data.hex()}")


@case
def stdin_eof_quits() -> None:
    """stdin 结束等同 Q，rc 为 0。"""
    proc = run("")
    expect_rc(proc, 0)
    expect_lines(proc, [])


@case
def help_and_version() -> None:
    """-h 打印用法；-V 打印单行版本；两者 rc 均为 0。"""
    proc = run("", ("-h",))
    expect_rc(proc, 0)
    assert "usage: tatum-dbg" in proc.stdout, proc.stdout

    proc = run("", ("-V",))
    expect_rc(proc, 0)
    lines = proc.stdout.splitlines()
    assert len(lines) == 1 and lines[0].startswith("tatum-dbg "), lines


@case
def bad_option_exits_2() -> None:
    """非法选项参数按用法错误退出（rc 2）。"""
    proc = run("", ("-b", "99"))
    expect_rc(proc, 2)
    expect_stderr_has(proc, "invalid bit width '99'")


@case
def startup_options() -> None:
    """-b / --org 决定初始位宽与起点。"""
    proc = run("a\nmov eax, 1\n\nq\n", ("-b", "32", "--org", "0x400"))
    expect_rc(proc, 0)
    expect_lines(proc, [row(0x400, [0xB8, 0x01, 0x00, 0x00, 0x00], "mov eax, 1",
                            width=8)], bits=32, org=0x400)


@case
def unknown_command_and_unassemble() -> None:
    """未知命令与空镜像上的 U 都只提示、不退出；两者文案不同。"""
    proc = run("z\nu\nq\n")
    expect_rc(proc, 0)
    expect_lines(proc, [])
    expect_stderr_has(proc, "unknown command 'z'", "outside the image")


@case
def help_command() -> None:
    """? 输出命令表（命令态下唯一会产出 stdout 的多行文本）。"""
    proc = run("?\nq\n")
    expect_rc(proc, 0)
    text = "\n".join(body_lines(proc))
    for needle in ("A ", "D ", "O ", "B ", "W ", "Q ", "? "):
        assert needle in text, f"帮助缺少 {needle!r}：\n{text}"


@case
def unassemble_after_assemble() -> None:
    """A 结束后 U 从该块的开头接着反汇编，版式与 A 的回显一致。"""
    proc = run("a\nmov ax, 0x1234\nint 0x21\nnop\n\nu\nq\n")
    expect_rc(proc, 0)
    expect_lines(proc, [
        row(0x100, [0xB8, 0x34, 0x12], "mov ax, 0x1234"),
        row(0x103, [0xCD, 0x21], "int 0x21"),
        row(0x105, [0x90], "nop"),
        row(0x100, [0xB8, 0x34, 0x12], "mov ax, 0x1234"),
        row(0x103, [0xCD, 0x21], "int 0x21"),
        row(0x105, [0x90], "nop"),
    ])


@case
def unassemble_addr_and_count() -> None:
    """U addr n 只看 n 条（条数是十六进制），随后裸 U 从游标继续。"""
    proc = run("a\nmov ax, 0x1234\nint 0x21\nnop\n\nu 103 1\nu\nq\n")
    expect_rc(proc, 0)
    expect_lines(proc, [
        row(0x100, [0xB8, 0x34, 0x12], "mov ax, 0x1234"),
        row(0x103, [0xCD, 0x21], "int 0x21"),
        row(0x105, [0x90], "nop"),
        row(0x103, [0xCD, 0x21], "int 0x21"),
        row(0x105, [0x90], "nop"),
    ])


@case
def unassemble_bits64() -> None:
    """bits 64 下地址列 8 位；编码正确反解（B8 无 REX.W 即 mov eax,imm32）。"""
    proc = run("b 64\na\nmov rax, 1\nret\n\nu\nq\n")
    expect_rc(proc, 0)
    expect_lines(proc, [
        "bits 64",
        row(0x100, [0xB8, 0x01, 0x00, 0x00, 0x00], "mov rax, 1", width=8),
        row(0x105, [0xC3], "ret", width=8),
        row(0x100, [0xB8, 0x01, 0x00, 0x00, 0x00], "mov eax, 0x1", width=8),
        row(0x105, [0xC3], "ret", width=8),
    ])


@case
def unassemble_empty_image() -> None:
    """镜像为空时 U 报地址越界，不崩、不打印垃圾行。"""
    proc = run("u\nq\n")
    expect_rc(proc, 0)
    assert body_lines(proc) == [], body_lines(proc)
    expect_stderr_has(proc, "outside the image")


@case
def unassemble_bad_args() -> None:
    """U 的地址与条数必须是十六进制。"""
    proc = run("a\nnop\n\nu zz\nu 100 zz\nq\n")
    expect_rc(proc, 0)
    expect_stderr_has(proc, "invalid address 'zz'", "invalid count 'zz'")


@case
def unassemble_unknown_byte_is_db() -> None:
    """镜像里认不出的字节按 db 退化（不静默跳过）。"""
    proc = run("a\ndb 0x0F\n\nu\nq\n")
    expect_rc(proc, 0)
    expect_lines(proc, [
        row(0x100, [0x0F], "db 0x0F"),
        row(0x100, [0x0F], "db 0x0F"),
    ])


@case
def tool_diagnostics_carry_codes() -> None:
    """工具级消息一律 `tatum-dbg: error[DBxxx]:`，不伪装成第 1 条语句的错误。

    这四条覆盖 DB001（行过长）/DB004（参数非法）/DB005（地址越界）/
    DB008（未知命令）；判据里有 `tatum-dbg: error[` 这个前缀，因此同一处
    也钉住了 ADR-0058 D6 的「工具级不走 `<dbg>:<序号>:` 形态」。
    """
    long_line = "a" + "x" * 1100
    # ADR-0113 起 D 的显式地址放宽到整个 64 KiB，越界地址用 0x10000。
    proc = run(f"x\nd zz\nd 10000\n{long_line}\nq\n")
    expect_rc(proc, 0)
    expect_stderr_has(
        proc,
        "tatum-dbg: error[DB008]: unknown command 'x'",
        "tatum-dbg: error[DB004]: invalid address 'zz'",
        "tatum-dbg: error[DB005]: address 0x10000 is outside the image",
        "tatum-dbg: error[DB001]: input line too long",
    )
    if "<dbg>:1:" in proc.stderr:
        raise AssertionError(
            f"工具级诊断不该带会话坐标，实际:\n{proc.stderr}")


@case
def startup_option_errors_carry_codes() -> None:
    """`parse_args` 阶段的错在 main 绑定诊断之前就会发生，仍要 tatum-dbg 前缀。"""
    proc = run("", ("-b", "12"))
    expect_rc(proc, 2)
    expect_stderr_has(proc, "tatum-dbg: error[DB007]: invalid bit width '12'")
    if "tatum: error[DB007]" in proc.stderr:
        raise AssertionError(
            f"启动参数错误落到了批处理前缀上，实际:\n{proc.stderr}")


@case
def write_failure_carries_code() -> None:
    """W 打不开目标文件时给 DB006，会话继续（退出码仍是 0）。"""
    proc = run("a\nnop\n\nw /nonexistent_dir_for_tatum/a.bin\nq\n")
    expect_rc(proc, 0)
    expect_stderr_has(proc, "tatum-dbg: error[DB006]: cannot open")


# ---------------------------------------------------------------- 配色（TC-142）
ANSI = "\x1b["


def run_env(script: str, args: tuple[str, ...] = (), env=None):
    """按需改环境变量（NO_COLOR / CLICOLOR_FORCE 的优先级用例）。"""
    assert EXE is not None, "EXE 未初始化"
    base = dict(os.environ)
    base.pop("NO_COLOR", None)
    base.pop("CLICOLOR_FORCE", None)
    if env:
        base.update(env)
    theme = () if any(a.startswith("--theme") for a in args) else ("--no-theme",)
    return subprocess.run(
        [EXE, *theme, *args],
        input=script,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        env=base,
    )


@case
def default_pipe_has_no_escape() -> None:
    """管道下 auto 关闭：整段输出没有 ESC（降级后与改动前逐字节相同）。"""
    proc = run("a\nmov ax, 1\n\nd 100 2\n?\nq\n")
    expect_rc(proc, 0)
    assert ANSI not in proc.stdout, "默认输出不应有 ESC"
    assert ANSI not in proc.stderr, "默认诊断不应有 ESC"


@case
def color_always_highlights_echo() -> None:
    """--color=always：A 模式回显的源码行按角色着色。"""
    proc = run("a\nmov ax, 0x1234\n\nq\n", ("--color=always",))
    expect_rc(proc, 0)
    out = proc.stdout
    assert "\x1b[33m" not in out  # 这里是助记符而非标签
    assert "\x1b[1;94mmov\x1b[0m" in out, out
    assert "\x1b[36max\x1b[0m" in out, out
    assert "\x1b[35m0x1234\x1b[0m" in out, out
    # 地址列按 address 角色（90）
    assert "\x1b[90m0100\x1b[0m" in out, out


@case
def color_never_has_no_escape() -> None:
    """--color=never：即使显式要求也不产生 ESC。"""
    proc = run("a\nmov ax, 1\n\nq\n", ("--color=never",))
    expect_rc(proc, 0)
    assert ANSI not in proc.stdout
    assert ANSI not in proc.stderr


@case
def color_always_marks_diagnostics() -> None:
    """诊断的 error 标签与码按角色包裹，消息正文保持原样。"""
    proc = run("a\nnop eax\n\nq\n", ("--color=always",))
    expect_rc(proc, 0)
    assert "\x1b[1;31merror\x1b[0m[\x1b[2m" in proc.stderr, proc.stderr


@case
def color_always_marks_command_table() -> None:
    """`?` 命令表的命令词按 command 角色着色，列宽不变。"""
    proc = run("?\nq\n", ("--color=always",))
    expect_rc(proc, 0)
    assert "  \x1b[1;36mD [addr [len]]\x1b[0m  hex dump" in proc.stdout, proc.stdout


@case
def show_colors_roundtrip() -> None:
    """--show-colors 的输出可以被 --theme 重读，且行为一致。"""
    shown = run("q\n", ("--show-colors",))
    expect_rc(shown, 0)
    assert '"color": "auto"' in shown.stdout
    assert '"tab": 4' in shown.stdout
    assert '"register": "36"' in shown.stdout
    with tempfile.TemporaryDirectory() as d:
        path = Path(d) / "shown.jsonc"
        path.write_text(shown.stdout, encoding="utf-8")
        a = run("a\nmov ax, 1\n\nq\n", ("--color=always",))
        b = run("a\nmov ax, 1\n\nq\n",
                ("--theme", str(path), "--color=always"))
        assert a.stdout == b.stdout, "重读主题后输出应完全一致"


@case
def theme_override_changes_roles() -> None:
    """主题文件覆盖生效：寄存器改成加粗绿，助记符改成 256 色。"""
    with tempfile.TemporaryDirectory() as d:
        path = Path(d) / "t.jsonc"
        path.write_text(
            '{\n  "register": "1;32",\n  "mnemonic": "38;5;214",\n}\n',
            encoding="utf-8",
        )
        proc = run("a\nmov ax, 1\n\nq\n",
                   ("--theme", str(path), "--color=always"))
        expect_rc(proc, 0)
        assert "\x1b[38;5;214mmov\x1b[0m" in proc.stdout, proc.stdout
        assert "\x1b[1;32max\x1b[0m" in proc.stdout, proc.stdout


@case
def theme_tab_width_key() -> None:
    """主题文件的 "tab": N 决定制表位宽度；越界报 DB009（ADR-0103 §7）。"""
    with tempfile.TemporaryDirectory() as d:
        path = Path(d) / "t.jsonc"
        path.write_text('{ "tab": 8 }\n', encoding="utf-8")
        shown = run("q\n", ("--theme", str(path), "--show-colors"))
        expect_rc(shown, 0)
        assert '"tab": 8' in shown.stdout, shown.stdout

        path.write_text('{ "tab": 0 }\n', encoding="utf-8")
        bad = run("q\n", ("--theme", str(path),))
        assert bad.returncode == 2, bad.returncode
        assert "[DB009]" in bad.stderr, bad.stderr
        assert "out of range" in bad.stderr, bad.stderr


@case
def theme_error_exits_2() -> None:
    """非法主题：DB009 + 文件名与行号，退出码 2（ADR-0103 D8）。"""
    with tempfile.TemporaryDirectory() as d:
        path = Path(d) / "bad.jsonc"
        path.write_text('{\n  "registr": "36"\n}\n', encoding="utf-8")
        proc = run("q\n", ("--theme", str(path)))
        expect_rc(proc, 2)
        expect_stderr_has(proc, "error[DB009]", "bad.jsonc:2:")


@case
def theme_missing_file_exits_2() -> None:
    proc = run("q\n", ("--theme", "no-such-theme.jsonc"))
    expect_rc(proc, 2)
    expect_stderr_has(proc, "error[DB009]", "cannot open theme file")


@case
def theme_and_no_theme_conflict() -> None:
    proc = run("q\n", ("--theme", "x.jsonc", "--no-theme"))
    expect_rc(proc, 2)
    expect_stderr_has(proc, "error[DB007]")


@case
def bad_color_value_exits_2() -> None:
    proc = run("q\n", ("--color=sometimes",))
    expect_rc(proc, 2)
    expect_stderr_has(proc, "error[DB007]", "invalid --color value")


@case
def no_color_env_disables_auto() -> None:
    proc = run_env("a\nnop\n\nq\n", (), env={"NO_COLOR": "1"})
    expect_rc(proc, 0)
    assert ANSI not in proc.stdout


@case
def explicit_always_beats_no_color() -> None:
    proc = run_env("a\nnop\n\nq\n", ("--color=always",),
                   env={"NO_COLOR": "1"})
    expect_rc(proc, 0)
    assert ANSI in proc.stdout


# ---------------------------------------------------------------- 行编辑器（TC-143）
@case
def raw_mode_never_enters_on_pipe() -> None:
    """管道下永不进 raw 路径：既没有括号粘贴开关，也没有任何重绘序列。

    这是 ADR-0104 D1 的「降级必须无损」——即使 `--color=always` 把颜色
    打开了，stdin 不是终端时也不能出现 `ESC[K` / `ESC[2J` / `ESC[?2004h`
    这类只有交互终端才该看到的东西。
    """
    proc = run("a\nmov ax, 1\n\nd 100 2\nq\n", ("--color=always",))
    expect_rc(proc, 0)
    for seq in ("\x1b[?2004h", "\x1b[?2004l", "\x1b[K", "\x1b[2J", "\x1b[1A",
                "\x1b[2A"):
        assert seq not in proc.stdout, f"管道输出里出现了重绘序列 {seq!r}"
    # 内容仍然是逐行回显，与 raw 路径无关（源码行按角色分了色，先剥 SGR）。
    plain = re.sub(r"\x1b\[[0-9;]*m", "", proc.stdout)
    assert "0100  B8 01 00" in plain, plain
    assert "mov ax, 1" in plain, plain


@case
def ctrl_c_byte_is_plain_input_on_pipe() -> None:
    """管道里 0x03 只是普通字节（不拦截、不退出），会话照旧继续。"""
    proc = run("a\nnop\n\n\x03\nq\n")
    expect_rc(proc, 0)
    assert ANSI not in proc.stdout
    # 那次提交把 0x03 当源码行，必然报错；错误之后会话仍接受 q 并正常退出。
    assert "[DB008]" not in proc.stdout


# ---------------------------------------------------------------- 执行（ADR-0112 / TC-159）
@case
def exec_register_view_and_set() -> None:
    """R 打印 16 位寄存器组；R reg 查看、R reg=value 设置（十六进制）。"""
    proc = run("r\nr ax\nr ax=1234\nr ax\nq\n")
    expect_rc(proc, 0)
    expect_lines(proc, [
        "AX=0000 CX=0000 DX=0000 BX=0000 SP=FFFE BP=0000 SI=0000 DI=0000 IP=0100 FLAGS=0000",
        "CS=0000 DS=0000 ES=0000 SS=0000",
        "AX=0000",
        "AX=1234",
        "AX=1234",
    ])


@case
def exec_step_single_and_multiple() -> None:
    """T 执行 mov 后打印反汇编行与寄存器摘要；T 2 含 HLT 后停机报错。"""
    proc = run("a\nmov ax, 0x1234\nhlt\n\nt\nt 2\nq\n")
    expect_rc(proc, 0)
    expect_lines(proc, [
        row(0x100, [0xB8, 0x34, 0x12], "mov ax, 0x1234"),
        row(0x103, [0xF4], "hlt"),
        "0100  B8 34 12                 mov ax, 0x1234",
        "AX=1234 BX=0000 CX=0000 DX=0000 SP=FFFE BP=0000 SI=0000 DI=0000 IP=0103 FLAGS=0000",
        "0103  F4                       hlt",
        "AX=1234 BX=0000 CX=0000 DX=0000 SP=FFFE BP=0000 SI=0000 DI=0000 IP=0104 FLAGS=0000",
    ])
    expect_stderr_has(proc, "[DB012]")


@case
def exec_rejects_unsupported_without_state_change() -> None:
    """白名单外指令（int 0x21）拒绝执行，IP 与寄存器保持不变。"""
    proc = run("a\nint 0x21\n\nt\nr ip\nq\n")
    expect_rc(proc, 0)
    expect_stderr_has(proc, "[DB012]")
    lines = body_lines(proc)
    assert lines[-1] == "IP=0100", lines


@case
def exec_rejects_bad_register_value() -> None:
    """非法寄存器名与非法数值都报 DB004，不改变状态。"""
    proc = run("r nope\nr ax=zz\nr ax\nq\n")
    expect_rc(proc, 0)
    assert proc.stderr.count("[DB004]") == 2, proc.stderr
    lines = body_lines(proc)
    assert lines == ["AX=0000"], lines


# ---------------------------------------------------------------- G 连续执行（TC-160）
@case
def go_to_halt() -> None:
    """G 从指定地址执行到 HLT，打印停机处反汇编、寄存器摘要与 halted。"""
    proc = run("a\nmov ax, 1\nhlt\n\ng 100\nq\n")
    expect_rc(proc, 0)
    expect_lines(proc, [
        row(0x100, [0xB8, 0x01, 0x00], "mov ax, 1"),
        row(0x103, [0xF4], "hlt"),
        "0103  F4                       hlt",
        "AX=0001 BX=0000 CX=0000 DX=0000 SP=FFFE BP=0000 SI=0000 DI=0000 IP=0104 FLAGS=0000",
        "halted",
    ])


@case
def go_stops_at_breakpoint() -> None:
    """G 的第二个及以后参数是断点地址；停在断点处、不执行该指令。"""
    proc = run("a\nmov ax, 1\nmov bx, 2\nhlt\n\ng 100 103\nr ip\nq\n")
    expect_rc(proc, 0)
    lines = body_lines(proc)
    assert "0103  BB 02 00                 mov bx, 0x2" in lines, lines
    assert any(l.startswith("AX=0001 BX=0000") and "IP=0103" in l for l in lines), lines
    assert lines[-2] == "breakpoint at 0103", lines
    assert lines[-1] == "IP=0103", lines


@case
def go_step_limit_reports_db013() -> None:
    """自跳转死循环在步数上限处报 DB013，交互器仍继续接受命令。"""
    proc = run("a\ndb 0xEB, 0xFE\n\ng 100\nr ip\nq\n")
    expect_rc(proc, 0)
    expect_stderr_has(proc, "[DB013]")
    assert body_lines(proc)[-1] == "IP=0100", body_lines(proc)


@case
def go_rejects_bad_breakpoint() -> None:
    """非十六进制的断点参数报 DB004，不改变 IP。"""
    proc = run("g 100 xyz\nr ip\nq\n")
    expect_rc(proc, 0)
    expect_stderr_has(proc, "[DB004]")
    assert body_lines(proc) == ["IP=0100"], body_lines(proc)


# ---------------------------------------------------------------- 调试命令集（ADR-0113 / TC-161）
@case
def mem_edit_changes_dump() -> None:
    """E 写执行内存后 D 看到新字节（D 与 T/G 同一份数据源）。"""
    proc = run("e 100 90 f4\nd 100 2\nq\n")
    expect_rc(proc, 0)
    expect_lines(proc, [drow(0x100, [0x90, 0xF4])])


@case
def dump_reflects_executed_store() -> None:
    """T 执行 push 改写栈内存后，D 在栈地址看到写入值。"""
    # mov ax,0x1234; push ax; hlt —— SP: FFFE→FFFC，写 [FFFC]=34 12（小端）
    proc = run("a\nmov ax, 0x1234\npush ax\nhlt\n\nt 2\nd fffc 2\nq\n")
    expect_rc(proc, 0)
    lines = body_lines(proc)
    assert any(l == drow(0xFFFC, [0x34, 0x12]) for l in lines), lines


@case
def mem_edit_rejects_bad_args() -> None:
    """E 的地址/字节非法报 DB004，地址越界报 DB005，状态不变。"""
    proc = run("e zz 90\ne 100 zz\ne 10000 90\nd 100 1\nq\n")
    expect_rc(proc, 0)
    assert proc.stderr.count("[DB004]") == 2, proc.stderr
    assert proc.stderr.count("[DB005]") == 1, proc.stderr
    assert body_lines(proc) == [drow(0x100, [0x00])], body_lines(proc)


@case
def persistent_breakpoint_lists_and_clears() -> None:
    """P 无参列出、带地址添加、-addr 删除、* 清空。"""
    proc = run("p\np 103\np 105\np\np -103\np\np *\np\nq\n")
    expect_rc(proc, 0)
    expect_lines(proc, [
        "breakpoints: (none)",
        "breakpoint added: 0103",
        "breakpoint added: 0105",
        "breakpoints: 0103 0105",
        "breakpoint removed: 0103",
        "breakpoints: 0105",
        "breakpoints cleared",
        "breakpoints: (none)",
    ])


@case
def persistent_breakpoint_survives_assemble_and_go() -> None:
    """P 断点在 A 重新装配后保留；G 无参时并入持久断点。"""
    # 两次 A 装配相同代码，断点 0103 在重装配后仍落在 mov bx 上。
    code = "a\nmov ax, 1\nmov bx, 2\nhlt\n\n"
    proc = run(code + "p 103\n" + code + "g\nr ip\nq\n")
    expect_rc(proc, 0)
    lines = body_lines(proc)
    assert any(l == "breakpoint at 0103" for l in lines), lines
    assert lines[-1] == "IP=0103", lines


@case
def persistent_breakpoint_rejects_bad_args() -> None:
    """P 的非法地址与超过 8 个断点报 DB004。"""
    proc = run("p zz\n" + "".join(f"p {i}\n" for i in range(1, 10)) + "q\n")
    expect_rc(proc, 0)
    assert proc.stderr.count("[DB004]") == 2, proc.stderr


@case
def flags_view_and_set() -> None:
    """F 无参符号列出 9 个标志位；F flag=0/1 置位/清零。"""
    proc = run("f\nf zf=1\nf\nf zf=0\nf cf=1\nf\nq\n")
    expect_rc(proc, 0)
    lines = body_lines(proc)
    assert lines[0] == ("CF=0 PF=0 AF=0 ZF=0 SF=0 "
                        "TF=0 IF=0 DF=0 OF=0"), lines
    assert lines[1] == "ZF=1", lines
    assert "ZF=1" in lines[2] and "CF=0" in lines[2], lines
    assert lines[3] == "ZF=0", lines
    assert lines[4] == "CF=1", lines
    assert "CF=1" in lines[5] and "ZF=0" in lines[5], lines


@case
def flags_rejects_bad_args() -> None:
    """F 的非法标志名与非法值报 DB004，状态不变。"""
    proc = run("f nope=1\nf zf=2\nf\nq\n")
    expect_rc(proc, 0)
    assert proc.stderr.count("[DB004]") == 2, proc.stderr
    assert body_lines(proc)[-1] == (
        "CF=0 PF=0 AF=0 ZF=0 SF=0 TF=0 IF=0 DF=0 OF=0"
    ), body_lines(proc)


# ---------------------------------------------------------------- 条件断点与观察点（TC-162）
@case
def conditional_breakpoint_stops_only_when_true() -> None:
    """C 条件为假时继续、为真时才停；同一地址第二次经过命中。"""
    # 0100 mov ax,1 / 0103 mov ax,0x1234 / 0106 jmp 0103 / 0108 hlt
    proc = run(
        "a\nmov ax, 1\nmov ax, 0x1234\njmp 0x103\nhlt\n\n"
        "c 103 ax=1234\ng\nr ax\nq\n"
    )
    expect_rc(proc, 0)
    lines = body_lines(proc)
    assert sum(1 for l in lines if l == "breakpoint at 0103 (ax=1234)") == 1, lines
    assert lines[-1] == "AX=1234", lines


@case
def conditional_breakpoint_flag_condition() -> None:
    """C 支持标志条件：cmp 置 ZF 后到 0102 才停。"""
    proc = run("a\ncmp ax, ax\nnop\nhlt\n\nc 102 zf=1\ng\nr ip\nq\n")
    expect_rc(proc, 0)
    lines = body_lines(proc)
    assert "breakpoint at 0102 (zf=1)" in lines, lines
    assert lines[-1] == "IP=0102", lines


@case
def conditional_breakpoint_rejects_bad_expr() -> None:
    """C 的未知寄存器、非法运算符与非法地址报 DB004，状态不变。"""
    proc = run("c 100 zz=1\nc 100 ax=>1\nc zz ax=1\nf\nq\n")
    expect_rc(proc, 0)
    assert proc.stderr.count("[DB004]") == 3, proc.stderr
    assert body_lines(proc)[-1] == (
        "CF=0 PF=0 AF=0 ZF=0 SF=0 TF=0 IF=0 DF=0 OF=0"
    ), body_lines(proc)


@case
def watchpoint_stops_on_write() -> None:
    """M 监控的地址被写入后停，输出观察地址与当前 IP。"""
    # 0100 mov byte [0x200],1（C6 形式）/ 0105 hlt
    proc = run("a\nmov byte [0x200], 1\nhlt\n\nm 200\ng\nr ip\nq\n")
    expect_rc(proc, 0)
    lines = body_lines(proc)
    assert "watchpoint at 0200" in lines, lines
    assert lines[-1] == "IP=0105", lines


@case
def watchpoint_ignores_reads_only() -> None:
    """只写观察点不因读内存而停，程序正常 HLT。"""
    proc = run("a\nmov bl, [0x200]\nhlt\n\nm 200\ng\nq\n")
    expect_rc(proc, 0)
    assert "[DB008]" not in proc.stderr, proc.stderr
    lines = body_lines(proc)
    assert "halted" in lines, lines
    assert not any(l.startswith("watchpoint at ") for l in lines), lines


@case
def watchpoint_net_change_limitation() -> None:
    """指令边界快照的固有限制：写回原值检测不到。"""
    proc = run("a\nmov byte [0x200], 1\nhlt\n\ne 200 1\nm 200\ng\nq\n")
    expect_rc(proc, 0)
    assert "[DB008]" not in proc.stderr, proc.stderr
    lines = body_lines(proc)
    assert "halted" in lines, lines
    assert not any(l.startswith("watchpoint at ") for l in lines), lines


@case
def watchpoint_list_add_remove_clear() -> None:
    """M 无参列出、带地址添加、-addr 删除、* 清空（与 P 同构）。"""
    proc = run("m\nm 200\nm 201\nm\nm -200\nm\nm *\nm\nq\n")
    expect_rc(proc, 0)
    expect_lines(proc, [
        "watchpoints: (none)",
        "watchpoint added: 0200",
        "watchpoint added: 0201",
        "watchpoints: 0200 0201",
        "watchpoint removed: 0200",
        "watchpoints: 0201",
        "watchpoints cleared",
        "watchpoints: (none)",
    ])


@case
def c_and_m_survive_reassemble() -> None:
    """C/M 与 P 一样是会话属性：A 重装配后仍参与 G。"""
    code = "a\nmov ax, 1\nhlt\n\n"
    proc = run(code + "c 103 ax=1\nm 200\n" + code + "g\nr ip\nq\n")
    expect_rc(proc, 0)
    lines = body_lines(proc)
    assert "breakpoint at 0103 (ax=1)" in lines, lines
    assert lines[-1] == "IP=0103", lines


# ---------------------------------------------------------------- 主流程
def main() -> int:
    global EXE
    ap = argparse.ArgumentParser(description="tatum-dbg 黑盒测试")
    ap.add_argument("--exe", required=True, help="tatum-dbg 可执行文件路径")
    ap.add_argument("-k", dest="filter", default=None, help="按用例名正则过滤")
    args = ap.parse_args()
    EXE = args.exe
    if not Path(EXE).is_file():
        sys.stderr.write(f"找不到可执行文件：{EXE}\n")
        return 1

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
