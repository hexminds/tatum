#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""校验两个生成器（tools/gen_insn_tables.py、tools/gen_cpu_tables.py）
及其产物。

检查内容：

1. 一致性：在临时目录用当前数据（insns.dat、cpus.dat、regs.dat）
   重新生成指令表与 CPU 能力表，分别与 src/lang_insn_tables.{c,h}、
   src/lang_cpu_tables.{c,h} 逐字节比较。防止生成器修改后忘记重新生成，
   也防止重新生成命令静默产生损坏的表（如 Form 构造参数错位导致
   GPR/分支行字段整体移位、头文件仍可编译的情况）。
2. 校验路径：对若干非法数据行，生成器必须以干净的错误消息退出
   （非零退出码、无 Python traceback），而不是接受后产出损坏头文件
   或直接崩溃：
   - ModRM.reg / VEX.vvvv 角色只允许纯寄存器类型词；
   - 未知操作数类型词必须被拒绝；
   - 未实现的编码规格必须被拒绝；
   - 同签名重复/乱序形式必须被拒绝。

全部检查在临时目录中进行，不修改源码树。由 CTest 用例
insn_tables_gen 调用。
"""

from __future__ import annotations

import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TOOLS = ROOT / "tools"
HEADER = ROOT / "src" / "lang_insn_tables.h"
SOURCE = ROOT / "src" / "lang_insn_tables.c"
CPU_HEADER = ROOT / "src" / "lang_cpu_tables.h"
CPU_SOURCE = ROOT / "src" / "lang_cpu_tables.c"

GEN_FILES = ("gen_insn_tables.py", "gen_cpu_tables.py", "env_config.py",
             "insns.dat", "cpus.dat", "regs.dat", "xref_access.dat")

# 追加的合成数据行不是真实指令，访问分类表里自然没有它们；生成器要求
# 「可访存的形式必须有访问类」（ADR-0065 D3），这里按行的操作数个数补
# 一条全 `x` 的存根——`x` 只是占位，用例断言的是其它字段。
_ENC_FIRST = ("FIXED", "GPR", "VEX", "EVEX", "SSE", "3DNOW", "MOFFS",
              "FAR", "ENTER", "BR", "XOP", "void")


def _stub_letter(nops: int) -> str:
    return " ".join(["x"] * nops)


def _access_stubs(rows: str) -> str:
    """为 rows 里出现的每个 (助记符, 操作数个数) 生成访问表存根。"""
    groups: dict[str, list[str]] = {}
    lines: list[str] = []
    seen: set[str] = set()
    for raw in rows.splitlines():
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        parts = line.split()
        head = parts[0]
        if head == "$group":
            name, _, rest = line.partition("{")
            groups[name.split()[1]] = re.findall(r"(\w+)\s*:", rest)
            continue
        if len(parts) < 2:
            continue
        ops_field = parts[1]
        if ops_field.split(".")[0] in _ENC_FIRST:
            nops = 0
        else:
            nops = len(ops_field.split(","))
        names = groups.get(head[1:], [head[1:]]) if head.startswith("$") else [head]
        for mn in names:
            stub = "%s:%d %s" % (mn, nops, _stub_letter(nops))
            if nops and stub not in seen:
                seen.add(stub)
                lines.append(stub)
    return "\n".join(lines) + ("\n" if lines else "")

# (描述, 追加到 insns.dat 末尾的数据行, 期望出现在错误消息中的片段；
#  片段为 None 时只要求干净失败)
# 行必须使用唯一的助记符：追加在文件末尾会破坏"同一助记符的形式必须
# 连续"的检查，会先于目标校验报错。row 可包含多行（\n 分隔），用于
# 构造需要前后文的用例（如重复签名）。
BAD_ROWS = [
    ("VEX /r 的 ModRM.reg 位置出现内存类型词",
     "vfoo r32/m32,vx VEX.NDS.66.0F:10/r avx",
     "register type"),
    ("VEX NDS 的 vvvv 位置出现内存类型词",
     "vfoo vx,r32/m32 VEX.NDS.66.0F:10/r avx",
     "register type"),
    ("GPR /r 的第一操作数出现内存类型词",
     "vfoo r32/m32,r32 GPR.NONE:01/r -",
     "register first operand"),
    ("未知操作数类型词被拒绝",
     "vfoo ah GPR.NONE:90/n -",
     "unknown operand type"),
    ("拼错的扩展键不会被静默接受",
     "vfoo gpr32 GPR.NONE:90/o i80186x",
     "unknown feature key"),
    ("未实现的 /i 编码规格被拒绝",
     "vfoo imm8 GPR.NONE:E4/i -",
     None),
    ("同签名同立即数后缀的重复形式被拒绝",
     "vfoo gpr32,gpr32 GPR.NONE:01/r -\n"
     "vfoo gpr32,gpr32 GPR.NONE:01/r -",
     "ambiguous"),
    ("同签名值域窄的形式声明在后被拒绝",
     "vfoo gpr32,imm GPR.NONE:B8/o+io -\n"
     "vfoo gpr32,imm GPR.NONE:B8/o+ib -",
     "narrower"),
    ("n1（隐式 1，秩 0）声明在 ib 行之后被拒绝",
     "vfoo gpr32,imm GPR.NONE:C1/4+ibu -\n"
     "vfoo gpr32,imm GPR.NONE:D1/4+n1 -",
     "narrower"),
    ("引用未定义的组被拒绝",
     "$vfoo imm BR.jmp:E9:EB -",
     "unknown group"),
    ("模板行未紧跟组定义被拒绝",
     "$group vg {a:0}\n"
     "$vg imm GPR.NONE:90/n -\n"
     "vgx imm GPR.NONE:90/n -\n"
     "$vg imm GPR.NONE:90/n -",
     "immediately"),
    ("GPR 的 N64 必须大写（FIXED 的小写 n64 是前缀、不是旗标）",
     "vfoo gpr32 GPR.n64.NONE:90/o -",
     "unsupported encoding spec"),
    ("MOFFS 不再接受 o32/B16（偏移宽度改由模式决定，ADR-0024 §8.1）",
     "vfoo gpr32,moffs32 MOFFS.o32.B16.A1 i386",
     "unsupported encoding spec"),
    ("FIXED 的模式前缀不识别拼错的组合（ADR-0021）",
     "vfoo void FIXED.o32.m32.60 i386",
     "unsupported encoding spec"),
    ("CR/DR/TR 没有 rm 角色，不能作 /s 的第一操作数（ADR-0022）",
     "vfoo cr,cr GPR.0F:20/s -",
     "memory-capable"),
    ("3DNOW 只允许 /r（没有存储形式与组号，ADR-0043）",
     "vfoo mm,mm/m64 3DNOW.9E/s -",
     "unsupported encoding spec"),
    ("3DNOW 的操作数表必须恰为 mm,mm/m64（ADR-0043）",
     "vfoo r32,r32/m32 3DNOW.9E/r -",
     "mm,mm/m64"),
    ("3DNOW 的后缀必须是两位十六进制（ADR-0043）",
     "vfoo mm,mm/m64 3DNOW.9E0/r -",
     "unsupported encoding spec"),
]

# 正向用例：(描述, 追加的数据行, 期望出现在生成输出中的片段；
# 片段为 None 时只要求生成成功)。防止校验过严或标志位解析回归。
GOOD_ROWS = [
    ("同签名值域窄的形式在前被接受",
     "vfoo gpr32,imm GPR.NONE:B8/o+ib -\n"
     "vfoo gpr32,imm GPR.NONE:B8/o+io -",
     None),
    ("n1 行排在 ib 行之前被接受并写入 .imm = 9",
     "vfoo gpr32,imm GPR.NONE:D1/4+n1 -\n"
     "vfoo gpr32,imm GPR.NONE:C1/4+ibu -",
     ".imm = 9"),
    ("N66 标志被解析并写入 no66 字段",
     "vfoo gpr16 GPR.N66.NONE:90/o -",
     ".no66 = 1"),
    ("组宏展开为成员 × 模板的普通行",
     "$group vg {va:0, vb:8}\n"
     "$vg gprmW,gprW  GPR.NONE:{p}/s    -\n"
     "$vg gprmW,imm   GPR.NONE:{p+1}/0+iz -",
     "/* vb */"),
    ("FIXED 的 n64 模式限定被解析并写入 n64 字段",
     "vfoo es FIXED.n64.06 -",
     ".n64 = 1"),
    ("FIXED 行接受 fs/gs 作固定段寄存器操作数（ADR-0017）",
     "vfoo fs FIXED.0FA0 i386",
     ".nfix = 2"),
    ("GPR 的 N64 模式限定被解析并写入 n64 字段（ADR-0020）",
     "vfoo gpr32 GPR.N64.NONE:50/o i386",
     ".n64 = 1"),
    ("MOFFS 的 n64 模式限定被解析并写入 n64 字段（ADR-0024 §8.1）",
     "vfoo gpr32,moffs32 MOFFS.n64.A1 i386",
     ".n64 = 1"),
    ("FIXED 的 o32.n64 组合前缀被同时解析（ADR-0021）",
     "vfoo void FIXED.o32.n64.60 i386",
     ".op32 = 1, .only64 = 0, .n64 = 1"),
    ("GPR 的 N66.N64 两个旗标可同时落盘（ADR-0022）",
     "vfoo gpr32,cr GPR.N66.N64.0F:20/s -",
     ".no66 = 1, .op16 = 0, .op32 = 0, .only64 = 0, "
     ".n64 = 1"),
    ("3DNOW 编译成 kind=10（ADR-0043）",
     "vfoo mm,mm/m64 3DNOW.9E/r -",
     ".kind = 10,"),
    ("3DNOW 的后缀落进 suffix 字段，操作码固定为 0F 0F（ADR-0043）",
     "vfoo mm,mm/m64 3DNOW.9E/r -",
     ".map = 1, .opc = 0x0F, .role = 0, .ext = 0xFF, .ib = 0, .ibw = 1, "
     ".w = 0, .l = 0xFF, .store = 0, .kind = 10,"),
]


def _copy_tools(dest: Path) -> None:
    tools = dest / "tools"
    tools.mkdir(parents=True)
    for name in GEN_FILES:
        shutil.copy2(TOOLS / name, tools / name)
    # 生成器把输出写到脚本目录的 ../src/ 下，目录必须预先存在。
    (dest / "src").mkdir()


def _run_gen(tools_dir: Path,
             script: str = "gen_insn_tables.py") -> subprocess.CompletedProcess:
    return subprocess.run(
        [sys.executable, str(tools_dir / script)],
        capture_output=True,
        text=True,
        encoding="utf-8",
    )


def check_regen(gen_name: str, outputs: list[tuple[Path, str]],
                regen_cmd: str) -> list[str]:
    """在临时目录用真实数据运行生成器，与已提交 .c/.h 逐字节比较。"""
    with tempfile.TemporaryDirectory() as td:
        t = Path(td)
        _copy_tools(t)
        proc = _run_gen(t / "tools", gen_name)
        if proc.returncode != 0:
            return ["%s failed on %s:\n%s" % (gen_name, TOOLS.name, proc.stderr)]
        for committed, out_name in outputs:
            generated = (t / "src" / out_name).read_bytes()
            if generated != committed.read_bytes():
                return [
                    "regenerated output of %s differs from %s; run '%s' and "
                    "commit the result" % (gen_name, committed.name, regen_cmd)
                ]
    return []


def check_insn_consistency() -> list[str]:
    return check_regen("gen_insn_tables.py",
                       [(HEADER, "lang_insn_tables.h"),
                        (SOURCE, "lang_insn_tables.c")],
                       "python tools/gen_insn_tables.py")


def check_cpu_consistency() -> list[str]:
    return check_regen("gen_cpu_tables.py",
                       [(CPU_HEADER, "lang_cpu_tables.h"),
                        (CPU_SOURCE, "lang_cpu_tables.c")],
                       "python tools/gen_cpu_tables.py")


def _cpus_with_extra_isa(rows: list[str]) -> str:
    """把合成 [isa] 行插到 [cpu] 小节之前（[isa] 必须排在 [cpu] 前）。"""
    text = (TOOLS / "cpus.dat").read_text(encoding="utf-8-sig")
    m = re.search(r"^\[cpu\]", text, re.MULTILINE)
    if m is None:
        raise RuntimeError("cpus.dat lacks a [cpu] section")
    at = m.start()
    return text[:at] + "\n".join(rows) + "\n\n" + text[at:]


def _isa_key_count() -> int:
    """当前 [isa] 小节的真实键数（注释与空行不计）。"""
    text = (TOOLS / "cpus.dat").read_text(encoding="utf-8-sig")
    start = re.search(r"^\[isa\]", text, re.MULTILINE)
    end = re.search(r"^\[cpu\]", text, re.MULTILINE)
    if start is None or end is None or end.start() <= start.start():
        raise RuntimeError("cpus.dat lacks ordered [isa]/[cpu] sections")
    n = 0
    for line in text[start.start():end.start()].splitlines():
        line = line.strip()
        if not line or line.startswith("#") or line.startswith("["):
            continue
        n += 1
    return n


def check_cpu_feat_capacity() -> list[str]:
    """TC-173 / ADR-0125：能力掩码为 128 位（两个字）。

    在当前键数之后追加 3 个键必须能生成，且它们落在正确的位；总键数
    达到 129 时必须被生成器干净拒绝，防止容量无上限增长。"""
    problems: list[str] = []
    base = _isa_key_count()
    extra = ["zzfeat%d ZZFEAT%d - ext 64" % (base + i, base + i)
             for i in range(3)]
    with tempfile.TemporaryDirectory() as td:
        t = Path(td)
        _copy_tools(t)
        (t / "tools" / "cpus.dat").write_text(_cpus_with_extra_isa(extra),
                                              encoding="utf-8")
        proc = _run_gen(t / "tools", "gen_cpu_tables.py")
        if proc.returncode != 0:
            problems.append(
                "keys after the current [isa] count were rejected: %s"
                % proc.stderr.strip())
        else:
            header = (t / "src" / "lang_cpu_tables.h").read_text(
                encoding="utf-8")
            source = (t / "src" / "lang_cpu_tables.c").read_text(
                encoding="utf-8")
            wants_hdr = []
            wants_src = []
            for i in (0, 2):
                bit = base + i
                wants_hdr.append(
                    "#define CPU_FEAT_ZZFEAT%d cpu_feat_bit(%d)"
                    % (bit, bit))
                # TC-477 / ADR-0284: ISA-level CpuDef entries carry vendor 0.
                wants_src.append(
                    '{"zzfeat%d", {{0x0000000000000000ull, 0x%016xull}}, %d, 0},'
                    % (bit, 1 << (bit % 64), (bit // 64) * 64))
            for want in wants_hdr:
                if want not in header:
                    problems.append(
                        "128-bit mask header lacks '%s'" % want)
            for want in wants_src:
                if want not in source:
                    problems.append(
                        "128-bit mask source lacks '%s'" % want)

    extra129 = ["zzfeat%d ZZFEAT%d - ext 64" % (i, i)
                for i in range(base, 129)]
    with tempfile.TemporaryDirectory() as td:
        t = Path(td)
        _copy_tools(t)
        (t / "tools" / "cpus.dat").write_text(_cpus_with_extra_isa(extra129),
                                              encoding="utf-8")
        proc = _run_gen(t / "tools", "gen_cpu_tables.py")
        if proc.returncode == 0:
            problems.append(
                "129th [isa] key was accepted; the mask must cap at 128 bits")
        elif "too many isa keys for a 128-bit mask" not in proc.stderr:
            problems.append(
                "129th [isa] key produced unexpected error: %s"
                % proc.stderr.strip())
    return problems


def _gen_with_rows(rows: str, t: Path) -> subprocess.CompletedProcess:
    """在临时目录 t 中用追加了 rows 的 insns.dat 运行生成器。

    同时补上合成助记符的访问表存根——否则生成器会先因为没有访问类而
    失败，掩盖用例真正要断言的校验（ADR-0065 D3）。"""
    data = (TOOLS / "insns.dat").read_text(encoding="utf-8") + "\n" + rows + "\n"
    (t / "tools" / "insns.dat").write_text(data, encoding="utf-8")
    acc = t / "tools" / "xref_access.dat"
    acc.write_text(acc.read_text(encoding="utf-8") + _access_stubs(rows),
                   encoding="utf-8")
    return _run_gen(t / "tools")


def check_bad_row(desc: str, row: str, expect: str | None) -> list[str]:
    with tempfile.TemporaryDirectory() as td:
        t = Path(td)
        _copy_tools(t)
        proc = _gen_with_rows(row, t)

        problems = []
        if proc.returncode == 0:
            problems.append("%s: generator accepted invalid row '%s'"
                            % (desc, row))
        if "Traceback" in proc.stderr:
            problems.append(
                "%s: generator crashed with traceback for '%s'\n%s"
                % (desc, row, proc.stderr))
        if expect is not None and expect not in proc.stderr:
            problems.append(
                "%s: expected error '%s' for '%s', got: %s"
                % (desc, expect, row, proc.stderr.strip()))
    return problems


def check_good_row(desc: str, row: str, expect: str | None) -> list[str]:
    with tempfile.TemporaryDirectory() as td:
        t = Path(td)
        _copy_tools(t)
        proc = _gen_with_rows(row, t)

        problems = []
        if proc.returncode != 0:
            problems.append("%s: generator rejected valid row '%s': %s"
                            % (desc, row, proc.stderr.strip()))
        if expect is not None and proc.returncode == 0:
            generated = (t / "src" / "lang_insn_tables.c").read_text(
                encoding="utf-8")
            if expect not in generated:
                problems.append("%s: output lacks '%s'" % (desc, expect))
    return problems


def check_access_coverage() -> list[str]:
    """访问分类表的覆盖率护栏（ADR-0065 D3）：删掉一条、或把可访存位置的
    字母改成 `-`，生成器都必须拒绝。"""
    problems: list[str] = []
    cases = (
        ("删掉一条访问分类", "mov", None),
        ("可访存位置写成 '-'", "mov", "- -"),
    )
    for desc, mn, value in cases:
        with tempfile.TemporaryDirectory() as td:
            t = Path(td)
            _copy_tools(t)
            acc = t / "tools" / "xref_access.dat"
            text = acc.read_text(encoding="utf-8")
            hits = [ln for ln in text.splitlines()
                    if ln.split() and ln.split()[0] == mn]
            if len(hits) != 1:
                problems.append("%s: cannot locate '%s' in the table"
                                % (desc, mn))
                continue
            if value is None:
                broken = text.replace(hits[0] + "\n", "")
            else:
                broken = text.replace(hits[0], "%-20s %s" % (mn, value))
            acc.write_text(broken, encoding="utf-8")
            proc = _run_gen(t / "tools")
            if proc.returncode == 0:
                problems.append("%s: generator accepted the broken table" % desc)
            elif "access" not in proc.stderr:
                problems.append("%s: unexpected error: %s"
                                % (desc, proc.stderr.strip()))
    return problems


def main() -> int:
    problems = check_insn_consistency()
    problems += check_cpu_consistency()
    problems += check_cpu_feat_capacity()
    for desc, row, expect in BAD_ROWS:
        problems.extend(check_bad_row(desc, row, expect))
    for desc, row, expect in GOOD_ROWS:
        problems.extend(check_good_row(desc, row, expect))
    problems += check_access_coverage()

    for problem in problems:
        sys.stderr.write("check_insn_tables: %s\n" % problem)
    if problems:
        return 1
    print("generated tables: both .c/.h match, %d invalid rows rejected, "
          "%d valid rows accepted" % (len(BAD_ROWS), len(GOOD_ROWS)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
