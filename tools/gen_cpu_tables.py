#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""生成 CPU 能力表（src/lang_cpu_tables.h 与 src/lang_cpu_tables.c）。

数据模型参考 NASM 的 insns.dat（每行指令标注所需 CPU 指令集）：
处理器型号与指令集级别映射到“已启用的扩展集合”。指令自身所需的
最低扩展由 tools/insns.dat 的第四个字段声明，本脚本不再维护指令表。
寄存器表（RegDef/REGS[]）由 tools/regs.dat 生成。

维护方式：

1. 新增或调整指令集扩展、CPU 型号：修改 tools/cpus.dat。
2. 新增或调整寄存器：修改 tools/regs.dat。
3. 新增指令的扩展要求：修改 tools/insns.dat（见 gen_insn_tables.py）。
4. 运行 `python tools/gen_cpu_tables.py` 重新生成头文件与源文件。

生成文件纳入源码树，正常构建不依赖 Python；只有修改数据时才需要
重新生成。生成结果使用 LF 换行，保证跨平台一致。
"""

from __future__ import annotations

import sys
from pathlib import Path

import env_config  # noqa: F401

OUT_HDR = Path(__file__).resolve().parent.parent / "src" / "lang_cpu_tables.h"
OUT_SRC = Path(__file__).resolve().parent.parent / "src" / "lang_cpu_tables.c"

# 能力掩码容量：两个 64 位字（128 位）。位 N 位于 w[N / 64] 的第 N % 64 位。
MASK_WORDS = 2
MASK_BITS = 64 * MASK_WORDS
MASK_VALUE = (1 << 64) - 1

# ---------------------------------------------------------------------------
# 数据加载：tools/cpus.dat 与 tools/regs.dat
# ---------------------------------------------------------------------------

# 数据来源：tools/cpus.dat 的 [isa] 与 [cpu] 两个小节。
TOOLS_DIR = Path(__file__).resolve().parent
DAT_PATH = TOOLS_DIR / "cpus.dat"
REGS_PATH = TOOLS_DIR / "regs.dat"

# max_bits -> 该模式下的基线键；型号闭包必须包含它。
BASE_KEY = {16: "i8086", 32: "i386", 64: "x86-64"}

# vendor 列 -> CpuDef.vendor 编码（ADR-0284 D4）。
VENDOR_CODE = {"generic": 0, "intel": 1, "amd": 2}


def fail(msg: str, lineno: int = 0, path: Path | None = None) -> None:
    p = path if path is not None else DAT_PATH
    where = "%s:%d" % (p.name, lineno) if lineno else p.name
    sys.stderr.write("gen_cpu_tables.py: %s: %s\n" % (where, msg))
    sys.exit(1)


def normalize(name: str) -> str:
    """名称规范化：忽略大小写、'-'、'_' 与 '.'。"""
    return "".join(c for c in name.lower() if c not in "-_.")


def feat_ident(key: str) -> str:
    ident = "".join(c for c in key.upper() if c.isalnum())
    if not ident or ident[0].isdigit():
        fail("isa key '%s' would produce an invalid C identifier" % key)
    return "CPU_FEAT_" + ident


def parse_count(text: str, lineno: int, what: str) -> int:
    try:
        return int(text, 10)
    except ValueError:
        fail("%s must be an integer, got '%s'" % (what, text), lineno)
        return 0


def load_dat() -> tuple[dict[str, dict], list[str], list[dict]]:
    """解析 cpus.dat，返回 (isa 表, isa 声明顺序, 型号原始记录)。"""
    isa: dict[str, dict] = {}
    order: list[str] = []
    cpus: list[dict] = []
    section = ""

    for lineno, raw in enumerate(
            DAT_PATH.read_text(encoding="utf-8-sig").splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        if line.startswith("["):
            if line not in ("[isa]", "[cpu]"):
                fail("unknown section '%s'" % line, lineno)
            section = line[1:-1]
            continue
        if not section:
            fail("entry before any section header", lineno)
        fields = line.split()

        if section == "isa":
            if len(fields) != 5:
                fail("[isa] expects key display parent class min_bits",
                     lineno)
            key, display, parent, cls, bits = fields
            if key != key.lower() or not all(
                    c.isalnum() or c == "-" for c in key):
                fail("isa key '%s' must be lowercase alphanumeric or '-'"
                     % key, lineno)
            if key in isa:
                fail("duplicate isa key '%s'" % key, lineno)
            if cls not in ("base", "ext", "ortho"):
                fail("class of '%s' must be base, ext or ortho" % key,
                     lineno)
            isa[key] = {
                "key": key,
                "display": display,
                "parents": [] if parent == "-" else parent.split(","),
                "class": cls,
                "min_bits": parse_count(bits, lineno, "min_bits"),
                "line": lineno,
            }
            order.append(key)
            continue

        if len(fields) != 8:
            fail("[cpu] expects name alias vendor year max_bits data_bus "
                 "addr_bus isa", lineno)
        name, alias, vendor, year, bits, data_bus, addr_bus, isa_text = fields
        if isa_text == "-":
            fail("cpu '%s' must list at least one isa key" % name, lineno)
        cpus.append({
            "name": name,
            "aliases": [] if alias == "-" else alias.split(","),
            "vendor": vendor,
            "year": year,
            "max_bits": parse_count(bits, lineno, "max_bits"),
            "data_bus": data_bus,
            "addr_bus": addr_bus,
            "isa": isa_text.split(","),
            "line": lineno,
        })

    if not order:
        fail("no [isa] entries")
    for key in order:
        for parent in isa[key]["parents"]:
            if parent not in isa:
                fail("parent '%s' of '%s' is not defined" % (parent, key),
                     isa[key]["line"])
            if parent == key:
                fail("isa key '%s' lists itself as parent" % key,
                     isa[key]["line"])
    return isa, order, cpus


def load_regs() -> list[dict]:
    """解析 regs.dat，返回寄存器记录列表（保持声明顺序）。"""
    regs: list[dict] = []
    seen: dict[str, int] = {}

    for lineno, raw in enumerate(
            REGS_PATH.read_text(encoding="utf-8").splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        fields = line.split()
        if len(fields) not in (3, 4, 5):
            fail("regs.dat expects name width code [flags] [cpu]", lineno,
                 REGS_PATH)
        name, width, code, flags, cpu = (fields + [""] * 5)[:5]
        if not name.islower() or not all(c.isalnum() for c in name):
            fail("register name '%s' must be lowercase alphanumeric"
                 % name, lineno, REGS_PATH)
        w = parse_count(width, lineno, "register width")
        c = parse_count(code, lineno, "register code")
        if not 0 <= c <= 31:
            fail("register code of '%s' must be 0..31" % name, lineno,
                 REGS_PATH)
        if w not in (0, 1, 2, 4, 8, 16, 32, 64):
            fail("register width of '%s' must be 0/1/2/4/8/16/32/64" % name,
                 lineno, REGS_PATH)
        # `-` 是「无标志」占位（与 xref_access.dat 同口径），只用于要给
        # 第 5 列 cpu 却不带任何标志的行（如 APX 的 r16–r31）。
        if flags == "-":
            flags = ""
        if flags not in ("", "h", "r", "m", "s", "c", "d", "t", "T"):
            fail("unknown register flag '%s' for '%s'" % (flags, name),
                 lineno, REGS_PATH)
        if cpu and cpu not in ISA:
            fail("register '%s' cpu '%s' is not an isa key in cpus.dat"
                 % (name, cpu), lineno, REGS_PATH)
        if name in seen:
            fail("duplicate register name '%s' (first on line %d)"
                 % (name, seen[name]), lineno, REGS_PATH)
        seen[name] = lineno
        regs.append({
            "name": name,
            "width": w,
            "code": c,
            "high8": flags == "h",
            "force_rex": flags == "r",
            "mmx": flags == "m",
            "sreg": flags == "s",
            "creg": flags == "c",
            "dreg": flags == "d",
            "treg": flags == "t",
            "tmm": flags == "T",
            "cpu": cpu,
            "line": lineno,
        })

    if not regs:
        fail("no registers in regs.dat", path=REGS_PATH)
    return regs


ISA, ISA_ORDER, RAW_CPUS = load_dat()
REGS = load_regs()


def closure(key: str, isa: dict[str, dict]) -> set[str]:
    """收集 key 及其全部祖先（父级可多个，故为 DAG 闭包）。"""
    out: set[str] = set()

    def walk(k: str, chain: tuple[str, ...]) -> None:
        if k in chain:
            fail("parent chain of '%s' forms a cycle at '%s'" % (key, k))
        if k in out:
            return
        out.add(k)
        for p in isa[k]["parents"]:
            walk(p, chain + (k,))

    walk(key, ())
    return out


FEATURES = [(key, ISA[key]["display"]) for key in ISA_ORDER]
BIT = {key: i for i, key in enumerate(ISA_ORDER)}


def isa_mask(key: str) -> int:
    mask = 0
    for k in closure(key, ISA):
        mask |= 1 << BIT[k]
    return mask


def feat_init(mask: int) -> str:
    """把掩码渲染成 CpuFeat 的 C 初始化器（显式两个字，不依赖宏）。"""
    if mask == 0:
        return "{{0, 0}}"
    words = ["0x%016Xull" % ((mask >> (64 * i)) & MASK_VALUE)
             for i in range(MASK_WORDS)]
    return "{{%s}}" % ", ".join(words)


def feat_mask(keys) -> int:
    """把 feat 键集合转为位掩码（AND 语义：掩码须同时含这些位）。"""
    mask = 0
    for k in keys:
        mask |= 1 << BIT[k]
    return mask


def build_cpus() -> list[dict]:
    """展开型号闭包并校验：基线键、模式上限、名称唯一。"""
    seen: dict[str, str] = {}
    models: list[dict] = []

    for c in RAW_CPUS:
        name = c["name"]
        if name != name.lower() or not all(
                ch.isalnum() or ch == "-" for ch in name):
            fail("cpu name '%s' must be lowercase alphanumeric or '-'"
                 % name, c["line"])
        if c["max_bits"] not in BASE_KEY:
            fail("cpu '%s' has unsupported max_bits %d"
                 % (name, c["max_bits"]), c["line"])
        if c["vendor"] not in VENDOR_CODE:
            fail("cpu '%s' has unknown vendor '%s'"
                 % (name, c["vendor"]), c["line"])
        c["vendor_code"] = VENDOR_CODE[c["vendor"]]

        feat: set[str] = set()
        for op in c["isa"]:
            if op not in ISA:
                fail("cpu '%s' refers to unknown isa key '%s'"
                     % (name, op), c["line"])
            feat |= closure(op, ISA)

        base = BASE_KEY[c["max_bits"]]
        if base not in feat:
            fail("cpu '%s' closure lacks base key '%s'" % (name, base),
                 c["line"])
        for k in sorted(feat):
            if ISA[k]["min_bits"] > c["max_bits"]:
                fail("cpu '%s' (max %d bits) closure contains '%s' "
                     "(needs %d bits)"
                     % (name, c["max_bits"], k, ISA[k]["min_bits"]),
                     c["line"])

        c["feat"] = 0
        for k in feat:
            c["feat"] |= 1 << BIT[k]

        for alias in [name] + c["aliases"]:
            if normalize(alias) == "all":
                fail("cpu name 'all' is reserved", c["line"])
            if normalize(alias) in seen:
                fail("cpu name '%s' duplicates '%s'"
                     % (alias, seen[normalize(alias)]), c["line"])
            seen[normalize(alias)] = alias
        models.append(c)

    for key in ISA_ORDER:
        if normalize(key) in seen:
            fail("isa key '%s' collides with cpu name '%s'"
                 % (key, seen[normalize(key)]), ISA[key]["line"])
    return models


CPUS = build_cpus()


# ---------------------------------------------------------------------------
# 校验
# ---------------------------------------------------------------------------

def validate() -> None:
    if len(ISA_ORDER) > MASK_BITS:
        fail("too many isa keys for a %d-bit mask" % MASK_BITS)
    for key in ISA_ORDER:
        feat_ident(key)


# ---------------------------------------------------------------------------
# 代码生成
# ---------------------------------------------------------------------------

HEADER = """\
/* 自动生成文件，请勿手工编辑。
 * 生成器：tools/gen_cpu_tables.py（数据源：tools/cpus.dat、tools/regs.dat）
 * 重新生成：python tools/gen_cpu_tables.py
 *
 * [isa] 指令集词表与 [cpu] 型号表由 cpus.dat 提供，型号的能力掩码由
 * 扩展闭包展开。max_bits 小于 64 的型号在 64 位输出下会被 cpu 伪指令
 * 拒绝；data_bus/addr_bus 等参考字段只存在于数据文件，不参与判断。
 * 寄存器表（RegDef/REGS[]）由 regs.dat 提供。
 *
 * 数组定义与查找函数单一定义于 lang_cpu_tables.c（ADR-0029），本头只暴露
 * CpuFeat 位操作辅助函数（static inline）与查找/显示函数的 extern 声明。
 */
#ifndef TATUM_LANG_CPU_TABLES_H
#define TATUM_LANG_CPU_TABLES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 指令集扩展能力位：两个 64 位字（128 位），位序与 cpus.dat 中 [isa]
 * 的声明顺序一致；位 N 位于 w[N / 64] 的第 N % 64 位。 */
#define CPU_FEAT_WORDS 2
#define CPU_FEAT_BITS (64 * CPU_FEAT_WORDS)

typedef struct {
    uint64_t w[CPU_FEAT_WORDS];
} CpuFeat;

/* 单键构造。bit 越界时返回全零（生成器已校验键数，这里只防误用）。 */
static inline CpuFeat cpu_feat_bit(unsigned bit) {
    CpuFeat f = {{0, 0}};

    if (bit < CPU_FEAT_BITS) {
        f.w[bit / 64] = 1ull << (bit % 64);
    }
    return f;
}

static inline CpuFeat cpu_feat_zero(void) {
    CpuFeat f = {{0, 0}};

    return f;
}

static inline bool cpu_feat_is_zero(CpuFeat f) {
    for (unsigned i = 0; i < CPU_FEAT_WORDS; i++) {
        if (f.w[i] != 0) {
            return false;
        }
    }
    return true;
}

static inline bool cpu_feat_eq(CpuFeat a, CpuFeat b) {
    for (unsigned i = 0; i < CPU_FEAT_WORDS; i++) {
        if (a.w[i] != b.w[i]) {
            return false;
        }
    }
    return true;
}

/* all 含 need 的全部位；need 为全零时恒真（与旧式 (all & need) == need 同义）。 */
static inline bool cpu_feat_contains(CpuFeat all, CpuFeat need) {
    for (unsigned i = 0; i < CPU_FEAT_WORDS; i++) {
        if ((all.w[i] & need.w[i]) != need.w[i]) {
            return false;
        }
    }
    return true;
}

"""


SOURCE = """\
/* 自动生成文件，请勿手工编辑。
 * 生成器：tools/gen_cpu_tables.py（数据源：tools/cpus.dat、tools/regs.dat）
 * 重新生成：python tools/gen_cpu_tables.py
 *
 * 单一定义（ADR-0029）：处理器型号表、指令集级别表、寄存器表、
 * 寄存器名索引与查找/显示函数。对外声明见 lang_cpu_tables.h。
 */
#include "lang_cpu_tables.h"

"""


def generate() -> tuple[str, str]:
    hdr = [HEADER]
    src = [SOURCE]

    for i, (key, _) in enumerate(FEATURES):
        hdr.append("#define %s cpu_feat_bit(%d)\n" % (feat_ident(key), i))
    hdr.append("\n")

    hdr.append("typedef struct {\n"
               "    const char *name;\n"
               "    CpuFeat     feat;\n"
               "    unsigned    max_bits;\n"
               "    unsigned char vendor; /* 0 generic, 1 intel, 2 amd */\n"
               "} CpuDef;\n\n")

    hdr.append("typedef struct {\n"
               "    const char *name;\n"
               "    int         code;      /* 0..31（16..31 仅 EVEX 编码可用） */\n"
               "    int         width;     /* 字节数：1/2/4/8 通用；"
               "16/32/64 向量；0 特殊（掩码/MMX） */\n"
               "    bool        high8;     /* ah/ch/dh/bh：不允许 REX */\n"
               "    bool        force_rex; /* spl/bpl/sil/dil：必须带 "
               "REX */\n"
               "    bool        mmx;       /* mm0-mm7：宽度 0 的 MMX 寄存器，"
               "与 k 区分 */\n"
               "    bool        sreg;      /* es/cs/ss/ds/fs/gs：宽度 2 的"
               "段寄存器，编码域独立 */\n"
               "    bool        creg;      /* cr0/cr2-cr4/cr8：宽度 0 的控制"
               "寄存器，编码在 ModRM.reg */\n"
               "    bool        dreg;      /* dr0-dr7：宽度 0 的调试寄存器 */\n"
               "    bool        treg;      /* tr3-tr7：宽度 0 的测试寄存器 */\n"
               "    bool        tmm;       /* tmm0-tmm7：宽度 0 的 tile 寄存器"
               "（AMX），与 k/mm 区分 */\n"
               "    CpuFeat     cpu;       /* 最低可用的能力位（fs/gs = "
               "CPU_FEAT_I386）；0 = 无要求 */\n"
               "} RegDef;\n\n")

    hdr.append("/* 寄存器表长度（由生成器按 regs.dat 行数固定）。 */\n")
    hdr.append("#define REGS_COUNT %d\n\n" % len(REGS))
    hdr.append("/* 表定义与查找函数单一定义于 lang_cpu_tables.c"
               "（ADR-0029）。 */\n")
    hdr.append("extern const RegDef REGS[REGS_COUNT];\n")
    hdr.append("extern const uint16_t REG_NAME_ORDER[REGS_COUNT];\n\n")
    hdr.append("char cpu_fold(char c);\n")
    hdr.append("bool cpu_name_eq(const char *a, const char *b);\n")
    hdr.append("const CpuDef *cpu_lookup(const char *name);\n")
    hdr.append("const CpuDef *cpu_isa_lookup(const char *name);\n")
    hdr.append("const char *cpu_feat_name(CpuFeat feat, char *buf,"
               " size_t cap);\n")
    hdr.append("const char *cpu_feat_name_at(unsigned bit);\n")
    hdr.append("/* 处理器型号枚举（含别名行，表序即 cpus.dat 声明序）。TC-531 / ADR-0311 audit 用。 */\n")
    hdr.append("size_t cpu_model_count(void);\n")
    hdr.append("const CpuDef *cpu_model_at(size_t i);\n")
    hdr.append("\n#endif /* TATUM_LANG_CPU_TABLES_H */\n")

    src.append("/* 处理器型号（含别名行）。查找时忽略大小写、'-'、'_' 与 '.'。 */\n")
    src.append("static const CpuDef CPU_DEFS[] = {\n")
    for c in CPUS:
        for name in [c["name"]] + c["aliases"]:
            src.append('    {"%s", %s, %d, %d},\n'
                       % (name, feat_init(c["feat"]), c["max_bits"],
                          c["vendor_code"]))
    src.append("};\n\n")

    src.append("/* 指令集级别：与处理器模式无关，max_bits 恒为 64，"
               "vendor 恒为 generic。 */\n")
    src.append("static const CpuDef ISA_DEFS[] = {\n")
    for key in ISA_ORDER:
        src.append('    {"%s", %s, 64, 0},\n'
                   % (key, feat_init(isa_mask(key))))
    src.append("};\n\n")

    src.append("/* 寄存器表（数据源：tools/regs.dat），按声明顺序排列；\n"
               " * 按名字查找走 REG_NAME_ORDER 的二分（ADR-0029），"
               "不扫描本表。 */\n")
    src.append("const RegDef REGS[REGS_COUNT] = {\n")
    for r in REGS:
        src.append('    {"%s", %d, %d, %s, %s, %s, %s, %s, %s, %s, %s, %s},\n'
                   % (r["name"], r["code"], r["width"],
                      "true" if r["high8"] else "false",
                      "true" if r["force_rex"] else "false",
                      "true" if r["mmx"] else "false",
                      "true" if r["sreg"] else "false",
                      "true" if r["creg"] else "false",
                      "true" if r["dreg"] else "false",
                      "true" if r["treg"] else "false",
                      "true" if r["tmm"] else "false",
                      # 寄存器门控只取该键自身的一位，不展开父级闭包
                      # （与 regs.dat 的历史语义一致：fs/gs 只要求 i386 位）。
                      feat_init(1 << BIT[r["cpu"]]) if r["cpu"]
                      else feat_init(0)))
    src.append("};\n\n")

    # 寄存器名索引（ADR-0029）：REGS[] 保持声明序供读者按 regs.dat 对照，
    # 运行期查找走这张按名字升序的下标表做二分。名字已由 load_regs 校验为
    # 小写字母数字，故 Python 的字符串序即 ASCII 字节序，与 lang_asm.c 的
    # reg_name_cmp（ASCII 大小写折叠）构成同一序。
    if len(REGS) > 0xFFFF:
        fail("regs.dat has %d registers; REG_NAME_ORDER is uint16_t"
             % len(REGS), path=REGS_PATH)
    order = sorted(range(len(REGS)), key=lambda i: REGS[i]["name"])
    src.append("/* 寄存器名索引：按名字升序排列的 REGS[] 下标，供二分查找"
               "（ADR-0029）。\n"
               " * 由生成器按 reg_name_cmp 的 ASCII 折叠序排序，不要手改。 */\n")
    src.append("const uint16_t REG_NAME_ORDER[REGS_COUNT] = {\n")
    for start in range(0, len(order), 12):
        src.append("    " + ", ".join(str(i) for i in order[start:start + 12])
                   + ",\n")
    src.append("};\n\n")

    src.append(r"""char cpu_fold(char c) {
    return (char)((c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c);
}

static bool cpu_ignored(char c) {
    return c == '-' || c == '_' || c == '.';
}

/* CPU 名比较：大小写不敏感，且忽略 '-'、'_' 与 '.'。 */
bool cpu_name_eq(const char *a, const char *b) {
    size_t i = 0, j = 0;

    for (;;) {
        while (a[i] && cpu_ignored(a[i])) {
            i++;
        }
        while (b[j] && cpu_ignored(b[j])) {
            j++;
        }
        if (!a[i] || !b[j]) {
            return a[i] == b[j];
        }
        if (cpu_fold(a[i]) != cpu_fold(b[j])) {
            return false;
        }
        i++;
        j++;
    }
}

/* 处理器型号查找（含别名）。 */
const CpuDef *cpu_lookup(const char *name) {
    for (size_t i = 0; i < sizeof CPU_DEFS / sizeof CPU_DEFS[0]; i++) {
        if (cpu_name_eq(CPU_DEFS[i].name, name)) {
            return &CPU_DEFS[i];
        }
    }
    return NULL;
}

/* 指令集级别查找；级别与处理器模式无关，可用于任意输出模式。 */
const CpuDef *cpu_isa_lookup(const char *name) {
    for (size_t i = 0; i < sizeof ISA_DEFS / sizeof ISA_DEFS[0]; i++) {
        if (cpu_name_eq(ISA_DEFS[i].name, name)) {
            return &ISA_DEFS[i];
        }
    }
    return NULL;
}

/* 处理器型号枚举（TC-531 / ADR-0311）：audit 的 min-profile 归约按行序
 * 遍历 CPU_DEFS；别名行与规范行同闭包，代表行取首行。 */
size_t cpu_model_count(void) {
    return sizeof CPU_DEFS / sizeof CPU_DEFS[0];
}

const CpuDef *cpu_model_at(size_t i) {
    if (i >= sizeof CPU_DEFS / sizeof CPU_DEFS[0]) {
        return NULL;
    }
    return &CPU_DEFS[i];
}

/* 单个能力位（0..CPU_FEAT_BITS-1）的显示名，位序与 cpus.dat 的 [isa]
 * 声明顺序一致。组合能力（数据行把 feat 写作 `a+b`）由 cpu_feat_name
 * 按位拆分后拼接。 */
static const char *const CPU_FEAT_NAMES[] = {
""")

    for key, display in FEATURES:
        src.append('    "%s",\n' % display)

    src.append(r"""};

static const char *cpu_feat_single_name(unsigned bit) {
    if (bit < sizeof CPU_FEAT_NAMES / sizeof CPU_FEAT_NAMES[0]) {
        return CPU_FEAT_NAMES[bit];
    }
    return "an unsupported instruction set";
}

/* 单键名（位序，TC-527 / ADR-0310）：bit 越界或未命名返回 NULL，调用方
 * 自行决定回落。与 cpu_feat_single_name 的区别是不给兜底文案。 */
const char *cpu_feat_name_at(unsigned bit) {
    if (bit < sizeof CPU_FEAT_NAMES / sizeof CPU_FEAT_NAMES[0]) {
        return CPU_FEAT_NAMES[bit];
    }
    return NULL;
}

/* 能力显示名。单键原样返回静态名；组合位用 " and " 连接写入 buf
 * （数据行的 feat 列允许 `a+b`，如 vaes+avx512f）。buf 为 NULL 或容量
 * 不足时退回笼统描述，不截断出半个名字。 */
const char *cpu_feat_name(CpuFeat feat, char *buf, size_t cap) {
    const char *first = NULL;
    size_t k = 0;
    int n = 0;

    if (buf == NULL || cap == 0) {
        return "an unsupported instruction set";
    }
    buf[0] = '\0';
    for (unsigned b = 0; b < CPU_FEAT_BITS; b++) {
        if (((feat.w[b / 64] >> (b % 64)) & 1ull) == 0) {
            continue;
        }
        const char *name = cpu_feat_single_name(b);
        size_t len = 0;
        while (name[len]) {
            len++;
        }
        size_t sep = (n > 0) ? 5 : 0; /* " and " */
        if (k + sep + len + 1 > cap) {
            buf[0] = '\0';
            return "an unsupported instruction set";
        }
        if (sep) {
            const char *sp = " and ";
            for (size_t i = 0; i < 5; i++) {
                buf[k++] = sp[i];
            }
        }
        for (size_t i = 0; i < len; i++) {
            buf[k++] = name[i];
        }
        buf[k] = '\0';
        if (n == 0) {
            first = name;
        }
        n++;
    }
    if (n == 0) {
        return "an unsupported instruction set";
    }
    return (n == 1) ? first : buf;
}
""")

    return "".join(hdr), "".join(src)


def main() -> int:
    validate()
    header, source = generate()
    OUT_HDR.write_bytes((header).encode("utf-8"))
    OUT_SRC.write_bytes((source).encode("utf-8"))
    print("generated %s + %s: %d features, %d cpus, %d registers"
          % (OUT_HDR.as_posix(), OUT_SRC.as_posix(), len(FEATURES),
             len(CPUS), len(REGS)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
