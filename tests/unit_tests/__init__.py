#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""tatum 的黑盒单元测试（Python 版）。

自动发现并运行 tests/golden 目录下全部 golden 测试用例，同时保留
原有的 11 个内联单元测试，总用例数超过 100 个。忠实复现 CMake
侧的全部运行语义，包括命令行参数、环境变量、工作目录、十六进制
比对、路径前缀归一化等，确保与现有 CTest 行为完全一致。

用法：

    python tests/unit_tests.py --tatum build/bin/tatum.exe
    python tests/unit_tests.py -t build/tatum -v
    python tests/unit_tests.py -t build/tatum -k "macro|rep"
    python tests/unit_tests.py -t build/tatum -q

启动时会在终端顶部打印 tests/Logo 中的 ASCII Logo（着色时呈苔藓绿）。
默认逐个显示测试状态，-q 切换为简洁的进度点模式。

二进制查找顺序：--tatum 参数 > TATUM_BIN 环境变量 > 项目目录下
build*/out* 等常见构建目录（含 bin/<Config> 多配置布局）。

只依赖标准库。彩色输出在非 TTY 或 NO_COLOR 环境下自动关闭，
可用 --color / --no-color 显式控制。
"""

from __future__ import annotations

import argparse
import functools
import os
import re
import struct
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from typing import Callable

ROOT = Path(__file__).resolve().parent.parent.parent
GOLDEN_DIR = ROOT / "tests" / "golden"

# ---- ANSI 颜色 ----
RESET = "\033[0m"
BOLD = "\033[1m"
DIM = "\033[2m"
RED = "\033[31m"
GREEN = "\033[32m"
YELLOW = "\033[33m"
CYAN = "\033[36m"

# 全局状态：tatum 可执行文件路径与是否着色，由 main() 设置。
BINARY: str | None = None
USE_COLOR = False


def _candidate_paths(exe: str) -> list[Path]:
    """枚举常见 CMake 输出位置，覆盖单/多配置生成器的目录布局。

    顺序即优先级：本项目约定的构建树是 `build/debug`、`build/release`
    （Ninja 单配置预设，见 `docs/operations.md` §2），排在最前；`build*`
    一并列出是为了兼容 `build-dev` 这类临时树与历史多配置 `build/`；
    `temp/build*` 是 2026-11-20 之前按配置分树时的历史开发树，放后面。
    顺序只影响候选的枚举次序，最终由 `find_binary` 取**最近链接**的那个。
    """
    paths: list[Path] = []
    configs = ("Debug", "Release", "RelWithDebInfo", "MinSizeRel")
    bases = (
        [ROOT / "build"]
        + sorted(ROOT.glob("build*"))
        + sorted(ROOT.glob("temp/build*"))
        + sorted(ROOT.glob("out*"))
        + sorted(ROOT.glob("cmake-build-*"))
    )
    # Ninja 单配置预设布局（2026-12-23 起）：build/<config>/bin/tatum(.exe)
    for d in sorted(ROOT.glob("build/*")):
        paths.append(d / "bin" / exe)
    for d in bases:
        paths.append(d / exe)                      # <build>/tatum(.exe)
        for cfg in configs:
            paths.append(d / cfg / exe)            # <build>/<Config>/...
            paths.append(d / "bin" / cfg / exe)    # <build>/bin/<Config>/...
    return paths


def _resolve_exe(path: Path) -> str | None:
    """路径存在则返回字符串路径；Windows 上允许省略 .exe 后缀。"""
    if path.is_file():
        return str(path)
    if os.name == "nt" and path.suffix.lower() != ".exe":
        pe = path.with_suffix(".exe")
        if pe.is_file():
            return str(pe)
    return None


def find_binary(explicit: str | None) -> str | None:
    """按优先级查找 tatum 可执行文件，找不到返回 None。

    显式指定（`--tatum` / `TATUM_BIN`）时**不回落到自动查找**：路径写错却
    悄悄换用别的构建（旧树里可能留着过期二进制）会让测试拿过期二进制跑出
    「假失败」，比直接报错难查得多。
    """
    for given, origin in ((explicit, "--tatum"), (os.environ.get("TATUM_BIN"), "TATUM_BIN")):
        if not given:
            continue
        found = _resolve_exe(Path(given))
        if found is None:
            print(f"错误：{origin} 指定的可执行文件不存在：{given}", file=sys.stderr)
            return None
        return found

    exe = "tatum.exe" if os.name == "nt" else "tatum"
    found: list[tuple[float, str]] = []
    for candidate in _candidate_paths(exe):
        resolved = _resolve_exe(candidate)
        if resolved is None:
            continue
        try:
            found.append((os.path.getmtime(resolved), resolved))
        except OSError:
            continue
    if not found:
        return None
    # 多棵树并存时取**最近链接**的那个：别让迁移前的旧产物抢先。
    return max(found)[1]


LOGO_PATH = Path(__file__).resolve().parent.parent / "Logo"


def print_logo() -> None:
    """打印 tests/Logo 中的 ASCII Logo（着色时呈苔藓绿）。"""
    if not LOGO_PATH.is_file():
        return
    text = LOGO_PATH.read_text(encoding="utf-8").rstrip("\n")
    for line in text.splitlines():
        print(f"{GREEN}{line}{RESET}" if USE_COLOR else line)
    print()
    sys.stdout.flush()


def _normalize_line_endings(text: str) -> str:
    """把 CRLF 统一转为 LF，行尾归一化。"""
    return text.replace("\r\n", "\n")

# 这些参数一旦出现，说明调用方自己选定了方言或执行模式；断言「比预处理文本」
# 的助手与 golden 生成器据此决定是否补 `--syntax=nasm -E`（ADR-0260：宏系统
# 绑定到 --syntax，默认方言 tatum 走卫生 '#' 展开，不再是 % 预处理）。
MODE_ARGS = (
    "--syntax",
    "-E",
    "--preprocess",
    "--no-preprocess",
    "--emit-asm",
    "--dump-tokens",
    "--disasm",
    "--emit-doc",
    "-M",
    "--dependencies",
)


def _read_normalized_text(path: Path) -> str:
    """读取文件并归一化行尾。"""
    return _normalize_line_endings(path.read_text(encoding="utf-8", errors="replace"))


def _replace_prefix(text: str, prefix: str, repl: str) -> str:
    """把文本中的指定路径前缀替换为目标字符串（用于行标记归一化）。"""
    return text.replace(prefix, repl)


def _file_to_hex(path: Path) -> str:
    """把二进制文件读为小写十六进制字符串。"""
    data = path.read_bytes()
    return "".join(f"{b:02x}" for b in data)


class TatumTestCase(unittest.TestCase):
    """黑盒测试基类：经 stdin 送入源码，捕获 stdout/stderr。

    默认方言是 `tatum`（出产物），而本助手的语义是「比 NASM 方言的 % 预处理
    文本」，因此默认补 `--syntax=nasm -E`；调用方自己点名了方言或模式（下列
    参数）时不再补——那说明这条用例要测的就是那条路径。
    """

    _MODE_ARGS = MODE_ARGS

    def run_tatum(self, source: str, *args: str) -> subprocess.CompletedProcess:
        assert BINARY is not None, "BINARY 未初始化"
        explicit = any(
            a in self._MODE_ARGS or a.startswith("--syntax")
            or a.startswith("--emit-doc") for a in args
        )
        prefix = () if explicit else ("--syntax=nasm", "-E")
        # 主题文件与用例无关：默认不读，避免工作目录里恰好有
        # tatum-theme.jsonc 时污染既有断言（TC-142）。
        theme = () if any(a.startswith("--theme") for a in args) else ("--no-theme",)
        cmd = [BINARY, "--no-config", *theme, *prefix, *args, "-"]
        return subprocess.run(
            cmd,
            input=source,
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
        )

    def assert_output(self, source: str, expected: str, *args: str) -> None:
        """运行并断言退出码为 0 且 stdout 与期望逐行相等。"""
        proc = self.run_tatum(source, *args)
        self.assertEqual(
            proc.returncode,
            0,
            "tatum 退出码 %d\nstderr:\n%s" % (proc.returncode, proc.stderr),
        )
        self.assertEqual(proc.stdout.splitlines(), expected.splitlines())

    def assert_error(self, source: str, message: str, *args: str) -> None:
        """运行并断言退出码非零、stderr 含指定片段。"""
        proc = self.run_tatum(source, *args)
        self.assertNotEqual(proc.returncode, 0, "预期非零退出码")
        self.assertIn(message, proc.stderr)


# ============================================================================
# 原有的 11 个手工内联用例，作为快速回归保留
# ============================================================================

class TestDefine(TatumTestCase):
    def test_substitution(self):
        self.assert_output(
            "%define WIDTH 32\n"
            "%define HEIGHT 16\n"
            "    db WIDTH\n"
            "    db HEIGHT + WIDTH\n",
            "    db 32\n"
            "    db 16 + 32\n",
        )

    def test_empty_define_collapses(self):
        self.assert_output(
            "%define EMPTY\n"
            "    db EMPTY 7\n",
            "    db  7\n",
        )


class TestMacro(TatumTestCase):
    def test_multiline_parameterized(self):
        self.assert_output(
            "%macro emit 2\n"
            "    db %1 ; first\n"
            "    db %2\n"
            "%endmacro\n"
            "emit 1, 2\n"
            "emit 3, 4\n",
            "    db 1 ; first\n"
            "    db 2\n"
            "    db 3 ; first\n"
            "    db 4\n",
        )


class TestConditional(TatumTestCase):
    def test_if_elif_else(self):
        self.assert_output(
            "%define LEVEL 2\n"
            "%if LEVEL > 3\n"
            "db 1\n"
            "%elif LEVEL == 2\n"
            "db 2\n"
            "%else\n"
            "db 3\n"
            "%endif\n"
            "%if 0\n"
            "db 4\n"
            "%endif\n"
            "db 5\n",
            "db 2\n"
            "db 5\n",
        )

    def test_ifdef_ifndef_undef(self):
        self.assert_output(
            "%define FOO 1\n"
            "%ifdef FOO\n"
            "db 1\n"
            "%endif\n"
            "%ifndef FOO\n"
            "db 2\n"
            "%endif\n"
            "%undef FOO\n"
            "%ifndef FOO\n"
            "db 3\n"
            "%endif\n",
            "db 1\n"
            "db 3\n",
        )


class TestExpression(TatumTestCase):
    def test_assign_arithmetic(self):
        self.assert_output(
            "%assign TOTAL 1 + 2 * 3\n"
            "%assign NEG -5\n"
            "%assign SHIFTED 1 << 4\n"
            "%assign NEXT TOTAL + 1\n"
            "    db TOTAL, NEG, SHIFTED, NEXT\n",
            "    db 7, -5, 16, 8\n",
        )

    def test_assign_charconst_folds_to_number(self):
        """%assign 只存数值（ADR-0051）：四种宽度都展开成同一个十进制数。"""
        self.assert_output(
            "%assign ch 'ab'\n"
            "    db ch\n"
            "    dw ch\n"
            "    dd ch\n"
            "    dq ch\n",
            "    db 25185\n"
            "    dw 25185\n"
            "    dd 25185\n"
            "    dq 25185\n",
        )

    def test_assign_charconst_warns_at_definition(self):
        """折叠字符常量时在定义点告警，退出码仍为 0（ADR-0051 D2）。"""
        proc = self.run_tatum("%assign ch 'ab'\n    dq ch\n")
        self.assertEqual(proc.returncode, 0, "stderr:\n%s" % proc.stderr)
        self.assertIn("character constant 'ab' folded into 25185", proc.stderr)
        self.assertIn("use %define for a string macro", proc.stderr)
        self.assertIn("'%assign ch'", proc.stderr)

    def test_assign_charconst_in_expression(self):
        """参与运算时同样折成数值：'ab' + 1 = 25186，且不告警。"""
        self.assert_output(
            "%assign ch 'ab' + 1\n"
            "    dd ch\n",
            "    dd 25186\n",
        )
        proc = self.run_tatum("%assign ch 'ab' + 0\n    dd ch\n")
        self.assertEqual(proc.returncode, 0, "stderr:\n%s" % proc.stderr)
        self.assertNotIn("folded into", proc.stderr)

    def test_assign_charconst_eight_bytes(self):
        """上限 8 字节，按小端取满 64 位。"""
        self.assert_output(
            "%assign ch 'abcdefgh'\n"
            "    dq ch\n",
            "    dq 7523094288207667809\n",
        )

    def test_assign_charconst_too_long(self):
        self.assert_error("%assign ch 'abcdefghi'\n", "character constant too long")

    def test_assign_charconst_dquote_rejected(self):
        # ADR-0069：表达式位置的字符常量接受单引号与反引号，双引号仍拒收。
        self.assert_error(
            '%assign ch "ab"\n',
            "only single-quoted or backquoted character constants",
        )

    def test_assign_charconst_backtick_accepted(self):
        """ADR-0069：反引号字符常量解转义后折成数值。"""
        self.assert_output(
            "%assign ch `\\n`\n"
            "    dd ch\n",
            "    dd 10\n",
        )


class TestRepetition(TatumTestCase):
    def test_rep_with_assign(self):
        self.assert_output(
            "%assign i 0\n"
            "%rep 3\n"
            "%assign i i + 1\n"
            "    db i\n"
            "%endrep\n",
            "    db 1\n"
            "    db 2\n"
            "    db 3\n",
        )


class TestString(TatumTestCase):
    def test_strlen(self):
        self.assert_output(
            '%strlen L1 "hello"\n'
            '%strlen L2 "ab"\n'
            "    db L1, L2\n",
            "    db 5, 2\n",
        )


class TestErrors(TatumTestCase):
    def test_division_by_zero(self):
        self.assert_error("%assign x 1 / 0\n", "division by zero")

    def test_unknown_directive(self):
        self.assert_error("%bogus stuff here\n", "unknown directive")

    def test_user_error(self):
        self.assert_error(
            "%define REASON missing config\n"
            "%if 1\n"
            "%error build failed: REASON\n"
            "%endif\n",
            "build failed: missing config",
        )


class TestListing(TatumTestCase):
    """预处理清单（-l）在传统前端上的契约（ADR-0070 / TC-104）。"""

    def _run_file(self, directory, source, *args):
        assert BINARY is not None, "BINARY 未初始化"
        src = Path(directory) / "case.asm"
        src.write_text(source, encoding="utf-8")
        lst = Path(directory) / "case.lst"
        proc = subprocess.run(
            [BINARY, "--no-config", *args, "-l", str(lst), str(src)],
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
        )
        return proc, lst

    def test_preproc_listing_written(self):
        """--syntax=nasm -E 给 -l 就出清单，头部是预处理清单标识。"""
        with tempfile.TemporaryDirectory() as d:
            proc, lst = self._run_file(d, "    db 1\n", "--syntax=nasm", "-E")
            self.assertEqual(proc.returncode, 0, "stderr:\n%s" % proc.stderr)
            self.assertTrue(lst.exists(), "清单文件没有生成")
            text = lst.read_text(encoding="utf-8")
            self.assertIn("; tatum preprocessed listing for", text)
            self.assertIn("; text preprocessor", text)

    def test_list_and_stdout_conflict(self):
        """-l - 且没有 -o：清单与产物都要 stdout，必须拒绝（CL010）。"""
        proc = self.run_tatum("    db 1\n", "-l", "-")
        self.assertEqual(proc.returncode, 2, "stderr:\n%s" % proc.stderr)
        self.assertIn("listing and output cannot both go to stdout", proc.stderr)

    def test_list_not_written_on_failure(self):
        """预处理失败时不产出清单（ADR-0070 D5）。"""
        with tempfile.TemporaryDirectory() as d:
            proc, lst = self._run_file(d, "%error boom\n", "--syntax=nasm", "-E")
            self.assertEqual(proc.returncode, 1, "stderr:\n%s" % proc.stderr)
            self.assertFalse(lst.exists(), "失败的运行留下了清单文件")


class TestAssemble(TatumTestCase):
    """一条命令走完宏替换 + 汇编（ADR-0071 / TC-105；ADR-0260 起由 --syntax=nasm 绑定）。"""

    SRC = (
        "%define N 3\n"
        "%macro f 1\n"
        "    db %1\n"
        "%endmacro\n"
        "bits 16\n"
        "start:\n"
        "f N\n"
        "    jmp start\n"
    )

    def _run_src(self, directory, *args):
        assert BINARY is not None, "BINARY 未初始化"
        src = Path(directory) / "case.asm"
        src.write_text(self.SRC, encoding="utf-8")
        proc = subprocess.run(
            [BINARY, "--no-config", *args, str(src)],
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
        )
        return proc, src

    def test_preprocess_flag_matches_long_form(self):
        """-E 与 --preprocess 逐字节相同（同一件事的两种写法）。"""
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / "case.asm"
            src.write_text(self.SRC, encoding="utf-8")
            short = subprocess.run(
                [BINARY, "--no-config", "--syntax=nasm", "-E", str(src)],
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
            )
            self.assertEqual(short.returncode, 0, "stderr:\n%s" % short.stderr)
            long = subprocess.run(
                [BINARY, "--no-config", "--syntax=nasm", "--preprocess", str(src)],
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
            )
            self.assertEqual(long.returncode, 0, "stderr:\n%s" % long.stderr)
            self.assertEqual(short.stdout, long.stdout)

    def test_assemble_matches_two_step(self):
        """--syntax=nasm 一条命令的二进制与「先展开再 --no-preprocess 汇编」逐字节一致。"""
        with tempfile.TemporaryDirectory() as d:
            one = Path(d) / "one.bin"
            proc, src = self._run_src(d, "--syntax=nasm", "-o", str(one))
            self.assertEqual(proc.returncode, 0, "stderr:\n%s" % proc.stderr)

            pp = Path(d) / "case.pp"
            step1 = subprocess.run(
                [BINARY, "--no-config", "--syntax=nasm", "-E", "--line-markers",
                 "-o", str(pp), str(src)],
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
            )
            self.assertEqual(step1.returncode, 0, "stderr:\n%s" % step1.stderr)
            two = Path(d) / "two.bin"
            step2 = subprocess.run(
                [BINARY, "--no-config", "--syntax=nasm", "--no-preprocess",
                 "-o", str(two), str(pp)],
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
            )
            self.assertEqual(step2.returncode, 0, "stderr:\n%s" % step2.stderr)
            self.assertEqual(one.read_bytes(), two.read_bytes())

    def test_assemble_elf64_matches_two_step(self):
        """对象格式同样成立：-f elf64 的一条命令 ≡ 两步式。"""
        src64 = (
            "%define REG rax\n"
            "bits 64\n"
            "start:\n"
            "    mov REG, 60\n"
            "    jmp start\n"
        )
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / "case64.asm"
            src.write_text(src64, encoding="utf-8")
            one = Path(d) / "one.o"
            proc = subprocess.run(
                [BINARY, "--no-config", "--syntax=nasm", "-f", "elf64",
                 "-o", str(one), str(src)],
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
            )
            self.assertEqual(proc.returncode, 0, "stderr:\n%s" % proc.stderr)

            pp = Path(d) / "case64.pp"
            subprocess.run(
                [BINARY, "--no-config", "--syntax=nasm", "-E", "-o", str(pp),
                 str(src)],
                capture_output=True,
                check=True,
            )
            two = Path(d) / "two.o"
            step2 = subprocess.run(
                [BINARY, "--no-config", "--syntax=nasm", "--no-preprocess", "-f", "elf64",
                 "-o", str(two), str(pp)],
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
            )
            self.assertEqual(step2.returncode, 0, "stderr:\n%s" % step2.stderr)
            self.assertEqual(one.read_bytes(), two.read_bytes())

    def test_preprocess_conflicts_with_no_preprocess(self):
        """-E（停在展开）与 --no-preprocess（直接汇编）互斥（CL006）。"""
        proc = self.run_tatum("    db 1\n", "--syntax=nasm", "-E", "--no-preprocess")
        self.assertEqual(proc.returncode, 2, "stderr:\n%s" % proc.stderr)
        self.assertIn("--preprocess (-E) and --no-preprocess are mutually exclusive",
                      proc.stderr)

    def test_no_preprocess_conflicts_with_dependencies(self):
        """-M 需要预处理阶段的 include 追踪，不能跳过（CL006）。"""
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "case.bin"
            proc, _src = self._run_src(d, "--syntax=nasm", "--no-preprocess", "-M",
                                       "-o", str(out))
            self.assertEqual(proc.returncode, 2, "stderr:\n%s" % proc.stderr)
            self.assertIn("--dependencies (-M) and --no-preprocess are mutually exclusive",
                          proc.stderr)

    def test_no_preprocess_rejected_under_tatum(self):
        """tatum 没有可跳过的独立文本预处理层：--no-preprocess 报 CL007。"""
        proc = self.run_tatum("    db 1\n", "--no-preprocess")
        self.assertEqual(proc.returncode, 2, "stderr:\n%s" % proc.stderr)
        self.assertIn("--no-preprocess requires --syntax=nasm|masm|asm86", proc.stderr)

    def test_assemble_failure_writes_nothing(self):
        """预处理失败就停：不产出二进制，也不产出清单（ADR-0039 D2）。"""
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "case.bin"
            lst = Path(d) / "case.lst"
            src = Path(d) / "case.asm"
            src.write_text("%error boom\n    nop\n", encoding="utf-8")
            proc = subprocess.run(
                [BINARY, "--no-config", "--syntax=nasm", "-o", str(out),
                 "-l", str(lst), str(src)],
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
            )
            self.assertEqual(proc.returncode, 1, "stderr:\n%s" % proc.stderr)
            self.assertFalse(out.exists(), "失败的运行留下了二进制")
            self.assertFalse(lst.exists(), "失败的运行留下了清单")


class TestDialectCli(unittest.TestCase):
    """ADR-0260 (TC-411): --syntax is the single selector; --frontend/-a/--assemble are gone."""

    def _run(self, source, *args, name="t.ttm"):
        assert BINARY is not None, "BINARY 未初始化"
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / name
            src.write_bytes((source).encode("utf-8"))
            out = Path(d) / "t.bin"
            proc = subprocess.run(
                [BINARY, "--no-config", *args, "-o", str(out), str(src)],
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
            )
            data = out.read_bytes() if out.exists() else None
        return proc, data

    def test_removed_frontend_flags(self):
        """ADR-0260 D1: --frontend, -a and --assemble are unrecognized options (CL011, rc 2)."""
        for flag in ("--frontend=lang", "-a", "--assemble"):
            with self.subTest(flag=flag):
                proc = subprocess.run(
                    [BINARY, "--no-config", flag, "-"],
                    input="nop\n",
                    capture_output=True,
                    text=True,
                    encoding="utf-8",
                    errors="replace",
                )
                self.assertEqual(proc.returncode, 2, proc.stderr)
                self.assertIn("CL011", proc.stderr)
                self.assertIn("option", proc.stderr)

    def test_nasm_one_step_expands_and_assembles(self):
        """--syntax=nasm expands %define/%macro and assembles in one command."""
        proc, data = self._run(
            "%define N 3\n%macro f 1\n    db %1\n%endmacro\nf N\n",
            "--syntax=nasm", name="t.asm")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(data, bytes([3]))

    def test_masm_and_asm86_one_step_preprocess(self):
        """--syntax=masm|asm86 run the MASM text preprocessor and assemble in one step."""
        source = "REPT 2\n    NOP\nENDM\nIF 1\n    DB 7\nENDIF\n"
        for syntax in ("masm", "asm86"):
            with self.subTest(syntax=syntax):
                proc, data = self._run(source, f"--syntax={syntax}", name="t.asm")
                self.assertEqual(proc.returncode, 0, proc.stderr)
                self.assertEqual(data, bytes.fromhex("909007"))

    def test_native_define_dash_d(self):
        """Native tatum -D binds top-level #const values; bare -D NAME is 1."""
        source = (
            "#if (DEBUG == 3) {\n"
            "    db DEBUG\n"
            "}\n"
            "#if (defined(FLAG)) {\n"
            "    db 9\n"
            "}\n"
        )
        proc, data = self._run(source, "-DDEBUG=3", "-DFLAG")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(data, bytes([3, 9]))

    def test_native_define_invalid_diagnostics(self):
        """Invalid -D names or values are rejected with CL002, not silently ignored."""
        proc, data = self._run("db 1\n", "-D1BAD")
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("CL002", proc.stderr)
        self.assertIsNone(data)
        proc, data = self._run("db 1\n", "-DBAD=xyz")
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("CL002", proc.stderr)
        self.assertIsNone(data)

    def test_native_dash_e_expands_to_pure_assembly(self):
        """tatum -E emits the hygienic expansion result with no '#' directives left."""
        assert BINARY is not None, "BINARY 未初始化"
        source = (
            "#macro pair(v) {\n"
            "    db v\n"
            "}\n"
            "#for (i in 1..3) {\n"
            "    pair(i)\n"
            "}\n"
        )
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / "t.ttm"
            src.write_bytes((source).encode("utf-8"))
            proc = subprocess.run(
                [BINARY, "--no-config", "-E", str(src)],
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
            )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertNotIn("#", proc.stdout)
        self.assertIn("db 1", proc.stdout)
        self.assertIn("db 2", proc.stdout)

    def test_native_meta_disabled_under_text_dialects(self):
        """#macro does not execute under nasm/masm/asm86; clean diagnostic, no artifact."""
        source = "#macro m() {\n    db 1\n}\nm()\n"
        for syntax in ("nasm", "masm", "asm86"):
            with self.subTest(syntax=syntax):
                proc, data = self._run(source, f"--syntax={syntax}", name="t.asm")
                self.assertEqual(proc.returncode, 1, proc.stderr)
                self.assertIn("LX004", proc.stderr)
                self.assertIsNone(data)

    def test_percent_directive_under_tatum_reports_as165(self):
        """% directives under --syntax=tatum point at '#' or --syntax=nasm (AS165)."""
        proc, data = self._run("%define X 1\ndb X\n")
        self.assertEqual(proc.returncode, 1, proc.stderr)
        self.assertIn("AS165", proc.stderr)
        self.assertIn("use '#' meta-directives or pass --syntax=nasm", proc.stderr)
        self.assertIsNone(data)


class TestTimes(TatumTestCase):
    """`times` 伪指令与 `$$` 段首偏移（ADR-0073 / TC-107）。

    这批用例要读**产物字节**，所以不能走 `run_tatum()`（它经 stdin 送源码、
    默认补 `-E`）：标准输入无法派生产物名，且 stdout 是文本模式装不下二进制。
    统一写临时文件 + `-o out.bin`。
    """

    def _asm(self, source, *args):
        """汇编一段源码，返回 (proc, bytes)。bytes 为 None 表示没有产物。"""
        assert BINARY is not None, "BINARY 未初始化"
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / "t.asm"
            src.write_text(source, encoding="utf-8")
            out = Path(d) / "t.bin"
            proc = subprocess.run(
                [BINARY, "--no-config", "-f", "bin", "-o", str(out), *args,
                 str(src)],
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
            )
            data = out.read_bytes() if out.exists() else None
        return proc, data

    def assert_bytes(self, source, expect_hex, *args):
        proc, data = self._asm(source, *args)
        self.assertEqual(
            proc.returncode,
            0,
            "tatum 退出码 %d\nstderr:\n%s" % (proc.returncode, proc.stderr),
        )
        self.assertIsNotNone(data, "没有产物\nstderr:\n%s" % proc.stderr)
        self.assertEqual(data.hex(), expect_hex, "stderr:\n%s" % proc.stderr)

    def assert_fail(self, source, code, message):
        proc, data = self._asm(source)
        self.assertNotEqual(proc.returncode, 0, "预期非零退出码")
        self.assertIn(code, proc.stderr)
        self.assertIn(message, proc.stderr)
        self.assertIsNone(data, "失败运行不得留下产物")

    def test_data_repeat(self):
        """`times N db` 重复数据伪指令：4 个零字节。"""
        self.assert_bytes("bits 16\ntimes 4 db 0\n", "00000000")

    def test_insn_repeat(self):
        """`times N nop` 重复指令：3 个 90。"""
        self.assert_bytes("bits 16\ntimes 3 nop\n", "909090")

    def test_zero_count(self):
        """计数 0 合法：不产出字节，也不是错误。"""
        self.assert_bytes("bits 16\ntimes 0 db 0\n", "")

    def test_word_repeat(self):
        """元素宽度由 body 决定：dw 重复两次是 4 字节小端。"""
        self.assert_bytes("bits 16\ntimes 2 dw 0x1234\n", "34123412")

    def test_multiple_operands(self):
        """body 的操作数列表整体重复：两遍 `1, 2`。"""
        self.assert_bytes("bits 16\ntimes 2 db 1, 2\n", "01020102")

    def test_negative_count(self):
        """负数计数报 AS243（重复次数不能为负）。"""
        self.assert_fail(
            "bits 16\ntimes -1 db 0\n", "AS243", "cannot be negative"
        )

    def test_max_rep_limit(self):
        """上限复用 --max-rep：先判上限再编码，不会为 100 个元素预分配。"""
        proc, data = self._asm("bits 16\ntimes 100 db 0\n", "--max-rep", "10")
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("AS243", proc.stderr)
        self.assertIn("exceeds limit 10", proc.stderr)
        self.assertIsNone(data, "失败运行不得留下产物")

    def test_forward_reference_rejected(self):
        """计数在布局期不可求值：前向引用报 AS242 并点名符号。"""
        self.assert_fail(
            "bits 16\ntimes later-$$ db 0\nlater:\n",
            "AS242",
            "'later' is not defined yet",
        )

    def test_label_body_rejected(self):
        """body 带标签会重复定义同名标签，报 AS242。"""
        self.assert_fail(
            "bits 16\ntimes 2 lbl: nop\n", "AS242", "must not carry a label"
        )

    def test_nested_rejected(self):
        """嵌套 times 第一版不支持，报 AS242。"""
        self.assert_fail(
            "bits 16\ntimes 2 times 3 db 0\n", "AS242", "cannot repeat 'times'"
        )

    def test_positional_body_rejected(self):
        """位置类伪指令不能重复（org 执行 N 次没有语义）。"""
        self.assert_fail(
            "bits 16\ntimes 2 org 0x100\n", "AS242", "cannot repeat 'org'"
        )

    def test_missing_body_rejected(self):
        """只有计数没有 body，报 AS242。"""
        self.assert_fail(
            "bits 16\ntimes 4\n", "AS242", "requires a statement"
        )

    def test_times_as_label(self):
        """ADR-0073 D8：`times` 是上下文关键字，`times:` 仍是标签。"""
        self.assert_bytes(
            "bits 16\ntimes: db 1\ndq times\n", "010000000000000000"
        )

    def test_times_with_label_prefix(self):
        """`start: times 3 nop` 合法：标签属于整条语句，只定义一次。"""
        self.assert_bytes(
            "bits 16\nstart: times 3 nop\ndq start\n",
            "9090900000000000000000",
        )

    def test_dollar_minus_secbase(self):
        """`$-$$` 是节内偏移：8 个 AA 之后 `$-$$` 就是 8。"""
        self.assert_bytes(
            "bits 16\ntimes 8 db 0xAA\ntimes ($-$$) db 0xBB\n",
            "aaaaaaaaaaaaaaaabbbbbbbbbbbbbbbb",
        )

    MBR = """bits 16
org 0x7C00
start:
    cli
    xor ax, ax
    mov ds, ax
    mov si, msg
    mov ah, 0x0E
.next:
    lodsb
    test al, al
    jz .hang
    int 0x10
    jmp .next
.hang:
    hlt
    jmp .hang
msg: db 'Hi', 0
    times 510 - ($ - $$) db 0
    dw 0xAA55
"""

    def test_mbr_is_512_bytes(self):
        """引导扇区：产物恰好 512 字节，末两字节 55 AA。"""
        proc, data = self._asm(self.MBR)
        self.assertEqual(
            proc.returncode,
            0,
            "tatum 退出码 %d\nstderr:\n%s" % (proc.returncode, proc.stderr),
        )
        self.assertIsNotNone(data)
        self.assertEqual(len(data), 512, "引导扇区必须是 512 字节")
        self.assertEqual(data[510:512], b"\x55\xaa", "签名必须在偏移 510")
        self.assertEqual(data[496:510], b"\x00" * 14, "填充必须是 0")

    def test_rom8086_64k_bios(self):
        """P24-M8 / rom8086：64KB 实模式 BIOS 镜像（port 0xE9 + 0xFFF0 远跳复位向量）。"""
        bios_src = (
            "bits 16\n"
            "org 0\n"
            "start:\n"
            "    cli\n"
            "    mov ax, cs\n"
            "    mov ds, ax\n"
            "    mov si, msg\n"
            ".next:\n"
            "    lodsb\n"
            "    test al, al\n"
            "    jz .done\n"
            "    out 0xE9, al\n"
            "    jmp .next\n"
            ".done:\n"
            "    nop\n"
            "    jmp .done\n"
            "msg: db 'MATUM-SMOKE', 10, 0\n"
            "    times 0FFF0h - ($ - $$) db 0\n"
            "    jmp 0F000h:start\n"
            "    times 65536 - ($ - $$) db 0\n"
        )
        proc, data = self._asm(bios_src, "--syntax=nasm")
        self.assertEqual(
            proc.returncode,
            0,
            "tatum 退出码 %d\nstderr:\n%s" % (proc.returncode, proc.stderr),
        )
        self.assertIsNotNone(data)
        self.assertEqual(len(data), 65536, "ROM 镜像必须是 65536 字节")
        self.assertEqual(
            data[0xFFF0:0xFFF5],
            b"\xea\x00\x00\x00\xf0",
            "0xFFF0 处必须是远跳 jmp 0F000h:0000h",
        )
        self.assertEqual(data[0xFFF5:], b"\x00" * 11, "复位向量后应零填充至 64KB")

    def test_mbr_survives_code_growth(self):
        """本卡的核心收益：把一条 2 字节指令换成 3 字节，产物仍是 512 字节。

        手算常量（resb 510 - USED）在这种改动下会变成 513 字节、签名落到
        511-512，而编译器不报错——这正是 times 510-($-$$) 存在的理由。
        """
        grown = self.MBR.replace("mov ah, 0x0E", "mov ax, 0x0E01")
        self.assertNotEqual(grown, self.MBR, "替换必须命中")
        proc, data = self._asm(grown)
        self.assertEqual(
            proc.returncode,
            0,
            "tatum 退出码 %d\nstderr:\n%s" % (proc.returncode, proc.stderr),
        )
        self.assertIsNotNone(data)
        self.assertEqual(len(data), 512, "代码变长后仍必须是 512 字节")
        self.assertEqual(data[510:512], b"\x55\xaa", "签名必须仍在偏移 510")


class TestDefaultFrontend(TatumTestCase):
    """默认方言是 tatum（原生汇编）：不给选项就出产物（ADR-0260）。

    这几条绕开 `run_tatum()`（它默认补 `--syntax=nasm -E`），直接起进程——
    要测的正是「什么都不给」时的行为。
    """

    SRC16 = (
        "bits 16\n"
        "start:\n"
        "    db 3\n"
        "    jmp start\n"
    )

    SRC64 = "bits 64\nstart:\n    mov rax, rbx\n    jmp start\n"

    def _case(self, directory, text=None, name="case.asm"):
        src = Path(directory) / name
        src.write_text(self.SRC16 if text is None else text, encoding="utf-8")
        return src

    def _run(self, directory, *args):
        assert BINARY is not None, "BINARY 未初始化"
        return subprocess.run(
            [BINARY, "--no-config", *args],
            cwd=str(directory),
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
        )

    def test_default_writes_derived_binary(self):
        """不给 -o 就在 cwd 派生 <输入名>.bin，字节与显式 -o 相同。"""
        with tempfile.TemporaryDirectory() as d:
            src = self._case(d)
            proc = self._run(d, str(src))
            self.assertEqual(proc.returncode, 0, "stderr:\n%s" % proc.stderr)
            derived = Path(d) / "case.bin"
            self.assertTrue(derived.exists(), "没有派生产物 case.bin")
            explicit = Path(d) / "explicit.bin"
            proc = self._run(d, "-o", str(explicit), str(src))
            self.assertEqual(proc.returncode, 0, "stderr:\n%s" % proc.stderr)
            self.assertEqual(derived.read_bytes(), explicit.read_bytes())

    def test_default_elf64_derives_object(self):
        """-f elf64 派生 .o（不是 .bin），且与显式 -o 的对象逐字节相同。"""
        with tempfile.TemporaryDirectory() as d:
            src = self._case(d, self.SRC64, name="case64.asm")
            proc = self._run(d, "-f", "elf64", str(src))
            self.assertEqual(proc.returncode, 0, "stderr:\n%s" % proc.stderr)
            derived = Path(d) / "case64.o"
            self.assertTrue(derived.exists(), "没有派生产物 case64.o")
            self.assertFalse((Path(d) / "case64.bin").exists(), "派生了错误的扩展名")
            explicit = Path(d) / "explicit.o"
            proc = self._run(d, "-f", "elf64", "-o", str(explicit), str(src))
            self.assertEqual(proc.returncode, 0, "stderr:\n%s" % proc.stderr)
            self.assertEqual(derived.read_bytes(), explicit.read_bytes())

    def test_default_listing_is_assembly(self):
        """默认的 -l 是汇编清单（有地址列），不是预处理清单。"""
        with tempfile.TemporaryDirectory() as d:
            src = self._case(d)
            lst = Path(d) / "case.lst"
            proc = self._run(d, "-l", str(lst), str(src))
            self.assertEqual(proc.returncode, 0, "stderr:\n%s" % proc.stderr)
            text = lst.read_text(encoding="utf-8")
            self.assertIn("; format bin", text)
            self.assertNotIn("; frontend preproc", text)
            self.assertIn("0000", text)

    def test_preprocess_flag_prints_text_only(self):
        """-E 出卫生展开后的纯汇编文本（ADR-0260 D3），且不落任何产物文件。"""
        with tempfile.TemporaryDirectory() as d:
            src = self._case(d)
            proc = self._run(d, "-E", str(src))
            self.assertEqual(proc.returncode, 0, "stderr:\n%s" % proc.stderr)
            self.assertIn("db 3", proc.stdout)
            self.assertFalse((Path(d) / "case.bin").exists(), "-E 也写了产物")

    def test_dependencies_imply_preprocess(self):
        """-M 对默认方言照出依赖规则（#include/#import），不生成产物。"""
        with tempfile.TemporaryDirectory() as d:
            src = self._case(d)
            proc = self._run(d, "-M", str(src))
            self.assertEqual(proc.returncode, 0, "stderr:\n%s" % proc.stderr)
            self.assertIn("case.asm", proc.stdout)
            self.assertFalse((Path(d) / "case.bin").exists(), "-M 也写了产物")

    def test_stdin_without_output_is_rejected(self):
        """标准输入无法派生名字：CL021，rc=2。"""
        assert BINARY is not None, "BINARY 未初始化"
        proc = subprocess.run(
            [BINARY, "--no-config", "-"],
            input="nop\n",
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
        )
        self.assertEqual(proc.returncode, 2, "stderr:\n%s" % proc.stderr)
        self.assertIn("CL021", proc.stderr)
        self.assertIn("use -o", proc.stderr)

    def test_stdin_with_dash_output_writes_stdout(self):
        """`-o -` 是显式的 stdout：进管道拿二进制，不被派生规则挡住。"""
        assert BINARY is not None, "BINARY 未初始化"
        proc = subprocess.run(
            [BINARY, "--no-config", "-", "-o", "-"],
            input=b"nop\n",
            capture_output=True,
        )
        self.assertEqual(proc.returncode, 0, proc.stderr.decode("utf-8", "replace"))
        self.assertEqual(proc.stdout, b"\x90")

    def test_emit_asm_does_not_derive(self):
        """--emit-asm 替代汇编，不写产物，IR 走 stdout。"""
        with tempfile.TemporaryDirectory() as d:
            src = self._case(d)
            proc = self._run(d, "--emit-asm", str(src))
            self.assertEqual(proc.returncode, 0, "stderr:\n%s" % proc.stderr)
            self.assertIn("db 3", proc.stdout)
            self.assertFalse((Path(d) / "case.bin").exists(), "--emit-asm 也写了产物")


class TestOptimizeFlag(unittest.TestCase):
    """`-O` 三档编码择优（TC-301 / ADR-0213）。

    期望值来自 NASM 3.02 实测（ADR-0213 §2.1）：`-O0` 不缩符号扩展
    imm8、`mov r64` 只走 movabs、`jmp` 恒近但 `jcc` 可短；`-O1` 缩 imm8、
    分支全近；`-O2`+ 与不带 `-O` 相同。这里绕开 `TatumTestCase`
    （它会补 `-E`）直接起进程——要测的是 argv 与产物字节。
    """

    SRC = "bits 32\nadd eax, 1\njmp l\nl:\n"
    DEFAULT = bytes.fromhex("83 c0 01 eb 00")
    O0 = bytes.fromhex("05 01 00 00 00 e9 00 00 00 00")
    O1 = bytes.fromhex("83 c0 01 e9 00 00 00 00")

    def _run_src(self, directory, text, *args):
        assert BINARY is not None, "BINARY 未初始化"
        src = Path(directory) / "o.asm"
        src.write_text(text, encoding="utf-8")
        out = Path(directory) / "o.bin"
        if out.exists():
            out.unlink()
        proc = subprocess.run(
            [BINARY, "--no-config", *args, "-f", "bin", "-o", str(out),
             str(src)],
            capture_output=True, text=True, encoding="utf-8", errors="replace")
        data = out.read_bytes() if proc.returncode == 0 and out.exists() else None
        return proc, data

    def _run(self, directory, *args):
        return self._run_src(directory, self.SRC, *args)

    def test_accepts_level2_and_above(self):
        """`-O2` 及以上（含 `-Ox`、前导零、`+` 号）接受且产物与不带 -O 相同。"""
        with tempfile.TemporaryDirectory() as d:
            base, base_data = self._run(d)
            self.assertEqual(base.returncode, 0, "stderr:\n%s" % base.stderr)
            self.assertIsNotNone(base_data, "没有产物\nstderr:\n%s" % base.stderr)
            for flag in ("-O2", "-O3", "-O10", "-Ox", "-O02", "-O+2", "-O99"):
                with self.subTest(flag=flag):
                    proc, data = self._run(d, flag)
                    self.assertEqual(proc.returncode, 0,
                                     "%s 退出码 %d\nstderr:\n%s" %
                                     (flag, proc.returncode, proc.stderr))
                    self.assertEqual(data, base_data,
                                     "%s 改变了产物字节" % flag)

    def test_level0_and_level1_bytes(self):
        """`-O0`/`-O1`（含前导零）接受并按各自档位产字节。"""
        with tempfile.TemporaryDirectory() as d:
            for flag, want in (("-O0", self.O0), ("-O00", self.O0),
                               ("-O1", self.O1), ("-O01", self.O1)):
                with self.subTest(flag=flag):
                    proc, data = self._run(d, flag)
                    self.assertEqual(proc.returncode, 0,
                                     "%s 退出码 %d\nstderr:\n%s" %
                                     (flag, proc.returncode, proc.stderr))
                    self.assertEqual(data, want,
                                     "%s 字节 %r" % (flag, data))

    def test_tiers_match_nasm_byte_table(self):
        """立即数与 `mov r64` 的三档期望值（ADR-0213 §2.1）。"""
        cases = [
            ("bits 32\npush 1\n",
             "68 01 00 00 00", "6a 01", "6a 01"),
            ("bits 32\nimul eax, eax, 2\n",
             "69 c0 02 00 00 00", "6b c0 02", "6b c0 02"),
            ("bits 64\nmov rax, 1\n",
             "48 b8 01 00 00 00 00 00 00 00",
             "48 b8 01 00 00 00 00 00 00 00",
             "b8 01 00 00 00"),
            ("bits 64\nmov r8, 1\n",
             "49 b8 01 00 00 00 00 00 00 00",
             "49 b8 01 00 00 00 00 00 00 00",
             "41 b8 01 00 00 00"),
            ("bits 64\nmov rax, -1\n",
             "48 b8 ff ff ff ff ff ff ff ff",
             "48 b8 ff ff ff ff ff ff ff ff",
             "48 c7 c0 ff ff ff ff"),
            ("bits 32\njz l\nl:\n", "74 00", "0f 84 00 00 00 00", "74 00"),
        ]
        with tempfile.TemporaryDirectory() as d:
            for src, o0, o1, o2 in cases:
                for flag, want in (("-O0", o0), ("-O1", o1), ("-O2", o2)):
                    with self.subTest(src=src, flag=flag):
                        proc, data = self._run_src(d, src, flag)
                        self.assertEqual(proc.returncode, 0,
                                         "stderr:\n%s" % proc.stderr)
                        self.assertEqual(data, bytes.fromhex(want),
                                         "%s %s 字节 %r" % (src, flag, data))

    def test_explicit_width_and_qualifier_not_overridden(self):
        """显式 `byte`/`short`/`near` 在 `-O0` 不被档位改写。

        这三条都是 NASM 方言的写法（`byte` 宽度声明、`short`/`near` 距离
        限定），所以要显式给 `--syntax=nasm`；`-O` 与方言正交，档位本身
        不依赖它。
        """
        cases = [
            ("bits 32\nadd eax, byte 1\n", "83 c0 01"),
            ("bits 32\njmp short l\nl:\n", "eb 00"),
            ("bits 32\njz near l\nl:\n", "0f 84 00 00 00 00"),
        ]
        with tempfile.TemporaryDirectory() as d:
            for src, want in cases:
                with self.subTest(src=src):
                    proc, data = self._run_src(d, src, "--syntax=nasm", "-O0")
                    self.assertEqual(proc.returncode, 0,
                                     "stderr:\n%s" % proc.stderr)
                    self.assertEqual(data, bytes.fromhex(want),
                                     "%s 字节 %r" % (src, data))

    def test_rejects_bad_value(self):
        """非数字、负数与缺参数都报 CL022，不退化成静默通过。"""
        with tempfile.TemporaryDirectory() as d:
            for args in (("-Oz",), ("-OX",), ("-O-1",), ("-O", "abc")):
                with self.subTest(args=args):
                    proc, _ = self._run(d, *args)
                    self.assertNotEqual(proc.returncode, 0)
                    self.assertIn("CL022", proc.stderr)

    def test_last_flag_wins(self):
        """重复出现时最后生效（与 NASM 一致）。"""
        with tempfile.TemporaryDirectory() as d:
            base, base_data = self._run(d)
            self.assertEqual(base.returncode, 0, "stderr:\n%s" % base.stderr)
            ok, data = self._run(d, "-O0", "-O2")
            self.assertEqual(ok.returncode, 0, "stderr:\n%s" % ok.stderr)
            self.assertEqual(data, base_data)
            o0, o0_data = self._run(d, "-O2", "-O0")
            self.assertEqual(o0.returncode, 0, "stderr:\n%s" % o0.stderr)
            self.assertEqual(o0_data, self.O0)
            o1, o1_data = self._run(d, "-O0", "-O1")
            self.assertEqual(o1.returncode, 0, "stderr:\n%s" % o1.stderr)
            self.assertEqual(o1_data, self.O1)


def _report_module():
    """导入 tests/gen_test_report.py（纯函数，模块级无副作用）。"""
    if str(Path(__file__).resolve().parent.parent) not in sys.path:
        sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
    import gen_test_report  # noqa: E402  （依赖 sys.path 调整）

    return gen_test_report


class TestReportCommand(unittest.TestCase):
    """报告里「实际执行的命令」必须等于真实跑的那条。

    2026-11-22 用户照 `tests/report/cases/golden_define_basic.html` 复现时发现
    命令里没有 `-E`：报告只照抄 ctest 的 `-D` 参数，没复现 harness 内部补的
    默认方言。ADR-0260 起默认补的是 `--syntax=nasm -E`（NASM 方言的 % 展开
    文本），漏了就会显示一条从未执行过的命令。
    """

    def setUp(self):
        self.mod = _report_module()
        self.ctx = {"commands": {}, "is_windows": True,
                    "build_dir": "C:/repo/build"}

    def _run(self, name, *argv):
        self.ctx["commands"][name] = list(argv)
        return self.mod.run_command(name, self.ctx)

    def test_case_without_dialect_gets_nasm_dash_e(self):
        """run_case 未点名方言 → 命令里带 `--syntax=nasm -E`（与 run_case.cmake 一致）。"""
        line = self._run(
            "golden_define_basic", "cmake",
            "-DEXE=C:/t/tatum.exe", "-DCASE=C:/g/define_basic.asm",
            "-DOUT=C:/b/define_basic.out", "-P", "C:/g/run_case.cmake")
        self.assertIn("tatum.exe --syntax=nasm -E -o", line)
        self.assertIn("define_basic.asm", line)

    def test_case_with_dialect_not_doubled(self):
        """ARGS 已点名方言 → 不重复补默认参数。"""
        line = self._run(
            "golden_x", "cmake", "-DEXE=t.exe", "-DCASE=c.asm",
            "-DOUT=o.out", "-DARGS=--syntax=tatum",
            "-P", "run_case.cmake")
        self.assertIn("--syntax=tatum", line)
        self.assertNotIn(" -E ", line)

    def test_fail_case_gets_dash_e_without_output(self):
        """run_fail 未点名方言 → 带 `--syntax=nasm -E`，且不出现 `-o`（失败用例不产出）。"""
        line = self._run(
            "golden_f", "cmake", "-DEXE=t.exe", "-DCASE=c.asm",
            "-P", "run_fail.cmake")
        self.assertIn(" --syntax=nasm -E ", line)
        self.assertNotIn(" -o ", line)

    def test_pipeline_shows_both_stages(self):
        """两段式用例显示两条命令，前段是 `--syntax=nasm -E`、后段是 ARGS2。"""
        line = self._run(
            "golden_p", "cmake", "-DEXE=t.exe", "-DCASE=C:/g/a.asm",
            "-DARGS2=--syntax=nasm;--no-preprocess;-f;bin", "-P", "run_pipeline.cmake")
        self.assertIn(" && ", line)
        self.assertIn(" --syntax=nasm -E ", line)
        self.assertIn("--no-preprocess", line)


class TestDiagSourceMap(TatumTestCase):
    """诊断报源坐标（ADR-0095 / TC-131，修 BUG-025）。

    `asm` 前端的中间流每个输出行前都有一行 `%line`，所以 lang 阶段
    拿到的行号是**中间流行号**（约 2× 源行）、`%include` 里出错还报成主
    文件名。这组用例直接起进程（要读真实 stderr 的位置字段），断言的都是
    「源坐标」这个事实，不依赖具体实现。
    """

    def _run(self, files, args, stdin_text=None, name="t.asm"):
        """在临时目录里写文件并起进程；返回 (proc, Path(directory))。

        files 是 {相对路径: 内容}；主输入固定为 `name`。
        """
        assert BINARY is not None, "BINARY 未初始化"
        d = tempfile.mkdtemp()
        for rel, text in files.items():
            f = Path(d) / rel
            f.parent.mkdir(parents=True, exist_ok=True)
            f.write_bytes((text).encode("utf-8"))
        argv = [BINARY, "--no-config", *args,
                str(Path(d) / name) if name else "-"]
        proc = subprocess.run(
            argv,
            cwd=d,
            input=stdin_text,
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
        )
        return proc, Path(d)

    def test_exec_position_is_source_line(self):
        """exec 阶段（AS023）：3 行源里第 3 行报错就报 3，不是中间流 6。"""
        src = "section .text\nmov ax, bx\ndb 300\n"
        proc, _ = self._run({"t.asm": src}, ["--syntax=nasm", "-f", "bin",
                                             "-o", "t.bin"])
        self.assertEqual(proc.returncode, 1, "stderr://n%s" % proc.stderr)
        self.assertIn(":3:1: error[AS023]", proc.stderr)
        self.assertNotIn(":6:1", proc.stderr)

    def test_parse_position_is_source_line(self):
        """parse 阶段（PA011）：同样要报源行——建表必须在 parse 之前。"""
        src = "section .text\nmov eax, [1\nret\n"
        proc, _ = self._run({"t.asm": src}, ["--syntax=nasm", "-f", "bin",
                                             "-o", "t.bin"])
        self.assertEqual(proc.returncode, 1, "stderr://n%s" % proc.stderr)
        self.assertIn(":2:1: error[PA011]", proc.stderr)
        self.assertNotIn(":4:1", proc.stderr)

    def test_include_reports_included_file(self):
        """`%include` 里的错误报被包含文件，不报主文件。"""
        proc, _ = self._run(
            {"t.asm": '%include "sub.asm"\nsection .text\nret\n',
             "inc/sub.asm": "db 300\n"},
            ["--syntax=nasm", "-f", "bin", "-o", "t.bin", "-I", "inc"])
        self.assertEqual(proc.returncode, 1, "stderr://n%s" % proc.stderr)
        self.assertIn("sub.asm:1:1: error[AS023]", proc.stderr)
        self.assertNotIn("t.asm:2", proc.stderr)

    def test_macro_body_reports_call_site_without_column(self):
        """宏体里的错误报**调用行**、且不带列号（列号在源里没有意义）。

        主位置与 NASM 3.02 一致（ADR-0095 §2.2）。
        """
        src = ("%macro m 0\n"
               "    db 300\n"
               "%endmacro\n"
               "section .text\n"
               "m\n"
               "ret\n")
        proc, _ = self._run({"t.asm": src}, ["--syntax=nasm", "-f", "bin",
                                             "-o", "t.bin"])
        self.assertEqual(proc.returncode, 1, "stderr://n%s" % proc.stderr)
        self.assertIn(":5: error[AS023]", proc.stderr)
        self.assertNotIn(":4:5", proc.stderr)

    def test_rep_body_keeps_column(self):
        """顶层 `%rep` 的链里只有 `@n`（`in_macro` 为假）：列号保留。"""
        src = "section .text\n%rep 2\n    db 300\n%endrep\n"
        proc, _ = self._run({"t.asm": src}, ["--syntax=nasm", "-f", "bin",
                                             "-o", "t.bin"])
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn(":3:5: error[AS023]", proc.stderr)

    def test_stdin_position_is_source_line(self):
        """从标准输入读时同样映射（中间流一样带标记）。"""
        src = "section .text\nmov ax, bx\ndb 300\n"
        proc, d = self._run({}, ["--syntax=nasm", "-f", "bin", "-o",
                                 "t.bin"], stdin_text=src, name=None)
        self.assertEqual(proc.returncode, 1, "stderr://n%s" % proc.stderr)
        self.assertIn(":3:1: error[AS023]", proc.stderr)

    def test_lang_frontend_position_unchanged(self):
        """默认 tatum 方言的输入没有标记：位置与改前逐字相同。"""
        src = "section .text\nmov ax, bx\nmov [eax], 1\n"
        proc, _ = self._run({"t.asm": src}, ["-f", "bin",
                                             "-o", "t.bin"])
        self.assertEqual(proc.returncode, 1, "stderr://n%s" % proc.stderr)
        self.assertIn(":3:1: error[AS198]", proc.stderr)

    def test_pp_position_unchanged(self):
        """预处理器自己的诊断本来就在源行上，映射不参与（不该被改成别的）。"""
        src = "section .text\nnop\n%endif\nret\n"
        proc, _ = self._run({"t.asm": src}, ["--syntax=nasm", "-f", "bin",
                                             "-o", "t.bin"])
        self.assertEqual(proc.returncode, 1, "stderr://n%s" % proc.stderr)
        self.assertIn(":3: error[PP001]", proc.stderr)

    def test_listing_keeps_source_lines(self):
        """清单的行号列仍是源行（它本来就查表；防建表判据漂移）。"""
        src = "section .text\nnop\nnop\nnop\nret\n"
        proc, d = self._run({"t.asm": src},
                            ["--syntax=nasm", "-f", "bin", "-o", "t.bin",
                             "-l", "t.lst"])
        self.assertEqual(proc.returncode, 0, "stderr://n%s" % proc.stderr)
        text = (d / "t.lst").read_text(encoding="utf-8")
        nums = [int(ln.split()[0]) for ln in text.splitlines()
                if ln.startswith("    ") and ln.split()
                and ln.split()[0].isdigit()]
        self.assertEqual(nums, [1, 2, 3, 4, 5], text)

    def test_malformed_marker_message_unchanged(self):
        """AS240 的八条文案逐字不变（解析器搬走后仍由执行器发）。"""
        proc, _ = self._run({"t.asm": '%line 3 foo\nret\n'},
                            ["--syntax=nasm", "--no-preprocess", "-f", "bin", "-o", "t.bin"])
        self.assertEqual(proc.returncode, 1, "stderr://n%s" % proc.stderr)
        self.assertIn(":1:9: error[AS240]: malformed source marker: file name "
                      "must be a quoted string, got 'foo'", proc.stderr)


class TestLexSourceMap(TatumTestCase):
    """词法诊断报源坐标（ADR-0097 / TC-133）。

    `LX…` 在 lex 内部发出，早于 ADR-0095 的正式位置表；这组用例钉住
    「静默试扫建早表」后的用户可见结果：带 `%line` 的输入报源坐标，
    无标记输入、转储文本与其它诊断码零变化。
    """

    def _run(self, files, args, name="t.asm"):
        """在临时目录写文件并起进程；返回 (proc, Path(directory))。"""
        assert BINARY is not None, "BINARY 未初始化"
        d = tempfile.mkdtemp()
        for rel, text in files.items():
            f = Path(d) / rel
            f.parent.mkdir(parents=True, exist_ok=True)
            f.write_bytes((text).encode("utf-8"))
        argv = [BINARY, "--no-config", *args,
                str(Path(d) / name) if name else "-"]
        proc = subprocess.run(
            argv,
            cwd=d,
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
        )
        return proc, Path(d)

    @staticmethod
    def _marked(statement):
        """手工 `%line` 标记：第 2 条语句对应源第 2 行。"""
        return ('%line 1 "t.asm"\nsection .text\n'
                '%line 2 "t.asm"\n' + statement + '\nret\n')

    def test_invalid_numeric_asm_reports_source_line(self):
        """`LX003` 在文本预处理方言的流水线里报源行（现状报中间流行 4）。"""
        src = "section .text\nmov ax, 12ab\nret\n"
        proc, _ = self._run({"t.asm": src},
                            ["--syntax=masm", "-f", "bin", "-o", "t.bin"])
        self.assertEqual(proc.returncode, 1, "stderr:\n%s" % proc.stderr)
        self.assertIn(":2:9: error[LX003]", proc.stderr)
        self.assertNotIn(":4:9", proc.stderr)

    def test_unexpected_char_asm_reports_source_line(self):
        """`LX004` 同样要报源行（现状报中间流行 6）。"""
        src = "section .text\nnop\n#\nret\n"
        proc, _ = self._run({"t.asm": src},
                            ["--syntax=nasm", "-f", "bin", "-o", "t.bin"])
        self.assertEqual(proc.returncode, 1, "stderr:\n%s" % proc.stderr)
        self.assertIn(":3:1: error[LX004]", proc.stderr)
        self.assertNotIn(":6:1", proc.stderr)

    def test_unterminated_string_lang_reports_source_line(self):
        """`LX001` 在带标记的输入上报源行（现状报 4）。"""
        proc, _ = self._run(
            {"t.asm": self._marked('"abc')},
            ["--syntax=tatum", "-f", "bin", "-o", "t.bin"])
        self.assertEqual(proc.returncode, 1, "stderr:\n%s" % proc.stderr)
        self.assertIn(":2:1: error[LX001]: unterminated string literal",
                      proc.stderr)
        self.assertNotIn(":4:1", proc.stderr)

    def test_unterminated_block_comment_lang_reports_source_line(self):
        """`LX002` 在带标记的输入上报源行（现状报 4）。"""
        proc, _ = self._run(
            {"t.asm": self._marked("/* open")},
            ["--syntax=tatum", "-f", "bin", "-o", "t.bin"])
        self.assertEqual(proc.returncode, 1, "stderr:\n%s" % proc.stderr)
        self.assertIn(":2:1: error[LX002]", proc.stderr)
        self.assertNotIn(":4:1", proc.stderr)

    def test_include_reports_included_file_and_line(self):
        """`%include` 内的词法错报被包含文件，不报主文件与中间流行。"""
        proc, _ = self._run(
            {"t.asm": '%include "sub.asm"\nsection .text\nret\n',
             "inc/sub.asm": "section .text\nnop\nnop #\n"},
            ["--syntax=nasm", "-f", "bin", "-o", "t.bin", "-I", "inc"])
        self.assertEqual(proc.returncode, 1, "stderr:\n%s" % proc.stderr)
        self.assertIn("inc/sub.asm:3:5: error[LX004]", proc.stderr)
        self.assertNotIn(".asm:6:5", proc.stderr)

    def test_dump_tokens_unchanged(self):
        """试扫不能污染 `--dump-tokens`：诊断只发一条，转储仍按中间流。"""
        proc, d = self._run(
            {"t.asm": self._marked("nop @")},
            ["--syntax=tatum", "--dump-tokens", "-o", "t.dump"])
        self.assertEqual(proc.returncode, 1, "stderr:\n%s" % proc.stderr)
        self.assertEqual(proc.stderr.count("error[LX004]"), 1, proc.stderr)
        self.assertIn(":2:5: error[LX004]", proc.stderr)
        text = (d / "t.dump").read_text(encoding="utf-8")
        self.assertIn('4:1 IDENT "nop"', text)
        self.assertIn('6:1 EOF ""', text)

    def test_lang_without_markers_unchanged(self):
        """裸默认 tatum 方言输入没有标记：位置与改前逐字相同。"""
        src = "section .text\nnop\n@\nret\n"
        proc, _ = self._run({"t.asm": src},
                            ["-f", "bin", "-o", "t.bin"])
        self.assertEqual(proc.returncode, 1, "stderr:\n%s" % proc.stderr)
        self.assertIn(":3:1: error[LX004]", proc.stderr)

    def test_lex_and_exec_share_source_line(self):
        """早表只服务 lex：同一样本里 `LX…` 与 `AS…` 都报同一源行。"""
        prefix = '%line 1 "t.asm"\nsection .text\n%line 2 "t.asm"\n'
        lex_proc, _ = self._run(
            {"t.asm": prefix + "@\nret\n"},
            ["--syntax=tatum", "-f", "bin", "-o", "t.bin"])
        exec_proc, _ = self._run(
            {"t.asm": prefix + "mov [eax], 1\nret\n"},
            ["--syntax=tatum", "-f", "bin", "-o", "t.bin"])
        self.assertIn(":2:1: error[LX004]", lex_proc.stderr)
        self.assertIn(":2:1: error[AS198]", exec_proc.stderr)


class TestMacroDefinitionNote(TatumTestCase):
    """宏体诊断的定义处附注（ADR-0098 / TC-134）。

    NASM 3.02 的主位置落在调用行，附注按外层→内层指向每层宏体里
    实际产生（或转交）诊断的那一行。这里断言用户可见的 `PP105`，
    并守住主诊断、产物与清单链不变。
    """

    def _run(self, files, args, name="t.asm"):
        assert BINARY is not None, "BINARY 未初始化"
        d = tempfile.mkdtemp()
        for rel, text in files.items():
            f = Path(d) / rel
            f.parent.mkdir(parents=True, exist_ok=True)
            f.write_bytes((text).encode("utf-8"))
        argv = [BINARY, "--no-config", *args,
                str(Path(d) / name) if name else "-"]
        proc = subprocess.run(
            argv, cwd=d, capture_output=True, text=True,
            encoding="utf-8", errors="replace")
        return proc, Path(d)

    ASM_ARGS = ["--syntax=nasm", "-f", "bin", "-o", "t.bin"]

    def test_basic_note_after_main(self):
        src = ("%macro m 0\n"
               "    db 300\n"
               "%endmacro\n"
               "section .text\n"
               "m\n"
               "ret\n")
        proc, _ = self._run({"t.asm": src}, self.ASM_ARGS)
        self.assertEqual(proc.returncode, 1, "stderr:\n%s" % proc.stderr)
        self.assertIn(":5: error[AS023]", proc.stderr)
        self.assertIn(":2: note[PP105]: from macro 'm' defined here",
                      proc.stderr)
        self.assertLess(proc.stderr.index("error[AS023]"),
                        proc.stderr.index("note[PP105]"))

    def test_body_line_not_open(self):
        """附注指产生诊断的宏体行，不是 `%macro` 指令行。"""
        src = ("%macro m 0\n"
               "\n"
               "    db 300\n"
               "%endmacro\n"
               "section .text\n"
               "m\n")
        proc, _ = self._run({"t.asm": src}, self.ASM_ARGS)
        self.assertEqual(proc.returncode, 1, "stderr:\n%s" % proc.stderr)
        self.assertIn(":3: note[PP105]: from macro 'm' defined here",
                      proc.stderr)
        self.assertNotIn(":1: note[PP105]", proc.stderr)

    def test_nested_order(self):
        src = ("%macro inner 0\n"
               "    db 300\n"
               "%endmacro\n"
               "%macro outer 0\n"
               "    inner\n"
               "%endmacro\n"
               "section .text\n"
               "outer\n")
        proc, _ = self._run({"t.asm": src}, self.ASM_ARGS)
        self.assertEqual(proc.returncode, 1, "stderr:\n%s" % proc.stderr)
        outer = proc.stderr.index("t.asm:5: note[PP105]: from macro 'outer' defined here")
        inner = proc.stderr.index("t.asm:2: note[PP105]: from macro 'inner' defined here")
        self.assertLess(outer, inner, proc.stderr)

    def test_include_uses_definition_file(self):
        proc, _ = self._run(
            {"t.asm": '%include "defs.inc"\nsection .text\nm\n',
             "inc/defs.inc": ("%macro m 0\n"
                              "    db 300\n"
                              "%endmacro\n")},
            self.ASM_ARGS + ["-I", "inc"])
        self.assertEqual(proc.returncode, 1, "stderr:\n%s" % proc.stderr)
        self.assertIn("t.asm:3: error[AS023]", proc.stderr)
        self.assertIn("defs.inc:2: note[PP105]: from macro 'm' defined here",
                      proc.stderr)

    def test_line_marker_before_definition(self):
        src = ('%line 100 "virtual.asm"\n'
               "%macro m 0\n"
               "    db 300\n"
               "%endmacro\n"
               "section .text\n"
               "m\n")
        proc, _ = self._run({"t.asm": src}, self.ASM_ARGS)
        self.assertEqual(proc.returncode, 1, "stderr:\n%s" % proc.stderr)
        self.assertIn("virtual.asm:102: note[PP105]: from macro 'm' defined here",
                      proc.stderr)
        self.assertIn("virtual.asm:105: error[AS023]", proc.stderr)

    def test_line_marker_only_at_call(self):
        src = ("%macro m 0\n"
               "    db 300\n"
               "%endmacro\n"
               '%line 100 "virtual.asm"\n'
               "section .text\n"
               "m\n")
        proc, _ = self._run({"t.asm": src}, self.ASM_ARGS)
        self.assertEqual(proc.returncode, 1, "stderr:\n%s" % proc.stderr)
        self.assertIn("virtual.asm:102: error[AS023]", proc.stderr)
        self.assertIn("t.asm:2: note[PP105]: from macro 'm' defined here",
                      proc.stderr)

    def test_single_line_macro_has_no_note(self):
        src = ("%define m db 300\n"
               "section .text\n"
               "m\n")
        proc, _ = self._run({"t.asm": src}, self.ASM_ARGS)
        self.assertEqual(proc.returncode, 1, "stderr:\n%s" % proc.stderr)
        self.assertIn(":3:1: error[AS023]", proc.stderr)
        self.assertNotIn("PP105", proc.stderr)

    def test_pp_stage_error_has_note(self):
        src = ("%macro m 0\n"
               "%fatal boom\n"
               "%endmacro\n"
               "section .text\n"
               "m\n")
        proc, _ = self._run({"t.asm": src}, self.ASM_ARGS)
        self.assertEqual(proc.returncode, 1, "stderr:\n%s" % proc.stderr)
        self.assertIn("error[PP071]: boom", proc.stderr)
        self.assertIn(":2: note[PP105]: from macro 'm' defined here",
                      proc.stderr)

    def test_manual_lang_marker(self):
        src = ('%line 2 "t.asm" "m" "#def" "m" "d.asm" "2"\n'
               "db 300\n")
        proc, _ = self._run(
            {"t.asm": src},
            ["--syntax=tatum", "-f", "bin", "-o", "t.bin"])
        self.assertEqual(proc.returncode, 1, "stderr:\n%s" % proc.stderr)
        self.assertIn("t.asm:2: error[AS023]", proc.stderr)
        self.assertIn("d.asm:2: note[PP105]: from macro 'm' defined here",
                      proc.stderr)

    def test_suppress_removes_only_note(self):
        src = ("%macro m 0\n"
               "    db 300\n"
               "%endmacro\n"
               "section .text\n"
               "m\n")
        proc, _ = self._run({"t.asm": src}, self.ASM_ARGS + ["--suppress", "PP105"])
        self.assertEqual(proc.returncode, 1, "stderr:\n%s" % proc.stderr)
        self.assertIn(":5: error[AS023]", proc.stderr)
        self.assertNotIn("PP105", proc.stderr)

    def test_object_and_listing_unchanged(self):
        macro_src = ("%macro m 0\n"
                     "    nop\n"
                     "%endmacro\n"
                     "section .text\n"
                     "m\n")
        p1, d1 = self._run({"t.asm": macro_src},
                           self.ASM_ARGS + ["-l", "t.lst"])
        p2, d2 = self._run({"t.asm": "section .text\nnop\n"}, self.ASM_ARGS)
        self.assertEqual(p1.returncode, 0, "stderr:\n%s" % p1.stderr)
        self.assertEqual(p2.returncode, 0, "stderr:\n%s" % p2.stderr)
        self.assertEqual((d1 / "t.bin").read_bytes(),
                         (d2 / "t.bin").read_bytes())
        listing = (d1 / "t.lst").read_text(encoding="utf-8")
        self.assertIn("; <- %m", listing)
        self.assertNotIn("#def", listing)


class TestListingChain(TatumTestCase):
    """清单展开链的两条增强（ADR-0106 / TC-146）。

    `%line` 标记里新增 `"#at" "<file>" "<line>"`（每层宏的调用点）与
    `@<i>/<n>`（`%rep` 总轮数）。这里跑真流水线只看 preproc 写出的标记
    形态；渲染成清单由 C 单测与 golden 覆盖。
    """

    def _run(self, files, args, name="t.asm"):
        assert BINARY is not None, "BINARY 未初始化"
        d = tempfile.mkdtemp()
        for rel, text in files.items():
            f = Path(d) / rel
            f.parent.mkdir(parents=True, exist_ok=True)
            f.write_bytes((text).encode("utf-8"))
        argv = [BINARY, "--no-config", *args,
                str(Path(d) / name) if name else "-"]
        proc = subprocess.run(
            argv, cwd=d, capture_output=True, text=True,
            encoding="utf-8", errors="replace")
        return proc, Path(d)

    def test_at_and_rep_total_in_markers(self):
        src = ("%macro inner 0\n"
               "    dw 1\n"
               "%endmacro\n"
               "%macro mid 0\n"
               "    inner\n"
               "%endmacro\n"
               "bits 16\n"
               "%rep 3\n"
               "    mid\n"
               "%endrep\n")
        proc, _ = self._run({"t.asm": src}, ["--syntax=nasm", "-E", "--line-markers"])
        self.assertEqual(proc.returncode, 0, proc.stderr)
        out = proc.stdout
        # 总数写进轮次字段，三轮各不相同
        self.assertIn('"@1/3"', out)
        self.assertIn('"@3/3"', out)
        # 两层宏 → 两个 `#at`（%rep 帧不占位）；宏体行不插值，所以都指向
        # 同一条 `mid` 调用语句（第 9 行）
        self.assertEqual(out.count('"#at"'), 6, out)
        # 调用点的 file 是全路径（用例目录是临时目录），只钉文件名与行号
        self.assertEqual(out.count('t.asm" "9"'), 6, out)

    def test_old_form_still_accepted(self):
        # `%line` 是 NASM 预处理阶段的标记，手工标记要走 `--syntax=nasm --no-preprocess`
        src = '%line 4 "t.asm" "m" "@2"\nbits 16\ndw 1\n'
        proc, _ = self._run({"t.asm": src},
                            ["--syntax=nasm", "--no-preprocess", "-f", "bin", "-o", "t.bin"])
        self.assertEqual(proc.returncode, 0, proc.stderr)

    def test_zeroes_rejected(self):
        for bad in ('"@0"', '"@2/0"', '"@2/"'):
            src = '%%line 4 "t.asm" %s\nbits 16\ndw 1\n' % bad
            proc, _ = self._run({"t.asm": src},
                                ["--syntax=nasm", "--no-preprocess", "-f", "bin", "-o", "t.bin"])
            self.assertEqual(proc.returncode, 1, "%s 应被拒绝" % bad)
            self.assertIn("AS240", proc.stderr)


class TestNasmSyntax(TatumTestCase):
    """`--syntax=nasm` 方言（ADR-0074 / TC-108）。

    判据是**逐字节相同**：下面的期望字节全部取自 `nasm -f bin` 同源实测，
    不是「tatum 现在输出什么」。每条都配一条隔离断言——同一份输入在默认
    方言（`--syntax=tatum`）下仍按旧语义报错或产出旧字节，防止方言开关漏传、
    或 NASM 语义泄漏进默认路径。

    这批用例要读产物，所以不用 `run_tatum()`（它经 stdin 送源码、默认补
    `-E`），统一写临时文件 + `-o`。
    """

    def _asm(self, lines, *args):
        """汇编一段源码（按行给，避免源码里的换行被工具层改写）。

        返回 (proc, bytes)；bytes 为 None 表示没有产物。
        """
        assert BINARY is not None, "BINARY 未初始化"
        source = "".join(line + "\n" for line in lines)
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / "t.asm"
            src.write_bytes((source).encode("utf-8"))
            out = Path(d) / "t.bin"
            proc = subprocess.run(
                [BINARY, "--no-config", "-f", "bin", "-o", str(out), *args,
                 str(src)],
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
            )
            data = out.read_bytes() if out.exists() else None
        return proc, data

    def _asm_obj(self, lines, fmt, *args):
        """汇编到对象文件；返回 (proc, bytes)，用于检查符号表字段。"""
        assert BINARY is not None, "BINARY 未初始化"
        source = "".join(line + "\n" for line in lines)
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / "t.asm"
            src.write_bytes((source).encode("utf-8"))
            out = Path(d) / "t.o"
            proc = subprocess.run(
                [BINARY, "--no-config", "-f", fmt, "-o", str(out), *args,
                 str(src)],
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
            )
            data = out.read_bytes() if out.exists() else None
        return proc, data

    @staticmethod
    def _elf64_syms(data):
        """解析 ELF64 .symtab：名字 -> (st_info, st_other, st_shndx)。"""
        shoff = struct.unpack_from("<Q", data, 0x28)[0]
        shentsize = struct.unpack_from("<H", data, 0x3A)[0]
        shnum = struct.unpack_from("<H", data, 0x3C)[0]
        shs = []
        for i in range(shnum):
            shs.append(struct.unpack_from("<IIQQQQIIQQ", data,
                                          shoff + i * shentsize))
        out = {}
        for sh in shs:
            if sh[1] != 2:  # SHT_SYMTAB
                continue
            stroff = shs[sh[6]][4]  # sh_link -> .strtab 的文件偏移
            symdata = data[sh[4]:sh[4] + sh[5]]
            entsize = sh[9] or 24  # sh_entsize
            for off in range(0, len(symdata), entsize):
                name, info, other, shndx, _value, _size = struct.unpack_from(
                    "<IBBHQQ", symdata, off)
                end = data.find(b"\0", stroff + name)
                sym_name = data[stroff + name:end].decode("utf-8", "replace")
                if sym_name:
                    out[sym_name] = (info, other, shndx)
        return out

    @staticmethod
    def _elf32_syms(data):
        """解析 ELF32 .symtab：名字 -> (st_info, st_other, st_shndx)。"""
        shoff = struct.unpack_from("<I", data, 0x20)[0]
        shentsize = struct.unpack_from("<H", data, 0x2E)[0]
        shnum = struct.unpack_from("<H", data, 0x30)[0]
        shs = []
        for i in range(shnum):
            shs.append(struct.unpack_from("<IIIIIIIIII", data,
                                          shoff + i * shentsize))
        out = {}
        for sh in shs:
            if sh[1] != 2:
                continue
            stroff = shs[sh[6]][4]
            symdata = data[sh[4]:sh[4] + sh[5]]
            entsize = sh[9] or 16
            for off in range(0, len(symdata), entsize):
                name, _value, _size, info, other, shndx = struct.unpack_from(
                    "<IIIBBH", symdata, off)
                end = data.find(b"\0", stroff + name)
                sym_name = data[stroff + name:end].decode("utf-8", "replace")
                if sym_name:
                    out[sym_name] = (info, other, shndx)
        return out

    @staticmethod
    def _macho_syms(data, is64=True):
        """解析 Mach-O LC_SYMTAB：名字 -> (n_type, n_sect, n_desc)。"""
        ncmds = struct.unpack_from("<I", data, 16)[0]
        off = 32 if is64 else 28  # mach_header_64 比 mach_header 多 4 字节
        out = {}
        for _ in range(ncmds):
            cmd, cmdsize = struct.unpack_from("<II", data, off)
            if cmd == 2:  # LC_SYMTAB
                symoff, nsyms, stroff, _strsize = struct.unpack_from(
                    "<IIII", data, off + 8)
                entsize = 16 if is64 else 12
                for j in range(nsyms):
                    so = symoff + j * entsize
                    if is64:
                        n_strx, n_type, n_sect, n_desc, _v = \
                            struct.unpack_from("<IBBHQ", data, so)
                    else:
                        n_strx, n_type, n_sect, n_desc, _v = \
                            struct.unpack_from("<IBBHI", data, so)
                    if n_strx == 0:
                        continue
                    end = data.find(b"\0", stroff + n_strx)
                    sym_name = data[stroff + n_strx:end].decode("utf-8",
                                                                "replace")
                    out[sym_name] = (n_type, n_sect, n_desc)
            off += cmdsize
        return out

    @staticmethod
    def _macho_flags(data):
        """Mach-O 头的 flags（64/32 位头都在第 24 字节，ADR-0094）。"""
        return struct.unpack_from("<I", data, 24)[0]

    @staticmethod
    def _macho_text(data, is64=True):
        """取第一段第一节的字节（测试里只有 __text）。"""
        ncmds = struct.unpack_from("<I", data, 16)[0]
        off = 32 if is64 else 28  # mach_header_64 比 mach_header 多 4 字节
        for _ in range(ncmds):
            cmd, cmdsize = struct.unpack_from("<II", data, off)
            if cmd in (1, 0x19):  # LC_SEGMENT / LC_SEGMENT_64
                if is64:
                    nsects = struct.unpack_from("<I", data, off + 64)[0]
                    so = off + 72
                    size = struct.unpack_from("<Q", data, so + 40)[0]
                    offset = struct.unpack_from("<I", data, so + 48)[0]
                else:
                    nsects = struct.unpack_from("<I", data, off + 48)[0]
                    so = off + 56
                    size = struct.unpack_from("<I", data, so + 36)[0]
                    offset = struct.unpack_from("<I", data, so + 40)[0]
                if nsects:
                    return data[offset:offset + size]
                return b""
            off += cmdsize
        return b""

    @staticmethod
    def _elf_sections(data, is64):
        """返回 (节名 -> (偏移, 大小), section headers)。"""
        if is64:
            shoff = struct.unpack_from("<Q", data, 0x28)[0]
            shentsize, shnum, shstrndx = struct.unpack_from("<HHH", data, 0x3A)
            fmt = "<IIQQQQIIQQ"
            symfmt = "<IBBHQQ"
            relfmt_rela, relfmt_rel = "<QQq", "<QQ"
        else:
            shoff = struct.unpack_from("<I", data, 0x20)[0]
            shentsize, shnum, shstrndx = struct.unpack_from("<HHH", data, 0x2E)
            fmt = "<IIIIIIIIII"
            symfmt = "<IIIBBH"
            relfmt_rela, relfmt_rel = "<IIi", "<II"
        shs = [struct.unpack_from(fmt, data, shoff + i * shentsize)
               for i in range(shnum)]
        base = shs[shstrndx][4]
        names = {}
        for i, sh in enumerate(shs):
            end = data.find(b"\0", base + sh[0])
            names[data[base + sh[0]:end].decode("utf-8", "replace")] = i
        return shs, names, symfmt, relfmt_rela, relfmt_rel

    @classmethod
    def _elf_relocs(cls, data, is64):
        """返回 (.text 字节, [(offset, type, symbol, addend/field)])。"""
        shs, names, symfmt, relfmt_rela, relfmt_rel = cls._elf_sections(
            data, is64)
        text = b""
        if ".text" in names:
            sh = shs[names[".text"]]
            text = data[sh[4]:sh[4] + sh[5]]
        symsh = next((s for s in shs if s[1] == 2), None)
        symnames = []
        if symsh is not None:
            stroff = shs[symsh[6]][4]
            for off in range(symsh[4], symsh[4] + symsh[5],
                             struct.calcsize(symfmt)):
                v = struct.unpack_from(symfmt, data, off)
                end = data.find(b"\0", stroff + v[0])
                symnames.append(data[stroff + v[0]:end]
                                .decode("utf-8", "replace"))
        out = []
        for sh in shs:
            if sh[1] not in (4, 9):  # SHT_RELA / SHT_REL
                continue
            rela = sh[1] == 4
            relfmt = relfmt_rela if rela else relfmt_rel
            for off in range(sh[4], sh[4] + sh[5], struct.calcsize(relfmt)):
                v = struct.unpack_from(relfmt, data, off)
                if is64:
                    roff, info, add = v if rela else (v[0], v[1], 0)
                    rtype, sym = info & 0xFFFFFFFF, info >> 32
                else:
                    roff, info, add = v if rela else (v[0], v[1], 0)
                    rtype, sym = info & 0xFF, info >> 8
                if not rela:
                    width = 1 if rtype == 22 else 2 if rtype == 20 else 4
                    add = int.from_bytes(text[roff:roff + width], "little",
                                         signed=True)
                out.append((roff, rtype,
                            symnames[sym] if sym < len(symnames) else "",
                            add))
        return text, out

    # 默认方言下的对照：同一份源码不带 --syntax，用来钉「方言隔离」。
    TATUM = ("--syntax=tatum",)
    NASM = ("--syntax=nasm",)

    def assert_hex(self, lines, expect_hex, args=None, msg=""):
        args = self.NASM if args is None else args
        proc, data = self._asm(lines, *args)
        self.assertEqual(
            proc.returncode, 0,
            "tatum 退出码 %d%s\nstderr://n%s"
            % (proc.returncode, (" " + msg) if msg else "", proc.stderr),
        )
        self.assertIsNotNone(data, "没有产物\nstderr://n%s" % proc.stderr)
        self.assertEqual(data.hex(), expect_hex,
                         "%s\nstderr://n%s" % (msg, proc.stderr))

    def assert_fail(self, lines, code, args=None, msg=""):
        args = self.NASM if args is None else args
        proc, _ = self._asm(lines, *args)
        self.assertNotEqual(proc.returncode, 0, "预期非零退出码 %s" % msg)
        self.assertIn(code, proc.stderr, "%s\nstderr://n%s" % (msg, proc.stderr))

    # ---- 词法（D2） ----

    def test_semicolon_is_line_comment(self):
        """nasm 模式 `;` 是行注释：`db 1; db 2` 只出一个字节。"""
        self.assert_hex(["bits 16", "db 1; db 2"], "01")

    def test_semicolon_still_separates_in_tatum(self):
        """隔离：默认方言里 `;` 仍是同行语句分隔符（两个字节）。"""
        self.assert_hex(["bits 16", "db 1; db 2"], "0102", self.TATUM)

    def test_at_sign_in_identifier(self):
        """`@` 是 NASM 的标识符字符（`a@b` 合法）。"""
        self.assert_hex(["bits 16", "a@b: db 1"], "01")

    def test_at_sign_rejected_in_tatum(self):
        """隔离：默认方言仍把 `@` 当非法字符（LX004）。"""
        self.assert_fail(["bits 16", "a@b: db 1"], "LX004", self.TATUM)

    def test_readnum_suffix_and_underscore(self):
        """`0q17` 是八进制、`1_000` 的 `_` 是分隔符（readnum 口径）。"""
        self.assert_hex(["bits 16", "dw 0q17", "dw 1_000"], "0f00e803")

    def test_suffix_numeric_rejected_in_tatum(self):
        """隔离：默认方言不认基数字母后缀（LX003）。"""
        self.assert_fail(["bits 16", "dw 0q17"], "LX003", self.TATUM)

    def test_orphan_local_label(self):
        """孤立局部标签（文件开头直接 `.start:`）在 NASM 里合法。"""
        self.assert_hex(
            ["bits 16", ".start:", "    nop", "    jmp .start"], "90ebfd")

    def test_orphan_local_label_rejected_in_tatum(self):
        """隔离：默认方言仍要求局部标签前面有非局部标签（AS003）。"""
        self.assert_fail(["bits 16", ".start:", "    nop"], "AS003", self.TATUM)

    # ---- 基础伪指令与默认宽度（D3） ----

    def test_bare_memory_defaults_to_byte(self):
        """裸内存默认 byte：`mov [eax], 1` → C6 00 01。"""
        self.assert_hex(["bits 32", "mov [eax], 1"], "c60001")

    def test_bare_memory_rejected_in_tatum(self):
        """隔离：默认方言要求写宽度前缀（AS198）。"""
        self.assert_fail(["bits 32", "mov [eax], 1"], "AS198", self.TATUM)

    def test_immediate_width_declaration_is_not_strict(self):
        """`dword` 声明只约束形式选择：仍落 imm8 符号扩展 `83 C0 01`。"""
        self.assert_hex(["bits 32", "add eax, dword 1"], "83c001")

    def test_align_fills_with_nop(self):
        """`align N` 缺省填充 0x90（NASM 的 ALIGN 宏默认 `nop`）。"""
        self.assert_hex(["bits 16", "db 1", "align 4", "db 2"], "0190909002")

    def test_align_fills_with_zero_in_tatum(self):
        """隔离：默认方言 `align` 缺省填 0。"""
        self.assert_hex(["bits 16", "db 1", "align 4", "db 2"],
                        "0100000002", self.TATUM)

    # ---- 分支距离 ----

    def test_near_forces_rel32(self):
        """`jz near` 即使目标在眼前也发 0F 84。"""
        self.assert_hex(
            ["bits 32", "foo:", "    jz near .x", "    nop", ".x: ret"],
            "0f840100000090c3")

    def test_short_forces_rel8(self):
        """`jmp short` 发 EB（短操作码在 opc2 那一格）。"""
        self.assert_hex(
            ["bits 32", "foo:", "    jmp short .z", "    nop", ".z: ret"],
            "eb0190c3")

    # ---- 寻址 ----

    def test_paren_is_only_grouping(self):
        """`(eax - 1) * 1` 与去括号写法同字节。"""
        self.assert_hex(
            ["bits 32", "mov dl, byte [esi + (eax - 1) * 1]"], "8a5406ff")

    def test_scaled_register_is_never_base(self):
        """显式 `* 1` 的寄存器让出基址位（NASM 的 NOTBASE）。"""
        self.assert_hex(["bits 32", "mov dl, byte [eax * 1 + esi]"], "8a1406")

    # ---- 数据伪指令 ----

    def test_float_literal_in_integer_data(self):
        """`dd 1.5` 按单精度位模式写出（不是整数截断）。"""
        self.assert_hex(["bits 32", "dd 1.5"], "0000c03f")

    def test_float_literal_accepted_in_tatum(self):
        """ADR-0278 D1：默认方言的 `dd`/`dq` 也接受浮点字面量（与 NASM 同字节）。"""
        self.assert_hex(["bits 32", "dd 1.5"], "0000c03f", self.TATUM)
        self.assert_hex(["bits 32", "dq 1.5"], "000000000000f83f", self.TATUM)

    def test_float_literal_expression_accepted_in_tatum(self):
        """ADR-0278 D1：`dd` 接受浮点常量表达式（binary64 求值后舍入）。"""
        self.assert_hex(["bits 32", "dd 1.5 + 2.5"], "00008040", self.TATUM)
        self.assert_hex(["bits 32", "dq 1.0 / 4.0"], "000000000000d03f", self.TATUM)

    def test_float_literal_rejected_for_db(self):
        """隔离：`db`/`dw` 仍拒收浮点字面量（AS011）。"""
        self.assert_fail(["bits 32", "db 1.5"], "AS011", self.TATUM)

    # ---- 对象格式的 global sym:type（TC-125 / ADR-0089） ----

    def test_obj_global_type_words_elf64(self):
        """ELF64 的 st_info 与 NASM 实测一致；逗号/空白列表都接受。"""
        proc, data = self._asm_obj(
            ["bits 64",
             "section .text",
             "extern ext:function",
             "global f:function, d:data",
             "global o:object n:notype",
             "f: ret",
             "d: db 1",
             "o: db 2",
             "n: ret",
             "call ext"],
            "elf64", *self.NASM)
        self.assertEqual(proc.returncode, 0,
                         "tatum 退出码 %d\nstderr:\n%s" %
                         (proc.returncode, proc.stderr))
        self.assertIsNotNone(data, "没有产物\nstderr:\n%s" % proc.stderr)
        syms = self._elf64_syms(data)
        self.assertEqual(syms.get("f", (None, None))[0], 0x12)
        self.assertEqual(syms.get("d", (None, None))[0], 0x11)
        self.assertEqual(syms.get("o", (None, None))[0], 0x11)
        self.assertEqual(syms.get("n", (None, None))[0], 0x10)
        self.assertEqual(syms.get("ext"), (0x12, 0, 0))

    def test_obj_global_type_rejected_words(self):
        """无模型/格式不支持的类型词必须报错，不能静默丢类型。"""
        proc, _ = self._asm_obj(
            ["bits 64", "global foo:syscall", "foo: ret"],
            "elf64", *self.NASM)
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("AS255", proc.stderr)

        proc, _ = self._asm_obj(
            ["bits 64", "global foo:data", "foo: ret"],
            "win64", *self.NASM)
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("AS255", proc.stderr)

        proc, _ = self._asm_obj(
            ["bits 64", "global foo:function", "foo: ret"],
            "macho64", *self.NASM)
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("AS255", proc.stderr)

    def test_obj_global_type_dialect_isolation(self):
        """默认方言仍 AS156；bin 仍按 ADR-0086 报 AS253。"""
        proc, _ = self._asm_obj(
            ["bits 64", "global foo:function", "foo: ret"],
            "elf64", *self.TATUM)
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("AS156", proc.stderr)
        self.assert_fail(["bits 16", "global foo:function", "foo: db 1"],
                         "AS253")

    # ---- 对象格式符号 bind/visibility 与 private_extern（TC-129 / ADR-0093） ----

    def test_obj_sym_bind_vis_elf64(self):
        """ELF64：weak→STB_WEAK，hidden/protected/internal/default→st_other，
        gnu_ifunc→STT_GNU_IFUNC；数值与 NASM 3.02 实测一致（ADR-0093 §2.2）。"""
        proc, data = self._asm_obj(
            ["bits 64",
             "section .text",
             "global w:weak",
             "global h:hidden",
             "global p:protected",
             "global i:internal",
             "global d:default",
             "global g:gnu_ifunc",
             "w: ret", "h: ret", "p: ret", "i: ret", "d: ret", "g: ret"],
            "elf64", *self.NASM)
        self.assertEqual(proc.returncode, 0,
                         "tatum 退出码 %d\nstderr:\n%s" %
                         (proc.returncode, proc.stderr))
        self.assertIsNotNone(data, "没有产物\nstderr:\n%s" % proc.stderr)
        syms = self._elf64_syms(data)
        self.assertEqual(syms.get("w"), (0x20, 0, 1))
        self.assertEqual(syms.get("h"), (0x10, 2, 1))
        self.assertEqual(syms.get("p"), (0x10, 3, 1))
        self.assertEqual(syms.get("i"), (0x10, 1, 1))
        self.assertEqual(syms.get("d"), (0x10, 0, 1))
        self.assertEqual(syms.get("g"), (0x1A, 0, 1))

    def test_obj_sym_bind_vis_elf32(self):
        """ELF32 的 st_info/st_other 与 ELF64 同口径。"""
        proc, data = self._asm_obj(
            ["bits 32",
             "section .text",
             "global w:weak",
             "global h:hidden",
             "global g:gnu_ifunc",
             "w: ret", "h: ret", "g: ret"],
            "elf32", *self.NASM)
        self.assertEqual(proc.returncode, 0,
                         "tatum 退出码 %d\nstderr:\n%s" %
                         (proc.returncode, proc.stderr))
        self.assertIsNotNone(data, "没有产物\nstderr:\n%s" % proc.stderr)
        syms = self._elf32_syms(data)
        self.assertEqual(syms.get("w"), (0x20, 0, 1))
        self.assertEqual(syms.get("h"), (0x10, 2, 1))
        self.assertEqual(syms.get("g"), (0x1A, 0, 1))

    def test_obj_sym_bind_vis_extern_elf64(self):
        """extern bar:weak 落弱未定义符号（st_shndx=0）。"""
        proc, data = self._asm_obj(
            ["bits 64",
             "section .text",
             "global foo",
             "extern bar:weak",
             "foo: call bar",
             "ret"],
            "elf64", *self.NASM)
        self.assertEqual(proc.returncode, 0,
                         "tatum 退出码 %d\nstderr:\n%s" %
                         (proc.returncode, proc.stderr))
        self.assertIsNotNone(data, "没有产物\nstderr:\n%s" % proc.stderr)
        self.assertEqual(self._elf64_syms(data).get("bar"), (0x20, 0, 0))

    def test_obj_private_extern_macho(self):
        """Mach-O：已定义符号置 N_PEXT（0x1F）；未定义的 extern 不带（0x01）。"""
        for fmt, is64, bits in (("macho64", True, 64), ("macho32", False, 32)):
            proc, data = self._asm_obj(
                ["bits %d" % bits,
                 "section .text",
                 "global foo:private_extern",
                 "extern bar:private_extern",
                 "foo: call bar",
                 "ret"],
                fmt, *self.NASM)
            self.assertEqual(proc.returncode, 0,
                             "%s 退出码 %d\nstderr:\n%s" %
                             (fmt, proc.returncode, proc.stderr))
            self.assertIsNotNone(data, "%s 没有产物\nstderr:\n%s" %
                                 (fmt, proc.stderr))
            syms = self._macho_syms(data, is64)
            self.assertEqual(syms.get("foo", (None,))[0], 0x1F, fmt)
            self.assertEqual(syms.get("bar", (None,))[0], 0x01, fmt)

    def test_obj_sym_attr_rejected(self):
        """bind/visibility 与 private_extern 的跨格式词仍报 AS255。"""
        for fmt, word in (("elf64", "private_extern"),
                          ("win64", "weak"),
                          ("win32", "hidden"),
                          ("macho64", "gnu_ifunc")):
            lines = (["bits 32"] if fmt == "win32" else ["bits 64"])
            lines += ["global foo:%s" % word, "foo: ret"]
            proc, _ = self._asm_obj(lines, fmt, *self.NASM)
            self.assertNotEqual(proc.returncode, 0, "%s/%s 应被拒" % (fmt, word))
            self.assertIn("AS255", proc.stderr, "%s/%s" % (fmt, word))

    def test_obj_sym_attr_inconsistent(self):
        """一个符号两个不同特殊词报 AS257；同词重复幂等。"""
        proc, _ = self._asm_obj(
            ["bits 64", "global foo:weak", "global foo:hidden", "foo: ret"],
            "elf64", *self.NASM)
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("AS257", proc.stderr)
        self.assertIn("inconsistent attributes", proc.stderr)

        proc, _ = self._asm_obj(
            ["bits 64", "global foo:weak", "global foo:weak", "foo: ret"],
            "elf64", *self.NASM)
        self.assertEqual(proc.returncode, 0,
                         "同词重复应幂等\nstderr:\n%s" % proc.stderr)

    def test_obj_sym_attr_dialect_isolation(self):
        """默认方言仍 AS156；bin 带 bind 词仍按 ADR-0086 报 AS253。"""
        proc, _ = self._asm_obj(
            ["bits 64", "global foo:weak", "foo: ret"],
            "elf64", *self.TATUM)
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("AS156", proc.stderr)
        self.assert_fail(["bits 16", "global foo:weak", "foo: db 1"],
                         "AS253")

    # ---- Mach-O %pragma macho subsections_via_symbols（TC-130 / ADR-0094） ----

    def test_pragma_macho_ssvs_flags(self):
        """头 flags 置 MH_SUBSECTIONS_VIA_SYMBOLS（0x2000），两次幂等。"""
        for fmt, is64, bits in (("macho64", True, 64), ("macho32", False, 32)):
            lines = ["%pragma macho subsections_via_symbols", "bits %d" % bits,
                     "section .text", "ret"]
            proc, data = self._asm_obj(lines, fmt, *self.NASM)
            self.assertEqual(proc.returncode, 0,
                             "%s 退出码 %d\nstderr://n%s" %
                             (fmt, proc.returncode, proc.stderr))
            self.assertEqual(self._macho_flags(data), 0x2000, fmt)
            # 不写 pragma 时仍是 0（默认路径零变化）
            proc, data = self._asm_obj(lines[1:], fmt, *self.NASM)
            self.assertEqual(proc.returncode, 0, fmt)
            self.assertEqual(self._macho_flags(data), 0, fmt)
            # 重复书写幂等
            proc, data = self._asm_obj(
                [lines[0], lines[0]] + lines[1:], fmt, *self.NASM)
            self.assertEqual(proc.returncode, 0, fmt)
            self.assertEqual(self._macho_flags(data), 0x2000, fmt)

    def test_pragma_macho_ssvs_jumps(self):
        """带 pragma 时关闭跳转短形择优：jmp/jcc 一律近形（含后向）。"""
        cases = [
            # (macho64，源码，__text 黄金字节；来自 NASM 3.02 实测)
            (["section .text", "jmp lbl", "nop", "lbl:", "ret"],
             "e90100000090c3"),
            (["section .text", "top:", "nop", "jmp top"],
             "90e9faffffff"),
            (["section .text", "jz lbl", "nop", "lbl:", "ret"],
             "0f840100000090c3"),
            # 显式 short / call / loop 不受影响
            (["section .text", "jmp short lbl", "nop", "lbl:", "ret"],
             "eb0190c3"),
            (["section .text", "call lbl", "nop", "lbl:", "ret"],
             "e80100000090c3"),
            (["section .text", "top:", "loop top"],
             "e2fe"),
        ]
        pragma = ["%pragma macho subsections_via_symbols"]
        for lines, golden in cases:
            proc, data = self._asm_obj(pragma + lines, "macho64", *self.NASM)
            self.assertEqual(proc.returncode, 0,
                             "%s\nstderr://n%s" % (lines, proc.stderr))
            self.assertEqual(self._macho_text(data, True).hex(), golden,
                             "带 pragma：%s" % lines)
        # 同一批源码不带 pragma 时仍是短形（默认路径不受影响）
        proc, data = self._asm_obj(cases[0][0], "macho64", *self.NASM)
        self.assertEqual(self._macho_text(data, True).hex(), "eb0190c3")
        # macho32 同样走近形
        proc, data = self._asm_obj(pragma + ["bits 32"] + cases[0][0],
                                   "macho32", *self.NASM)
        self.assertEqual(self._macho_text(data, False).hex(),
                         "e90100000090c3")

    def test_pragma_macho_ssvs_scope(self):
        """命名空间须与格式匹配；非 macho 格式静默无效（NASM 同款）。"""
        body = ["section .text", "jmp lbl", "nop", "lbl:", "ret"]
        # 命名空间不匹配：macho32 写在 macho64 里、macho64 写在 macho32 里
        for fmt, ns, is64 in (("macho64", "macho32", True),
                              ("macho32", "macho64", False)):
            proc, data = self._asm_obj(
                ["%%pragma %s subsections_via_symbols" % ns, "bits %d" %
                 (64 if is64 else 32)] + body, fmt, *self.NASM)
            self.assertEqual(proc.returncode, 0, fmt)
            self.assertEqual(self._macho_flags(data), 0, fmt)
            self.assertEqual(self._macho_text(data, is64).hex(), "eb0190c3",
                             fmt)
        # 大小写不敏感
        proc, data = self._asm_obj(
            ["%pragma MACHO SUBSECTIONS_VIA_SYMBOLS", "bits 64"] + body,
            "macho64", *self.NASM)
        self.assertEqual(proc.returncode, 0)
        self.assertEqual(self._macho_flags(data), 0x2000)
        # 未知子指令、未知命名空间：静默、无效果
        for line in ("%pragma macho nosuch", "%pragma nosuchns subsections_via_symbols"):
            proc, data = self._asm_obj([line, "bits 64"] + body, "macho64",
                                       *self.NASM)
            self.assertEqual(proc.returncode, 0, line)
            self.assertEqual(self._macho_flags(data), 0, line)
        # 非 macho 格式：静默接受，跳转仍是短形
        for fmt, extra in (("elf64", ["bits 64"]), ("bin", ["bits 64"])):
            proc, data = self._asm_obj(
                ["%pragma macho subsections_via_symbols"] + extra + body,
                fmt, *self.NASM)
            self.assertEqual(proc.returncode, 0, fmt)
            text = (self._elf_relocs(data, True)[0] if fmt == "elf64" else data)
            self.assertEqual(text.hex(), "eb0190c3", fmt)

    def test_pragma_macho_ssvs_bad_arg(self):
        """多余实参报 PP104；空 `%pragma macho` 静默（NASM 3.02 崩溃）。"""
        proc, data = self._asm_obj(
            ["%pragma macho subsections_via_symbols 1", "bits 64",
             "section .text", "ret"], "macho64", *self.NASM)
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("PP104", proc.stderr)
        self.assertIsNone(data)

        proc, data = self._asm_obj(["%pragma macho", "bits 64",
                                    "section .text", "ret"],
                                   "macho64", *self.NASM)
        self.assertEqual(proc.returncode, 0,
                         "空 pragma 应静默\nstderr://n%s" % proc.stderr)
        self.assertEqual(self._macho_flags(data), 0)

    # ---- NASM ELF wrt ..gotpc（TC-126 / ADR-0090） ----

    def test_obj_wrt_gotpc_elf64(self):
        """非 PC 用 GOTPC32，call/jmp 用 GOTPCREL；字段与加数逐项钉住。"""
        cases = [
            (["bits 64", "section .text", "extern sym",
              "dd sym wrt ..gotpc"],
             "00000000", [(0, 26, "sym", 0)]),
            (["bits 64", "section .text", "extern sym",
              "mov eax, sym wrt ..gotpc"],
             "b800000000", [(1, 26, "sym", 1)]),
            (["bits 64", "section .text", "extern sym",
              "mov eax, [sym wrt ..gotpc]"],
             "8b042500000000", [(3, 26, "sym", 3)]),
            (["bits 64", "section .text", "extern sym",
              "lea rax, [sym wrt ..gotpc]"],
             "488d042500000000", [(4, 26, "sym", 4)]),
            (["bits 64", "section .text", "extern sym",
              "call sym wrt ..gotpc"],
             "e800000000", [(1, 9, "sym", -4)]),
            (["bits 64", "section .text", "extern sym",
              "jmp sym wrt ..gotpc"],
             "e900000000", [(1, 9, "sym", -4)]),
            # 显式 `rel` 走 GOTPCREL（PC 相对上下文），与 `default rel`
            # 下的裸 `[sym]` 同口径。
            (["bits 64", "section .text", "extern sym",
              "lea rax, [rel sym wrt ..gotpc]"],
             "488d0500000000", [(3, 9, "sym", -4)]),
            # 纯常量：NASM 接受并忽略修饰，不产生重定位。
            (["bits 64", "section .text", "dd 5 wrt ..gotpc"],
             "05000000", []),
        ]
        for lines, text, relocs in cases:
            with self.subTest(source=lines[-1]):
                proc, data = self._asm_obj(lines, "elf64", *self.NASM)
                self.assertEqual(proc.returncode, 0,
                                 "tatum 退出码 %d\nstderr:\n%s" %
                                 (proc.returncode, proc.stderr))
                self.assertIsNotNone(data, "没有产物\nstderr:\n%s" % proc.stderr)
                got_text, got_relocs = self._elf_relocs(data, True)
                self.assertEqual(got_text.hex(), text)
                self.assertEqual(got_relocs, relocs)

    def test_obj_wrt_gotpc_elf32(self):
        """ELF32 是 REL：加数在字段里，PC 相对上下文由 NASM 拒绝。"""
        cases = [
            (["bits 32", "section .text", "extern sym",
              "dd sym wrt ..gotpc"],
             "00000000", [(0, 10, "sym", 0)]),
            (["bits 32", "section .text", "extern sym",
              "dd sym+4 wrt ..gotpc"],
             "04000000", [(0, 10, "sym", 4)]),
            (["bits 32", "section .text", "extern sym",
              "mov eax, [sym wrt ..gotpc]"],
             "a101000000", [(1, 10, "sym", 1)]),
        ]
        for lines, text, relocs in cases:
            with self.subTest(source=lines[-1]):
                proc, data = self._asm_obj(lines, "elf32", *self.NASM)
                self.assertEqual(proc.returncode, 0,
                                 "tatum 退出码 %d\nstderr:\n%s" %
                                 (proc.returncode, proc.stderr))
                self.assertIsNotNone(data, "没有产物\nstderr:\n%s" % proc.stderr)
                got_text, got_relocs = self._elf_relocs(data, False)
                self.assertEqual(got_text.hex(), text)
                self.assertEqual(got_relocs, relocs)

    def test_obj_wrt_gotpc_local_symbol(self):
        """本文件定义的符号：重定位落节符号，加数 = 符号节内偏移 + 字段偏移。"""
        proc, data = self._asm_obj(
            ["bits 64", "section .text", "db 1,2,3", "sym:",
             "dd sym wrt ..gotpc"], "elf64", *self.NASM)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        text, relocs = self._elf_relocs(data, True)
        self.assertEqual(text.hex(), "01020300000000")
        # 字段偏移 3 + 符号偏移 3 = 6（NASM 3.02 实测同值）。
        self.assertEqual([r[:2] for r in relocs], [(3, 26)])
        self.assertEqual(relocs[0][3], 6)

        proc, data = self._asm_obj(
            ["bits 32", "section .text", "db 1,2,3,4,5",
             "mov eax, [sym wrt ..gotpc]", "sym:"], "elf32", *self.NASM)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        text, relocs = self._elf_relocs(data, False)
        self.assertEqual(text.hex(), "0102030405a110000000")
        self.assertEqual([r[:2] for r in relocs], [(6, 10)])
        self.assertEqual(relocs[0][3], 0x10)  # 符号 10 + 字段 6

    def test_obj_wrt_gotpc_rejected(self):
        """非 ELF、其他特殊符号、ELF32 PC 相对与默认方言都不得静默通过。"""
        bad = [
            ("elf64", ["bits 64", "section .text", "extern sym",
                       "dd sym wrt ..GOTPC"]),
            ("elf32", ["bits 32", "section .text", "extern sym",
                       "call sym wrt ..gotpc"]),
            ("elf64", ["bits 64", "section .text", "extern sym",
                       "call sym+4 wrt ..gotpc"]),
            ("win64", ["bits 64", "section .text", "extern sym",
                       "dd sym wrt ..gotpc"]),
            ("macho64", ["bits 64", "section .text", "extern sym",
                         "dd sym wrt ..gotpc"]),
            # 字段宽度：NASM 会把 32 位 GOTPC 重定位塞进 db/dw 或 64 位
            # 立即数字段（坏对象），本实现只接受 32 位字段（ADR-0090 D6）。
            ("elf64", ["bits 64", "section .text", "extern sym",
                       "db sym wrt ..gotpc"]),
            ("elf64", ["bits 64", "section .text", "extern sym",
                       "mov rax, sym wrt ..gotpc"]),
            # PC 相对上下文的左侧必须是裸外部符号。
            ("elf64", ["bits 64", "section .text", "extern sym",
                       "lea rax, [rel sym+4 wrt ..gotpc]"]),
        ]
        for fmt, lines in bad:
            with self.subTest(fmt=fmt, source=lines[-1]):
                proc, _ = self._asm_obj(lines, fmt, *self.NASM)
                self.assertNotEqual(proc.returncode, 0)
                self.assertIn("AS256", proc.stderr)

    # ---- NASM ELF wrt 远端修饰（TC-128 / ADR-0092） ----

    def test_obj_wrt_family_elf64(self):
        """ELF64：GOTOFF64/GOT32/GOT64/PLT32/符号级重定位的字节与加数。"""
        cases = [
            (["bits 64", "section .text", "extern sym",
              "dq sym+4 wrt ..gotoff"],
             "00" * 8, [(0, 25, "sym", 4)]),
            (["bits 64", "section .text", "extern sym",
              "mov rax, sym wrt ..gotoff"],
             "48b80000000000000000", [(2, 25, "sym", 0)]),
            (["bits 64", "section .text", "extern sym",
              "call sym wrt ..plt"],
             "e800000000", [(1, 4, "sym", -4)]),
            (["bits 64", "section .text", "extern sym",
              "lea rax, [rel sym wrt ..plt]"],
             "488d0500000000", [(3, 4, "sym", -4)]),
            (["bits 64", "section .text", "extern sym",
              "dd sym wrt ..got"],
             "00000000", [(0, 3, "sym", 0)]),
            (["bits 64", "section .text", "extern sym",
              "dq sym wrt ..got"],
             "00" * 8, [(0, 27, "sym", 0)]),
            (["bits 64", "section .text", "extern sym",
              "mov rax, sym wrt ..got"],
             "48b80000000000000000", [(2, 27, "sym", 0)]),
            (["bits 64", "section .text", "extern sym",
              "call sym wrt ..got"],
             "e800000000", [(1, 9, "sym", -4)]),
            (["bits 64", "section .text", "extern sym",
              "dd sym wrt ..sym"],
             "00000000", [(0, 10, "sym", 0)]),
            (["bits 64", "section .text", "extern sym",
              "dq sym+4 wrt ..sym"],
             "00" * 8, [(0, 1, "sym", 4)]),
            (["bits 64", "section .text", "extern sym",
              "mov eax, [sym wrt ..sym]"],
             "8b042500000000", [(3, 11, "sym", 0)]),
            (["bits 64", "section .text", "extern sym",
              "mov eax, sym wrt ..sym"],
             "b800000000", [(1, 10, "sym", 0)]),
            (["bits 64", "section .text", "extern sym",
              "db sym wrt ..sym"],
             "00", [(0, 14, "sym", 0)]),
            (["bits 64", "section .text", "extern sym",
              "dw sym wrt ..sym"],
             "0000", [(0, 12, "sym", 0)]),
            # 声明 global 的本文件符号：重定位打符号本身，不改写节符号。
            (["bits 64", "global loc", "section .text",
              "dd loc wrt ..sym", "loc:"],
             "00000000", [(0, 10, "loc", 0)]),
            # 纯常量：修饰被忽略，不产生重定位。
            (["bits 64", "section .text", "dd 5 wrt ..got"],
             "05000000", []),
        ]
        for lines, text, relocs in cases:
            with self.subTest(source=lines[-1]):
                proc, data = self._asm_obj(lines, "elf64", *self.NASM)
                self.assertEqual(proc.returncode, 0,
                                 "tatum 退出码 %d\nstderr:\n%s" %
                                 (proc.returncode, proc.stderr))
                self.assertIsNotNone(data, "没有产物\nstderr:\n%s" % proc.stderr)
                got_text, got_relocs = self._elf_relocs(data, True)
                self.assertEqual(got_text.hex(), text)
                self.assertEqual(got_relocs, relocs)

    def test_obj_wrt_family_elf32(self):
        """ELF32：REL 加数进字段，GOTOFF 不加字段偏移，符号级重定位打符号。"""
        cases = [
            (["bits 32", "section .text", "extern sym",
              "dd sym wrt ..gotoff"],
             "00000000", [(0, 9, "sym", 0)]),
            (["bits 32", "section .text", "extern sym",
              "dd sym+4 wrt ..gotoff"],
             "04000000", [(0, 9, "sym", 4)]),
            (["bits 32", "section .text", "extern sym",
              "mov eax, [ebx+sym+4 wrt ..gotoff]"],
             "8b8304000000", [(2, 9, "sym", 4)]),
            (["bits 32", "section .text", "extern sym",
              "mov eax, [ebx+sym wrt ..got]"],
             "8b8300000000", [(2, 3, "sym", 0)]),
            (["bits 32", "section .text", "extern sym",
              "call sym wrt ..plt"],
             "e8fcffffff", [(1, 4, "sym", -4)]),
            (["bits 32", "section .text", "extern sym",
              "dd sym wrt ..sym"],
             "00000000", [(0, 1, "sym", 0)]),
            (["bits 32", "section .text", "extern sym",
              "db sym wrt ..sym"],
             "00", [(0, 22, "sym", 0)]),
            (["bits 32", "section .text", "extern sym",
              "dw sym wrt ..sym"],
             "0000", [(0, 20, "sym", 0)]),
            (["bits 32", "global loc", "section .text",
              "dd loc wrt ..sym", "loc:"],
             "00000000", [(0, 1, "loc", 0)]),
            # 普通本文件符号配 ..gotoff：落到节符号，加数 = 符号节内偏移。
            # 节符号在本实现里命名为节名（NASM 的 st_name 为空串，属既有
            # 对象命名差异，不影响重定位目标与加数）。
            (["bits 32", "section .text", "dd loc wrt ..gotoff", "loc:"],
             "04000000", [(0, 9, ".text", 4)]),
        ]
        for lines, text, relocs in cases:
            with self.subTest(source=lines[-1]):
                proc, data = self._asm_obj(lines, "elf32", *self.NASM)
                self.assertEqual(proc.returncode, 0,
                                 "tatum 退出码 %d\nstderr:\n%s" %
                                 (proc.returncode, proc.stderr))
                self.assertIsNotNone(data, "没有产物\nstderr:\n%s" % proc.stderr)
                got_text, got_relocs = self._elf_relocs(data, False)
                self.assertEqual(got_text.hex(), text)
                self.assertEqual(got_relocs, relocs)

    def test_obj_wrt_family_rejected(self):
        """格式、上下文、宽度与符号要求都由 AS256 收口。"""
        bad = [
            # 上下文：gotoff/got 的 PC 相对、plt 的非 PC 相对、sym 的 PC 相对。
            ("elf64", ["bits 64", "section .text", "extern sym",
                       "mov eax, [rel sym wrt ..gotoff]"]),
            ("elf32", ["bits 32", "section .text", "extern sym",
                       "call sym wrt ..got"]),
            ("elf64", ["bits 64", "section .text", "extern sym",
                       "dd sym wrt ..plt"]),
            ("elf64", ["bits 64", "section .text", "extern sym",
                       "lea rax, [rel sym wrt ..sym]"]),
            # 宽度：gotoff 只认 ELF32-4/ELF64-8，sym 在 ELF32 只到 32 位。
            ("elf64", ["bits 64", "section .text", "extern sym",
                       "dd sym wrt ..gotoff"]),
            ("elf64", ["bits 64", "section .text", "extern sym",
                       "mov eax, [sym wrt ..gotoff]"]),
            ("elf32", ["bits 32", "section .text", "extern sym",
                       "dw sym wrt ..gotoff"]),
            ("elf32", ["bits 32", "section .text", "extern sym",
                       "dq sym wrt ..gotoff"]),
            ("elf32", ["bits 32", "section .text", "extern sym",
                       "dq sym wrt ..sym"]),
            # 符号要求：got/sym/plt 的普通局部与常量偏移。
            ("elf64", ["bits 64", "section .text", "extern sym",
                       "dd loc wrt ..got", "loc:"]),
            ("elf64", ["bits 64", "section .text", "extern sym",
                       "dd loc wrt ..sym", "loc:"]),
            ("elf64", ["bits 64", "section .text", "extern sym",
                       "dd sym+4 wrt ..got"]),
            ("elf64", ["bits 64", "section .text", "extern sym",
                       "call sym+4 wrt ..plt"]),
            # 名字大小写与未知修饰。
            ("elf64", ["bits 64", "section .text", "extern sym",
                       "dd sym wrt ..GOT"]),
            ("elf64", ["bits 64", "section .text", "extern sym",
                       "dd sym wrt ..gotfoo"]),
            # 非 ELF 格式。
            ("win64", ["bits 64", "section .text", "extern sym",
                       "dd sym wrt ..got"]),
            ("macho64", ["bits 64", "section .text", "extern sym",
                         "dd sym wrt ..plt"]),
        ]
        for fmt, lines in bad:
            with self.subTest(fmt=fmt, source=lines[-1]):
                proc, _ = self._asm_obj(lines, fmt, *self.NASM)
                self.assertNotEqual(proc.returncode, 0)
                self.assertIn("AS256", proc.stderr)

        proc, _ = self._asm_obj(
            ["bits 64", "section .text", "extern sym",
             "dd sym wrt ..gotpc"], "elf64", *self.TATUM)
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("PA006", proc.stderr)

    # ---- 指令表 ----

    def test_vex_omitted_operand(self):
        """`insns.dat` 里 `xmmreg*` 那位可省：`vpalignr xmm0, xmm1, 4`。"""
        self.assert_hex(["bits 32", "vpalignr xmm0, xmm1, 4"], "c4e3790fc104")

    # ---- TC-274：x87 固定形式、SSE 非临时存与 VEX 化的旧 SSE ----

    def test_x87_fixed_no_operand_gaps(self):
        """`fptan/ftst/fxam/fxtract` 是 D9 组的固定字节形式。"""
        self.assert_hex(
            ["bits 64", "fptan", "ftst", "fxam", "fxtract"],
            "d9f2d9e4d9e5d9f4")

    def test_movntps_movntpd(self):
        """SSE 非临时存储：`movntps` = 0F 2B，`movntpd` 另加 66。"""
        self.assert_hex(["bits 32", "movntps [eax], xmm0"], "0f2b00")
        self.assert_hex(["bits 32", "movntpd [eax], xmm0"], "660f2b00")

    def test_vex_blend_dp(self):
        """VEX 化的 blendps/pd 与 dpps/dppd（0F3A 0C/0D/40/41）。"""
        self.assert_hex(["bits 64", "vblendps xmm0, xmm1, xmm2, 3"],
                        "c4e3710cc203")
        self.assert_hex(["bits 64", "vblendps ymm0, ymm1, ymm2, 3"],
                        "c4e3750cc203")
        self.assert_hex(["bits 64", "vblendpd xmm0, xmm1, xmm2, 3"],
                        "c4e3710dc203")
        self.assert_hex(["bits 64", "vdpps xmm0, xmm1, xmm2, 3"],
                        "c4e37140c203")
        self.assert_hex(["bits 64", "vdppd xmm0, xmm1, xmm2, 3"],
                        "c4e37141c203")

    def test_vex_extract_insert(self):
        """vextractps/vinsertps 与 vpextr*/vpinsr* 的寄存器与内存形式。"""
        self.assert_hex(["bits 64", "vextractps eax, xmm0, 1"],
                        "c4e37917c001")
        self.assert_hex(["bits 64", "vextractps dword [rax], xmm0, 1"],
                        "c4e379170001")
        self.assert_hex(["bits 64", "vinsertps xmm0, xmm1, xmm2, 1"],
                        "c4e37121c201")
        self.assert_hex(["bits 64", "vinsertps xmm0, xmm1, dword [rax], 1"],
                        "c4e371210001")
        self.assert_hex(["bits 64", "vpextrb eax, xmm0, 1"],
                        "c4e37914c001")
        self.assert_hex(["bits 64", "vpextrb byte [rax], xmm0, 1"],
                        "c4e379140001")
        self.assert_hex(["bits 64", "vpextrw eax, xmm0, 1"],
                        "c5f9c5c001")
        self.assert_hex(["bits 64", "vpextrw word [rax], xmm0, 1"],
                        "c4e379150001")
        self.assert_hex(["bits 64", "vpextrd eax, xmm0, 1"],
                        "c4e37916c001")
        self.assert_hex(["bits 64", "vpextrq rax, xmm0, 1"],
                        "c4e3f916c001")
        self.assert_hex(["bits 64", "vpinsrb xmm0, xmm1, eax, 1"],
                        "c4e37120c001")
        self.assert_hex(["bits 64", "vpinsrw xmm0, xmm1, eax, 1"],
                        "c5f1c4c001")
        self.assert_hex(["bits 64", "vpinsrd xmm0, xmm1, eax, 1"],
                        "c4e37122c001")
        self.assert_hex(["bits 64", "vpinsrq xmm0, xmm1, rax, 1"],
                        "c4e3f122c001")

    def test_vex_pmovmskb_phminposuw(self):
        """vpmovmskb 的 128/256 位与 vphminposuw 的 VEX 形式。"""
        self.assert_hex(["bits 64", "vpmovmskb eax, xmm0"], "c5f9d7c0")
        self.assert_hex(["bits 64", "vpmovmskb eax, ymm0"], "c5fdd7c0")
        self.assert_hex(["bits 64", "vphminposuw xmm0, xmm1"],
                        "c4e27941c1")

    # ---- TC-275：AVX-512 通用族 ----

    def test_avx512_vpcmp_imm_and_aliases(self):
        """`vpcmp*` 的 imm8 形式与 `vpcmp<谓词><类型>` 别名。"""
        self.assert_hex(["bits 64", "vpcmpb k1, xmm0, xmm1, 1"],
                        "62f37d083fc901")
        self.assert_hex(["bits 64", "vpcmpd k1, xmm0, [rax]{1to4}, 2"],
                        "62f37d181f0802")
        self.assert_hex(["bits 64", "vpcmpequb k1, xmm0, xmm1"],
                        "62f37d083ec900")
        self.assert_hex(["bits 64", "vpcmpngtq k1, xmm0, xmm1"],
                        "62f3fd081fc902")

    def test_avx512_vptest_perm_blend_minmax(self):
        """测试/置换/混合/最值族的寄存器、内存与广播形式。"""
        self.assert_hex(["bits 64", "vptestnmd k1, xmm0, [rax]{1to4}"],
                        "62f27e182708")
        self.assert_hex(["bits 64", "vpermb xmm0, xmm1, xmm2"],
                        "62f275088dc2")
        self.assert_hex(["bits 64", "vpermt2w xmm0, xmm1, xmm2"],
                        "62f2f5087dc2")
        self.assert_hex(["bits 64", "vblendmps xmm0{k1}, xmm1, xmm2"],
                        "62f2750965c2")
        self.assert_hex(["bits 64", "vpblendmb xmm0{k1}, xmm1, xmm2"],
                        "62f2750966c2")
        self.assert_hex(["bits 64", "vpabsq xmm0, xmm1"],
                        "62f2fd081fc1")
        self.assert_hex(["bits 64", "vpmaxuq zmm0, zmm1, [rax]{1to8}"],
                        "62f2f5583f00")

    def test_avx512_shuff_broadcast(self):
        """置换与广播：256/512 分档、128 位内存与 VEX 旧形式。"""
        self.assert_hex(["bits 64", "vshuff32x4 ymm0, ymm1, ymm2, 1"],
                        "62f3752823c201")
        self.assert_hex(["bits 64", "vshuff64x2 zmm0, zmm1, zmm2, 1"],
                        "62f3f54823c201")
        self.assert_hex(["bits 64", "vbroadcastf32x4 ymm0, [rax]"],
                        "62f27d281a00")
        self.assert_hex(["bits 64", "vbroadcasti32x2 xmm0, xmm1"],
                        "62f27d0859c1")
        self.assert_hex(["bits 64", "vbroadcastf128 ymm0, [rax]"],
                        "c4e27d1a00")
        self.assert_hex(["bits 64", "vpbroadcastmb2q xmm0, k1"],
                        "62f2fe082ac1")

    def test_avx512_misc_convert(self):
        """位测试、无符号转换与与非。"""
        self.assert_hex(["bits 64", "vpshufbitqmb k1, xmm0, xmm1"],
                        "62f27d088fc9")
        self.assert_hex(["bits 64", "vcvtudq2ps xmm0, [rax]{1to4}"],
                        "62f17f187a00")
        self.assert_hex(["bits 64", "vcvtusi2sd xmm0, xmm1, eax"],
                        "62f177087bc0")
        self.assert_hex(["bits 64", "vcvtusi2sd xmm0, xmm1, rax"],
                        "62f1f7087bc0")
        self.assert_hex(["bits 64", "vcvtusi2ss xmm0, xmm1, dword [rax]"],
                        "62f176087b00")
        self.assert_hex(["bits 64", "vpandnd xmm0, xmm1, [rax]{1to4}"],
                        "62f17518df00")

    def test_vex_sse42_string_compare(self):
        """普查归入 `vpcmp*` 的 VEX 化 SSE4.2 字符串比较。"""
        self.assert_hex(["bits 64", "vpcmpestri xmm0, xmm1, 1"],
                        "c4e37961c101")
        self.assert_hex(["bits 32", "vpcmpistrm xmm0, [eax], 2"],
                        "c4e379620002")

    # ---- TC-276 / ADR-0201：FP16 复数/4FMAPS/4VNNIW/AMX 转置与 jmpabs ----

    def test_fp16_complex_and_scale(self):
        """FP16 复数加法与指数缩放；字节取自 NASM 3.02 实测。"""
        self.assert_hex(["bits 64", "vfmaddcph xmm0, xmm1, xmm2"],
                        "62f6760856c2")
        self.assert_hex(["bits 64", "vfmaddcph zmm0{k1}, zmm1, zmm2"],
                        "62f6764956c2")
        self.assert_hex(["bits 64", "vfmaddcsh xmm0, xmm1, xmm2"],
                        "62f6760857c2")
        self.assert_hex(["bits 64", "vfcmaddcph xmm0, xmm1, xmm2"],
                        "62f6770856c2")
        self.assert_hex(["bits 64", "vfcmaddcph zmm0, zmm1, zmm2, {rn-sae}"],
                        "62f6771856c2")
        self.assert_hex(["bits 64", "vfcmaddcsh xmm0, xmm1, xmm2"],
                        "62f6770857c2")
        self.assert_hex(["bits 64", "vendscaleph xmm0, xmm1, 1"],
                        "62f37c0808c101")
        self.assert_hex(["bits 64", "vendscaleph zmm0{k1}, zmm1, 3"],
                        "62f37c4908c103")
        self.assert_hex(["bits 64", "vendscalesh xmm0, xmm1, xmm2, 1"],
                        "62f374080ac201")

    def test_4fmaps_4vnniw(self):
        """4FMAPS/4VNNIW：内存恒 m128，disp8 元组为 T16。"""
        self.assert_hex(["bits 64", "v4fmaddps zmm0{k1}, zmm1, [rax]"],
                        "62f277499a00")
        self.assert_hex(["bits 64", "v4fmaddps zmm4{k1}, zmm8, [rax+0x40]"],
                        "62f23f499a6004")
        self.assert_hex(["bits 64", "v4fmaddss xmm0, xmm1, [rax]"],
                        "62f277089b00")
        self.assert_hex(["bits 64", "v4fnmaddps zmm0{k1}, zmm1, [rax]"],
                        "62f27749aa00")
        self.assert_hex(["bits 64", "v4fnmaddss xmm0, xmm1, [rax]"],
                        "62f27708ab00")
        self.assert_hex(["bits 64", "vp4dpwssd zmm0{k1}, zmm1, [rax]"],
                        "62f277495200")
        self.assert_hex(["bits 64", "vp4dpwssds zmm0{k1}, zmm1, [rax]"],
                        "62f277495300")

    def test_amx_transpose_complex_rest(self):
        """AMX 转置/复数的剩余 10 条；RS 形式强制 SIB。"""
        self.assert_hex(["bits 64", "t2rpntlvwz0rs tmm0, [rax]"],
                        "c4e578f80420")
        self.assert_hex(["bits 64", "t2rpntlvwz0rst1 tmm0, [rax]"],
                        "c4e578f90420")
        self.assert_hex(["bits 64", "t2rpntlvwz1rs tmm0, [rax]"],
                        "c4e579f80420")
        self.assert_hex(["bits 64", "t2rpntlvwz1rst1 tmm0, [rax]"],
                        "c4e579f90420")
        self.assert_hex(["bits 64", "tconjtfp16 tmm0, tmm1"],
                        "c4e2796bc1")
        self.assert_hex(["bits 64", "tconjtcmmimfp16ps tmm0, tmm1, tmm2"],
                        "c4e2686bc1")
        self.assert_hex(["bits 64", "ttcmmimfp16ps tmm0, tmm1, tmm2"],
                        "c4e26b6bc1")
        self.assert_hex(["bits 64", "ttcmmrlfp16ps tmm0, tmm1, tmm2"],
                        "c4e26a6bc1")
        self.assert_hex(["bits 64", "ttdpfp16ps tmm0, tmm1, tmm2"],
                        "c4e26b6cc1")
        self.assert_hex(["bits 64", "ttmmultf32ps tmm0, tmm1, tmm2"],
                        "c4e26848c1")

    def test_jmpabs_rex2_imm(self):
        """APX JMPABS：REX2 payload 0 + 操作码 A1 + imm64，仅长模式。"""
        self.assert_hex(["bits 64", "jmpabs 0x123456789"],
                        "d500a18967452301000000")
        self.assert_hex(["bits 64", "jmpabs 1"],
                        "d500a10100000000000000")
        self.assert_fail(["bits 32", "jmpabs 1"], "AS234")
        self.assert_fail(
            ["bits 64", "cpu avx512f", "v4fmaddps zmm0, zmm1, [rax]"],
            "AS083")

    # ---- TC-277 / ADR-0202：系统/虚拟化支持族与非目标族 ----

    def test_system_virtualization(self):
        """支持族的 0F 01 组与 invpcid；字节取自 NASM 3.02 实测。"""
        self.assert_hex(["bits 64", "serialize"], "0f01e8")
        self.assert_hex(["bits 64", "invpcid rax, [rbx]"], "660f388203")
        self.assert_hex(["bits 32", "invpcid eax, [ebx]"], "660f388203")
        self.assert_hex(["bits 64", "wbnoinvd"], "f30f09")
        self.assert_hex(["bits 64", "vmrun"], "0f01d8")
        self.assert_hex(["bits 64", "vmmcall"], "0f01d9")
        self.assert_hex(["bits 64", "vmload"], "0f01da")
        self.assert_hex(["bits 64", "vmsave"], "0f01db")
        self.assert_hex(["bits 64", "stgi"], "0f01dc")
        self.assert_hex(["bits 64", "clgi"], "0f01dd")
        self.assert_hex(["bits 64", "skinit"], "0f01de")
        self.assert_hex(["bits 64", "invlpga"], "0f01df")
        self.assert_hex(["bits 32", "invlpga"], "0f01df")
        self.assert_hex(["bits 64", "vmgexit"], "f20f01c1")
        self.assert_hex(["bits 64", "encls"], "0f01cf")
        self.assert_hex(["bits 64", "enclu"], "0f01d7")
        self.assert_hex(["bits 64", "enclv"], "0f01c0")
        self.assert_hex(["bits 64", "rmpadjust"], "f30f01fe")
        self.assert_hex(["bits 64", "pvalidate"], "f20f01ff")
        self.assert_hex(["bits 64", "clzero"], "0f01fc")
        self.assert_hex(["bits 64", "rdpru"], "0f01fd")
        self.assert_hex(["bits 64", "mwaitx"], "0f01fb")
        self.assert_hex(["bits 64", "monitorx"], "0f01fa")
        # 门控：svm 与 vmx 是不同 CPUID 位；新键需显式启用。
        self.assert_fail(["bits 64", "cpu vmx", "vmrun"], "AS083")
        self.assert_fail(["bits 64", "cpu x86-64", "serialize"], "AS083")

    def test_system_vendor_non_goals(self):
        """非目标族（ADR-0202）必须继续报 AS121，不得静默吞掉。"""
        for line in ("bndcl bnd0, [rbx]", "xbegin 1", "paddsiw mm0, mm1",
                     "xcryptecb", "loadall", "lwpins eax, [rbx], 1",
                     "erets", "getsec"):
            self.assert_fail(["bits 64", line], "AS121")

    # ---- TC-278：FMA 置换别名与杂项别名 ----
    #
    # 123/312/321 是纯改名（NASM 实测：123→213、312→132、321→231），
    # 操作数顺序不变；下面期望字节均取自 `nasm -f bin` 同源实测。

    def test_fma_permutation_aliases(self):
        """FMA 置换别名与对应基础形式逐字节相同。"""
        self.assert_hex(["bits 64", "vfmadd312ps xmm0, xmm1, xmm2"],
                        "c4e27198c2")
        self.assert_hex(["bits 64", "vfmadd123ps xmm0, xmm1, xmm2"],
                        "c4e271a8c2")
        self.assert_hex(["bits 64", "vfmadd321ps xmm0, xmm1, xmm2"],
                        "c4e271b8c2")
        self.assert_hex(["bits 64", "vfmsub312pd xmm0, xmm1, xmm2"],
                        "c4e2f19ac2")
        self.assert_hex(["bits 64", "vfnmadd123ss xmm0, xmm1, xmm2"],
                        "c4e271adc2")
        self.assert_hex(["bits 64", "vfnmsub321sd xmm0, xmm1, xmm2"],
                        "c4e2f1bfc2")
        self.assert_hex(["bits 64", "vfmaddsub312ps xmm0, xmm1, xmm2"],
                        "c4e27196c2")
        self.assert_hex(["bits 64", "vfmsubadd123pd xmm0, xmm1, xmm2"],
                        "c4e2f1a7c2")
        self.assert_hex(["bits 64", "vfmadd123ps ymm0, ymm1, [rax]"],
                        "c4e275a800")

    def test_fma_permutation_alias_matches_base(self):
        """同一操作数序列下，别名产物与基础助记符产物完全一致。"""
        for alias, base in (
            ("vfmadd312ps", "vfmadd132ps"),
            ("vfmadd123ps", "vfmadd213ps"),
            ("vfmadd321ps", "vfmadd231ps"),
            ("vfmaddsub312ps", "vfmaddsub132ps"),
            ("vfmsubadd321pd", "vfmsubadd231pd"),
        ):
            with self.subTest(alias=alias):
                pa, da = self._asm(
                    ["bits 64", "%s xmm0, xmm1, xmm2" % alias])
                pb, db = self._asm(
                    ["bits 64", "%s xmm0, xmm1, xmm2" % base])
                self.assertEqual(pa.returncode, 0, pa.stderr)
                self.assertEqual(pb.returncode, 0, pb.stderr)
                self.assertEqual(da, db)

    def test_misc_aliases_and_ud_encodings(self):
        """brkpt/int01/int03/nop2/ud2a/ud2b 与独立编码 ud0/ud1。"""
        self.assert_hex(["bits 64", "brkpt"], "cc")
        self.assert_hex(["bits 64", "int01"], "f1")
        self.assert_hex(["bits 64", "int03"], "cc")
        self.assert_hex(["bits 64", "nop2"], "6690")
        self.assert_hex(["bits 64", "ud0"], "0fff")
        self.assert_hex(["bits 64", "ud1"], "0fb9")
        self.assert_hex(["bits 64", "ud2a"], "0f0b")
        self.assert_hex(["bits 64", "ud2b"], "0fb9")
        # NASM 的 reg,rm 形式（16/32/64 与内存）。
        self.assert_hex(["bits 64", "ud0 eax, ebx"], "0fffc3")
        self.assert_hex(["bits 64", "ud0 rax, rbx"], "480fffc3")
        self.assert_hex(["bits 64", "ud0 ax, bx"], "660fffc3")
        self.assert_hex(["bits 64", "ud0 eax, [ebx]"], "670fff03")
        self.assert_hex(["bits 64", "ud1 eax, ebx"], "0fb9c3")
        self.assert_hex(["bits 64", "ud2a eax, ebx"], "0f0bc3")
        self.assert_hex(["bits 64", "ud2b eax, ebx"], "0fb9c3")
        self.assert_hex(["bits 64", "ud2 rax, rbx"], "480f0bc3")

    def test_avx_legacy_name_aliases(self):
        """vldqqu→vlddqu、vmovqqa→vmovdqa、vmovqqu→vmovdqu、
        vmovntqq→vmovntdq（NASM 的 256 位旧名）。"""
        self.assert_hex(["bits 64", "vldqqu ymm0, [eax]"],
                        "67c5fff000")
        self.assert_hex(["bits 64", "vmovqqa ymm0, ymm1"], "c5fd6fc1")
        self.assert_hex(["bits 64", "vmovqqa [eax], ymm1"],
                        "67c5fd7f08")
        self.assert_hex(["bits 64", "vmovqqu ymm0, ymm1"], "c5fe6fc1")
        self.assert_hex(["bits 64", "vmovntqq [eax], ymm0"],
                        "67c5fde700")
        # NASM 的旧名只收 256 位：128 位与显式 16 字节内存都必须拒绝。
        self.assert_fail(["bits 64", "vldqqu xmm0, [eax]"], "AS105")
        self.assert_fail(["bits 64", "vldqqu ymm0, dword [eax]"], "AS120")
        self.assert_fail(["bits 64", "vmovqqa xmm0, xmm1"], "AS105")
        self.assert_fail(["bits 64", "vmovqqa [eax], xmm1"], "AS105")
        self.assert_fail(["bits 64", "vmovqqu xmm0, xmm1"], "AS105")
        self.assert_fail(["bits 64", "vmovntqq [eax], xmm0"], "AS105")

    def test_fma_alias_does_not_steal_label_namespace(self):
        """`vfmadd123ps:` 仍是标签，别名只作用于语句头。"""
        self.assert_hex(["bits 64", "vfmadd123ps:", "    nop"], "90")

    def test_fma4_nondigit_mnemonics(self):
        """AMD FMA4 无数字名：四/三操作数与两种内存位置（ADR-0197）。"""
        self.assert_hex(["bits 64", "vfmaddps xmm0, xmm1, xmm2, xmm3"],
                        "c4e37168c230")
        self.assert_hex(["bits 64", "vfmaddps ymm0, ymm1, ymm2, ymm3"],
                        "c4e37568c230")
        self.assert_hex(["bits 64", "vfmaddps xmm0, xmm1, [eax], xmm3"],
                        "67c4e371680030")
        self.assert_hex(["bits 64", "vfmaddps xmm0, xmm1, xmm2, [eax]"],
                        "67c4e3f1680020")
        self.assert_hex(["bits 64", "vfmaddps xmm0, xmm1, xmm2"],
                        "c4e37968c120")
        self.assert_hex(["bits 64", "vfmaddps xmm0, [eax], xmm2"],
                        "67c4e379680020")
        self.assert_hex(["bits 64", "vfmaddps xmm0, xmm1, [eax]"],
                        "67c4e3f9680010")
        self.assert_hex(["bits 64", "vfmaddss xmm0, xmm1, xmm2, xmm3"],
                        "c4e3716ac230")
        self.assert_hex(["bits 64", "vfmaddsd xmm0, xmm1, qword [eax], xmm3"],
                        "67c4e3716b0030")
        self.assert_hex(["bits 64", "vfmaddsubps ymm0, ymm1, ymm2, ymm3"],
                        "c4e3755cc230")
        self.assert_hex(["bits 64", "cpu bulldozer",
                         "vfmaddps xmm0, xmm1, xmm2, xmm3"],
                        "c4e37168c230")
        self.assert_fail(["bits 64", "cpu haswell",
                          "vfmaddps xmm0, xmm1, xmm2, xmm3"], "AS083")
        self.assert_fail(["bits 64", "cpu zen",
                          "vfmaddps xmm0, xmm1, xmm2, xmm3"], "AS083")

    def test_tc282_blend_3dnow_x87_bmm(self):
        """普查残余：VEX blend/is4、3DNow、ffreep/salc 与 AVX512BMM（TC-282）。"""
        # VEX blend：128/256 与内存源。
        self.assert_hex(["bits 64", "vpblendd xmm0, xmm1, xmm2, 3"],
                        "c4e37102c203")
        self.assert_hex(["bits 64", "vpblendd ymm0, ymm1, ymm2, 3"],
                        "c4e37502c203")
        self.assert_hex(["bits 64", "vpblendd xmm0, xmm1, [eax], 3"],
                        "67c4e371020003")
        self.assert_hex(["bits 64", "vblendvps ymm0, ymm1, ymm2, ymm3"],
                        "c4e3754ac230")
        self.assert_hex(["bits 64", "vblendvpd xmm0, xmm1, xmm2, xmm3"],
                        "c4e3714bc230")
        self.assert_hex(["bits 64", "vpblendvb ymm0, ymm1, ymm2, ymm3"],
                        "c4e3754cc230")
        self.assert_hex(["bits 64", "vpblendw ymm0, ymm1, ymm2, 3"],
                        "c4e3750ec203")
        # 3DNow：MMX 寄存器与内存源。
        self.assert_hex(["bits 64", "pfrcpv mm0, mm1"], "0f0fc186")
        self.assert_hex(["bits 64", "pfrsqrtv mm0, qword [eax]"],
                        "670f0f0087")
        # x87 ffreep：裸写法（DF C1）与显式 st。
        self.assert_hex(["bits 64", "ffreep"], "dfc1")
        self.assert_hex(["bits 64", "ffreep st0"], "dfc0")
        self.assert_hex(["bits 64", "ffreep st1"], "dfc1")
        # SALC 只在非 64 位模式。
        self.assert_hex(["bits 32", "salc"], "d6")
        self.assert_hex(["bits 16", "salc"], "d6")
        # AVX512BMM：256/512、W 位与内存源。
        self.assert_hex(["bits 64", "vbmacor16x16x16 ymm0, ymm1, ymm2"],
                        "62f6742880c2")
        self.assert_hex(["bits 64", "vbmacxor16x16x16 zmm0, zmm1, zmm2"],
                        "62f6f44880c2")
        self.assert_hex(["bits 64", "vbmacor16x16x16 ymm0, ymm1, [eax]"],
                        "6762f674288000")
        # 门控与 NASM 不存在的 128 位形式。
        self.assert_fail(["bits 64", "salc"], "AS202")
        self.assert_fail(["bits 64", "vbmacor16x16x16 xmm0, xmm1, xmm2"],
                         "AS108")
        self.assert_fail(["bits 64", "cpu sandybridge",
                          "vpblendvb ymm0, ymm1, ymm2, ymm3"], "AS083")
        self.assert_fail(["bits 64", "cpu sandybridge",
                          "vpblendd ymm0, ymm1, ymm2, 3"], "AS083")
        self.assert_hex(["bits 64", "cpu sandybridge",
                         "vblendvps ymm0, ymm1, ymm2, ymm3"],
                        "c4e3754ac230")

    def test_tc284_mmx_forms(self):
        """SSSE3/SSE2 指令的 MMX 形式与能力门控（TC-284）。"""
        self.assert_hex(["bits 64", "pshufb mm0, mm1"], "0f3800c1")
        self.assert_hex(["bits 64", "pshufb mm0, qword [rax]"], "0f380000")
        self.assert_hex(["bits 64", "paddq mm0, mm1"], "0fd4c1")
        self.assert_hex(["bits 64", "psubq mm2, mm3"], "0ffbd3")
        self.assert_hex(["bits 64", "palignr mm0, mm1, 4"], "0f3a0fc104")
        self.assert_hex(["bits 64", "pabsb mm0, qword [rax]"], "0f381c00")
        self.assert_hex(["bits 64", "pmaddubsw mm0, mm1"], "0f3804c1")
        self.assert_hex(["bits 64", "phaddw mm0, mm1"], "0f3801c1")
        # MMX 形式按「引入该形式的扩展」门控，而不是只挂 mmx。
        self.assert_fail(["bits 32", "cpu pentium4", "pshufb mm0, mm1"],
                         "AS083")
        self.assert_fail(["bits 32", "cpu pentium3", "paddq mm0, mm1"],
                         "AS083")
        self.assert_hex(["bits 32", "cpu pentium4", "paddq mm0, mm1"],
                        "0fd4c1")

    def test_tc285_x87_explicit_operands(self):
        """x87 显式 st 操作数与 XOP 省略源形式（TC-285）。"""
        self.assert_hex(["bits 64", "fcmovb st1"], "dac1")
        self.assert_hex(["bits 64", "fcmovbe st2"], "dad2")
        self.assert_hex(["bits 64", "fcmove st3"], "dacb")
        self.assert_hex(["bits 64", "fcmovne st4"], "dbcc")
        self.assert_hex(["bits 64", "fcmovnb st5"], "dbc5")
        self.assert_hex(["bits 64", "fcmovnbe st6"], "dbd6")
        self.assert_hex(["bits 64", "fcmovnu st7"], "dbdf")
        self.assert_hex(["bits 64", "fcmovu st1"], "dad9")
        self.assert_hex(["bits 64", "fcom st0, st1"], "d8d1")
        self.assert_hex(["bits 64", "fcomp st0, st2"], "d8da")
        self.assert_hex(["bits 64", "fucom st0, st3"], "dde3")
        self.assert_hex(["bits 64", "fucomp st0, st4"], "ddec")
        self.assert_hex(["bits 64", "fxch st0, st1"], "d9c9")
        self.assert_hex(["bits 64", "fxch st1, st0"], "d9c9")
        self.assert_hex(["bits 64", "fxch st7, st0"], "d9cf")
        # XOP 省略源：源与目的同号。
        self.assert_hex(["bits 64", "vfrczps xmm0"], "8fe97880c0")
        self.assert_hex(["bits 64", "vfrczps ymm1"], "8fe97c80c9")
        self.assert_hex(["bits 64", "vfrczpd xmm2"], "8fe97881d2")
        self.assert_hex(["bits 64", "vfrczpd ymm3"], "8fe97c81db")
        self.assert_hex(["bits 64", "vfrczss xmm4"], "8fe97882e4")
        self.assert_hex(["bits 64", "vfrczsd xmm5"], "8fe97883ed")
        self.assert_fail(["bits 64", "fcom st1, st2"], "AS098")
        self.assert_fail(["bits 64", "fxch st1, st2"], "AS098")
        self.assert_fail(["bits 64", "vfrczps zmm0"], "AS118")

    def test_tc286_avx2_vex_forms(self):
        """vpsllvq/vpsrlvq 的 VEX 行与 vpmovsx*/zx* 源内存宽度（TC-286）。"""
        self.assert_hex(["bits 64", "vpsllvq ymm0, ymm1, ymm2"],
                        "c4e2f547c2")
        self.assert_hex(["bits 64", "vpsrlvq ymm0, ymm1, ymm2"],
                        "c4e2f545c2")
        self.assert_hex(["bits 64", "vpsllvq xmm0, xmm1, xmm2"],
                        "c4e2f147c2")
        # 省略中位源：与 NASM 一样取目的寄存器。
        self.assert_hex(["bits 64", "vpsllvq ymm0, [rax]"],
                        "c4e2fd4700")
        self.assert_hex(["bits 64", "vpmovsxbd ymm0, qword [rax]"],
                        "c4e27d2100")
        self.assert_hex(["bits 64", "vpmovsxbq ymm0, dword [rax]"],
                        "c4e27d2200")
        self.assert_hex(["bits 64", "vpmovsxwq ymm0, qword [rax]"],
                        "c4e27d2400")
        self.assert_hex(["bits 64", "vpmovzxbd ymm0, qword [rax]"],
                        "c4e27d3100")
        self.assert_hex(["bits 64", "vpmovzxbq ymm0, dword [rax]"],
                        "c4e27d3200")
        self.assert_hex(["bits 64", "vpmovzxwq ymm0, qword [rax]"],
                        "c4e27d3400")
        # zmm 仍走 EVEX。
        self.assert_hex(["bits 64", "vpsllvq zmm0, zmm1, zmm2"],
                        "62f2f54847c2")
        self.assert_fail(["bits 64", "vpmovsxbq ymm0, qword [rax]"],
                         "AS235")

    def test_tc287_avx512_residual_forms(self):
        """AVX-512 残余：变量移位、SM4 zmm、vcmpph 省略源与宽度前缀（TC-287）。"""
        self.assert_hex(["bits 64", "vpslld zmm0, zmm1, xmm2"],
                        "62f17548f2c2")
        self.assert_hex(["bits 64", "vpsrld zmm0, zmm1, xmm2"],
                        "62f17548d2c2")
        self.assert_hex(["bits 64", "vpsrad zmm0, zmm1, xmm2"],
                        "62f17548e2c2")
        self.assert_hex(["bits 64", "vpslld ymm0, ymm1, xmm2"],
                        "c5f5f2c2")
        self.assert_hex(["bits 64", "vsm4key4 zmm0, zmm1, zmm2"],
                        "62f27648dac2")
        self.assert_hex(["bits 64", "vsm4rnds4 zmm0, zmm1, zmm2"],
                        "62f27748dac2")
        self.assert_hex(["bits 64", "vsm4key4 ymm0, ymm1, ymm2"],
                        "c4e276dac2")
        # NASM 的省略中位源：vvvv 取目的寄存器号（k1 → xmm1）。
        self.assert_hex(["bits 64", "vcmpph k1, [rax], 1"],
                        "62f37408c20801")
        self.assert_hex(["bits 64", "vcmpph k0, xmm2, 1"],
                        "62f37c08c2c201")
        self.assert_hex(["bits 64", "vcmpph k3, zmm4, 1"],
                        "62f36448c2dc01")
        self.assert_hex(["bits 64", "vldmxcsr dword [rax]"],
                        "c5f8ae10")
        self.assert_hex(["bits 64", "vstmxcsr dword [rax]"],
                        "c5f8ae18")
        self.assert_hex(["bits 64", "vldmxcsr [rax]"], "c5f8ae10")
        self.assert_fail(["bits 64", "vldmxcsr qword [rax]"], "AS235")

    def test_tc288_remaining_rejects(self):
        """审计剩余 reject 的真实缺口（TC-288）。"""
        self.assert_hex(["bits 64", "vphaddbw xmm0"], "8fe978c1c0")
        self.assert_hex(["bits 64", "vphsubdq xmm14"], "8f4978e3f6")
        self.assert_hex(["bits 64", "vdpps ymm0, ymm1, ymm2, 3"],
                        "c4e37540c203")
        self.assert_hex(["bits 64", "vmovntdqa ymm0, [rax]"],
                        "c4e27d2a00")
        self.assert_hex(["bits 64", "vmovntdqa zmm0, [rax]"],
                        "62f27d482a00")
        self.assert_hex(["bits 64", "vinsertf32x4 ymm0, ymm1, xmm2, 3"],
                        "62f3752818c203")
        self.assert_hex(["bits 64", "vextracti32x4 [rax], ymm1, 3"],
                        "62f37d28390803")
        self.assert_hex(["bits 64", "vmovss xmm1, dword [rax]"],
                        "c5fa1008")
        self.assert_hex(["bits 64", "vmovsd xmm1, qword [rax]"],
                        "c5fb1008")
        self.assert_hex(["bits 64", "vmovsh xmm1, word [rax]"],
                        "62f57e081008")
        self.assert_hex(["bits 64", "vmovss xmm1, xmm2"], "c5f210ca")
        self.assert_hex(["bits 64", "vcmpsh k1, [rax], 1"],
                        "62f37608c20801")
        self.assert_hex(["bits 64", "vrcpsh xmm0, xmm1, xmm2"],
                        "62f675084dc2")
        self.assert_hex(["bits 64", "vrsqrtsh xmm0, xmm1, [rax]"],
                        "62f675084f00")
        self.assert_hex(["bits 64", "pextrw word [rax], xmm0, 1"],
                        "660f3a150001")
        # 32 位系统形式：N64 行只在非 64 位生效。
        self.assert_hex(["bits 32", "invept eax, [eax]"], "660f388000")
        self.assert_hex(["bits 32", "invvpid eax, [eax]"], "660f388100")
        self.assert_hex(["bits 32", "vmread dword [eax], eax"], "0f7800")
        self.assert_hex(["bits 32", "vmwrite eax, dword [eax]"], "0f7900")
        self.assert_fail(["bits 64", "invept eax, [rax]"], "AS202")
        self.assert_fail(["bits 64", "vmovss xmm1, qword [rax]"], "AS235")
        self.assert_fail(["bits 64", "vphaddbw ymm0"], "AS108")

    def test_tc290_form_audit_seven(self):
        """ADR-0204 的 7 条真实缺口：APX ND 别名与 VEX MAP7 MSR imm32。"""
        # APX ND 别名：与 push2/push2p/pop2/pop2p 逐字节相同。
        self.assert_hex(["bits 64", "push rax, rbx"], "62f47c18fff3")
        self.assert_hex(["bits 64", "pushp rax, rbx"], "62f4fc18fff3")
        self.assert_hex(["bits 64", "pop rax, rbx"], "62f47c188fc3")
        self.assert_hex(["bits 64", "popp rax, rbx"], "62f4fc188fc3")
        # VEX MAP7 的 imm32 形式（NASM 实测字节）。
        self.assert_hex(["bits 64", "rdmsr rax, 0x12345678"],
                        "c4e77bf6c078563412")
        self.assert_hex(["bits 64", "urdmsr rax, 0x12345678"],
                        "c4e77bf8c078563412")
        self.assert_hex(["bits 64", "uwrmsr 0x12345678, rax"],
                        "c4e77af8c078563412")
        # rdmsr 的 imm32 形式只在长模式可编码。
        self.assert_fail(["bits 32", "rdmsr rax, 0x12345678"], "AS234")
        # ILEAD 反汇编必须把立即数写在前面，重编得到同一字节。
        proc = subprocess.run(
            [BINARY, "--no-config", "--no-theme", "--disasm",
             "--disasm-bits", "64", "-"],
            input=bytes.fromhex("c4e77af8c078563412"),
            capture_output=True,
        )
        self.assertEqual(proc.returncode, 0, proc.stderr.decode("utf-8", "replace"))
        self.assertIn("uwrmsr 0x12345678, rax",
                      proc.stdout.decode("utf-8", "replace"))

    def test_tc291_explicit_implicit_operands(self):
        """ADR-0206：显式写出隐式操作数，与两操作数形式逐字节相同。"""
        # blendv 族：第三操作数 xmm0 只匹配不编码。
        self.assert_hex(["bits 64", "blendvpd xmm0, xmm1, xmm0"],
                        "660f3815c1")
        self.assert_hex(["bits 64", "blendvpd xmm0, [rax], xmm0"],
                        "660f381500")
        self.assert_hex(["bits 32", "blendvps xmm0, [eax], xmm0"],
                        "660f381400")
        self.assert_hex(["bits 64", "pblendvb xmm0, xmm1, xmm0"],
                        "660f3810c1")
        self.assert_hex(["bits 64", "sha256rnds2 xmm0, xmm1, xmm0"],
                        "0f38cbc1")
        self.assert_hex(["bits 32", "sha256rnds2 xmm0, [eax], xmm0"],
                        "0f38cb00")
        # mwait 族：固定 GPR 只匹配不编码；第一操作数仍进 ModRM.rm。
        self.assert_hex(["bits 64", "mwait eax, ecx"], "0f01c9")
        self.assert_hex(["bits 32", "mwaitx eax, ecx"], "0f01fb")
        self.assert_hex(["bits 64", "tpause eax, edx, eax"], "660faef0")
        self.assert_hex(["bits 64", "tpause ecx, edx, eax"], "660faef1")
        self.assert_hex(["bits 64", "umwait eax, edx, eax"], "f20faef0")
        # 固定寄存器写错必须拒收（不能静默按隐式值编码）。
        self.assert_fail(["bits 64", "blendvpd xmm0, xmm1, xmm1"], "AS105")
        self.assert_fail(["bits 64", "blendvps xmm0, xmm1, xmm2"], "AS105")
        self.assert_fail(["bits 64", "mwait eax, ebx"], "AS105")
        self.assert_fail(["bits 64", "tpause eax, ecx, eax"], "AS105")

    # ---- struc 一族（D8 / TC-109） ----
    #
    # NASM 把 struc/endstruc/istruc/at/iend 实现成 macros/standard.mac 里的
    # 标准宏（`nasm -e` 可展开），期望值全部取自 `nasm -f bin` 同源实测。

    STRUC_P = ["struc p", "    .a resd 1", "    .b resw 1", "    .c resb 1",
               "endstruc"]

    def test_struc_member_offsets(self):
        """成员是绝对偏移常量：p.a=0、p.b=4、p.c=6、p_size=7。"""
        self.assert_hex(self.STRUC_P + ["bits 32", "dd p.a, p.b, p.c, p_size"],
                        "00000000040000000600000007000000")

    def test_struc_rejected_in_tatum(self):
        """隔离：默认方言没有 struc，仍按未知指令拒绝（AS121）。"""
        self.assert_fail(self.STRUC_P + ["bits 32", "dd p.a"], "AS121",
                         self.TATUM)

    def test_istruc_at_iend(self):
        """`at .x, dd 1` 从结构起点补零，`iend` 补到 p_size。"""
        self.assert_hex(
            ["struc p", "    .x resd 1", "    .y resd 1", "endstruc",
             "bits 32", "p1: istruc p", "    at .x, dd 1", "iend",
             "db 0x7F"],
            "01000000000000007f")

    def test_struc_definition_in_data_restores_section(self):
        """endstruc 恢复的是**进入时具名的节**：在 .data 里定义 struc 后，
        后面的 `dd p_size` 仍落 .data（不是回 .text）。"""
        self.assert_hex(
            ["bits 32", "section .text", "db 0x11,0x12,0x13,0x14",
             "section .data", "db 0xAA"] + self.STRUC_P +
            ["dd p_size", "db 0x22"],
            # .text 四字节 + .data：aa + p_size(7) + 22
            "11121314aa0700000022")

    def test_struc_definition_emits_no_bytes(self):
        """struc 定义本身不产出任何字节（只有 istruc 之后的语句会）。"""
        self.assert_hex(self.STRUC_P + ["bits 32", "db 0x7F"], "7f")

    def test_struc_cannot_emit_bytes(self):
        """绝对偏移上下文里发字节是错（NASM: [ABSOLUTE] space），AS247。"""
        self.assert_fail(["struc s", "    .a resd 1", "    db 1", "endstruc"],
                         "AS247")

    def test_nested_struc_rejected(self):
        """嵌套 struc 拒收（AS246）：NASM 的 endstruc 恢复外层具名节，
        嵌套时外层 NAME_size 变成「节偏移 - 0」，属实现副产物。"""
        self.assert_fail(
            ["struc outer", "    .x resd 1", "    struc inner",
             "        .y resd 1", "    endstruc", "endstruc"],
            "AS246")

    def test_struc_takes_single_name(self):
        """`struc p 4` 在 NASM 3.02 里是标签 `p 4:`（宏只有一个参数）。"""
        self.assert_fail(["struc p 4", "    .x resd 1", "endstruc"], "AS244")

    def test_endstruc_without_struc(self):
        """没有配对的 struc（AS244）。"""
        self.assert_fail(["bits 32", "endstruc"], "AS244")

    def test_at_outside_istruc(self):
        """`at` 必须在 istruc 之内（AS245）。"""
        self.assert_fail(self.STRUC_P + ["bits 32", "    at p.a, dd 1"],
                         "AS245")

    def test_iend_without_istruc(self):
        """`iend` 必须在 istruc 之内（AS245）。"""
        self.assert_fail(self.STRUC_P + ["bits 32", "iend"], "AS245")

    def test_at_unknown_member(self):
        """成员名不在结构里（AS245）。"""
        self.assert_fail(
            self.STRUC_P + ["bits 32", "q: istruc p", "    at p.z, dd 1",
                            "iend"],
            "AS245")

    # ---- 未实现助记符（TC-273） ----
    #
    # NASM 认识、tatum 指令表没有的无操作数助记符不能当无冒号标签吞掉
    # （退出码 0 且 0 字节），要与带操作数的未实现指令一样报 AS121。

    def test_unimplemented_nooperand_mnemonic_is_error(self):
        """`erets`/`xtest`/`rsm` 报 AS121，不再静默输出 0 字节。"""
        for mnemonic in ("erets", "xtest", "rsm"):
            with self.subTest(mnemonic=mnemonic):
                self.assert_fail(["bits 64", mnemonic], "AS121")

    def test_unimplemented_nooperand_diagnostic_has_position(self):
        """诊断带源位置（文件:行:列），满足 INV-06。"""
        proc, _ = self._asm(["bits 64", "erets"])
        self.assertEqual(proc.returncode, 1, proc.stderr)
        self.assertIn("AS121", proc.stderr)
        self.assertIn("t.asm:2:1", proc.stderr)

    def test_reserved_word_with_colon_is_label(self):
        """`ffreep:` 仍是标签定义（带冒号不受保留表影响）。"""
        self.assert_hex(["bits 64", "ffreep:", "db 0x90"], "90")

    def test_ordinary_no_colon_label_still_ok(self):
        """普通无冒号标签不受影响。"""
        self.assert_hex(["bits 64", "foo", "db 0x90"], "90")

    def test_unimplemented_with_operands_still_error(self):
        """带操作数的未实现助记符仍走 AS121（回归）。"""
        self.assert_fail(["bits 64", "xabort 1"], "AS121")

    def test_unimplemented_mnemonic_rejected_in_tatum_too(self):
        """隔离：默认方言本来就把 `rsm` 当未知指令（AS121）。"""
        self.assert_fail(["bits 64", "rsm"], "AS121", self.TATUM)

    # ---- 开关本身 ----

    def test_invalid_syntax_value(self):
        """`--syntax` 非法值按用法错误拒绝（退出码 2）。"""
        assert BINARY is not None
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / "t.asm"
            src.write_text("bits 16\ndb 1\n", encoding="utf-8")
            proc = subprocess.run(
                [BINARY, "--no-config", "--syntax=masmx", "-E", str(src)],
                capture_output=True, text=True, encoding="utf-8",
                errors="replace")
        self.assertEqual(proc.returncode, 2, proc.stderr)
        self.assertIn("invalid syntax", proc.stderr)

    # ---- vpclmulqdq EVEX（TC-135）：期望字节取自 NASM 3.02 实测 ----

    EVEX_P = ["bits 64", "cpu sapphirerapids"]

    def test_vpclmulqdq_evex_zmm_reg(self):
        """512 位寄存器形式：NASM `62 f3 6d 48 44 cb 11`。"""
        self.assert_hex(self.EVEX_P + ["vpclmulqdq zmm1, zmm2, zmm3, 0x11"],
                        "62f36d4844cb11")

    def test_vpclmulqdq_evex_imm8_bounds(self):
        """imm8 全值域放行：0x00 / 0xff 两侧都编（NASM 不校验位语义）。"""
        self.assert_hex(self.EVEX_P + ["vpclmulqdq zmm1, zmm2, zmm3, 0"],
                        "62f36d4844cb00")
        self.assert_hex(self.EVEX_P + ["vpclmulqdq zmm1, zmm2, zmm3, 0xff"],
                        "62f36d4844cbff")

    def test_vpclmulqdq_evex_mem_disp8_scale(self):
        """内存源 disp8 按 TFV（×64）压缩：`[rax+64]` → disp8=01。"""
        self.assert_hex(
            self.EVEX_P + ["vpclmulqdq zmm1, zmm2, [rax], 0x11"],
            "62f36d48440811")
        self.assert_hex(
            self.EVEX_P + ["vpclmulqdq zmm1, zmm2, [rax+64], 0x11"],
            "62f36d4844480111")

    def test_vpclmulqdq_evex_rejects_mask(self):
        """`NM`：掩码与归零被拒（AS213），与 NASM 3.02 的拒绝口径一致。"""
        self.assert_fail(
            self.EVEX_P + ["vpclmulqdq zmm1{k1}{z}, zmm2, zmm3, 0x11"],
            "AS213")

    def test_vpclmulqdq_vex_unchanged(self):
        """回归：128/256 位 VEX 两档字节零变化。"""
        self.assert_hex(self.EVEX_P + ["vpclmulqdq xmm1, xmm2, xmm3, 0x11"],
                        "c4e36944cb11")
        self.assert_hex(self.EVEX_P + ["vpclmulqdq ymm1, ymm2, ymm3, 0x11"],
                        "c4e36d44cb11")

    def test_vpclmulqdq_evex_cpu_gate(self):
        """有 avx512f 但无 vpclmulqdq 键的型号拒收 512 位形式。

        `skylake-avx512` / `cascadelake` 早于 Ice Lake，没有该扩展；
        门控用 `ortho` 键，不能靠 avx512f 继承误放行。
        """
        self.assert_fail(["bits 64", "cpu skylake-avx512",
                          "vpclmulqdq zmm1, zmm2, zmm3, 0x11"],
                         "AS083")

    def test_vpclmulqdq_evex_shared_across_dialects(self):
        """指令表按方言共享（ADR-0074 D3）：`--syntax` 只切词法/伪指令，
        新指令形式在默认方言同样可用，且字节一致。"""
        self.assert_hex(self.EVEX_P + ["vpclmulqdq zmm1, zmm2, zmm3, 0x11"],
                        "62f36d4844cb11", args=self.TATUM)


class TestMasmSyntax(TatumTestCase):
    """`--syntax=masm` 独立方言（ADR-0217 / TC-306）。

    只覆盖首批「基础兼容批」：大小写不敏感、DUP(初值)、位宽切换、
    `--compat`/`--rom-*` 组合与 CL006 边界。逐字节期望值来自手工推导
    与本机实测，不用 MASM 二进制作为判据。
    """

    MASM = ("--syntax=masm",)

    @staticmethod
    def _asm(lines, *args):
        assert BINARY is not None, "BINARY 未初始化"
        source = "".join(line + "\n" for line in lines)
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / "t.asm"
            src.write_bytes((source).encode("utf-8"))
            out = Path(d) / "t.bin"
            proc = subprocess.run(
                [BINARY, "--no-config", "-f", "bin", "-o", str(out), *args,
                 str(src)],
                capture_output=True, text=True, encoding="utf-8",
                errors="replace")
            data = out.read_bytes() if out.exists() else None
        return proc, data

    def test_basic_and_case_insensitive(self):
        proc, data = self._asm(
            ["_T SEGMENT AT 0F000H", "here: JMP HERE", "MOV AX,BX",
             "_T ENDS", "END"], *self.MASM)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(data, bytes.fromhex("ebfe89d8"))

    def test_dup_initializer(self):
        proc, data = self._asm(["T DB 2 DUP(1,2)"], *self.MASM)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(data, bytes.fromhex("01020102"))

    def test_processor_directive_switches_bits(self):
        proc, data = self._asm([".386", "MOV EAX,1"], *self.MASM)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(data, bytes.fromhex("b801000000"))

    def test_masm_win64_iretq(self):
        """TC-378: --syntax=masm -f win64 supports iretq (48 CF) while iret stays CF."""
        assert BINARY is not None, "BINARY 未初始化"
        src_text = (
            ".code\n"
            "foo PROC\n"
            "    iret\n"
            "    iretq\n"
            "    ret\n"
            "foo ENDP\n"
            "END\n"
        )
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / "t.asm"
            out = Path(d) / "t.obj"
            src.write_bytes((src_text).encode("utf-8"))
            proc = subprocess.run(
                [BINARY, "--no-config", "--syntax=masm", "-f", "win64",
                 "-o", str(out), str(src)],
                capture_output=True, text=True, encoding="utf-8",
                errors="replace")
            self.assertEqual(proc.returncode, 0, proc.stderr)
            raw = out.read_bytes()
        # COFF64 .text starts right after 20-byte file header + 40-byte section header?
        # Check exact opcode sequence cf 48 cf c3 is present in .obj.
        self.assertIn(bytes.fromhex("cf48cfc3"), raw)

    def test_masm_typed_ptr_member_win64(self):
        """TC-379 / ADR-0239: (type PTR [reg]).field emits ML64-identical bytes."""
        assert BINARY is not None, "BINARY 未初始化"
        src_text = (
            "Point STRUCT\n"
            "  x DW 1\n"
            "  y DW 2\n"
            "Point ENDS\n"
            ".code\n"
            "foo PROC\n"
            "  mov ax, (Point PTR [rbx]).y\n"
            "  ret\n"
            "foo ENDP\n"
            "END\n"
        )
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / "t.asm"
            out = Path(d) / "t.obj"
            src.write_bytes((src_text).encode("utf-8"))
            proc = subprocess.run(
                [BINARY, "--no-config", "--syntax=masm", "-f", "win64",
                 "-o", str(out), str(src)],
                capture_output=True, text=True, encoding="utf-8", errors="replace")
            self.assertEqual(proc.returncode, 0, proc.stderr)
            raw = out.read_bytes()
        # ML64 14.52: mov ax,(Point PTR [rbx]).y -> 66 8B 43 02 (word ptr [rbx+2]).
        self.assertIn(bytes.fromhex("668b4302"), raw)

    def test_masm_indirect_branch_reg_win64_and_win32(self):
        """TC-413 / BUG-061: --syntax=masm 32/64-bit call/jmp <gpr> encodes FF /2 and FF /4."""
        assert BINARY is not None, "BINARY 未初始化"
        # 64-bit: call rax (FF D0), call r11 (41 FF D3), call qword ptr [rax] (FF 10),
        # jmp rax (FF E0), jmp r15 (41 FF E7), and label K1 (must NOT collide with AVX-512 k1).
        src64 = (
            ".code\n"
            "foo PROC\n"
            "  call rax\n"
            "  call r11\n"
            "  call qword ptr [rax]\n"
            "  jmp rax\n"
            "  jmp r15\n"
            "  jmp K1\n"
            "K1:\n"
            "  ret\n"
            "foo ENDP\n"
            "END\n"
        )
        with tempfile.TemporaryDirectory() as d:
            p64 = Path(d) / "p64.asm"
            o64 = Path(d) / "p64.obj"
            p64.write_bytes((src64).encode("utf-8"))
            proc64 = subprocess.run(
                [BINARY, "--no-config", "--syntax=masm", "-f", "win64",
                 "-o", str(o64), str(p64)],
                capture_output=True, text=True, encoding="utf-8", errors="replace")
            self.assertEqual(proc64.returncode, 0, proc64.stderr)
            raw64 = o64.read_bytes()
            # FF D0 | 41 FF D3 | FF 10 | FF E0 | 41 FF E7
            self.assertIn(bytes.fromhex("ffd041ffd3ff10ffe041ffe7"), raw64)

            # 32-bit: call eax (FF D0), jmp edi (FF E7)
            src32 = (
                ".386\n"
                ".model flat\n"
                ".code\n"
                "bar PROC\n"
                "  call eax\n"
                "  jmp edi\n"
                "  ret\n"
                "bar ENDP\n"
                "END\n"
            )
            p32 = Path(d) / "p32.asm"
            o32 = Path(d) / "p32.obj"
            p32.write_bytes((src32).encode("utf-8"))
            proc32 = subprocess.run(
                [BINARY, "--no-config", "--syntax=masm", "-f", "win32",
                 "-o", str(o32), str(p32)],
                capture_output=True, text=True, encoding="utf-8", errors="replace")
            self.assertEqual(proc32.returncode, 0, proc32.stderr)
            raw32 = o32.read_bytes()
            self.assertIn(bytes.fromhex("ffd0ffe7c3"), raw32)

            # 64-bit negative: `call eax` is illegal in 64-bit mode, must NOT report AS012
            pbad = Path(d) / "pbad.asm"
            obad = Path(d) / "pbad.obj"
            pbad.write_bytes((".code\nfoo PROC\n  call eax\nfoo ENDP\nEND\n").encode("utf-8"))
            proc_bad = subprocess.run(
                [BINARY, "--no-config", "--syntax=masm", "-f", "win64",
                 "-o", str(obad), str(pbad)],
                capture_output=True, text=True, encoding="utf-8", errors="replace")
            self.assertNotEqual(proc_bad.returncode, 0)
            self.assertNotIn("AS012", proc_bad.stderr)

    def test_masm_not_unary_32_64_no_8bit_truncation(self):
        """TC-414 / BUG-062: 32/64-bit MASM NOT 0..255 must not truncate to 8 bits."""
        assert BINARY is not None, "BINARY 未初始化"
        with tempfile.TemporaryDirectory() as d:
            # 64-bit: and rax, NOT 7 -> 48 83 E0 F8 (NOT 48 25 F8 00 00 00)
            p64 = Path(d) / "n64.asm"
            o64 = Path(d) / "n64.obj"
            p64.write_bytes((".code\nfoo PROC\n  and rax, NOT 7\n  ret\nfoo ENDP\nEND\n").encode("utf-8"))
            r64 = subprocess.run(
                [BINARY, "--no-config", "--syntax=masm", "-f", "win64",
                 "-o", str(o64), str(p64)],
                capture_output=True, text=True, encoding="utf-8", errors="replace")
            self.assertEqual(r64.returncode, 0, r64.stderr)
            self.assertIn(bytes.fromhex("4883e0f8c3"), o64.read_bytes())

            # 32-bit: and eax, NOT 3 -> 83 E0 FC
            p32 = Path(d) / "n32.asm"
            o32 = Path(d) / "n32.obj"
            p32.write_bytes((".386\n.model flat\n.code\nbar PROC\n  and eax, NOT 3\n  ret\nbar ENDP\nEND\n").encode("utf-8"))
            r32 = subprocess.run(
                [BINARY, "--no-config", "--syntax=masm", "-f", "win32",
                 "-o", str(o32), str(p32)],
                capture_output=True, text=True, encoding="utf-8", errors="replace")
            self.assertEqual(r32.returncode, 0, r32.stderr)
            self.assertIn(bytes.fromhex("83e0fcc3"), o32.read_bytes())

            # 16-bit: and al, NOT 80h -> 24 7F (IBM 5150 BIOS 8-bit NOT preserved)
            proc16, data16 = self._asm(["and al, NOT 80h"], *self.MASM)
            self.assertEqual(proc16.returncode, 0, proc16.stderr)
            self.assertEqual(data16, bytes.fromhex("247f"))

    def test_masm_proc_local_uses_win64(self):
        """TC-414 / BUG-063: 64-bit MASM PROC/LOCAL/USES uses rbp, REX.W, and REX.B."""
        assert BINARY is not None, "BINARY 未初始化"
        src_small = (
            ".code\n"
            "foo PROC USES rbx r12\n"
            "  LOCAL x:QWORD\n"
            "  mov rax, x\n"
            "  ret\n"
            "foo ENDP\n"
            "END\n"
        )
        src_large = (
            ".code\n"
            "big PROC\n"
            "  LOCAL buf[32]:QWORD\n"
            "  ret\n"
            "big ENDP\n"
            "END\n"
        )
        with tempfile.TemporaryDirectory() as d:
            ps = Path(d) / "ps.asm"
            os_ = Path(d) / "ps.obj"
            ps.write_bytes((src_small).encode("utf-8"))
            rs = subprocess.run(
                [BINARY, "--no-config", "--syntax=masm", "-f", "win64",
                 "-o", str(os_), str(ps)],
                capture_output=True, text=True, encoding="utf-8", errors="replace")
            self.assertEqual(rs.returncode, 0, rs.stderr)
            # 55 48 89 E5 | 48 83 EC 08 | 53 | 41 54 | 48 8B 45 F8 | 41 5C | 5B | 48 89 EC 5D C3
            want_small = bytes.fromhex("554889e54883ec08534154488b45f8415c5b4889ec5dc3")
            self.assertIn(want_small, os_.read_bytes())

            pl = Path(d) / "pl.asm"
            ol = Path(d) / "pl.obj"
            pl.write_bytes((src_large).encode("utf-8"))
            rl = subprocess.run(
                [BINARY, "--no-config", "--syntax=masm", "-f", "win64",
                 "-o", str(ol), str(pl)],
                capture_output=True, text=True, encoding="utf-8", errors="replace")
            self.assertEqual(rl.returncode, 0, rl.stderr)
            # 55 48 89 E5 | 48 81 EC 00 01 00 00 | 48 89 EC 5D C3
            want_large = bytes.fromhex("554889e54881ec000100004889ec5dc3")
            self.assertIn(want_large, ol.read_bytes())

    def test_simplified_small_segments(self):
        # TC-307 / ADR-0218 D3：固定段序与 16 字节对齐基址。
        # 代码 21 字节 → _DATA 0x20 → CONST 0x30；.STACK/.DATA? 不占文件。
        want = bytes.fromhex(
            "b80200bb0000b90500ba0200be0200bf0000a10000"
            + "00" * 11 + "3412" + "00" * 14 + "56")
        proc, data = self._asm(
            [".model small", ".stack 100h", ".data", "D1 dw 1234h",
             ".const", "C1 db 56h", ".data?", "B1 db ?", ".code",
             "    mov ax, @data", "    mov bx, @code",
             "    mov cx, @stack", "    mov dx, DGROUP",
             "    mov si, SEG D1", "    mov di, OFFSET D1",
             "    mov ax, D1", "end start"], *self.MASM)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(data, want)

    def test_simplified_tiny_segments(self):
        # tiny：代码与数据同段，@code = @data = @stack = DGROUP = 0。
        proc, data = self._asm(
            [".model tiny", ".stack 100h", ".data", "D1 dw 1234h",
             ".code", "    mov ax, @data", "    mov bx, @code",
             "    mov cx, @stack", "    mov dx, DGROUP", "end start"],
            *self.MASM)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(data, bytes.fromhex("3412b80000bb0000b90000ba0000"))

    def test_simplified_model_rejection(self):
        proc, data = self._asm([".model bogus"], *self.MASM)
        self.assertEqual(proc.returncode, 1)
        self.assertIn("AS282", proc.stderr)
        self.assertIn("unsupported MASM memory model", proc.stderr)
        self.assertIsNone(data)

    def test_compat_is_orthogonal(self):
        proc, data = self._asm(["bits 16", "MOV AX,BX"],
                               "--syntax=masm", "--compat=asm86-v2")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        # V2 兼容档把 reg,reg 方向位翻成 8B C3（ADR-0163 / 0162 D3）。
        self.assertEqual(data, bytes.fromhex("8bc3"))

    def test_tmpfile_minimal_env(self):
        # BUG-057: CreateProcessA 最小环境变量 + 根目录 CWD 下不触发 IO007。
        assert BINARY is not None
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / "t.asm"
            obj = Path(d) / "t.obj"
            src.write_text("bits 64\nmov rax, 1\n", encoding="utf-8")
            env = {"SystemRoot": os.environ.get("SystemRoot", r"C:\Windows")} if os.name == "nt" else {}
            cwd = "C:\\" if os.name == "nt" else d
            proc = subprocess.run(
                [BINARY, "--no-config", "--syntax=masm", "-f", "win64",
                 "-o", str(obj), str(src)],
                cwd=cwd, env=env, capture_output=True, text=True)
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertTrue(obj.exists())

    def test_object_format_rejected(self):
        assert BINARY is not None
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / "t.asm"
            src.write_text("MOV AX,BX\n", encoding="utf-8")
            proc = subprocess.run(
                [BINARY, "--no-config", "--syntax=masm", "-f", "elf64",
                 "-o", str(Path(d) / "t.o"), str(src)],
                capture_output=True, text=True, encoding="utf-8",
                errors="replace")
        self.assertEqual(proc.returncode, 2, proc.stderr)
        self.assertIn("requires -f bin", proc.stderr)

    def test_help_lists_masm(self):
        assert BINARY is not None
        proc = subprocess.run([BINARY, "--help"], capture_output=True,
                              text=True, encoding="utf-8", errors="replace")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertIn("tatum|nasm|asm86|masm", proc.stdout)


class TestDwarfDebugInfo(TatumTestCase):
    """`-g` 的 ELF DWARF 3 输出（TC-136 / ADR-0099）。

    只用标准库解析产物：构建门禁不得依赖第三方库；`pyelftools` 只在
    开发机上做完整的语义对拍，不进本类。
    """

    SRC = ("bits 64\n"
           "global _start\n"
           "section .text\n"
           "_start:\n"
           "  mov eax, 1\n"
           "  ret\n")

    @staticmethod
    def _uleb(data, pos):
        val = 0
        shift = 0
        while True:
            b = data[pos]
            pos += 1
            val |= (b & 0x7f) << shift
            if not b & 0x80:
                return val, pos
            shift += 7

    @staticmethod
    def _sleb(data, pos):
        val = 0
        shift = 0
        while True:
            b = data[pos]
            pos += 1
            val |= (b & 0x7f) << shift
            shift += 7
            if not b & 0x80:
                if b & 0x40:
                    val -= 1 << shift
                return val, pos

    @staticmethod
    def _cstr(data, pos):
        end = data.index(b"\0", pos)
        return data[pos:end].decode("utf-8", "replace"), end + 1

    def _line_file_names(self, data, is64):
        secs = self._sections(data, is64)
        off, size = secs[".debug_line"]
        lp = data[off:off + size]
        opcode_base = lp[14]
        pos = 15 + opcode_base - 1
        while True:  # include dirs: non-empty cstrs then an empty cstr
            end = lp.index(b"\0", pos)
            if end == pos:
                pos += 1
                break
            pos = end + 1
        names = []
        while True:  # file names: entries terminated by an empty cstr
            end = lp.index(b"\0", pos)
            if end == pos:
                break
            names.append(lp[pos:end].decode("utf-8", "replace"))
            pos = end + 1
            for _ in range(3):
                _, pos = self._uleb(lp, pos)
        return names

    def _cu_name(self, data, is64):
        secs = self._sections(data, is64)
        off, _ = secs[".debug_info"]
        pos = off + 4 + 2 + 4 + 1
        code, pos = self._uleb(data, pos)
        self.assertEqual(code, 1)
        _, pos = self._cstr(data, pos)  # DW_AT_producer
        name, _ = self._cstr(data, pos)  # DW_AT_name
        return name

    def _compile(self, fmt="elf64", *args, source=None):
        assert BINARY is not None
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / "t.asm"
            src.write_bytes((self.SRC if source is None else source).encode("utf-8"))
            out = Path(d) / "t.o"
            proc = subprocess.run(
                [BINARY, "--no-config", "-g", "-f", fmt, "-o", str(out),
                 *args, str(src)],
                capture_output=True, text=True, encoding="utf-8",
                errors="replace")
            data = out.read_bytes() if out.exists() else None
        return proc, data

    @staticmethod
    def _sections(data, is64):
        if is64:
            shoff = struct.unpack_from("<Q", data, 0x28)[0]
            ent, num = struct.unpack_from("<HH", data, 0x3A)
            shstr = struct.unpack_from("<H", data, 0x3E)[0]
            get = lambda o: struct.unpack_from("<IIQQQQ", data, o)
        else:
            shoff = struct.unpack_from("<I", data, 0x20)[0]
            ent, num = struct.unpack_from("<HH", data, 0x2E)
            shstr = struct.unpack_from("<H", data, 0x32)[0]
            get = lambda o: struct.unpack_from("<IIIIII", data, o)
        hs = [get(shoff + i * ent) for i in range(num)]
        stroff = hs[shstr][4]
        out = {}
        for h in hs:
            start = stroff + h[0]
            end = data.index(b"\0", start)
            out[data[start:end].decode("ascii")] = (h[4], h[5])
        return out

    def _line_rows(self, data, is64):
        secs = self._sections(data, is64)
        off, size = secs[".debug_line"]
        lp = data[off:off + size]
        hlen = struct.unpack_from("<I", lp, 6)[0]
        opcode_base = lp[14]
        pos = 15 + opcode_base - 1
        while True:  # include dirs
            end = lp.index(b"\0", pos)
            pos = end + 1
            if lp[end] == 0:
                break
        while True:  # file names
            end = lp.index(b"\0", pos)
            pos = end + 1
            if lp[end] == 0:
                break
            for _ in range(3):
                _, pos = self._uleb(lp, pos)
        pos = 10 + hlen
        rows = []
        addr_size = 8 if is64 else 4
        line = 1
        while pos < len(lp):
            op = lp[pos]
            pos += 1
            if op == 0:
                length, pos = self._uleb(lp, pos)
                end = pos + length
                sub = lp[pos]
                pos += 1
                if sub == 0x02:  # DW_LNE_set_address
                    rows.append(("addr", int.from_bytes(lp[pos:end], "little")))
                elif sub == 0x01:  # DW_LNE_end_sequence
                    rows.append(("end", line))
                pos = end
            elif op == 0x01:  # DW_LNS_copy
                rows.append(("line", line))
            elif op == 0x03:  # DW_LNS_advance_line
                delta, pos = self._sleb(lp, pos)
                line += delta
            else:
                self.fail("unexpected line opcode %#x" % op)
        return rows

    def test_elf64_has_dwarf_sections(self):
        proc, data = self._compile("elf64")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        secs = self._sections(data, True)
        for name in (".debug_info", ".debug_abbrev", ".debug_line",
                     ".debug_aranges", ".rela.debug_info",
                     ".rela.debug_line", ".rela.debug_aranges"):
            self.assertIn(name, secs, "missing %s" % name)

    def test_elf64_aranges_high_pc_has_no_reloc(self):
        proc, data = self._compile("elf64")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        secs = self._sections(data, True)
        aoff, _ = secs[".debug_aranges"]
        roff, rsize = secs[".rela.debug_aranges"]
        relocs = {struct.unpack_from("<Q", data, roff + 24 * i)[0]
                  for i in range(rsize // 24)}
        self.assertIn(16, relocs, "low_pc 应保留重定位")
        self.assertNotIn(24, relocs, "high_pc 不应挂重定位")
        self.assertEqual(struct.unpack_from("<Q", data, aoff + 24)[0], 6)

    def test_elf32_aranges_high_pc_has_no_reloc(self):
        proc, data = self._compile(
            "elf32", source=self.SRC.replace("bits 64", "bits 32"))
        self.assertEqual(proc.returncode, 0, proc.stderr)
        secs = self._sections(data, False)
        aoff, _ = secs[".debug_aranges"]
        roff, rsize = secs[".rel.debug_aranges"]
        relocs = {struct.unpack_from("<I", data, roff + 8 * i)[0]
                  for i in range(rsize // 8)}
        self.assertIn(16, relocs, "low_pc 应保留重定位")
        self.assertNotIn(20, relocs, "high_pc 不应挂重定位")
        # ADR-0102 D1：32 位表头 12 字节，同样补到 16 才满足「项大小整数倍」。
        # 28 = 12 表头 + 4 补齐 + 8 项 + 8 终止项（NASM 3.02 实测同值）。
        self.assertEqual(struct.unpack_from("<I", data, aoff)[0], 28)
        self.assertEqual(struct.unpack_from("<I", data, aoff + 20)[0], 6)

    def test_elf64_cu_version_is_3(self):
        proc, data = self._compile("elf64")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        secs = self._sections(data, True)
        off, _ = secs[".debug_info"]
        self.assertEqual(struct.unpack_from("<H", data, off + 4)[0], 3)

    def test_elf64_line_rows_match_source(self):
        proc, data = self._compile("elf64")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        rows = self._line_rows(data, True)
        lines = [v for kind, v in rows if kind == "line"]
        self.assertIn(5, lines, "mov 的源行未进行表: %r" % rows)
        self.assertIn(6, lines, "ret 的源行未进行表: %r" % rows)
        self.assertEqual(sum(1 for k, _ in rows if k == "end"), 1)

    def test_elf64_lang_macro_line_maps_to_call_site(self):
        """ADR-0242 D4 / TC-386: lang 宏体语句的行表行号取最外层调用行。"""
        src = ("#macro emit(v) {\n"
               "    db v\n"
               "}\n"
               "bits 64\n"
               "section .text\n"
               "emit(0x42)\n"
               "ret\n")
        proc, data = self._compile("elf64", source=src)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        rows = self._line_rows(data, True)
        lines = [v for kind, v in rows if kind == "line"]
        self.assertIn(6, lines, "宏展开语句应映射到调用行 6: %r" % rows)
        self.assertIn(7, lines, "ret 源行 7 不应丢失: %r" % rows)
        self.assertNotIn(2, lines, "宏体定义行 2 不应进入行表: %r" % rows)

    LINE_MARKED_SRC = ("%line 2 \"app.mtm\"\n"
                       "bits 64\n"
                       "section .text\n"
                       "global _start\n"
                       "%line 3 \"app.mtm\"\n"
                       "_start:\n"
                       "  mov eax, 1\n"
                       "%line 4 \"app.mtm\"\n"
                       "  ret\n")

    def test_elf64_dwarf_file_name_follows_line_marker(self):
        """BUG-094 / ADR-0099 D3: CU name and file_names use the %line file."""
        proc, data = self._compile("elf64", source=self.LINE_MARKED_SRC)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(self._line_file_names(data, True), ["app.mtm"])
        self.assertEqual(self._cu_name(data, True), "app.mtm")
        secs = self._sections(data, True)
        for sec in (".debug_info", ".debug_line"):
            off, size = secs[sec]
            self.assertNotIn(b"t.asm", data[off:off + size],
                             "%s leaked the input path" % sec)

    def test_elf64_dwarf_file_name_defaults_to_input(self):
        proc, data = self._compile("elf64")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        names = self._line_file_names(data, True)
        self.assertEqual(len(names), 1)
        self.assertTrue(names[0].endswith("t.asm"), names)
        self.assertEqual(self._cu_name(data, True), names[0])

    def test_elf64_dwarf_file_name_single_entry_first_row(self):
        """ADR-0099 D2 single file_names entry: the first emitted .text row picks it."""
        src = ("bits 64\n"
               "section .text\n"
               "global _start\n"
               "%line 2 \"first.mtm\"\n"
               "_start:\n"
               "  mov eax, 1\n"
               "%line 3 \"second.mtm\"\n"
               "  ret\n")
        proc, data = self._compile("elf64", source=src)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(self._line_file_names(data, True), ["first.mtm"])
        self.assertEqual(self._cu_name(data, True), "first.mtm")
        rows = self._line_rows(data, True)
        lines = [v for kind, v in rows if kind == "line"]
        self.assertEqual(lines, [2, 3], rows)

    def test_elf32_has_dwarf_sections(self):
        proc, data = self._compile(
            "elf32", source=self.SRC.replace("bits 64", "bits 32"))
        self.assertEqual(proc.returncode, 0, proc.stderr)
        secs = self._sections(data, False)
        for name in (".debug_info", ".debug_line", ".debug_aranges"):
            self.assertIn(name, secs)
        self.assertEqual(struct.unpack_from("<H", data,
                                            secs[".debug_info"][0] + 4)[0], 3)

    def test_g_with_bin_rejected(self):
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / "t.asm"
            src.write_text(self.SRC, encoding="utf-8")
            proc = subprocess.run(
                [BINARY, "--no-config", "-g", "-f", "bin", "-o",
                 str(Path(d) / "t.bin"), str(src)],
                capture_output=True, text=True, encoding="utf-8",
                errors="replace")
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("CL006", proc.stderr)

    def test_g_with_preprocess_rejected(self):
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / "t.asm"
            src.write_text(self.SRC, encoding="utf-8")
            proc = subprocess.run(
                [BINARY, "--no-config", "-g", "-E", str(src)],
                capture_output=True, text=True, encoding="utf-8",
                errors="replace")
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("CL006", proc.stderr)

    def test_show_config_has_debug_info(self):
        assert BINARY is not None
        proc = subprocess.run(
            [BINARY, "--no-config", "--show-config", "default"],
            capture_output=True, text=True, encoding="utf-8", errors="replace")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertIn('"debug-info": false', proc.stdout)

    def test_no_g_object_bytes_unchanged(self):
        assert BINARY is not None
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / "t.asm"
            src.write_bytes((self.SRC).encode("utf-8"))
            out = Path(d) / "t.o"
            proc = subprocess.run(
                [BINARY, "--no-config", "-f", "elf64", "-o", str(out),
                 str(src)], capture_output=True, text=True, encoding="utf-8",
                errors="replace")
            self.assertEqual(proc.returncode, 0, proc.stderr)
            plain = out.read_bytes()
        proc, dbg = self._compile("elf64")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        plain_secs = self._sections(plain, True)
        dbg_secs = self._sections(dbg, True)
        for name, (off, size) in plain_secs.items():
            if name in (".shstrtab", ".symtab", ".strtab"):
                continue
            self.assertIn(name, dbg_secs)
            self.assertEqual(dbg_secs[name][1], size, "section %s size" % name)


class TestReadBuffer(TatumTestCase):
    """可切换流式读入（ADR-0096 / TC-132）。

    判据是「双模式逐字节恒等」：同一份源码在 N=0（原 fgets 按行路径）
    与任意合法 N>0（环形缓冲路径）下，展开文本必须完全相同。
    """

    SIMPLE = "%define X 42\ndb X\n"

    def _compare(self, source, sizes=(1, 2, 16, 64, 4096), extra=()):
        base = self.run_tatum(source, "--read-buffer=0", *extra)
        self.assertEqual(base.returncode, 0, base.stderr)
        for n in sizes:
            proc = self.run_tatum(source, f"--read-buffer={n}", *extra)
            self.assertEqual(proc.returncode, 0, "N=%d: %s" % (n, proc.stderr))
            self.assertEqual(proc.stdout, base.stdout, "N=%d 输出不一致" % n)
        return base.stdout

    def test_simple_matches_line_mode(self):
        self.assertEqual(self._compare(self.SIMPLE).splitlines(), ["db 42"])

    def test_long_line_grows_ring(self):
        src = "; " + "x" * 200000 + "\ndb 1\n"
        self._compare(src, sizes=(1, 8, 64, 4096))

    def test_continuation_across_ring_wrap(self):
        src = "db 1 + \\\n 2\n%define A \\\n 7\ndb A\n"
        self._compare(src, sizes=(1, 2, 16, 32))

    def test_block_comment_across_ring(self):
        src = "/* first\nsecond\nthird */\ndb 9\n"
        self._compare(src, sizes=(1, 5, 16))

    def test_crlf_and_missing_final_newline(self):
        self._compare("db 1\r\ndb 2", sizes=(1, 3, 64))

    def test_line_markers_included(self):
        out = self._compare(self.SIMPLE, sizes=(1, 16),
                            extra=("--line-markers",))
        self.assertIn("%line", out)

    def test_config_key_and_cli_override(self):
        assert BINARY is not None, "BINARY 未初始化"
        d = tempfile.mkdtemp()
        cfg = Path(d) / "tatum.jsonc"
        cfg.write_bytes(('{\n  "read-buffer": 64\n}\n').encode("utf-8"))
        argv = [BINARY, "--config", str(cfg), "--syntax=nasm", "-E", "-o", "-", "-"]
        proc = subprocess.run(argv, cwd=d, input=self.SIMPLE,
                              capture_output=True, text=True,
                              encoding="utf-8", errors="replace")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        shown = subprocess.run(
            [BINARY, "--config", str(cfg), "--show-config=actual"], cwd=d,
            capture_output=True, text=True, encoding="utf-8",
            errors="replace")
        self.assertIn('"read-buffer": 64', shown.stdout)
        argv[1:1] = ["--read-buffer=8"]
        overridden = subprocess.run(argv, cwd=d, input=self.SIMPLE,
                                    capture_output=True, text=True,
                                    encoding="utf-8", errors="replace")
        self.assertEqual(overridden.returncode, 0, overridden.stderr)
        self.assertEqual(overridden.stdout, proc.stdout)

    def test_include_line_markers_match(self):
        assert BINARY is not None, "BINARY 未初始化"
        d = tempfile.mkdtemp()
        (Path(d) / "inc.asm").write_bytes(("db 3\n").encode("utf-8"))
        (Path(d) / "t.asm").write_bytes(('%include "inc.asm"\n').encode("utf-8"))
        base = subprocess.run(
            [BINARY, "--no-config", "--syntax=nasm", "-E", "--line-markers", "-o", "-",
             str(Path(d) / "t.asm")],
            cwd=d, capture_output=True, text=True, encoding="utf-8",
            errors="replace")
        self.assertEqual(base.returncode, 0, base.stderr)
        streamed = subprocess.run(
            [BINARY, "--no-config", "--syntax=nasm", "-E", "--line-markers",
             "--read-buffer=16", "-o", "-", str(Path(d) / "t.asm")],
            cwd=d, capture_output=True, text=True, encoding="utf-8",
            errors="replace")
        self.assertEqual(streamed.returncode, 0, streamed.stderr)
        self.assertEqual(streamed.stdout, base.stdout)

    def test_invalid_values(self):
        for bad in ("-1", "abc", "16777217"):
            proc = self.run_tatum(self.SIMPLE, f"--read-buffer={bad}")
            self.assertEqual(proc.returncode, 2, proc.stderr)
            self.assertIn("invalid read-buffer", proc.stderr)


class TestInputLineLimits(TatumTestCase):
    """Configurable input-size and line-length ceilings (ADR-0301 / TC-513)."""

    def _tmpdir(self):
        td = tempfile.TemporaryDirectory()
        self.addCleanup(td.cleanup)
        return td.name

    def _run_file(self, src_bytes, *args):
        d = self._tmpdir()
        p = Path(d) / "in.asm"
        p.write_bytes(src_bytes)
        out = Path(d) / "out.bin"
        proc = subprocess.run(
            [BINARY, "--no-config", *args, "-o", str(out), str(p)],
            capture_output=True, text=True, encoding="utf-8", errors="replace"
        )
        return proc, p, out

    def _run_stdin(self, src_bytes, *args):
        d = self._tmpdir()
        out = Path(d) / "out.bin"
        proc = subprocess.run(
            [BINARY, "--no-config", *args, "-o", str(out), "-"],
            input=src_bytes, capture_output=True
        )
        proc.stderr_text = proc.stderr.decode("utf-8", errors="replace")
        proc.stdout_text = proc.stdout.decode("utf-8", errors="replace")
        return proc, out

    def test_default_zero_in_show_config(self):
        proc = subprocess.run(
            [BINARY, "--show-config=default"],
            capture_output=True, text=True, encoding="utf-8", errors="replace"
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertIn('"max-input-bytes": 0', proc.stdout)
        self.assertIn('"max-line-bytes": 0', proc.stdout)

    def test_invalid_values(self):
        for opt in ("--max-input-bytes", "--max-line-bytes"):
            for bad in ("-1", "abc", "99999999999999999999999999"):
                proc, _, _ = self._run_file(b"nop\n", f"{opt}={bad}")
                self.assertEqual(proc.returncode, 2, f"{opt}={bad}: {proc.stderr}")
                self.assertIn("CL003", proc.stderr)

    def test_cli_zero_overrides_config(self):
        d = self._tmpdir()
        cfg = Path(d) / "tatum.jsonc"
        cfg.write_text('{"max-input-bytes": 100, "max-line-bytes": 20}\n', encoding="utf-8")
        proc = subprocess.run(
            [BINARY, f"--config={cfg}", "--show-config=actual",
             "--max-input-bytes=0", "--max-line-bytes=0"],
            capture_output=True, text=True, encoding="utf-8", errors="replace"
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertIn('"max-input-bytes": 0', proc.stdout)
        self.assertIn('"max-line-bytes": 0', proc.stdout)

    def test_max_input_bytes_boundary_tatum(self):
        src = b"nop\n"  # 4 bytes
        ok, _, _ = self._run_file(src, "--max-input-bytes=4")
        self.assertEqual(ok.returncode, 0, ok.stderr)
        bad, _, _ = self._run_file(src, "--max-input-bytes=3")
        self.assertEqual(bad.returncode, 1, bad.stderr)
        self.assertIn("IO008", bad.stderr)

    def test_max_input_bytes_boundary_stdin_and_nasm(self):
        src = b"bits 16\nnop\n"  # 12 bytes
        ok, _ = self._run_stdin(src, "--syntax=nasm", "--max-input-bytes=12")
        self.assertEqual(ok.returncode, 0, ok.stderr_text)
        bad, _ = self._run_stdin(src, "--syntax=nasm", "--max-input-bytes=11")
        self.assertEqual(bad.returncode, 1, bad.stderr_text)
        self.assertIn("IO008", bad.stderr_text)

    def test_max_input_bytes_include_nasm_and_tatum(self):
        d = self._tmpdir()
        inc = Path(d) / "inc.asm"
        inc.write_bytes(b"nop\nnop\n")  # 8 bytes
        main_nasm = Path(d) / "m.asm"
        main_nasm.write_bytes(b'bits 16\n%include "inc.asm"\n')
        out = Path(d) / "o.bin"
        bad = subprocess.run(
            [BINARY, "--no-config", "--syntax=nasm", "-I", str(d),
             "--max-input-bytes=7", "-o", str(out), str(main_nasm)],
            capture_output=True, text=True, encoding="utf-8", errors="replace"
        )
        self.assertEqual(bad.returncode, 1, bad.stderr)
        self.assertIn("IO008", bad.stderr)

        main_ttm = Path(d) / "m.ttm"
        main_ttm.write_bytes(b'#include "inc.asm"\n')
        bad2 = subprocess.run(
            [BINARY, "--no-config", "-I", str(d),
             "--max-input-bytes=7", "-o", str(out), str(main_ttm)],
            capture_output=True, text=True, encoding="utf-8", errors="replace"
        )
        self.assertEqual(bad2.returncode, 1, bad2.stderr)
        self.assertIn("IO008", bad2.stderr)

    def test_max_input_bytes_disasm(self):
        d = self._tmpdir()
        binp = Path(d) / "code.bin"
        binp.write_bytes(b"\x90\x90\x90\x90")  # 4 bytes
        ok = subprocess.run(
            [BINARY, "--no-config", "--disasm", "--max-input-bytes=4", str(binp)],
            capture_output=True, text=True, encoding="utf-8", errors="replace"
        )
        self.assertEqual(ok.returncode, 0, ok.stderr)
        bad = subprocess.run(
            [BINARY, "--no-config", "--disasm", "--max-input-bytes=3", str(binp)],
            capture_output=True, text=True, encoding="utf-8", errors="replace"
        )
        self.assertEqual(bad.returncode, 1, bad.stderr)
        self.assertIn("IO008", bad.stderr)

    def test_max_line_bytes_lf_and_crlf_tatum_and_nasm(self):
        # "bits 16" is 7 bytes; CRLF excluded
        for eol in (b"\n", b"\r\n"):
            src = b"bits 16" + eol + b"nop" + eol
            for extra in ((), ("--syntax=nasm",)):
                ok, _, _ = self._run_file(src, *extra, "--max-line-bytes=7")
                self.assertEqual(ok.returncode, 0, f"{eol!r} {extra}: {ok.stderr}")
                bad, _, _ = self._run_file(src, *extra, "--max-line-bytes=6")
                self.assertEqual(bad.returncode, 1, f"{eol!r} {extra}: {bad.stderr}")
                self.assertIn("IO009", bad.stderr)

    def test_max_line_bytes_nasm_ring_buffer(self):
        src = b"bits 16\nnop\n"
        ok, _, _ = self._run_file(src, "--syntax=nasm", "--read-buffer=4", "--max-line-bytes=7")
        self.assertEqual(ok.returncode, 0, ok.stderr)
        bad, _, _ = self._run_file(src, "--syntax=nasm", "--read-buffer=4", "--max-line-bytes=6")
        self.assertEqual(bad.returncode, 1, bad.stderr)
        self.assertIn("IO009", bad.stderr)


class TestColorTheme(unittest.TestCase):
    """终端配色与主题（ADR-0103 / TC-142）。

    判据分三层：
      1. 默认（管道、auto）输出**逐字节**等同上色前——既有 397 条用例
         已经在守着这一条，这里只补「没有 ESC」的直接断言；
      2. `--color=always` 的 SGR 序列确定（诊断、`--disasm`）；
      3. 主题文件的覆盖、往返与错误路径（CL012/CL013/CL006/CL001）。
    """

    ANSI = "\x1b["

    def run_raw(self, *args, source=b"", env=None, cwd=None):
        assert BINARY is not None, "BINARY 未初始化"
        base = dict(os.environ)
        base.pop("NO_COLOR", None)
        base.pop("CLICOLOR_FORCE", None)
        base.pop("TERM", None)
        if env:
            base.update(env)
        return subprocess.run(
            [BINARY, "--no-config", *args],
            input=source,
            capture_output=True,
            env=base,
            cwd=cwd,
        )

    def _bin(self, tmp, data=b"\x90\xC3") -> Path:
        p = Path(tmp) / "code.bin"
        p.write_bytes(data)
        return p

    # ---------------- 默认路径：没有 ESC
    def test_default_pipe_has_no_escape(self):
        proc = self.run_raw("-E", "--no-theme", "-", source=b"db 1\n")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertNotIn(self.ANSI.encode(), proc.stdout)
        self.assertNotIn(self.ANSI.encode(), proc.stderr)

    def test_color_never_has_no_escape(self):
        with tempfile.TemporaryDirectory() as d:
            binp = self._bin(Path(d))
            proc = self.run_raw("--no-theme", "--color=never", "--disasm",
                                "--disasm-bits", "16", str(binp))
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertNotIn(self.ANSI.encode(), proc.stdout)

    # ---------------- 诊断着色
    def test_diagnostic_colored(self):
        proc = self.run_raw("--no-theme", "--color=always", "-o", os.devnull,
                            "-", source=b"mov eax,\n")
        self.assertNotEqual(proc.returncode, 0)
        out = proc.stderr
        self.assertIn(b"\x1b[1;31merror\x1b[0m[\x1b[2mAS024\x1b[0m]:", out)

    def test_diagnostic_plain_matches_format(self):
        proc = self.run_raw("--no-theme", "--color=never", "-o", os.devnull,
                            "-", source=b"mov eax,\n")
        self.assertNotEqual(proc.returncode, 0)
        self.assertNotIn(self.ANSI.encode(), proc.stderr)
        self.assertIn(b"error[AS024]: empty operand", proc.stderr)

    # ---------------- --disasm 着色
    def test_disasm_colored_roles(self):
        with tempfile.TemporaryDirectory() as d:
            binp = self._bin(Path(d), b"\xB8\x3C\x00\x00\x00\xC3")
            proc = self.run_raw("--no-theme", "--color=always", "--disasm",
                                "--disasm-bits", "64", str(binp))
            self.assertEqual(proc.returncode, 0, proc.stderr)
            out = proc.stdout
            self.assertIn(b"\x1b[90m0000000000000000\x1b[0m", out)
            self.assertIn(b"\x1b[1;94mmov\x1b[0m", out)
            self.assertIn(b"\x1b[36meax\x1b[0m", out)
            self.assertIn(b"\x1b[35m0x3c\x1b[0m", out)

    def test_disasm_default_plain(self):
        with tempfile.TemporaryDirectory() as d:
            binp = self._bin(Path(d), b"\xB8\x3C\x00\x00\x00\xC3")
            proc = self.run_raw("--no-theme", "--disasm", "--disasm-bits",
                                "64", str(binp))
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertNotIn(self.ANSI.encode(), proc.stdout)
            self.assertIn(b"mov eax, 0x3c", proc.stdout)

    # ---------------- 数据类输出永不着色
    def test_data_outputs_stay_plain(self):
        with tempfile.TemporaryDirectory() as d:
            d = Path(d)
            src = d / "a.asm"
            src.write_text('bits 64\nstart://n  mov eax, 1\n  ret\n',
                           encoding="utf-8")
            lst = d / "a.lst"
            obj = d / "a.o"
            proc = self.run_raw("--no-theme", "--color=always",
                                "--syntax=nasm", "-f", "elf64", "-l", str(lst),
                                "-o", str(obj), str(src))
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertNotIn(self.ANSI.encode(), proc.stdout)
            self.assertNotIn(self.ANSI.encode(), lst.read_bytes())
            self.assertNotIn(self.ANSI.encode(), obj.read_bytes())

            proc = self.run_raw("--no-theme", "--color=always", "-E", str(src))
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertNotIn(self.ANSI.encode(), proc.stdout)

    # ---------------- 主题文件
    def test_theme_override_applies(self):
        with tempfile.TemporaryDirectory() as d:
            d = Path(d)
            binp = self._bin(d, b"\xB8\x3C\x00\x00\x00")
            th = d / "t.jsonc"
            th.write_text('{\n  // custom\n  "register": "1;32",\n'
                          '  "mnemonic": "38;5;214",\n}\n', encoding="utf-8")
            proc = self.run_raw("--theme", str(th), "--color=always",
                                "--disasm", "--disasm-bits", "64", str(binp))
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertIn(b"\x1b[38;5;214mmov\x1b[0m", proc.stdout)
            self.assertIn(b"\x1b[1;32meax\x1b[0m", proc.stdout)

    def test_show_colors_roundtrip(self):
        with tempfile.TemporaryDirectory() as d:
            d = Path(d)
            binp = self._bin(d, b"\xB8\x3C\x00\x00\x00")
            shown = self.run_raw("--no-theme", "--show-colors")
            self.assertEqual(shown.returncode, 0, shown.stderr)
            self.assertIn(b'"color": "auto"', shown.stdout)
            th = d / "shown.jsonc"
            th.write_bytes(shown.stdout)

            a = self.run_raw("--no-theme", "--color=always", "--disasm",
                             "--disasm-bits", "64", str(binp))
            b = self.run_raw("--theme", str(th), "--color=always", "--disasm",
                             "--disasm-bits", "64", str(binp))
            self.assertEqual(a.stdout, b.stdout)

    def test_theme_unknown_key_reports_line(self):
        with tempfile.TemporaryDirectory() as d:
            d = Path(d)
            th = d / "bad.jsonc"
            th.write_text('{\n  "registr": "36"\n}\n', encoding="utf-8")
            proc = self.run_raw("--theme", str(th), "--disasm", str(
                self._bin(d)))
            self.assertEqual(proc.returncode, 2)
            self.assertIn(b"error[CL013]", proc.stderr)
            self.assertIn(b"bad.jsonc:2:", proc.stderr)

    def test_theme_missing_file(self):
        proc = self.run_raw("--theme", "definitely-missing.jsonc", "--disasm",
                            "-", source=b"")
        self.assertEqual(proc.returncode, 2)
        self.assertIn(b"error[CL012]", proc.stderr)

    def test_theme_and_no_theme_conflict(self):
        proc = self.run_raw("--theme", "x.jsonc", "--no-theme", "--disasm", "-",
                            source=b"")
        self.assertEqual(proc.returncode, 2)
        self.assertIn(b"error[CL006]", proc.stderr)

    def test_bad_color_value(self):
        proc = self.run_raw("--color=sometimes", "-E", "-", source=b"db 1\n")
        self.assertEqual(proc.returncode, 2)
        self.assertIn(b"error[CL001]", proc.stderr)

    # ---------------- 环境变量优先级
    def test_no_color_env_disables(self):
        with tempfile.TemporaryDirectory() as d:
            binp = self._bin(d, b"\x90\xC3")
            proc = self.run_raw("--no-theme", "--disasm", str(binp),
                                env={"NO_COLOR": "1"})
            self.assertNotIn(self.ANSI.encode(), proc.stdout)

    def test_explicit_always_beats_no_color(self):
        with tempfile.TemporaryDirectory() as d:
            binp = self._bin(d, b"\x90\xC3")
            proc = self.run_raw("--no-theme", "--color=always", "--disasm",
                                str(binp), env={"NO_COLOR": "1"})
            self.assertIn(self.ANSI.encode(), proc.stdout)

    def test_clicolor_force_enables(self):
        with tempfile.TemporaryDirectory() as d:
            binp = self._bin(d, b"\x90\xC3")
            proc = self.run_raw("--no-theme", "--disasm", str(binp),
                                env={"CLICOLOR_FORCE": "1"})
            self.assertIn(self.ANSI.encode(), proc.stdout)

    def test_term_dumb_disables_auto(self):
        with tempfile.TemporaryDirectory() as d:
            binp = self._bin(d, b"\x90\xC3")
            # 管道下 auto 本来就关；这条锁住「即使 somehow 是 TTY，
            # TERM=dumb 也不着色」的判定顺序不倒退。
            proc = self.run_raw("--no-theme", "--disasm", str(binp),
                                env={"TERM": "dumb", "CLICOLOR_FORCE": ""})
            self.assertNotIn(self.ANSI.encode(), proc.stdout)


class TestMachoDebugInfo(TestDwarfDebugInfo):
    """`-g` 的 Mach-O DWARF 2 输出（TC-138 / ADR-0101）。

    继承 ELF 版的 ULEB/行表解码器；只重写 Mach-O 节表解析与编译目标。
    """

    SRC64 = ("bits 64\n"
             "global _start\n"
             "section .text\n"
             "_start:\n"
             "  mov eax, 1\n"
             "  ret\n")
    SRC32 = SRC64.replace("bits 64", "bits 32")

    def _compile(self, fmt="macho64", *args, source=None):
        assert BINARY is not None
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / "t.asm"
            src.write_bytes((self.SRC64 if source is None else source).encode("utf-8"))
            out = Path(d) / "t.o"
            proc = subprocess.run(
                [BINARY, "--no-config", "-g", "-f", fmt, "-o", str(out),
                 *args, str(src)],
                capture_output=True, text=True, encoding="utf-8",
                errors="replace")
            data = out.read_bytes() if out.exists() else None
        return proc, data

    @staticmethod
    def _macho_sections(data):
        """返回 {(seg, sect): (addr, size, off, flags, nreloc)}。"""
        magic = struct.unpack_from("<I", data, 0)[0]
        is64 = magic == 0xFEEDFACF
        ncmds = struct.unpack_from("<I", data, 16)[0]
        p = 32 if is64 else 28
        out = {}
        for _ in range(ncmds):
            cmd, cmdsize = struct.unpack_from("<II", data, p)
            if cmd in (0x1, 0x19):
                is_seg64 = cmd == 0x19
                n = struct.unpack_from("<I", data,
                                       p + (64 if is_seg64 else 48))[0]
                base = p + (72 if is_seg64 else 56)
                width = 80 if is_seg64 else 68
                for j in range(n):
                    sp = base + j * width
                    sect = data[sp:sp + 16].rstrip(b"\0").decode("ascii")
                    seg = data[sp + 16:sp + 32].rstrip(b"\0").decode("ascii")
                    if is_seg64:
                        addr, size = struct.unpack_from("<QQ", data, sp + 32)
                        off = struct.unpack_from("<I", data, sp + 48)[0]
                        flags = struct.unpack_from("<I", data, sp + 64)[0]
                    else:
                        addr, size = struct.unpack_from("<II", data, sp + 32)
                        off = struct.unpack_from("<I", data, sp + 40)[0]
                        flags = struct.unpack_from("<I", data, sp + 56)[0]
                    nreloc = struct.unpack_from("<I", data, sp +
                                                (60 if is_seg64 else 52))[0]
                    out[(seg, sect)] = (addr, size, off, flags, nreloc)
            p += cmdsize
        return out

    def _section_blob(self, data, sect):
        secs = self._macho_sections(data)
        for (seg, name), (addr, size, off, flags, nreloc) in secs.items():
            if name == sect:
                return data[off:off + size]
        self.fail("missing section %s" % sect)

    def test_macho64_has_dwarf_sections(self):
        proc, data = self._compile("macho64")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        secs = self._macho_sections(data)
        for name in ("__debug_abbrev", "__debug_info", "__debug_line",
                     "__debug_str"):
            self.assertIn(("__DWARF", name), secs, "missing %s" % name)
            self.assertEqual(secs[("__DWARF", name)][3], 0x02000000,
                             "flags of %s" % name)
            self.assertEqual(secs[("__DWARF", name)][4], 0,
                             "nreloc of %s must be 0" % name)
        self.assertNotIn(("__DWARF", "__debug_aranges"), secs)

    def test_macho64_cu_version_is_2(self):
        proc, data = self._compile("macho64")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        blob = self._section_blob(data, "__debug_info")
        self.assertEqual(struct.unpack_from("<H", blob, 4)[0], 2)

    def test_macho64_debug_str_present(self):
        proc, data = self._compile("macho64")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        blob = self._section_blob(data, "__debug_str")
        self.assertGreater(len(blob), 0)
        self.assertIn(b"\0", blob)

    def test_macho64_line_rows_match_source(self):
        proc, data = self._compile("macho64")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        blob = self._section_blob(data, "__debug_line")
        hlen = struct.unpack_from("<I", blob, 6)[0]
        opcode_base = blob[14]
        pos = 15 + opcode_base - 1
        while True:
            end = blob.index(b"\0", pos)
            pos = end + 1
            if blob[end] == 0:
                break
        while True:
            end = blob.index(b"\0", pos)
            pos = end + 1
            if blob[end] == 0:
                break
            for _ in range(3):
                _, pos = self._uleb(blob, pos)
        pos = 10 + hlen
        rows = []
        line = 1
        while pos < len(blob):
            op = blob[pos]
            pos += 1
            if op == 0:
                length, pos = self._uleb(blob, pos)
                end = pos + length
                sub = blob[pos]
                pos += 1
                if sub == 0x02:
                    rows.append(("addr", int.from_bytes(blob[pos:end], "little")))
                elif sub == 0x01:
                    rows.append(("end", line))
                pos = end
            elif op == 0x01:
                rows.append(("line", line))
            elif op == 0x03:
                delta, pos = self._sleb(blob, pos)
                line += delta
            else:
                self.fail("unexpected line opcode %#x" % op)
        lines = [v for kind, v in rows if kind == "line"]
        self.assertIn(5, lines, "mov 的源行未进行表: %r" % rows)
        self.assertIn(6, lines, "ret 的源行未进行表: %r" % rows)
        self.assertEqual(sum(1 for k, _ in rows if k == "end"), 1)
        addrs = [v for kind, v in rows if kind == "addr"]
        self.assertEqual(addrs[0], 0, "第一个 set_address 应为 0")

    @staticmethod
    def _macho_line_file_names(blob):
        opcode_base = blob[14]
        pos = 15 + opcode_base - 1
        while True:  # include dirs
            end = blob.index(b"\0", pos)
            if end == pos:
                pos += 1
                break
            pos = end + 1
        names = []
        while True:  # file names
            end = blob.index(b"\0", pos)
            if end == pos:
                break
            names.append(blob[pos:end].decode("utf-8", "replace"))
            pos = end + 1
            for _ in range(3):
                _, pos = TestMachoDebugInfo._uleb(blob, pos)
        return names

    def test_macho64_dwarf_file_name_follows_line_marker(self):
        proc, data = self._compile("macho64", source=self.LINE_MARKED_SRC)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        line = self._section_blob(data, "__debug_line")
        self.assertEqual(self._macho_line_file_names(line), ["app.mtm"])
        info = self._section_blob(data, "__debug_info")
        strblob = self._section_blob(data, "__debug_str")
        pos = 4 + 2 + 4 + 1
        code, pos = self._uleb(info, pos)
        self.assertEqual(code, 1)
        pos += 4  # DW_AT_producer is a strp on Mach-O
        name_off = struct.unpack_from("<I", info, pos)[0]
        end = strblob.index(b"\0", name_off)
        self.assertEqual(strblob[name_off:end].decode("utf-8"), "app.mtm")

    def test_macho32_has_dwarf_sections(self):
        proc, data = self._compile(
            "macho32", source=self.SRC32)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        secs = self._macho_sections(data)
        for name in ("__debug_info", "__debug_line", "__debug_str"):
            self.assertIn(("__DWARF", name), secs, "missing %s" % name)
        blob = self._section_blob(data, "__debug_info")
        self.assertEqual(struct.unpack_from("<H", blob, 4)[0], 2)

    def test_g_with_bin_still_rejected(self):
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / "t.asm"
            src.write_text(self.SRC64, encoding="utf-8")
            proc = subprocess.run(
                [BINARY, "--no-config", "-g", "-f", "bin", "-o",
                 str(Path(d) / "t.bin"), str(src)],
                capture_output=True, text=True, encoding="utf-8",
                errors="replace")
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("CL006", proc.stderr)


class TestWinDebugInfo(TestDwarfDebugInfo):
    """`-g` 的 win32/win64 CodeView 8 输出（TC-139 / ADR-0101）。

    只用标准库解析 COFF 节表与 CodeView 子节/记录（子节 = kind+size+payload，
    符号记录 = len+kind+data），不依赖第三方库。
    """

    SRC64 = ("bits 64\n"
             "global _start\n"
             "section .text\n"
             "_start:\n"
             "  mov eax, 1\n"
             "  ret\n")
    SRC32 = SRC64.replace("bits 64", "bits 32")

    def _compile(self, fmt="win64", *args, source=None):
        assert BINARY is not None
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / "t.asm"
            src.write_bytes((self.SRC64 if source is None else source).encode("utf-8"))
            out = Path(d) / "t.obj"
            proc = subprocess.run(
                [BINARY, "--no-config", "-g", "-f", fmt, "-o", str(out),
                 *args, str(src)],
                capture_output=True, text=True, encoding="utf-8",
                errors="replace")
            data = out.read_bytes() if out.exists() else None
        return proc, data

    @staticmethod
    def _coff_sections(data):
        n = struct.unpack_from("<H", data, 2)[0]
        out = {}
        for i in range(n):
            o = 20 + i * 40
            name = data[o:o + 8].rstrip(b"\0").decode("ascii", "replace")
            size, ptr, nreloc = (struct.unpack_from("<I", data, o + 16)[0],
                                 struct.unpack_from("<I", data, o + 20)[0],
                                 struct.unpack_from("<H", data, o + 32)[0])
            flags = struct.unpack_from("<I", data, o + 36)[0]
            out[name] = (size, ptr, nreloc, flags)
        return out

    @staticmethod
    def _cv_subsections(blob):
        sig = struct.unpack_from("<I", blob, 0)[0]
        subs = {}
        p = 4
        while p + 8 <= len(blob):
            kind, size = struct.unpack_from("<II", blob, p)
            subs[kind] = blob[p + 8:p + 8 + size]
            p = (p + 8 + size + 3) & ~3  # ADR-0102 D3：子节 4 字节对齐
        return sig, subs

    @staticmethod
    def _cv_symbols(payload):
        """返回 [(kind, data_bytes)]。"""
        out = []
        p = 0
        while p + 4 <= len(payload):
            length, kind = struct.unpack_from("<HH", payload, p)
            if length < 2 or p + 2 + length > len(payload):
                break
            out.append((kind, payload[p + 4:p + 2 + length]))
            p += 2 + length
        return out

    @staticmethod
    def _coff_symbols(data):
        symptr, nsym = struct.unpack_from("<II", data, 8)
        out = []
        p = symptr
        for _ in range(nsym):
            b = data[p:p + 18]
            p += 18
            name = b[:8].rstrip(b"\0").decode("ascii", "replace")
            val, sec, typ, cls, naux = struct.unpack_from("<IhHBB", b, 8)
            out.append((name, val, sec, typ, cls, naux))
        return out

    @staticmethod
    def _coff_relocs(data, wanted):
        n = struct.unpack_from("<H", data, 2)[0]
        for i in range(n):
            o = 20 + i * 40
            name = data[o:o + 8].rstrip(b"\0").decode("ascii", "replace")
            if name != wanted:
                continue
            ptr = struct.unpack_from("<I", data, o + 24)[0]
            count = struct.unpack_from("<H", data, o + 32)[0]
            out = []
            for k in range(count):
                off, sym = struct.unpack_from("<II", data, ptr + 10 * k)
                typ = struct.unpack_from("<H", data, ptr + 10 * k + 8)[0]
                out.append((off, sym, typ))
            return out
        return []

    @staticmethod
    def _cv_subsection_offsets(blob):
        out = []
        p = 4
        while p + 8 <= len(blob):
            out.append(p)
            size = struct.unpack_from("<I", blob, p + 4)[0]
            p = (p + 8 + size + 3) & ~3
        return out

    def test_win64_has_codeview_sections(self):
        proc, data = self._compile("win64")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        secs = self._coff_sections(data)
        for name in (".debug$S", ".debug$T"):
            self.assertIn(name, secs, "missing %s" % name)
            self.assertEqual(secs[name][3], 0x42100040)
        size, ptr, nreloc, _ = secs[".debug$S"]
        self.assertEqual(nreloc, 4)

    def test_win64_debug_signatures(self):
        proc, data = self._compile("win64")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        secs = self._coff_sections(data)
        sblob = data[secs[".debug$S"][1]:secs[".debug$S"][1] + secs[".debug$S"][0]]
        tbl = data[secs[".debug$T"][1]:secs[".debug$T"][1] + secs[".debug$T"][0]]
        self.assertEqual(struct.unpack_from("<I", sblob, 0)[0], 4)
        self.assertEqual(struct.unpack_from("<I", tbl, 0)[0], 4)

    def test_win64_has_four_subsections(self):
        proc, data = self._compile("win64")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        secs = self._coff_sections(data)
        sblob = data[secs[".debug$S"][1]:secs[".debug$S"][1] + secs[".debug$S"][0]]
        sig, subs = self._cv_subsections(sblob)
        for kind in (0xf3, 0xf4, 0xf2, 0xf1):
            self.assertIn(kind, subs, "missing subsection %#x" % kind)

    def test_win64_symbols_have_objname_compile_label(self):
        proc, data = self._compile("win64")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        secs = self._coff_sections(data)
        sblob = data[secs[".debug$S"][1]:secs[".debug$S"][1] + secs[".debug$S"][0]]
        _, subs = self._cv_subsections(sblob)
        syms = self._cv_symbols(subs[0xf1])
        kinds = [k for k, _ in syms]
        self.assertIn(0x1101, kinds, "missing S_OBJNAME")  # 0x1101
        self.assertIn(0x1116, kinds, "missing S_COMPILE2")  # 0x1116
        self.assertTrue(any(0x1105 == k for k in kinds), "missing S_LABEL32")

    def test_win64_type_records(self):
        proc, data = self._compile("win64")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        secs = self._coff_sections(data)
        tbl = data[secs[".debug$T"][1]:secs[".debug$T"][1] + secs[".debug$T"][0]]
        p = 4
        kinds = []
        while p + 4 <= len(tbl):
            length, kind = struct.unpack_from("<HH", tbl, p)
            if length < 2:
                break
            kinds.append(kind)
            p += 2 + length
        self.assertIn(0x1201, kinds, "missing LF_ARGLIST")
        self.assertIn(0x1008, kinds, "missing LF_PROCEDURE")

    def test_win64_symbol_table_starts_with_file(self):
        proc, data = self._compile("win64")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        syms = self._coff_symbols(data)
        self.assertEqual(syms[0][0], ".file")
        self.assertEqual(syms[0][4], 103)  # IMAGE_SYM_CLASS_DEBUG
        self.assertEqual(syms[0][5], 1)

    def test_win_no_debug_has_no_null_first_symbol(self):
        assert BINARY is not None
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / "t.asm"
            src.write_bytes((self.SRC64).encode("utf-8"))
            out = Path(d) / "t.obj"
            proc = subprocess.run(
                [BINARY, "--no-config", "-f", "win64", "-o", str(out),
                 str(src)], capture_output=True, text=True, encoding="utf-8",
                errors="replace")
            data = out.read_bytes()
        self.assertEqual(proc.returncode, 0, proc.stderr)
        syms = self._coff_symbols(data)
        self.assertTrue(syms[0][0], "COFF 首符号不得是全零项")

    def test_win64_debug_reloc_types(self):
        proc, data = self._compile("win64")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        relocs = self._coff_relocs(data, ".debug$S")
        self.assertEqual([t for _, _, t in relocs], [0x0b, 0x0a, 0x0b, 0x0a])
        self.assertEqual(len({sym for _, sym, _ in relocs}), 1)

    def test_win64_cv_subsections_are_aligned(self):
        proc, data = self._compile("win64")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        secs = self._coff_sections(data)
        blob = data[secs[".debug$S"][1]:secs[".debug$S"][1] + secs[".debug$S"][0]]
        offsets = self._cv_subsection_offsets(blob)
        self.assertTrue(offsets, "未解析到子节")
        self.assertTrue(all(p % 4 == 0 for p in offsets), offsets)

    def test_win64_line_block_layout(self):
        proc, data = self._compile("win64")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        secs = self._coff_sections(data)
        blob = data[secs[".debug$S"][1]:secs[".debug$S"][1] + secs[".debug$S"][0]]
        _, subs = self._cv_subsections(blob)
        f2 = subs[0xf2]
        self.assertEqual(len(f2), 40)
        self.assertEqual(struct.unpack_from("<I", f2, 8)[0], 6)  # code size
        self.assertEqual(struct.unpack_from("<I", f2, 16)[0], 2)  # NameIndex
        self.assertEqual(struct.unpack_from("<I", f2, 20)[0], 28)  # BlockSize
        self.assertEqual(f2[28:32], b"\x05\x00\x00\x80")
        self.assertEqual(f2[36:40], b"\x06\x00\x00\x80")

    def test_win64_lang_macro_line_maps_to_call_site(self):
        """ADR-0242 D4 / TC-386: CodeView 行记录同样取最外层调用行。"""
        src = ("#macro emit(v) {\n"
               "    db v\n"
               "}\n"
               "bits 64\n"
               "section .text\n"
               "emit(0x42)\n"
               "ret\n")
        proc, data = self._compile("win64", source=src)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        secs = self._coff_sections(data)
        blob = data[secs[".debug$S"][1]:secs[".debug$S"][1] + secs[".debug$S"][0]]
        _, subs = self._cv_subsections(blob)
        f2 = subs[0xf2]
        self.assertEqual(len(f2), 40)
        first = struct.unpack_from("<I", f2, 28)[0] & 0x7fffffff
        last = struct.unpack_from("<I", f2, 36)[0] & 0x7fffffff
        self.assertEqual((first, last), (6, 7))

    def test_win64_label32_canonical_layout(self):
        """BUG-092: S_LABEL32 must use the canonical NASM/LLVM field order
        (payload: offset u32 @0, segment u16 @4, flags u8 @6, name @7).
        The SECREL/SECTION fields hold 0 in the object and are filled by the
        SECREL/SECTION relocations at link time (ADR-0101); the name at
        payload offset 7 is the layout discriminator (old layout: 10)."""
        proc, data = self._compile("win64")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        secs = self._coff_sections(data)
        blob = data[secs[".debug$S"][1]:secs[".debug$S"][1] + secs[".debug$S"][0]]
        _, subs = self._cv_subsections(blob)
        syms = self._cv_symbols(subs[0xf1])
        label = [payload for kind, payload in syms if kind == 0x1105]
        self.assertTrue(label)
        body = label[0]
        self.assertEqual(struct.unpack_from("<I", body, 0)[0], 0)   # SECREL (relocated)
        self.assertEqual(struct.unpack_from("<H", body, 4)[0], 0)   # SECTION (relocated)
        self.assertEqual(body[6], 0)                                # flags u8
        self.assertEqual(body[7:body.index(b"\0", 7)], b"_start")   # name @7

    def test_win64_type_records_use_nasm_layout(self):
        proc, data = self._compile("win64")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        secs = self._coff_sections(data)
        tbl = data[secs[".debug$T"][1]:secs[".debug$T"][1] + secs[".debug$T"][0]]
        p = 4
        records = {}
        while p + 4 <= len(tbl):
            length, kind = struct.unpack_from("<HH", tbl, p)
            records[kind] = tbl[p + 4:p + 2 + length]
            p += 2 + length
        self.assertEqual(records[0x1201], b"\0\0\0\0")
        self.assertEqual(records[0x1008][8:12], b"\x00\x10\x00\x00")

    def test_win32_has_codeview_sections(self):
        proc, data = self._compile("win32", source=self.SRC32)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        secs = self._coff_sections(data)
        for name in (".debug$S", ".debug$T"):
            self.assertIn(name, secs, "missing %s" % name)
        sblob = data[secs[".debug$S"][1]:secs[".debug$S"][1] + secs[".debug$S"][0]]
        _, subs = self._cv_subsections(sblob)
        self.assertIn(0xf1, subs)


class TestWarningErrorPolicy(TatumTestCase):
    """-W/-w 警告提升（TC-137 / ADR-0100）。

    规格词表沿用两位前缀 / 五位码；抑制先于提升，note 与 error 不参与。
    """

    SRC = "%warning hello\n%!TATUM_UNDEF_XYZ\n"

    def test_global_promotion(self):
        proc = self.run_tatum("%warning hello\n", "-Werror")
        self.assertEqual(proc.returncode, 1, proc.stderr)
        self.assertIn("error[PP072]: hello", proc.stderr)
        self.assertNotIn("warning[PP072]", proc.stderr)

    def test_short_w_global_promotion(self):
        proc = self.run_tatum("%warning hello\n", "-w+error")
        self.assertEqual(proc.returncode, 1, proc.stderr)
        self.assertIn("error[PP072]: hello", proc.stderr)

    def test_promote_one_code(self):
        proc = self.run_tatum(self.SRC, "-Werror=PP072")
        self.assertEqual(proc.returncode, 1, proc.stderr)
        self.assertIn("error[PP072]: hello", proc.stderr)
        self.assertIn("warning[PP085]", proc.stderr)

    def test_promote_prefix(self):
        proc = self.run_tatum(self.SRC, "-Werror=PP")
        self.assertEqual(proc.returncode, 1, proc.stderr)
        self.assertIn("error[PP072]: hello", proc.stderr)
        self.assertIn("error[PP085]", proc.stderr)

    def test_demote_override(self):
        proc = self.run_tatum(self.SRC, "-Werror", "-Wno-error=PP072")
        self.assertEqual(proc.returncode, 1, proc.stderr)
        self.assertIn("warning[PP072]: hello", proc.stderr)
        self.assertIn("error[PP085]", proc.stderr)

    def test_disable_wins_over_promotion(self):
        proc = self.run_tatum(self.SRC, "-Wno-PP072", "-Werror")
        self.assertEqual(proc.returncode, 1, proc.stderr)
        self.assertNotIn("PP072", proc.stderr)
        self.assertIn("error[PP085]", proc.stderr)

    def test_suppress_wins_over_promotion(self):
        proc = self.run_tatum("%warning hello\n", "--suppress", "PP072",
                              "-Werror")
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertNotIn("PP072", proc.stderr)

    def test_pure_enable_rejected(self):
        proc = self.run_tatum("%warning hello\n", "-WPP072")
        self.assertEqual(proc.returncode, 2, proc.stderr)
        self.assertIn("CL023", proc.stderr)
        self.assertIn("enabled by default", proc.stderr)

    def test_note_and_error_specs_rejected(self):
        for spec in ("CL020", "AS014"):
            with self.subTest(spec=spec):
                proc = self.run_tatum("%warning hello\n", "-Werror=" + spec)
                self.assertEqual(proc.returncode, 2, proc.stderr)
                self.assertIn("CL023", proc.stderr)

    def test_promotion_writes_no_output(self):
        assert BINARY is not None
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / "t.asm"
            src.write_bytes(("%warning hello\n").encode("utf-8"))
            out = Path(d) / "t.pp"
            proc = subprocess.run(
                [BINARY, "--no-config", "--syntax=nasm", "-E", "-Werror", "-o", str(out),
                 str(src)], capture_output=True, text=True, encoding="utf-8",
                errors="replace")
            self.assertEqual(proc.returncode, 1, proc.stderr)
            self.assertFalse(out.exists(), "提升为 error 后不应产出文件")


class TestLangIncludeAndDeps(unittest.TestCase):
    """P27-M1a (ADR-0241 D1/D2 / TC-384): native tatum #include and -M."""

    def _run_lang(self, cwd: str, *args: str, stdin_text: str | None = None):
        return subprocess.run(
            [BINARY, "--no-config", *args],
            cwd=cwd,
            input=stdin_text,
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
        )

    def test_include_relative_const_macro_and_bytes(self):
        """#include resolves relative to including file and shares #const/#macro."""
        with tempfile.TemporaryDirectory() as d:
            sub = Path(d) / "sub"
            sub.mkdir()
            (sub / "defs.asm").write_text(
                "#const VAL = 0x2A\n"
                "#macro emit_byte(v) {\n"
                "    db v\n"
                "}\n",
                encoding="utf-8",
            )
            main_f = sub / "main.asm"
            main_f.write_text(
                "#include \"defs.asm\"\n"
                "bits 64\n"
                "nop\n"
                "emit_byte(VAL)\n",
                encoding="utf-8",
            )
            out = Path(d) / "out.bin"
            proc = self._run_lang(d, "-f", "bin", "-o", str(out), str(main_f))
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertEqual(out.read_bytes(), bytes([0x90, 0x2A]))

    def test_include_search_dir_nested_and_repeated(self):
        """#include searches -I dirs, supports nesting, and is non-idempotent."""
        with tempfile.TemporaryDirectory() as d:
            inc = Path(d) / "inc"
            inc.mkdir()
            (inc / "leaf.asm").write_text("db 0x11, 0x22\n", encoding="utf-8")
            (inc / "mid.asm").write_text("#include \"leaf.asm\"\n", encoding="utf-8")
            main_f = Path(d) / "main.asm"
            main_f.write_text(
                "bits 64\n"
                "#include \"mid.asm\"\n"
                "#include \"leaf.asm\"\n",
                encoding="utf-8",
            )
            out = Path(d) / "out.bin"
            proc = self._run_lang(d, "-I", str(inc), "-f", "bin", "-o", str(out), str(main_f))
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertEqual(out.read_bytes(), bytes([0x11, 0x22, 0x11, 0x22]))

    def test_include_error_attribution_and_trace(self):
        """Errors in included files report child filename/line + EX058 traceback."""
        with tempfile.TemporaryDirectory() as d:
            (Path(d) / "bad.asm").write_text(
                "nop\n"
                "#const x = 1 / 0\n",
                encoding="utf-8",
            )
            main_f = Path(d) / "main.asm"
            main_f.write_text("#include \"bad.asm\"\n", encoding="utf-8")
            out = Path(d) / "out.bin"
            proc = self._run_lang(d, "-f", "bin", "-o", str(out), str(main_f))
            self.assertEqual(proc.returncode, 1)
            self.assertIn("bad.asm:2:", proc.stderr)
            self.assertIn("EX058", proc.stderr)
            self.assertIn("main.asm:1:", proc.stderr)

    def test_include_asm_error_and_listing_source_switch(self):
        """Assembly diagnostics and -l listings attribute child file paths."""
        with tempfile.TemporaryDirectory() as d:
            (Path(d) / "frag.asm").write_text("nop\n", encoding="utf-8")
            main_f = Path(d) / "main.asm"
            main_f.write_text(
                "bits 64\n"
                "nop\n"
                "#include \"frag.asm\"\n"
                "ret\n",
                encoding="utf-8",
            )
            out = Path(d) / "out.bin"
            lst = Path(d) / "out.lst"
            proc = self._run_lang(d, "-f", "bin", "-o", str(out), "-l", str(lst), str(main_f))
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertEqual(out.read_bytes(), bytes([0x90, 0x90, 0xC3]))
            lst_text = lst.read_text(encoding="utf-8")
            self.assertIn("; source ", lst_text)
            self.assertIn("frag.asm", lst_text)

            # Assembly-time error inside included file points to child file.
            (Path(d) / "bad_asm.asm").write_text("nop\ndb 300\n", encoding="utf-8")
            main_err = Path(d) / "main_err.asm"
            main_err.write_text("bits 64\n#include \"bad_asm.asm\"\n", encoding="utf-8")
            proc2 = self._run_lang(d, "-f", "bin", "-o", str(out), str(main_err))
            self.assertEqual(proc2.returncode, 1)
            self.assertIn("bad_asm.asm:2:", proc2.stderr)
            self.assertIn("AS023", proc2.stderr)

    def test_include_max_depth_and_missing(self):
        """Cyclic #include hits --max-include (EX057); missing/empty hits EX056."""
        with tempfile.TemporaryDirectory() as d:
            loop_f = Path(d) / "loop.asm"
            loop_f.write_text("#include \"loop.asm\"\n", encoding="utf-8")
            out = Path(d) / "out.bin"
            proc = self._run_lang(d, "--max-include=2", "-o", str(out), str(loop_f))
            self.assertEqual(proc.returncode, 1)
            self.assertIn("EX057", proc.stderr)

            miss_f = Path(d) / "miss.asm"
            miss_f.write_text("#include \"no_such_file.asm\"\n", encoding="utf-8")
            proc2 = self._run_lang(d, "-o", str(out), str(miss_f))
            self.assertEqual(proc2.returncode, 1)
            self.assertIn("EX056", proc2.stderr)

    def test_lang_dependencies_makefile_rule(self):
        """-M under native tatum emits deduplicated Makefile dependency rules."""
        with tempfile.TemporaryDirectory() as d:
            inc = Path(d) / "inc"
            inc.mkdir()
            (inc / "a.asm").write_text("db 1\n", encoding="utf-8")
            (inc / "b.asm").write_text("#include \"a.asm\"\n", encoding="utf-8")
            main_f = Path(d) / "app.asm"
            main_f.write_text(
                "#include \"b.asm\"\n"
                "#include \"a.asm\"\n",
                encoding="utf-8",
            )
            proc = self._run_lang(d, "-I", str(inc), "-M", str(main_f))
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertTrue(proc.stdout.startswith("app.o: "), proc.stdout)
            self.assertIn("app.asm", proc.stdout)
            self.assertIn("b.asm", proc.stdout)
            self.assertEqual(proc.stdout.count("a.asm"), 1, proc.stdout)
            self.assertFalse((Path(d) / "app.bin").exists())

            # Custom -o overrides dependency target name.
            proc2 = self._run_lang(d, "-I", str(inc), "-M", "-o", "custom.obj", str(main_f))
            self.assertEqual(proc2.returncode, 0, proc2.stderr)
            self.assertTrue(proc2.stdout.startswith("custom.obj: "), proc2.stdout)

            # Stdin + -M without -o is rejected with CL008 (rc=2).
            proc3 = self._run_lang(d, "-M", "-", stdin_text="nop\n")
            self.assertEqual(proc3.returncode, 2)
            self.assertIn("CL008", proc3.stderr)

    def test_native_incbin_and_asset_dependencies(self):
        """ADR-0266 / TC-439: native tatum incbin + -M asset dependency tracking."""
        with tempfile.TemporaryDirectory() as d:
            sub = Path(d) / "assets"
            sub.mkdir()
            blob = sub / "blob.bin"
            blob.write_bytes(b"\x10\x20\x30\x40\x50")

            # 1. Native tatum assembles incbin (with skip & count).
            src = Path(d) / "native.asm"
            src.write_text('bits 64\nincbin "assets/blob.bin", 1, 3\n', encoding="utf-8")
            out = Path(d) / "native.bin"
            proc = self._run_lang(d, "-o", str(out), str(src))
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertEqual(out.read_bytes(), b"\x20\x30\x40")

            # 2. Native tatum -M includes incbin asset path.
            proc_m = self._run_lang(d, "-M", str(src))
            self.assertEqual(proc_m.returncode, 0, proc_m.stderr)
            self.assertIn("assets/blob.bin", proc_m.stdout)

            # 3. NASM -M also includes incbin asset path.
            nsrc = Path(d) / "nasm_inc.asm"
            nsrc.write_text('bits 64\nincbin "assets/blob.bin"\n', encoding="utf-8")
            proc_nm = subprocess.run(
                [BINARY, "--no-config", "--syntax=nasm", "-M", str(nsrc)],
                cwd=d, capture_output=True, text=True, encoding="utf-8", errors="replace",
            )
            self.assertEqual(proc_nm.returncode, 0, proc_nm.stderr)
            self.assertIn("assets/blob.bin", proc_nm.stdout)

    def test_md_mf_mt_compile_and_emit_dependencies(self):
        """ADR-0267 / TC-440: -MD / -MF / -MT across dialects + atomicity + errors."""
        with tempfile.TemporaryDirectory() as d:
            (Path(d) / "hdr.asm").write_text("db 0x42\n", encoding="utf-8")
            (Path(d) / "data.bin").write_bytes(b"\xAA\xBB")

            # 1. Native tatum -MD writes both object and default <output>.d.
            src = Path(d) / "main.asm"
            src.write_text(
                'bits 64\n#include "hdr.asm"\nincbin "data.bin"\n',
                encoding="utf-8",
            )
            out = Path(d) / "main.bin"
            dep = Path(d) / "main.bin.d"
            proc = self._run_lang(d, "-MD", "-o", str(out), str(src))
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertEqual(out.read_bytes(), b"\x42\xAA\xBB")
            self.assertTrue(dep.exists())
            dtxt = dep.read_text(encoding="utf-8")
            self.assertIn("main.bin:", dtxt)
            self.assertIn("hdr.asm", dtxt)
            self.assertIn("data.bin", dtxt)

            # 2. NASM -MD -MF custom.d -MT custom.o with %include + incbin.
            (Path(d) / "nhdr.inc").write_text("db 0x99\n", encoding="utf-8")
            nsrc = Path(d) / "nmain.asm"
            nsrc.write_text(
                'bits 64\n%include "nhdr.inc"\nincbin "data.bin"\n',
                encoding="utf-8",
            )
            nout = Path(d) / "nmain.o"
            ndep = Path(d) / "custom.d"
            proc_n = subprocess.run(
                [
                    BINARY, "--no-config", "--syntax=nasm", "-f", "elf64",
                    "-MD", "-MF", str(ndep), "-MT", "custom.o",
                    "-o", str(nout), str(nsrc),
                ],
                cwd=d, capture_output=True, text=True, encoding="utf-8", errors="replace",
            )
            self.assertEqual(proc_n.returncode, 0, proc_n.stderr)
            self.assertTrue(nout.exists())
            self.assertTrue(ndep.exists())
            ntxt = ndep.read_text(encoding="utf-8")
            self.assertTrue(ntxt.startswith("custom.o: "), ntxt)
            self.assertIn("nhdr.inc", ntxt)
            self.assertIn("data.bin", ntxt)

            # 3. Failure atomicity: assembly error writes neither object nor .d file.
            bad = Path(d) / "bad.asm"
            bad.write_text("bits 64\nnot_a_real_insn_xyz\n", encoding="utf-8")
            bad_out = Path(d) / "bad.bin"
            bad_dep = Path(d) / "bad.bin.d"
            proc_bad = self._run_lang(d, "-MD", "-o", str(bad_out), str(bad))
            self.assertEqual(proc_bad.returncode, 1)
            self.assertFalse(bad_out.exists())
            self.assertFalse(bad_dep.exists())

            # 4. Invalid flag combinations report CL006 (rc=2).
            p_mf = self._run_lang(d, "-MF", str(ndep), "-o", str(out), str(src))
            self.assertEqual(p_mf.returncode, 2)
            self.assertIn("CL006", p_mf.stderr)
            p_both = self._run_lang(d, "-M", "-MD", str(src))
            self.assertEqual(p_both.returncode, 2)
            self.assertIn("CL006", p_both.stderr)
            p_same = self._run_lang(d, "-MD", "-MF", str(out), "-o", str(out), str(src))
            self.assertEqual(p_same.returncode, 2)
            self.assertIn("CL006", p_same.stderr)


class TestLangImportNamespaces(unittest.TestCase):
    """P27-M1b (ADR-0241 D3 / TC-385): #import + :: namespaces."""

    def _run(self, cwd: str, *args: str):
        return subprocess.run(
            [BINARY, "--no-config", *args],
            cwd=cwd,
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
        )

    def _write(self, base: Path, rel: str, text: str) -> Path:
        p = base / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes((text).encode("utf-8"))
        return p

    def _build(self, d: str, main_f: Path, *extra: str):
        out = Path(d) / "out.bin"
        proc = self._run(d, "-f", "bin", "-o", str(out), *extra, str(main_f))
        return proc, (out.read_bytes() if out.exists() else b"")

    def test_import_exports_expr_macro_and_closure(self):
        with tempfile.TemporaryDirectory() as d:
            base = Path(d)
            self._write(base, "lib/sub.asm", "#const SUBVAL = 0x07\n")
            self._write(
                base,
                "lib/os.asm",
                "#const MAGIC = 0x2A\n"
                "#var hidden = 99\n"
                "#expr twice(v: value) = v * 2\n"
                "#import \"sub.asm\" as sub\n"
                "#macro emit_pair(v) {\n"
                "    db v, MAGIC\n"
                "}\n"
                "#macro emit_sub() {\n"
                "    db sub::SUBVAL\n"
                "}\n",
            )
            self._write(
                base,
                "main.asm",
                "bits 64\n"
                "#import \"lib/os.asm\" as os\n"
                "#const doubled = os::twice(3)\n"
                "db os::MAGIC\n"
                "db doubled\n"
                "os::emit_pair(1)\n"
                "os::emit_sub()\n",
            )
            proc, data = self._build(d, base / "main.asm")
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertEqual(data, bytes([0x2A, 0x06, 0x01, 0x2A, 0x07]))

            # Default alias comes from the filename stem.
            self._write(base, "defs.asm", "#const VAL = 0x2A\n")
            self._write(base, "defmain.asm", "#import \"defs.asm\"\ndb defs::VAL\n")
            proc2, data2 = self._build(d, base / "defmain.asm")
            self.assertEqual(proc2.returncode, 0, proc2.stderr)
            self.assertEqual(data2, bytes([0x2A]))

            # -I search directory works for #import too.
            self._write(base, "inc/ext.asm", "#const EXT = 0x55\n")
            self._write(base, "incmain.asm", "#import \"ext.asm\"\ndb ext::EXT\n")
            proc3, data3 = self._build(d, base / "incmain.asm", "-I", str(base / "inc"))
            self.assertEqual(proc3.returncode, 0, proc3.stderr)
            self.assertEqual(data3, bytes([0x55]))

    def test_import_idempotent_and_dependencies(self):
        with tempfile.TemporaryDirectory() as d:
            base = Path(d)
            self._write(base, "decl.asm", "extern decl_ext\n#const K = 5\n")
            main_f = self._write(
                base,
                "app.asm",
                "#import \"decl.asm\" as d\n"
                "#import \"decl.asm\" as d\n"
                "#import \"decl.asm\" as d2\n"
                "db d::K\n",
            )
            # -M lists the import dependency once (deduplicated by exact path).
            proc = self._run(d, "-M", str(main_f))
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertTrue(proc.stdout.startswith("app.o: "), proc.stdout)
            self.assertEqual(proc.stdout.count("decl.asm"), 1, proc.stdout)

            # Re-import is a no-op: declarative statement emitted only once.
            proc2 = self._run(d, "--emit-asm", str(main_f))
            self.assertEqual(proc2.returncode, 0, proc2.stderr)
            self.assertEqual(proc2.stdout.count("extern decl_ext"), 1, proc2.stdout)

            proc3 = self._run(d, "-f", "elf64", "-o", str(base / "app.o"), str(main_f))
            self.assertEqual(proc3.returncode, 0, proc3.stderr)
            self.assertTrue((base / "app.o").exists(), proc3.stderr)

    def test_import_declarative_guardrail(self):
        disallowed = {
            "insn": "nop\n",
            "data": "db 1\n",
            "section": "section .text\n",
            "label": "foo:\n",
            "global": "global foo\n",
            "org": "org 0\n",
            "through_include": "#include \"emit.asm\"\n",
        }
        with tempfile.TemporaryDirectory() as d:
            base = Path(d)
            self._write(base, "emit.asm", "nop\n")
            for name, body in disallowed.items():
                with self.subTest(case=name):
                    self._write(base, f"bad_{name}.asm", body)
                    main_f = self._write(
                        base, f"main_{name}.asm",
                        f"bits 64\n#import \"bad_{name}.asm\" as b\nnop\n")
                    proc, _ = self._build(d, main_f)
                    self.assertEqual(proc.returncode, 1, name)
                    self.assertIn("EX061", proc.stderr, name)

            # Allowed declarative statements enter IR once and can be used later.
            # ADR-0260: #import is a native tatum directive, so raw declarations
            # are the tatum-valid extern/type forms (NASM's `name equ` no longer
            # reaches the tatum dialect).
            self._write(
                base, "ok.asm",
                "extern ext_sym\n"
                "type ext_sym function\n")
            main_ok = self._write(
                base, "main_ok.asm",
                "bits 64\n#import \"ok.asm\" as ok\nnop\n")
            proc = self._run(d, "--emit-asm", str(main_ok))
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertEqual(proc.stdout.count("extern ext_sym"), 1, proc.stdout)
            self.assertEqual(proc.stdout.count("type ext_sym function"), 1, proc.stdout)

            # A const-only imported module resolves through its namespace.
            self._write(base, "const_only.asm", "#const COUNT = 7\n")
            main_const = self._write(
                base, "main_const.asm",
                "bits 64\n#import \"const_only.asm\" as eq\ndb eq::COUNT\n")
            proc, data = self._build(d, main_const)
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertEqual(data, bytes([7]))

    def test_import_error_diagnostics(self):
        with tempfile.TemporaryDirectory() as d:
            base = Path(d)
            out = Path(d) / "out.bin"

            # Missing file / empty path -> EX056.
            miss = self._write(base, "m1.asm", "#import \"nope_missing.asm\"\n")
            p = self._run(d, "-f", "bin", "-o", str(out), str(miss))
            self.assertEqual(p.returncode, 1)
            self.assertIn("EX056", p.stderr)

            empty = self._write(base, "m2.asm", "#import \"\"\n")
            p = self._run(d, "-f", "bin", "-o", str(out), str(empty))
            self.assertEqual(p.returncode, 1)
            self.assertIn("EX056", p.stderr)

            # Invalid default alias stem -> EX059.
            self._write(base, "bad-name.asm", "#const X = 1\n")
            badstem = self._write(base, "m3.asm", "#import \"bad-name.asm\"\n")
            p = self._run(d, "-f", "bin", "-o", str(out), str(badstem))
            self.assertEqual(p.returncode, 1)
            self.assertIn("EX059", p.stderr)

            # Direct and indirect cycles -> EX060 + EX058 trace.
            self._write(base, "self.asm", "#import \"self.asm\" as s\n")
            selfcycle = self._write(base, "m4.asm", "#import \"self.asm\" as s\n")
            p = self._run(d, "-f", "bin", "-o", str(out), str(selfcycle))
            self.assertEqual(p.returncode, 1)
            self.assertIn("EX060", p.stderr)

            self._write(base, "ca.asm", "#import \"cb.asm\" as b\n")
            self._write(base, "cb.asm", "#import \"ca.asm\" as a\n")
            cycle = self._write(base, "m5.asm", "#import \"ca.asm\" as a\n")
            p = self._run(d, "-f", "bin", "-o", str(out), str(cycle))
            self.assertEqual(p.returncode, 1)
            self.assertIn("EX060", p.stderr)
            self.assertIn("EX058", p.stderr)
            self.assertIn("imported from", p.stderr)

            # Parser errors for malformed #import.
            bad_syntax = self._write(base, "m6.asm", "#import \"x.asm\" as\n")
            p = self._run(d, "-f", "bin", "-o", str(out), str(bad_syntax))
            self.assertEqual(p.returncode, 1)
            self.assertIn("PA025", p.stderr)

            bad_path = self._write(base, "m7.asm", "#import x.asm\n")
            p = self._run(d, "-f", "bin", "-o", str(out), str(bad_path))
            self.assertEqual(p.returncode, 1)
            self.assertIn("PA024", p.stderr)

    def test_import_collisions_scope_and_unknown_members(self):
        with tempfile.TemporaryDirectory() as d:
            base = Path(d)
            self._write(base, "lib.asm", "#const X = 1\n#var hidden = 2\n")
            self._write(base, "other.asm", "#const Y = 3\n")
            self._write(base, "wraps.asm", "#import \"lib.asm\" as inner\n")

            def fail_case(name: str, src: str, code: str):
                f = self._write(base, name, src)
                p = self._run(d, "-f", "bin", "-o", str(Path(d) / "o.bin"), str(f))
                self.assertEqual(p.returncode, 1, name)
                self.assertIn(code, p.stderr, name)

            # Alias collides with #const / existing alias (EX062).
            fail_case("c1.asm",
                      "#const a = 1\n#import \"lib.asm\" as a\ndb a\n", "EX062")
            fail_case("c2.asm",
                      "#import \"lib.asm\" as a\n#import \"other.asm\" as a\ndb a::X\n", "EX062")

            # Inner block may shadow an outer alias.
            ok_shadow = self._write(
                base, "s1.asm",
                "#import \"lib.asm\" as a\n"
                "#if (1) {\n"
                "    #import \"other.asm\" as a\n"
                "    db a::Y\n"
                "}\n"
                "db a::X\n")
            p = self._run(d, "-f", "bin", "-o", str(Path(d) / "s1.bin"), str(ok_shadow))
            self.assertEqual(p.returncode, 0, p.stderr)
            self.assertEqual((Path(d) / "s1.bin").read_bytes(), bytes([3, 1]))

            # Block-scoped alias is not visible outside its block (EX063).
            fail_case("s2.asm",
                      "bits 64\n#if (1) {\n    #import \"lib.asm\" as a\n}\ndb a::X\n",
                      "EX063")

            # Unknown alias / unknown member / #var private / transitive access.
            fail_case("u1.asm", "#import \"lib.asm\" as a\ndb nope::X\n", "EX063")
            fail_case("u2.asm", "#import \"lib.asm\" as a\ndb a::MISSING\n", "EX063")
            fail_case("u3.asm", "#import \"lib.asm\" as a\ndb a::hidden\n", "EX063")
            fail_case("u4.asm", "#import \"wraps.asm\" as w\ndb w::inner::X\n", "EX063")

            # Qualified #expr call with unknown member / transitive call.
            fail_case("u5.asm", "#import \"lib.asm\" as a\n#const v = a::no_such()\n", "EX063")

            # Imported macro invoked by importer may emit instructions (guardrail off).
            self._write(base, "gen.asm", "#macro two_nops() {\n    nop\n    nop\n}\n")
            gm = self._write(base, "gm.asm", "#import \"gen.asm\" as g\ng::two_nops()\n")
            p = self._run(d, "-f", "bin", "-o", str(Path(d) / "gm.bin"), str(gm))
            self.assertEqual(p.returncode, 0, p.stderr)
            self.assertEqual((Path(d) / "gm.bin").read_bytes(), bytes([0x90, 0x90]))


class TestLangMacroExpansionChain(unittest.TestCase):
    """P27-M2 (ADR-0242 D1-D4 / TC-386): lang #macro expansion-chain propagation."""

    def _run(self, cwd: str, *args: str):
        return subprocess.run(
            [BINARY, "--no-config", *args],
            cwd=cwd,
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
        )

    def _write(self, base: Path, rel: str, text: str) -> Path:
        p = base / rel
        p.write_bytes((text).encode("utf-8"))
        return p

    def test_asm_diag_traceback_inner_outer_and_defs(self):
        with tempfile.TemporaryDirectory() as d:
            base = Path(d)
            main_f = self._write(
                base,
                "main.asm",
                "bits 64\n"
                "#macro inner(v) {\n"
                "    db v\n"
                "}\n"
                "#macro outer(x) {\n"
                "    inner(x)\n"
                "}\n"
                "section .text\n"
                "outer(300)\n",
            )
            p = self._run(d, "-f", "bin", "-o", str(base / "o.bin"), str(main_f))
            self.assertEqual(p.returncode, 1)
            err = p.stderr
            self.assertIn("main.asm:3:5: error[AS023]", err)
            inner_call = "main.asm:6:5: note[EX015]: in expansion of #macro 'inner'"
            outer_call = "main.asm:9:1: note[EX015]: in expansion of #macro 'outer'"
            self.assertIn(inner_call, err)
            self.assertIn(outer_call, err)
            self.assertLess(err.index(inner_call), err.index(outer_call))
            outer_def = "main.asm:5: note[PP105]: from macro 'outer' defined here"
            inner_def = "main.asm:2: note[PP105]: from macro 'inner' defined here"
            self.assertIn(outer_def, err)
            self.assertIn(inner_def, err)
            self.assertLess(err.index(outer_def), err.index(inner_def))

    def test_cross_file_macro_definition_file_attribution(self):
        with tempfile.TemporaryDirectory() as d:
            base = Path(d)
            self._write(
                base,
                "defs.asm",
                "#macro emit(v) {\n"
                "    db v\n"
                "}\n",
            )
            main_f = self._write(
                base,
                "main.asm",
                "bits 64\n"
                "#include \"defs.asm\"\n"
                "section .text\n"
                "emit(300)\n",
            )
            p = self._run(d, "-f", "bin", "-o", str(base / "o.bin"), str(main_f))
            self.assertEqual(p.returncode, 1)
            err = p.stderr
            self.assertIn("defs.asm:2:5: error[AS023]", err)
            self.assertIn("main.asm:4:1: note[EX015]: in expansion of #macro 'emit'", err)
            self.assertIn("defs.asm:1: note[PP105]: from macro 'emit' defined here", err)

    def test_listing_chain_for_native_macro(self):
        with tempfile.TemporaryDirectory() as d:
            base = Path(d)
            main_f = self._write(
                base,
                "main.asm",
                "bits 64\n"
                "#macro inner(v) {\n"
                "    db v\n"
                "}\n"
                "#macro outer(x) {\n"
                "    inner(x)\n"
                "}\n"
                "section .text\n"
                "outer(0x42)\n",
            )
            out = base / "o.bin"
            lst = base / "o.lst"
            p = self._run(d, "-f", "bin", "-o", str(out), "-l", str(lst), str(main_f))
            self.assertEqual(p.returncode, 0, p.stderr)
            self.assertEqual(out.read_bytes(), bytes([0x42]))
            text = lst.read_text(encoding="utf-8")
            self.assertIn("    3  00000000  42", text)
            self.assertIn(
                f"db 0x42  ; <- #inner ({main_f}:6) <- #outer ({main_f}:9)",
                text,
            )

    def test_emit_asm_unchanged_for_macro_call(self):
        with tempfile.TemporaryDirectory() as d:
            base = Path(d)
            main_f = self._write(
                base,
                "main.asm",
                "bits 64\n"
                "#macro emit(v) {\n"
                "    db v\n"
                "}\n"
                "section .text\n"
                "emit(0x42)\n",
            )
            p = self._run(d, "--emit-asm", str(main_f))
            self.assertEqual(p.returncode, 0, p.stderr)
            self.assertEqual(p.stdout, "bits 64\nsection . text\ndb 0x42\n")
            self.assertNotIn("#emit", p.stdout)


class TestLangOperandCategories(unittest.TestCase):
    """P27-M3 (ADR-0243 D1-D5 / TC-387): lang operand categories and predicates."""

    def _run(self, cwd: str, *args: str):
        return subprocess.run(
            [BINARY, "--no-config", *args],
            cwd=cwd,
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
        )

    def _write(self, base: Path, rel: str, text: str) -> Path:
        p = base / rel
        p.write_bytes((text).encode("utf-8"))
        return p

    def test_categories_compile_and_emit_bytes(self):
        with tempfile.TemporaryDirectory() as d:
            base = Path(d)
            main_f = self._write(
                base,
                "main.asm",
                "bits 64\n"
                "#macro load(dst: reg, src: mem, off: imm) {\n"
                "    mov dst, src\n"
                "    db off\n"
                "}\n"
                "section .text\n"
                "load(rax, [rbp - 8], 0x2A)\n"
                "load(R15, [rsi], 0x20 + 1)\n"
                "load(rax, fs:[rsi], 7)\n",
            )
            out = base / "o.bin"
            p = self._run(d, "-f", "bin", "-o", str(out), str(main_f))
            self.assertEqual(p.returncode, 0, p.stderr)
            self.assertEqual(
                out.read_bytes(),
                bytes.fromhex(
                    "48 8b 45 f8 2a "
                    "4c 8b 3e 21 "
                    "64 48 8b 06 07"
                ),
            )

    def test_predicates_compile_and_drive_bytes(self):
        with tempfile.TemporaryDirectory() as d:
            base = Path(d)
            main_f = self._write(
                base,
                "main.asm",
                "bits 64\n"
                "section .text\n"
                "#macro classify(x: tokens) {\n"
                "    #const r = is_reg(x)\n"
                "    #const m = is_mem(x)\n"
                "    #const i = is_imm(x)\n"
                "    db r, m, i\n"
                "}\n"
                "#const lit = is_mem([rax + (1 << 2)])\n"
                "#const num = is_imm(sym + 4)\n"
                "#const bad = is_reg(sym)\n"
                "#const seg_mem = is_mem(fs:[rsi])\n"
                "#var v = 5\n"
                "#const vv = is_imm(v)\n"
                "#if (is_reg(rax)) {\n"
                "    db 0x42\n"
                "} #else {\n"
                "    db 0\n"
                "}\n"
                "db lit, num, bad, seg_mem, vv\n"
                "classify(rax)\n"
                "classify([rbp - 8])\n"
                "classify(5)\n",
            )
            out = base / "o.bin"
            p = self._run(d, "-f", "bin", "-o", str(out), str(main_f))
            self.assertEqual(p.returncode, 0, p.stderr)
            self.assertEqual(
                out.read_bytes(),
                bytes([0x42, 1, 1, 0, 1, 1, 1, 0, 0, 0, 1, 0, 0, 0, 1]),
            )

    def _assert_category_error(
        self,
        base: Path,
        name: str,
        param_cls: str,
        arg: str,
        code: str,
        phrase: str,
        default: str | None = None,
    ):
        if default is None:
            signature = f"v: {param_cls}"
            call = f"need({arg})"
        else:
            signature = f"v: {param_cls} = {default}"
            call = "need()"
        f = self._write(
            base,
            name,
            "bits 64\n"
            f"#macro need({signature}) {{\n"
            "    db v\n"
            "}\n"
            "section .text\n"
            f"{call}\n",
        )
        p = self._run(base, "-f", "bin", "-o", str(base / "o.bin"), str(f))
        self.assertEqual(p.returncode, 1, f"{name}:\n{p.stderr}")
        self.assertIn(
            f"{name}:6:1: error[{code}]: parameter 'v' expects {phrase}",
            p.stderr,
            name,
        )

    def test_category_mismatch_diagnostics(self):
        with tempfile.TemporaryDirectory() as d:
            base = Path(d)
            cases = [
                ("reg_mem.asm", "reg", "[rbp - 8]", "EX064", "a register"),
                ("reg_imm.asm", "reg", "5", "EX064", "a register"),
                ("mem_reg.asm", "mem", "rax", "EX065", "a memory operand"),
                ("mem_imm.asm", "mem", "5", "EX065", "a memory operand"),
                ("mem_badseg.asm", "mem", "es:rax", "EX065", "a memory operand"),
                ("mem_trail.asm", "mem", "[rax] + 1", "EX065", "a memory operand"),
                ("imm_mem.asm", "imm", "[rax]", "EX066", "an immediate operand"),
                ("imm_reg.asm", "imm", "rax", "EX066", "an immediate operand"),
                ("imm_seg.asm", "imm", "es:[bx]", "EX066", "an immediate operand"),
                ("imm_comma.asm", "imm", "(1, 2)", "EX066", "an immediate operand"),
            ]
            for name, cls, arg, code, phrase in cases:
                with self.subTest(case=name):
                    self._assert_category_error(base, name, cls, arg, code, phrase)
            defaults = [
                ("def_reg.asm", "reg", "[rax]", "EX064", "a register"),
                ("def_mem.asm", "mem", "rax", "EX065", "a memory operand"),
                ("def_imm.asm", "imm", "[rax]", "EX066", "an immediate operand"),
            ]
            for name, cls, default, code, phrase in defaults:
                with self.subTest(case=name):
                    self._assert_category_error(
                        base, name, cls, "", code, phrase, default=default
                    )

    def test_nested_category_error_has_expansion_trace(self):
        with tempfile.TemporaryDirectory() as d:
            base = Path(d)
            f = self._write(
                base,
                "trace.asm",
                "bits 64\n"
                "#macro need_reg(v: reg) {\n"
                "    db v\n"
                "}\n"
                "#macro forward(x: tokens) {\n"
                "    need_reg(x)\n"
                "}\n"
                "section .text\n"
                "forward([rbp - 8])\n",
            )
            p = self._run(base, "-f", "bin", "-o", str(base / "o.bin"), str(f))
            self.assertEqual(p.returncode, 1)
            err = p.stderr
            self.assertIn(
                "trace.asm:6:5: error[EX064]: parameter 'v' expects a register",
                err,
            )
            inner = "trace.asm:6:5: note[EX015]: in expansion of #macro 'need_reg'"
            outer = "trace.asm:9:1: note[EX015]: in expansion of #macro 'forward'"
            self.assertIn(inner, err)
            self.assertIn(outer, err)
            self.assertLess(err.index(inner), err.index(outer))

    def test_operand_class_and_predicate_arity_errors(self):
        with tempfile.TemporaryDirectory() as d:
            base = Path(d)
            for cls in ("reg", "mem", "imm"):
                name = f"expr_{cls}.asm"
                f = self._write(base, name, f"#expr bad(v: {cls}) = v\n")
                p = self._run(base, "-f", "bin", "-o", str(base / "o.bin"), str(f))
                self.assertEqual(p.returncode, 1, cls)
                self.assertIn(
                    f"{name}:1:14: error[PA026]: operand parameter class "
                    f"'{cls}' is only allowed on #macro",
                    p.stderr,
                    cls,
                )
            preds = [
                ("is_reg()", "is_reg"),
                ("is_mem(1, 2)", "is_mem"),
                ("is_imm(1, 2)", "is_imm"),
            ]
            for call, name in preds:
                fname = f"pred_{name}.asm"
                f = self._write(base, fname, f"#const a = {call}\n")
                p = self._run(base, "-f", "bin", "-o", str(base / "o.bin"), str(f))
                self.assertEqual(p.returncode, 1, name)
                self.assertIn(
                    f"{fname}:1:12: error[EX067]: {name}() expects one operand",
                    p.stderr,
                    name,
                )

            var_f = self._write(
                base,
                "varargs.asm",
                "bits 64\n"
                "#macro check(xs...) {\n"
                "    #const c = is_reg(xs)\n"
                "    db c\n"
                "}\n"
                "section .text\n"
                "check(1, 2)\n",
            )
            p = self._run(base, "-f", "bin", "-o", str(base / "o.bin"), str(var_f))
            self.assertEqual(p.returncode, 1)
            self.assertIn(
                "varargs.asm:3:16: error[EX067]: is_reg() expects one operand",
                p.stderr,
            )
            self.assertIn(
                "varargs.asm:7:1: note[EX015]: in expansion of #macro 'check'",
                p.stderr,
            )


INLINE_TEST_CLASSES = [
    TestDefine,
    TestMacro,
    TestConditional,
    TestExpression,
    TestRepetition,
    TestString,
    TestErrors,
    TestListing,
    TestAssemble,
    TestDialectCli,
    TestTimes,
    TestDefaultFrontend,
    TestDiagSourceMap,
    TestLexSourceMap,
    TestMacroDefinitionNote,
    TestListingChain,
    TestDwarfDebugInfo,
    TestMachoDebugInfo,
    TestWinDebugInfo,
    TestWarningErrorPolicy,
    TestReadBuffer,
    TestInputLineLimits,
    TestOptimizeFlag,
    TestNasmSyntax,
    TestMasmSyntax,
    TestReportCommand,
    TestColorTheme,
    TestLangIncludeAndDeps,
    TestLangImportNamespaces,
    TestLangMacroExpansionChain,
    TestLangOperandCategories,
]


# ============================================================================
# Golden 测试用例的描述与动态生成
# ============================================================================

# 全部运行期临时产物都以该前缀落在 GOLDEN_DIR 下。Windows 上子进程刚退出时
# 文件句柄可能尚未完全释放，`unlink()` 有极小概率失败；崩溃或 Ctrl-C 中断时
# 更是必然残留。因此：删除一律走 `_remove_temp()`（重试 + 不抛），并在进出
# golden 类时各清扫一次，残留不跨轮次累积。
TEMP_PREFIX = "_temp_"

# Shard workers must not sweep: a sweep would delete a sibling shard's
# in-flight temporary file (see the --jobs block below).
SWEEP_ENABLED = True


def _remove_temp(path: Path) -> None:
    """删除临时文件；瞬时失败重试一次，彻底失败也不抛。"""
    for attempt in range(2):
        try:
            path.unlink(missing_ok=True)
            return
        except OSError:
            if attempt == 0:
                time.sleep(0.05)


def sweep_stale_temp_files() -> int:
    """清扫 GOLDEN_DIR 下遗留的临时产物，返回删除条数。"""
    if not SWEEP_ENABLED:
        return 0
    removed = 0
    for path in GOLDEN_DIR.glob(f"{TEMP_PREFIX}*"):
        try:
            path.unlink()
            removed += 1
        except OSError:
            pass
    return removed


def _explicit_mode(args) -> bool:
    """args 里是否已经点名了方言或执行模式（ADR-0260 D4）。"""
    for a in args or ():
        if a in MODE_ARGS or a.startswith("--syntax") or a.startswith("--emit-doc"):
            return True
    return False


def _with_preproc_default(args) -> list[str]:
    """golden 用例比的是 NASM 方言的预处理文本：没点名方言就补 `--syntax=nasm -E`。"""
    args = list(args or [])
    if _explicit_mode(args):
        return args
    return ["--syntax=nasm", "-E", *args]


def _make_golden_pass_method(
    case_relpath: str,
    expected_relpath: str,
    args: list[str] | None = None,
    args_post: list[str] | None = None,
    use_stdin: bool = False,
    normalize_prefix: str | None = None,
    env_name: str | None = None,
    env_value: str | None = None,
    working_dir: Path | None = None,
    capture_stdout: bool = False,
    hex_output: bool = False,
) -> Callable[[unittest.TestCase], None]:
    """生成一个 golden 通过测试方法。"""

    def test_golden_pass(self: unittest.TestCase) -> None:
        assert BINARY is not None, "BINARY 未初始化"

        case_path = GOLDEN_DIR / case_relpath
        expected_path = GOLDEN_DIR / expected_relpath
        temp_out = GOLDEN_DIR / f"_temp_{os.urandom(8).hex()}.tmp"

        try:
            environ = os.environ.copy()
            if env_name is not None:
                environ[env_name] = env_value or ""

            cmd_args = [BINARY]
            cmd_args.extend(_with_preproc_default(args))
            if not capture_stdout:
                cmd_args.extend(["-o", str(temp_out)])
            if use_stdin:
                cmd_args.append("-")
            else:
                cmd_args.append(str(case_path))
            cmd_args.extend(args_post or [])

            cwd = str(working_dir) if working_dir else str(GOLDEN_DIR)

            if use_stdin:
                input_text = case_path.read_bytes()
                proc = subprocess.run(
                    cmd_args,
                    input=input_text,
                    capture_output=True,
                    cwd=cwd,
                    env=environ,
                )
            else:
                proc = subprocess.run(
                    cmd_args,
                    capture_output=True,
                    cwd=cwd,
                    env=environ,
                )

            self.assertEqual(
                proc.returncode,
                0,
                f"tatum 退出码 {proc.returncode}\nstderr:\n{proc.stderr.decode('utf-8', errors='replace')}",
            )

            if capture_stdout:
                actual = _normalize_line_endings(proc.stdout.decode("utf-8", errors="replace"))
            else:
                temp_residue = Path(str(temp_out) + ".tmp")
                self.assertFalse(
                    temp_residue.exists(),
                    f"临时文件残留: {temp_residue}",
                )
                if hex_output:
                    actual = _file_to_hex(temp_out)
                    expected_raw = expected_path.read_text(encoding="utf-8", errors="replace")
                    expected_clean = re.sub(r"[ \t\r\n]+", "", expected_raw).lower()
                    self.assertEqual(actual, expected_clean, f"二进制输出不匹配: {case_relpath}")
                    return
                else:
                    actual = _read_normalized_text(temp_out)

            expected = _read_normalized_text(expected_path)

            if normalize_prefix is not None:
                # Windows: 先把实际输出中的反斜杠归一化为正斜杠，再替换前缀
                actual = actual.replace("\\", "/")
                normalized_prefix = normalize_prefix.replace("\\", "/")
                actual = _replace_prefix(actual, normalized_prefix, "<root>")
                expected = _replace_prefix(expected, normalized_prefix, "<root>")

            self.assertEqual(actual, expected, f"输出不匹配: {case_relpath}")
        finally:
            _remove_temp(temp_out)

    return test_golden_pass


def _make_golden_fail_method(
    case_relpath: str,
    expected_regex: str,
    args: list[str] | None = None,
    expect_rc: int | None = None,
    use_stdin: bool = False,
    expected_stdout_relpath: str | None = None,
    expect_empty_stdout: bool = False,
    working_dir: Path | None = None,
) -> Callable[[unittest.TestCase], None]:
    """生成一个 golden 失败测试方法。"""

    def test_golden_fail(self: unittest.TestCase) -> None:
        assert BINARY is not None, "BINARY 未初始化"

        case_path = GOLDEN_DIR / case_relpath

        environ = os.environ.copy()
        cmd_args = [BINARY]
        cmd_args.extend(_with_preproc_default(args))
        if use_stdin:
            cmd_args.append("-")
        else:
            cmd_args.append(str(case_path))

        cwd = str(working_dir) if working_dir else str(GOLDEN_DIR)

        if use_stdin:
            input_text = case_path.read_bytes()
            proc = subprocess.run(
                cmd_args,
                input=input_text,
                capture_output=True,
                cwd=cwd,
                env=environ,
            )
        else:
            proc = subprocess.run(
                cmd_args,
                capture_output=True,
                cwd=cwd,
                env=environ,
            )

        if expect_rc is None:
            self.assertNotEqual(
                proc.returncode,
                0,
                f"预期失败但 tatum 退出码为 0\nstdout:\n{proc.stdout.decode('utf-8', errors='replace')}\nstderr:\n{proc.stderr.decode('utf-8', errors='replace')}",
            )
        else:
            self.assertEqual(
                proc.returncode,
                expect_rc,
                f"预期退出码 {expect_rc}, 实际得到 {proc.returncode}\nstderr:\n{proc.stderr.decode('utf-8', errors='replace')}",
            )

        stderr_text = proc.stderr.decode("utf-8", errors="replace")
        self.assertRegex(stderr_text, re.compile(expected_regex, re.MULTILINE))

        if expected_stdout_relpath is not None:
            expected_stdout_path = GOLDEN_DIR / expected_stdout_relpath
            actual_stdout = _normalize_line_endings(proc.stdout.decode("utf-8", errors="replace"))
            expected_stdout = _read_normalized_text(expected_stdout_path)
            self.assertEqual(actual_stdout, expected_stdout, "stdout 不匹配")

        if expect_empty_stdout:
            self.assertEqual(
                proc.stdout.decode("utf-8", errors="replace"),
                "",
                "预期 stdout 为空",
            )

    return test_golden_fail


def generate_golden_test_class() -> type[unittest.TestCase]:
    """动态生成包含全部 golden 用例的测试类。"""
    tests: dict[str, Callable] = {}

    # ------------------------------
    # 基础正常用例：GOLDEN_CASES 循环
    # ------------------------------
    basic_cases = [
        "define_basic", "define_param", "xdefine", "assign", "icase", "concat",
        "escape", "comment", "comment_block", "comment_block_scope", "undef",
        "continuation", "include_rel", "if_basic", "if_nested", "ifdef",
        "ifidn", "iftypes", "macro_basic", "macro_args", "macro_local",
        "macro_local_name", "macro_rotate", "macro_rep", "macro_rep_nested",
        "macro_nested", "macro_empty_arg", "ctx_stack", "macro_imacro",
        "macro_range", "str_defstr", "str_deftok", "str_strcat", "str_strlen",
        "str_substr", "str_str", "define_paren_zero", "macro_rmacro",
        "macro_name_refs", "macro_label_prefix", "macro_exitmacro",
        "macro_default_expr", "macro_label_call", "exit_cond_cleanup",
        "namespace", "unmacro", "macro_overload", "macro_label_chain",
    ]
    for name in basic_cases:
        method = _make_golden_pass_method(
            f"cases/{name}.asm",
            f"expected/{name}.asm",
        )
        method_name = f"test_pass_{name}"
        method.__name__ = method_name
        tests[method_name] = method

    # 各种注释相关用例
    tests["test_pass_comment_block_keep"] = _make_golden_pass_method(
        "cases/comment_block_keep.asm",
        "expected/comment_block_keep.asm",
    )
    tests["test_pass_comment_keep_line"] = _make_golden_pass_method(
        "cases/comment_keep_line.asm",
        "expected/comment_keep_line.asm",
    )
    tests["test_pass_comment_drop_line"] = _make_golden_pass_method(
        "cases/comment_drop_line.asm",
        "expected/comment_drop_line.asm",
    )
    tests["test_pass_comment_keep_block"] = _make_golden_pass_method(
        "cases/comment_keep_block.asm",
        "expected/comment_keep_block.asm",
    )
    tests["test_pass_comment_drop_block"] = _make_golden_pass_method(
        "cases/comment_drop_block.asm",
        "expected/comment_drop_block.asm",
    )
    tests["test_pass_comment_priority_keep"] = _make_golden_pass_method(
        "cases/comment_priority_keep.asm",
        "expected/comment_priority_keep.asm",
        args=["--comment-priority=keep"],
    )

    # 嵌套注释
    tests["test_pass_comment_nesting_default"] = _make_golden_pass_method(
        "cases/comment_nesting.asm",
        "expected/comment_nesting_off.asm",
    )
    tests["test_pass_comment_nesting_cli"] = _make_golden_pass_method(
        "cases/comment_nesting.asm",
        "expected/comment_nesting_on.asm",
        args=["--comment-nesting=on"],
    )
    tests["test_pass_comment_nesting_config"] = _make_golden_pass_method(
        "cases/comment_nesting.asm",
        "expected/comment_nesting_on.asm",
        args=[f"--config={GOLDEN_DIR / 'configdir' / 'comment_nesting.jsonc'}"],
    )

    # 空白保留
    tests["test_pass_whitespace_preserve"] = _make_golden_pass_method(
        "cases/whitespace_preserve.asm",
        "expected/whitespace_preserve.asm",
        args=["--whitespace=preserve"],
    )
    tests["test_pass_config_whitespace_preserve"] = _make_golden_pass_method(
        "cases/whitespace_preserve.asm",
        "expected/whitespace_preserve.asm",
        args=[f"--config={GOLDEN_DIR / 'configdir' / 'whitespace_preserve.jsonc'}"],
    )
    tests["test_pass_empty_ws_keep"] = _make_golden_pass_method(
        "cases/empty_ws.asm",
        "expected/empty_ws_keep.asm",
        args=["--whitespace=preserve", "--empty-ws=keep"],
    )
    tests["test_pass_empty_ws_drop"] = _make_golden_pass_method(
        "cases/empty_ws.asm",
        "expected/empty_ws_drop.asm",
        args=["--whitespace=preserve", "--empty-ws=drop"],
    )
    tests["test_pass_config_empty_ws_drop"] = _make_golden_pass_method(
        "cases/empty_ws.asm",
        "expected/empty_ws_drop.asm",
        args=[f"--config={GOLDEN_DIR / 'configdir' / 'empty_ws.jsonc'}"],
    )

    # show-config
    tests["test_pass_show_config_default"] = _make_golden_pass_method(
        "", "expected/show_config_default.json",
        args=["--show-config=default"],
        capture_stdout=True,
    )
    tests["test_pass_show_config_actual_default"] = _make_golden_pass_method(
        "", "expected/show_config_default.json",
        args=["--show-config=actual", "--no-config"],
        capture_stdout=True,
    )
    tests["test_pass_show_config_actual_merged"] = _make_golden_pass_method(
        "", "expected/show_config_actual.json",
        args=[
            "--show-config=actual",
            f"--config={GOLDEN_DIR / 'configdir' / 'show_config_actual.jsonc'}",
            "--whitespace=preserve",
            "--empty-ws=drop",
            "--comment-priority=keep",
            "--comment-nesting=off",
            "--max-depth=64",
            "--max-rep=1000",
        ],
        capture_stdout=True,
    )

    # max-limits
    tests["test_pass_max_rep_cli"] = _make_golden_pass_method(
        "cases/max_limits.asm",
        "expected/max_limits.asm",
        args=["--max-rep=5"],
    )
    tests["test_pass_max_rep_config"] = _make_golden_pass_method(
        "cases/max_limits.asm",
        "expected/max_limits.asm",
        args=[f"--config={GOLDEN_DIR / 'configdir' / 'max_rep.jsonc'}"],
    )

    # include 路径
    tests["test_pass_include_path"] = _make_golden_pass_method(
        "cases/include_path.asm",
        "expected/include_path.asm",
        args=[f"-I{GOLDEN_DIR / 'cases' / 'libdir'}"],
    )
    tests["test_pass_include_macro"] = _make_golden_pass_method(
        "cases/include_macro.asm",
        "expected/include_macro.asm",
        args=[f"-I{GOLDEN_DIR / 'cases' / 'libdir'}"],
    )
    tests["test_pass_pathsearch"] = _make_golden_pass_method(
        "cases/pathsearch.asm",
        "expected/pathsearch.asm",
        args=[f"-I{GOLDEN_DIR / 'cases' / 'libdir'}"],
    )

    # 环境变量
    tests["test_pass_cond_env"] = _make_golden_pass_method(
        "cases/cond_env.asm",
        "expected/cond_env.asm",
        env_name="TATUM_TEST_ENV",
        env_value="1",
    )
    tests["test_pass_cond_env_empty"] = _make_golden_pass_method(
        "cases/cond_env_empty.asm",
        "expected/cond_env_empty.asm",
        env_name="TATUM_TEST_EMPTY_ENV",
        env_value="",
    )

    # 自定义前缀
    tests["test_pass_prefix"] = _make_golden_pass_method(
        "cases/prefix.asm",
        "expected/prefix.asm",
        args=["-p!"],
    )

    # include 绝对路径：动态替换 @GOLDEN_DIR@ 后临时生成
    def _gen_test_include_abs(self):
        include_abs_in = GOLDEN_DIR / "cases" / "include_abs.asm.in"
        include_abs_content = include_abs_in.read_text(encoding="utf-8")
        include_abs_content = include_abs_content.replace("@GOLDEN_DIR@", str(GOLDEN_DIR).replace("\\", "/"))
        temp_include_abs = GOLDEN_DIR / f"_temp_inc_abs_{os.urandom(8).hex()}.asm"
        temp_include_abs.write_text(include_abs_content, encoding="utf-8")
        temp_out = GOLDEN_DIR / f"_temp_out_{os.urandom(8).hex()}.tmp"
        try:
            assert BINARY is not None, "BINARY 未初始化"
            proc = subprocess.run(
                [BINARY, "--syntax=nasm", "-E", "-o", str(temp_out), str(temp_include_abs)],
                capture_output=True,
                cwd=str(GOLDEN_DIR),
            )
            self.assertEqual(proc.returncode, 0, f"退出码 {proc.returncode}\nstderr:\n{proc.stderr.decode('utf-8', errors='replace')}")
            actual = _read_normalized_text(temp_out)
            expected = _read_normalized_text(GOLDEN_DIR / "expected" / "include_abs.asm")
            self.assertEqual(actual, expected, "输出不匹配")
        finally:
            _remove_temp(temp_include_abs)
            _remove_temp(temp_out)
    tests["test_pass_include_abs"] = _gen_test_include_abs

    # 命令行 -D
    tests["test_pass_cmdline_define"] = _make_golden_pass_method(
        "cases/cmdline_define.asm",
        "expected/cmdline_define.asm",
        args=["-DWITHDEF=123"],
    )
    tests["test_pass_cmdline_define_long"] = _make_golden_pass_method(
        "cases/cmdline_define.asm",
        "expected/cmdline_define.asm",
        args=["--define=WITHDEF=123"],
    )
    tests["test_pass_cmdline_define_abbrev"] = _make_golden_pass_method(
        "cases/cmdline_define.asm",
        "expected/cmdline_define.asm",
        args=["--def=WITHDEF=123"],
    )
    tests["test_pass_include_long"] = _make_golden_pass_method(
        "cases/include_path.asm",
        "expected/include_path.asm",
        args=[f"--include={GOLDEN_DIR / 'cases' / 'libdir'}"],
    )

    # stdin
    tests["test_pass_cmdline_stdin"] = _make_golden_pass_method(
        "cases/define_basic.asm",
        "expected/define_basic.asm",
        use_stdin=True,
    )

    # 参数排列
    tests["test_pass_cmdline_permute"] = _make_golden_pass_method(
        "cases/cmdline_define.asm",
        "expected/cmdline_define.asm",
        args_post=["-DWITHDEF=123"],
    )

    # 行标记
    tests["test_pass_line_markers"] = _make_golden_pass_method(
        "cases/line_markers.asm",
        "expected/line_markers.asm",
        args=["--line-markers"],
        normalize_prefix=str(GOLDEN_DIR),
    )
    tests["test_pass_rep_line_markers"] = _make_golden_pass_method(
        "cases/rep_line_markers.asm",
        "expected/rep_line_markers.asm",
        args=["--line-markers"],
        normalize_prefix=str(GOLDEN_DIR),
    )

    # 替换已存在输出文件：先预写 stale 内容到目标输出路径，再运行 tatum
    def _gen_test_preexist(self):
        assert BINARY is not None, "BINARY 未初始化"
        case_path = GOLDEN_DIR / "cases" / "define_basic.asm"
        expected_path = GOLDEN_DIR / "expected" / "define_basic.asm"
        temp_out = GOLDEN_DIR / f"_temp_preexist_{os.urandom(8).hex()}.out"
        temp_out.write_text("stale\n", encoding="utf-8")
        try:
            proc = subprocess.run(
                [BINARY, "--syntax=nasm", "-E", "-o", str(temp_out), str(case_path)],
                capture_output=True,
                cwd=str(GOLDEN_DIR),
            )
            self.assertEqual(proc.returncode, 0, f"退出码 {proc.returncode}\nstderr:\n{proc.stderr.decode('utf-8', errors='replace')}")
            actual = _read_normalized_text(temp_out)
            expected = _read_normalized_text(expected_path)
            self.assertEqual(actual, expected, "输出不匹配（预存文件替换失败）")
        finally:
            _remove_temp(temp_out)
    tests["test_pass_cli_replace_existing"] = _gen_test_preexist

    # 配置文件相关
    tests["test_pass_config_file"] = _make_golden_pass_method(
        "cases/config_comment.asm",
        "expected/config_comment.asm",
        args=[f"--config={GOLDEN_DIR / 'configdir' / 'tatum.jsonc'}"],
    )
    tests["test_pass_config_default"] = _make_golden_pass_method(
        "cases/config_comment.asm",
        "expected/config_comment.asm",
        working_dir=GOLDEN_DIR / "configdir",
    )
    tests["test_pass_config_cli_comment"] = _make_golden_pass_method(
        "cases/config_comment.asm",
        "expected/config_comment_cli.asm",
        args=[
            f"--config={GOLDEN_DIR / 'configdir' / 'tatum.jsonc'}",
            "--comment=/",
        ],
    )
    tests["test_pass_config_no_config"] = _make_golden_pass_method(
        "cases/define_basic.asm",
        "expected/define_basic.asm",
        args=["--no-config"],
        working_dir=GOLDEN_DIR / "configdir",
    )

    # lang 前端
    tests["test_pass_lang_basic"] = _make_golden_pass_method(
        "cases/lang_basic.ttm",
        "expected/lang_basic.asm",
        args=["--emit-asm"],
    )
    tests["test_pass_lang_bin"] = _make_golden_pass_method(
        "cases/lang_bin.asm",
        "expected/lang_bin.hex",
        args=["--syntax=tatum"],
        hex_output=True,
    )
    tests["test_pass_lang_facilities"] = _make_golden_pass_method(
        "cases/lang_facilities.asm",
        "expected/lang_facilities.hex",
        args=["--syntax=tatum"],
        hex_output=True,
    )
    tests["test_pass_lang_cli_default_asm"] = _make_golden_pass_method(
        "cases/lang_basic.ttm",
        "expected/lang_basic.hex",
        args=["--syntax=tatum"],
        hex_output=True,
    )
    tests["test_pass_lang_cli_branch_auto"] = _make_golden_pass_method(
        "cases/lang_branch.asm",
        "expected/lang_branch_auto.hex",
        args=["--syntax=tatum"],
        hex_output=True,
    )
    tests["test_pass_lang_cli_branch_none"] = _make_golden_pass_method(
        "cases/lang_branch.asm",
        "expected/lang_branch_none.hex",
        args=["--syntax=tatum", "--branch-relax=none"],
        hex_output=True,
    )

    # ------------------------------
    # 失败用例：全部 GOLDEN_FAIL_CASES
    # ------------------------------
    fail_specs = [
        ("fail_divzero", "division by zero"),
        ("fail_param_range", "out of range"),
        ("fail_unknown_directive", "unknown directive"),
        ("fail_argcount", "expects 2 argument"),
        ("fail_include", "not found"),
        ("fail_endif_unmatched", "without matching"),
        ("fail_elif_without_if", "without matching"),
        ("fail_unterminated_if", "unterminated conditional block"),
        ("fail_user_error", "missing config"),
        ("fail_if_divzero", "division by zero"),
        ("fail_macro_unterminated", "unterminated %macro"),
        ("fail_macro_argcount", "expects 2 argument"),
        ("fail_rotate_no_macro", "outside of a macro"),
        ("fail_local_outside", "outside of a macro"),
        ("fail_local_dup", "already declared"),
        ("fail_ifenv_args", "environment variable name"),
        ("fail_exitrep", "outside of a %rep"),
        ("fail_rep_unterminated", "unterminated %rep"),
        ("fail_macro_param_range", "out of range"),
        ("fail_endmacro_orphan", "without matching"),
        ("fail_rep_negative", "negative iteration count"),
        ("fail_rep_too_large", "exceeds limit"),
        ("fail_macro_recursive", "recursive invocation"),
        ("fail_pop_empty", "without matching %push"),
        ("fail_repl_empty", "without matching %push"),
        ("fail_macro_range", "invalid parameter range"),
        ("fail_macro_defaults", "too many default values"),
        ("fail_macro_min_args", "expects between 2 and 3 argument"),
        ("fail_defstr_name", "requires a macro name"),
        ("fail_str_argtype", "expects a string constant"),
        ("fail_strcat_type", "is not a string constant"),
        ("fail_paren_zero_args", "expects 0 argument"),
        ("fail_rmacro_depth", "depth exceeds"),
        ("fail_exitmacro", "outside of a macro"),
        ("fail_default_param_range", "out of range"),
        ("fail_define_dup_param", "duplicate parameter name"),
        ("fail_pathsearch", "not found"),
        ("fail_depend", "depend file"),
        ("fail_unmacro_args", "requires a macro name"),
        ("fail_ifmacro_args", "expects exactly one macro name"),
        ("fail_macro_overload_overlap", "overlaps existing definition"),
        ("fail_macro_overload_nomatch", "no overload of macro"),
        ("fail_macro_overload_case", "must agree on case sensitivity"),
    ]
    for name, regex in fail_specs:
        method = _make_golden_fail_method(f"fail_cases/{name}.asm", regex)
        method_name = f"test_fail_{name}"
        method.__name__ = method_name
        tests[method_name] = method

    # 失败位置格式。诊断码是必需契约（ADR-0056 D9），这里连码一起钉住：
    # 位置、码、消息三者在同一行，任一处回退都会红。
    tests["test_fail_location"] = _make_golden_fail_method(
        "fail_cases/fail_unknown_directive.asm",
        r"fail_unknown_directive\.asm:1:1: error\[PP070\]: unknown directive",
    )

    # fail_fatal
    tests["test_fail_fatal"] = _make_golden_fail_method(
        "fail_cases/fail_fatal.asm",
        r"stop here",
        expected_stdout_relpath="fail_cases/fail_fatal.stdout",
        expect_rc=1,
    )

    # fail_ifdef_badarg
    tests["test_fail_ifdef_badarg"] = _make_golden_fail_method(
        "fail_cases/fail_ifdef_badarg.asm",
        r"expects exactly one macro name",
    )

    # 各种 CLI 参数非法用例
    tests["test_fail_cli_comment_priority_invalid"] = _make_golden_fail_method(
        "cases/define_basic.asm",
        r"invalid comment priority",
        args=["--comment-priority=bogus"],
        expect_rc=2,
    )
    tests["test_fail_cli_comment_nesting_invalid"] = _make_golden_fail_method(
        "cases/define_basic.asm",
        r"invalid comment nesting mode",
        args=["--comment-nesting=bogus"],
        expect_rc=2,
    )
    tests["test_fail_cli_whitespace_invalid"] = _make_golden_fail_method(
        "cases/define_basic.asm",
        r"invalid whitespace mode",
        args=["--whitespace=bogus"],
        expect_rc=2,
    )
    tests["test_fail_cli_empty_ws_invalid"] = _make_golden_fail_method(
        "cases/define_basic.asm",
        r"invalid empty whitespace mode",
        args=["--empty-ws=bogus"],
        expect_rc=2,
    )
    tests["test_fail_cli_show_config_invalid"] = _make_golden_fail_method(
        "cases/define_basic.asm",
        r"invalid show-config",
        args=["--show-config=bogus"],
        expect_rc=2,
    )
    tests["test_fail_max_rep_exceeded"] = _make_golden_fail_method(
        "fail_cases/fail_rep_too_large.asm",
        r"exceeds limit",
        args=["--max-rep=10"],
    )
    tests["test_fail_max_depth_cli"] = _make_golden_fail_method(
        "fail_cases/fail_rmacro_depth.asm",
        r"depth exceeds",
        args=["--max-depth=1"],
    )
    tests["test_fail_max_include_cli"] = _make_golden_fail_method(
        "fail_cases/fail_include_depth.asm",
        r"nesting exceeds",
        args=["--max-include=1"],
    )
    tests["test_fail_cli_max_rep_invalid"] = _make_golden_fail_method(
        "cases/define_basic.asm",
        r"invalid max-rep",
        args=["--max-rep=0"],
        expect_rc=2,
    )
    tests["test_fail_cli_max_depth_invalid"] = _make_golden_fail_method(
        "cases/define_basic.asm",
        r"invalid max-depth",
        args=["--max-depth=abc"],
        expect_rc=2,
    )
    tests["test_fail_cli_max_include_invalid"] = _make_golden_fail_method(
        "cases/define_basic.asm",
        r"invalid max-include",
        args=["--max-include=-1"],
        expect_rc=2,
    )
    tests["test_fail_cli_unknown_option"] = _make_golden_fail_method(
        "cases/cmdline_define.asm",
        r"unrecognized option",
        args=["--bogus"],
    )
    tests["test_fail_cli_duplicate_output"] = _make_golden_fail_method(
        "cases/cmdline_define.asm",
        r"duplicate output option",
        args=["-o", "/tmp/dup1", "-o", "/tmp/dup2"],
        expect_rc=2,
    )
    tests["test_fail_cli_empty_output"] = _make_golden_fail_method(
        "cases/cmdline_define.asm",
        r"empty output file name",
        args=["--output="],
        expect_rc=2,
    )

    # 同一文件输入输出：先复制源文件到临时路径，输入输出完全相同
    def _gen_test_same_file(self):
        assert BINARY is not None, "BINARY 未初始化"
        orig_src = GOLDEN_DIR / "cases" / "define_basic.asm"
        temp_both = GOLDEN_DIR / f"_temp_same_{os.urandom(8).hex()}.asm"
        import shutil
        shutil.copy2(orig_src, temp_both)
        try:
            proc = subprocess.run(
                [BINARY, "-o", str(temp_both), str(temp_both)],
                capture_output=True,
                cwd=str(GOLDEN_DIR),
            )
            self.assertNotEqual(proc.returncode, 0, f"预期失败但退出码为 0\nstdout:\n{proc.stdout.decode('utf-8', errors='replace')}\nstderr:\n{proc.stderr.decode('utf-8', errors='replace')}")
            self.assertRegex(
                proc.stderr.decode("utf-8", errors="replace"),
                re.compile(r"input and output are the same file", re.MULTILINE),
            )
            # 验证源文件未被修改
            after = temp_both.read_bytes()
            before = orig_src.read_bytes()
            self.assertEqual(before, after, "源文件被修改了！")
        finally:
            _remove_temp(temp_both)
    tests["test_fail_cli_same_file"] = _gen_test_same_file

    # 输出目录不可写
    tests["test_fail_cli_output_unwritable"] = _make_golden_fail_method(
        "cases/define_basic.asm",
        r"cannot write output file",
        args=["-o", str(GOLDEN_DIR)],
        expect_rc=1,
    )

    tests["test_fail_cli_invalid_define"] = _make_golden_fail_method(
        "cases/cmdline_define.asm",
        r"invalid macro name",
        args=["-D1FOO=1"],
        expect_rc=1,
    )
    tests["test_fail_cli_prefix_multichar"] = _make_golden_fail_method(
        "cases/define_basic.asm",
        r"invalid prefix character",
        args=["-pab"],
        expect_rc=2,
    )
    tests["test_fail_cli_prefix_alnum"] = _make_golden_fail_method(
        "cases/define_basic.asm",
        r"invalid prefix character",
        args=["-p1"],
        expect_rc=2,
    )
    tests["test_fail_prefix_unknown"] = _make_golden_fail_method(
        "fail_cases/fail_prefix_unknown.asm",
        r"unknown directive.*bogus",
        args=["-p!"],
        expect_rc=1,
    )
    tests["test_fail_cli_depend_stdin"] = _make_golden_fail_method(
        "cases/define_basic.asm",
        r"dependency output requires an output file",
        args=["-M"],
        use_stdin=True,
        expect_rc=2,
    )
    tests["test_fail_depend_error"] = _make_golden_fail_method(
        "fail_cases/fail_include.asm",
        r"not found",
        args=["--syntax=nasm", "-M"],
        expect_rc=1,
        expect_empty_stdout=True,
    )

    # 配置文件错误
    tests["test_fail_config_missing"] = _make_golden_fail_method(
        "cases/define_basic.asm",
        r"cannot open configuration file",
        args=["--config=no_such_config.jsonc"],
        expect_rc=2,
    )
    tests["test_fail_config_bad"] = _make_golden_fail_method(
        "cases/define_basic.asm",
        r"unknown key",
        args=[f"--config={GOLDEN_DIR / 'configdir' / 'bad.jsonc'}"],
        expect_rc=2,
    )
    tests["test_fail_config_bad_default"] = _make_golden_fail_method(
        "cases/define_basic.asm",
        r"invalid directive prefix character",
        working_dir=GOLDEN_DIR / "configdir_bad",
        expect_rc=2,
    )
    tests["test_fail_config_conflict"] = _make_golden_fail_method(
        "cases/define_basic.asm",
        r"mutually exclusive",
        args=[f"--config={GOLDEN_DIR / 'configdir' / 'tatum.jsonc'}", "--no-config"],
        expect_rc=2,
    )
    tests["test_fail_cli_comment_invalid"] = _make_golden_fail_method(
        "cases/define_basic.asm",
        r"invalid comment character",
        args=["--comment=ab"],
        expect_rc=2,
    )
    tests["test_fail_config_same_char"] = _make_golden_fail_method(
        "cases/define_basic.asm",
        r"must differ",
        args=[f"--config={GOLDEN_DIR / 'configdir' / 'tatum.jsonc'}", "--comment=!"],
        expect_rc=2,
    )

    # lang 前端失败用例
    tests["test_fail_lang_align_invalid"] = _make_golden_fail_method(
        "fail_cases/lang_align_invalid.asm",
        r"align argument must be a positive power of two",
        args=["--syntax=tatum"],
    )
    tests["test_fail_lang_cli_emit_without_lang"] = _make_golden_fail_method(
        "cases/lang_basic.ttm",
        r"and --emit-asm are mutually exclusive",
        args=["--syntax=nasm", "-E", "--emit-asm"],
        expect_rc=2,
    )
    tests["test_fail_lang_cli_invalid_frontend"] = _make_golden_fail_method(
        "cases/lang_basic.ttm",
        r"unrecognized option",
        args=["--frontend=lang"],
        expect_rc=2,
    )
    tests["test_fail_lang_cli_dependencies"] = _make_golden_fail_method(
        "cases/lang_basic.ttm",
        r"--dependencies and --emit-asm are mutually exclusive",
        args=["--emit-asm", "-M"],
        expect_rc=2,
    )
    tests["test_fail_lang_redefinition"] = _make_golden_fail_method(
        "fail_cases/lang_redefinition.ttm",
        r"redefinition of .a.",
        args=["--emit-asm"],
        expect_rc=1,
    )
    tests["test_fail_lang_break_outside"] = _make_golden_fail_method(
        "fail_cases/lang_break_outside.ttm",
        r"#break outside loop",
        args=["--emit-asm"],
        expect_rc=1,
    )
    tests["test_fail_lang_trace"] = _make_golden_fail_method(
        "fail_cases/lang_trace.ttm",
        r"in expansion of #macro .inner.",
        args=["--emit-asm"],
        expect_rc=1,
    )
    tests["test_fail_lang_asm_undefined"] = _make_golden_fail_method(
        "fail_cases/lang_asm_undefined.asm",
        r"undefined symbol .nowhere.",
        args=["--syntax=tatum"],
        expect_rc=1,
    )
    tests["test_fail_lang_asm_duplicate"] = _make_golden_fail_method(
        "fail_cases/lang_asm_duplicate.asm",
        r"duplicate symbol .x.",
        args=["--syntax=tatum"],
        expect_rc=1,
    )
    tests["test_fail_lang_asm_range"] = _make_golden_fail_method(
        "fail_cases/lang_asm_range.asm",
        r"out of range for db",
        args=["--syntax=tatum"],
        expect_rc=1,
    )
    tests["test_fail_lang_asm_insn"] = _make_golden_fail_method(
        "fail_cases/lang_asm_insn.asm",
        r"unsupported instruction .xtest.",
        args=["--syntax=tatum"],
        expect_rc=1,
    )

    # 组装动态类。进出类各清扫一次临时产物：清理逻辑本身失败（句柄未释放）
    # 或上一轮被中断时，残留不会跨轮次累积。
    def setUpClass(cls) -> None:  # noqa: N802 - unittest 约定的驼峰名
        swept = sweep_stale_temp_files()
        if swept:
            sys.stdout.write(f"\n[清扫] 删除上一轮遗留的临时文件 {swept} 个\n")

    def tearDownClass(cls) -> None:  # noqa: N802
        sweep_stale_temp_files()

    tests["setUpClass"] = classmethod(setUpClass)
    tests["tearDownClass"] = classmethod(tearDownClass)

    klass = type("TestGolden", (unittest.TestCase,), tests)
    return klass


# ============================================================================
# 测试运行器基础设施
# ============================================================================

class _WritelnStream:
    """包装缺少 writeln 的文本流，补齐 unittest 3.13+ 所需的 writeln。"""

    def __init__(self, stream):
        self._stream = stream

    def write(self, s: str) -> int:
        return self._stream.write(s)

    def writeln(self, s: str = "") -> None:
        self._stream.write(s + "\n")

    def flush(self) -> None:
        self._stream.flush()

    def isatty(self) -> bool:
        return self._stream.isatty()

    def __getattr__(self, name):
        return getattr(self._stream, name)


class ColorTextTestResult(unittest.TextTestResult):
    """带 ANSI 着色的 TextTestResult，统一自己控制状态输出。"""

    def __init__(self, stream, descriptions, verbosity, use_color=False):
        super().__init__(stream, descriptions, verbosity)
        self.use_color = use_color

    def _paint(self, text: str, color: str) -> str:
        return f"{color}{text}{RESET}" if self.use_color else text

    def _mark(self, short: str, word: str, color: str) -> None:
        if self.showAll:
            self.stream.writeln(self._paint(word, color))
        else:
            self.stream.write(self._paint(short, color))
        self.stream.flush()

    def startTest(self, test):
        unittest.result.TestResult.startTest(self, test)
        if self.showAll:
            self.stream.write(
                self._paint("test ", CYAN) + self.getDescription(test) + " ... "
            )
            self.stream.flush()

    def addSuccess(self, test):
        unittest.result.TestResult.addSuccess(self, test)
        self._mark(".", "ok", GREEN)

    def addFailure(self, test, err):
        unittest.result.TestResult.addFailure(self, test, err)
        self._mark("F", "FAIL", RED)

    def addError(self, test, err):
        unittest.result.TestResult.addError(self, test, err)
        self._mark("E", "ERROR", YELLOW)

    def addSkip(self, test, reason):
        unittest.result.TestResult.addSkip(self, test, reason)
        self._mark("s", f"skipped ({reason})", YELLOW)

    def addExpectedFailure(self, test, err):
        unittest.result.TestResult.addExpectedFailure(self, test, err)
        self._mark("x", "expected failure", YELLOW)

    def addUnexpectedSuccess(self, test):
        unittest.result.TestResult.addUnexpectedSuccess(self, test)
        self._mark("u", "unexpected success", RED)

    def printErrorList(self, flavour: str, errors) -> None:
        colour = RED if flavour == "FAIL" else YELLOW
        for test, err in errors:
            self.stream.writeln(self.separator1)
            self.stream.writeln(
                self._paint(f"{flavour}: {self.getDescription(test)}", colour)
            )
            self.stream.writeln(self.separator2)
            self.stream.writeln(self._paint(str(err), colour))


def filter_suite(suite: unittest.TestSuite, pattern: str) -> unittest.TestSuite:
    """按 id 正则过滤测试套件（对应 -k 参数）。"""
    rx = re.compile(pattern)
    out = unittest.TestSuite()

    def walk(node) -> None:
        for t in node:
            if isinstance(t, unittest.TestSuite):
                walk(t)
            elif rx.search(t.id()):
                out.addTest(t)

    walk(suite)
    return out


def print_summary(result: ColorTextTestResult, elapsed: float) -> None:
    """输出带颜色的汇总行。"""

    def p(text: str, color: str) -> str:
        return f"{color}{text}{RESET}" if USE_COLOR else text

    fails = len(result.failures)
    errors = len(result.errors)
    skipped = len(result.skipped)
    expected = len(result.expectedFailures)
    unexpected = len(result.unexpectedSuccesses)
    ok = not fails and not errors and not unexpected

    sys.stdout.write("\n")
    sys.stdout.write(p("─" * 56, DIM) + "\n")
    sys.stdout.write(f"Ran {result.testsRun} tests in {elapsed:.3f}s\n")

    bits = []
    if fails:
        bits.append(p(f"{fails} failed", RED))
    if errors:
        bits.append(p(f"{errors} errors", YELLOW))
    if unexpected:
        bits.append(p(f"{unexpected} unexpected", RED))
    if expected:
        bits.append(p(f"{expected} expected-fail", YELLOW))
    if skipped:
        bits.append(p(f"{skipped} skipped", YELLOW))

    line = p("OK", GREEN) if ok else p("FAILED", RED)
    if bits:
        line += "  (" + ", ".join(bits) + ")"
    sys.stdout.write(line + "\n")


def decide_color(args) -> bool:
    if args.no_color:
        return False
    if args.color:
        return True
    if os.environ.get("NO_COLOR"):
        return False
    return sys.stdout.isatty()


def build_suite() -> unittest.TestSuite:
    loader = unittest.TestLoader()
    suite = unittest.TestSuite()
    for cls in INLINE_TEST_CLASSES:
        suite.addTests(loader.loadTestsFromTestCase(cls))
    suite.addTests(loader.loadTestsFromTestCase(generate_golden_test_class()))
    return suite


# ---- Sharded parallel execution (--jobs) ---------------------------------
#
# unit_python is the slowest CTest case: every black-box case spawns a tatum
# process. --jobs N splits the suite into N shards by case index, runs each
# shard in its own child process, and merges the counters into the same
# summary line the serial run prints. The default N=1 keeps the serial
# behaviour unchanged.
#
# Two invariants keep the shards independent:
#   1. The golden class sweeps stale `_temp_*` files in GOLDEN_DIR on
#      setUpClass/tearDownClass. One shard sweeping would delete a sibling
#      shard's in-flight temporary file, so shard workers disable the sweep
#      (SWEEP_ENABLED).
#   2. Every shard worker runs in its own scratch working directory, so a
#      product written through a relative path stays inside that directory.
#
# The cases themselves share no mutable state: inline cases build their own
# temporary directory and run the binary with cwd=<that directory>; golden
# cases use random `_temp_<hex>` file names.

SHARD_RESULT_TAG = "TATUM_SHARD_RESULT"


class _NullStream:
    """Discard writer: shard workers report through stderr and the result tag."""

    def write(self, text: str) -> int:
        return len(text)

    def writeln(self, text: str = "") -> None:
        pass

    def flush(self) -> None:
        pass


class ShardTotals:
    """Merged counters of all shards, shaped for print_summary()."""

    def __init__(self) -> None:
        self.testsRun = 0
        self.failures: list = []
        self.errors: list = []
        self.skipped: list = []
        self.expectedFailures: list = []
        self.unexpectedSuccesses: list = []


def flatten_suite(suite: unittest.TestSuite) -> list:
    """Flatten a suite into a stable list of test cases."""
    flat: list = []
    for item in suite:
        if isinstance(item, unittest.TestSuite):
            flat.extend(flatten_suite(item))
        else:
            flat.append(item)
    return flat


def shard_suite(suite: unittest.TestSuite, shard: int, shards: int) -> unittest.TestSuite:
    """Select the cases whose index satisfies index % shards == shard."""
    cases = flatten_suite(suite)
    return unittest.TestSuite([c for i, c in enumerate(cases) if i % shards == shard])


def emit_shard_result(result) -> None:
    """Print the machine-readable shard counter line on stdout."""
    print(
        f"{SHARD_RESULT_TAG} {result.testsRun} {len(result.failures)} "
        f"{len(result.errors)} {len(result.skipped)} "
        f"{len(result.expectedFailures)} {len(result.unexpectedSuccesses)}"
    )


def run_shard_worker(args) -> int:
    """Run one shard and report its counters (worker mode)."""
    global SWEEP_ENABLED
    SWEEP_ENABLED = False

    suite = build_suite()
    if args.pattern:
        suite = filter_suite(suite, args.pattern)
    suite = shard_suite(suite, args.shard, args.shards)

    result = ColorTextTestResult(_NullStream(), True, 0, use_color=False)
    result.startTestRun()
    try:
        suite.run(result)
    finally:
        result.stopTestRun()
    # Failure details go to stderr so the parent can forward them untouched.
    result.stream = _WritelnStream(sys.stderr)
    result.printErrors()
    emit_shard_result(result)

    fails = len(result.failures)
    errors = len(result.errors)
    unexpected = len(result.unexpectedSuccesses)
    return 0 if not (fails or errors or unexpected) else 1


def run_shards(args, binary: str, jobs: int) -> int:
    """Run the suite in `jobs` child processes and merge their results."""
    script = Path(__file__).resolve().parent.parent / "unit_tests.py"
    # The worker runs in its own working directory, so the binary path must
    # be absolute; a relative path would not resolve there.
    binary_path = str(Path(binary).resolve())
    procs: list = []
    for index in range(jobs):
        # Each worker owns its scratch directory: relative-path products stay
        # inside it and cannot overwrite a sibling worker's file.
        scratch = tempfile.mkdtemp(prefix="tatum-unit-shard-")
        cmd = [
            sys.executable,
            str(script),
            "--tatum",
            binary_path,
            "--no-color",
            "--quiet",
            "--shard",
            str(index),
            "--shards",
            str(jobs),
        ]
        if args.pattern:
            cmd += ["--pattern", args.pattern]
        procs.append(
            (
                index,
                subprocess.Popen(
                    cmd,
                    cwd=scratch,
                    stdout=subprocess.PIPE,
                    stderr=None,
                    text=True,
                    encoding="utf-8",
                    errors="replace",
                    creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
                ),
                scratch,
            )
        )

    totals = ShardTotals()
    broken: list = []
    start = time.perf_counter()
    for index, proc, scratch in procs:
        out, _ = proc.communicate()
        # The scratch directory only holds relative-path products (rare); an
        # empty one is removed, a non-empty one is left for the OS to reap.
        try:
            os.rmdir(scratch)
        except OSError:
            pass
        counts = None
        for line in (out or "").splitlines():
            if line.startswith(SHARD_RESULT_TAG):
                counts = line.split()
        if counts is None or len(counts) != 7:
            broken.append(index)
            sys.stderr.write(
                f"shard {index} produced no result line (exit code {proc.returncode})\n"
            )
            continue
        ran, fails, errs, skips, expected, unexpected = (int(v) for v in counts[1:7])
        totals.testsRun += ran
        totals.failures += [f"shard {index}"] * fails
        totals.errors += [f"shard {index}"] * errs
        totals.skipped += [f"shard {index}"] * skips
        totals.expectedFailures += [f"shard {index}"] * expected
        totals.unexpectedSuccesses += [f"shard {index}"] * unexpected
    elapsed = time.perf_counter() - start

    print_summary(totals, elapsed)
    if broken:
        sys.stderr.write(f"parallel run incomplete: shards {broken} did not report\n")
        return 1
    fails = len(totals.failures)
    errors = len(totals.errors)
    unexpected = len(totals.unexpectedSuccesses)
    return 0 if not (fails or errors or unexpected) else 1


def main(argv=None) -> int:
    global BINARY, USE_COLOR

    parser = argparse.ArgumentParser(
        description="tatum 黑盒单元测试（彩色输出，含全部 golden 用例）",
        add_help=True,
    )
    parser.add_argument("--tatum", "-t", help="tatum 可执行文件路径")
    parser.add_argument("--color", action="store_true", help="强制彩色输出")
    parser.add_argument("--no-color", action="store_true", help="禁用彩色输出")
    parser.add_argument("-v", "--verbose", action="store_true", help="逐个显示测试（默认开启）")
    parser.add_argument("-q", "--quiet", action="store_true", help="简洁模式：仅显示进度点")
    parser.add_argument("-k", "--pattern", help="只运行名称匹配（正则）的测试")
    parser.add_argument(
        "--jobs",
        type=int,
        default=1,
        help="run the suite in N parallel shards (default 1 = serial)",
    )
    # Internal: set by the parent process when it spawns a shard worker.
    parser.add_argument("--shard", type=int, default=None, help=argparse.SUPPRESS)
    parser.add_argument("--shards", type=int, default=None, help=argparse.SUPPRESS)
    args = parser.parse_args(argv)

    if args.jobs < 1:
        parser.error("--jobs must be >= 1")
    if (args.shard is None) != (args.shards is None):
        parser.error("--shard and --shards must be used together")
    if args.shard is not None and not (0 <= args.shard < args.shards):
        parser.error("--shard must be in the range [0, --shards)")
    args.shard_worker = args.shard is not None

    USE_COLOR = decide_color(args)

    if not args.shard_worker:
        print_logo()

    BINARY = find_binary(args.tatum)
    if BINARY is None:
        # 显式指定但不存在时 find_binary 已报出具体路径，这里只兜自动查找失败。
        if not (args.tatum or os.environ.get("TATUM_BIN")):
            msg = (
                f"{RED}错误：未找到 tatum 可执行文件。{RESET}"
                if USE_COLOR
                else "错误：未找到 tatum 可执行文件。"
            )
            print(msg, file=sys.stderr)
            print(
                "请用 --tatum PATH 或环境变量 TATUM_BIN 指定，或先按 "
                "docs/operations.md §2 构建。",
                file=sys.stderr,
            )
        return 2

    if args.shard_worker:
        return run_shard_worker(args)

    # 显式打印被测二进制：自动查找可能命中别的构建配置，日志里必须能看出来。
    sys.stdout.write(f"tatum: {BINARY}\n")

    if args.jobs > 1:
        return run_shards(args, BINARY, args.jobs)

    suite = build_suite()
    if args.pattern:
        suite = filter_suite(suite, args.pattern)

    verbosity = 1 if args.quiet else 2
    result = ColorTextTestResult(
        _WritelnStream(sys.stdout), True, verbosity, use_color=USE_COLOR
    )
    start = time.perf_counter()
    result.startTestRun()
    try:
        suite.run(result)
    finally:
        result.stopTestRun()
    elapsed = time.perf_counter() - start

    result.printErrors()
    print_summary(result, elapsed)

    fails = len(result.failures)
    errors = len(result.errors)
    unexpected = len(result.unexpectedSuccesses)
    return 0 if not (fails or errors or unexpected) else 1


if __name__ == "__main__":
    sys.exit(main())
