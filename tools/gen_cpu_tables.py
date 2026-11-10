#!/usr/bin/env python3
"""生成 CPU 能力表（src/lang_cpu_tables.h）。

数据模型参考 NASM 的 insns.dat（每行指令标注所需 CPU 指令集）：
指令只声明“所需的最低扩展”，处理器型号与指令集级别则映射到
“已启用的扩展集合”。

维护方式：

1. 新增或调整指令集扩展、CPU 型号：修改 tools/cpus.dat。
2. 新增指令的扩展要求：修改本脚本的 INSTRUCTIONS（迁移后改为
   tools/insns.dat）。
3. 运行 `python tools/gen_cpu_tables.py` 重新生成头文件。

生成文件纳入源码树，正常构建不依赖 Python；只有修改数据时才需要
重新生成。生成结果使用 LF 换行，保证跨平台一致。
"""

from __future__ import annotations

import sys
from pathlib import Path

OUT_PATH = Path(__file__).resolve().parent.parent / "src" / "lang_cpu_tables.h"

# ---------------------------------------------------------------------------
# 数据加载：tools/cpus.dat
# ---------------------------------------------------------------------------

# 数据来源：tools/cpus.dat 的 [isa] 与 [cpu] 两个小节。
TOOLS_DIR = Path(__file__).resolve().parent
DAT_PATH = TOOLS_DIR / "cpus.dat"

# max_bits -> 该模式下的基线键；型号闭包必须包含它。
BASE_KEY = {16: "i8086", 32: "i386", 64: "x86-64"}


def fail(msg: str, lineno: int = 0) -> None:
    where = "%s:%d" % (DAT_PATH.name, lineno) if lineno else DAT_PATH.name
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
                "parent": parent,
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
        parent = isa[key]["parent"]
        if parent != "-" and parent not in isa:
            fail("parent '%s' of '%s' is not defined" % (parent, key),
                 isa[key]["line"])
    return isa, order, cpus


def closure(key: str, isa: dict[str, dict]) -> set[str]:
    """沿 parent 链收集 key 及其全部祖先。"""
    out: set[str] = set()
    cur = key
    while cur != "-":
        if cur in out:
            fail("parent chain of '%s' forms a cycle at '%s'" % (key, cur))
        out.add(cur)
        cur = isa[cur]["parent"]
    return out


ISA, ISA_ORDER, RAW_CPUS = load_dat()
FEATURES = [(key, ISA[key]["display"]) for key in ISA_ORDER]
BIT = {key: i for i, key in enumerate(ISA_ORDER)}


def isa_mask(key: str) -> int:
    mask = 0
    for k in closure(key, ISA):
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

# 指令：(助记符, 所需最低扩展键)。未列出的指令不检查 cpu 能力。
INSTRUCTIONS = [
    # SSE 标量单精度
    ("addss", "sse"),
    ("subss", "sse"),
    ("mulss", "sse"),
    ("divss", "sse"),
    ("sqrtss", "sse"),
    ("minss", "sse"),
    ("maxss", "sse"),
    ("comiss", "sse"),
    ("ucomiss", "sse"),
    ("cvtss2si", "sse"),
    ("cvttss2si", "sse"),
    ("cvtsi2ss", "sse"),
    # SSE 打包单精度与逻辑
    ("addps", "sse"),
    ("subps", "sse"),
    ("mulps", "sse"),
    ("divps", "sse"),
    ("sqrtps", "sse"),
    ("minps", "sse"),
    ("maxps", "sse"),
    ("unpcklps", "sse"),
    ("unpckhps", "sse"),
    ("andps", "sse"),
    ("andnps", "sse"),
    ("orps", "sse"),
    ("xorps", "sse"),
    # SSE 传送、比较与洗牌
    ("movss", "sse"),
    ("movaps", "sse"),
    ("movups", "sse"),
    ("movmskps", "sse"),
    ("cmpps", "sse"),
    ("cmpss", "sse"),
    ("shufps", "sse"),
    # SSE 半宽传送与预取
    ("movlps", "sse"),
    ("movhps", "sse"),
    ("movhlps", "sse"),
    ("movlhps", "sse"),
    ("prefetchnta", "sse"),
    ("prefetcht0", "sse"),
    ("prefetcht1", "sse"),
    ("prefetcht2", "sse"),
    # SSE2 标量双精度
    ("addsd", "sse2"),
    ("subsd", "sse2"),
    ("mulsd", "sse2"),
    ("divsd", "sse2"),
    ("sqrtsd", "sse2"),
    ("minsd", "sse2"),
    ("maxsd", "sse2"),
    ("comisd", "sse2"),
    ("ucomisd", "sse2"),
    ("cvtsd2si", "sse2"),
    ("cvttsd2si", "sse2"),
    ("cvtsi2sd", "sse2"),
    # SSE2 打包双精度与逻辑
    ("addpd", "sse2"),
    ("subpd", "sse2"),
    ("mulpd", "sse2"),
    ("divpd", "sse2"),
    ("sqrtpd", "sse2"),
    ("minpd", "sse2"),
    ("maxpd", "sse2"),
    ("unpcklpd", "sse2"),
    ("unpckhpd", "sse2"),
    ("andpd", "sse2"),
    ("andnpd", "sse2"),
    ("orpd", "sse2"),
    ("xorpd", "sse2"),
    # SSE2 传送、比较与洗牌
    ("movsd", "sse2"),
    ("movapd", "sse2"),
    ("movupd", "sse2"),
    ("movmskpd", "sse2"),
    ("cmppd", "sse2"),
    ("cmpsd", "sse2"),
    ("shufpd", "sse2"),
    # SSE2 半宽传送、非临时存储与掩码存储
    ("movlpd", "sse2"),
    ("movhpd", "sse2"),
    ("movntdq", "sse2"),
    ("movnti", "sse2"),
    ("maskmovdqu", "sse2"),
    # SSE2 内存屏障与缓存控制
    ("lfence", "sse2"),
    ("mfence", "sse2"),
    ("sfence", "sse2"),
    ("pause", "sse2"),
    ("clflush", "sse2"),
    # SSE2 转换
    ("cvtss2sd", "sse2"),
    ("cvtsd2ss", "sse2"),
    ("cvtps2pd", "sse2"),
    ("cvtpd2ps", "sse2"),
    ("cvtdq2ps", "sse2"),
    ("cvtps2dq", "sse2"),
    ("cvttps2dq", "sse2"),
    ("cvtdq2pd", "sse2"),
    ("cvtpd2dq", "sse2"),
    ("cvttpd2dq", "sse2"),
    # SSE2 打包整数：传送
    ("movdqa", "sse2"),
    ("movdqu", "sse2"),
    ("movd", "sse2"),
    ("movq", "sse2"),
    # SSE2 打包整数：算术
    ("paddb", "sse2"),
    ("paddw", "sse2"),
    ("paddd", "sse2"),
    ("paddq", "sse2"),
    ("psubb", "sse2"),
    ("psubw", "sse2"),
    ("psubd", "sse2"),
    ("psubq", "sse2"),
    ("paddsb", "sse2"),
    ("paddsw", "sse2"),
    ("paddusb", "sse2"),
    ("paddusw", "sse2"),
    ("psubsb", "sse2"),
    ("psubsw", "sse2"),
    ("psubusb", "sse2"),
    ("psubusw", "sse2"),
    ("pmullw", "sse2"),
    ("pmulhw", "sse2"),
    ("pmulhuw", "sse2"),
    ("pmuludq", "sse2"),
    ("pmaddwd", "sse2"),
    ("psadbw", "sse2"),
    # SSE2 打包整数：均值与最值
    ("pavgb", "sse2"),
    ("pavgw", "sse2"),
    ("pminsw", "sse2"),
    ("pmaxsw", "sse2"),
    ("pminub", "sse2"),
    ("pmaxub", "sse2"),
    # SSE2 打包整数：逻辑与比较
    ("pand", "sse2"),
    ("pandn", "sse2"),
    ("por", "sse2"),
    ("pxor", "sse2"),
    ("pcmpeqb", "sse2"),
    ("pcmpeqw", "sse2"),
    ("pcmpeqd", "sse2"),
    ("pcmpgtb", "sse2"),
    ("pcmpgtw", "sse2"),
    ("pcmpgtd", "sse2"),
    # SSE2 打包整数：解包与打包
    ("punpcklbw", "sse2"),
    ("punpcklwd", "sse2"),
    ("punpckldq", "sse2"),
    ("punpcklqdq", "sse2"),
    ("punpckhbw", "sse2"),
    ("punpckhwd", "sse2"),
    ("punpckhdq", "sse2"),
    ("punpckhqdq", "sse2"),
    ("packsswb", "sse2"),
    ("packssdw", "sse2"),
    ("packuswb", "sse2"),
    # SSE2 打包整数：移位与洗牌
    ("psllw", "sse2"),
    ("pslld", "sse2"),
    ("psllq", "sse2"),
    ("psrlw", "sse2"),
    ("psrld", "sse2"),
    ("psrlq", "sse2"),
    ("psraw", "sse2"),
    ("psrad", "sse2"),
    ("pslldq", "sse2"),
    ("psrldq", "sse2"),
    ("pshufd", "sse2"),
    ("pshuflw", "sse2"),
    ("pshufhw", "sse2"),
    # SSE3
    ("addsubps", "sse3"),
    ("addsubpd", "sse3"),
    ("haddps", "sse3"),
    ("haddpd", "sse3"),
    ("hsubps", "sse3"),
    ("hsubpd", "sse3"),
    ("lddqu", "sse3"),
    ("movddup", "sse3"),
    ("movshdup", "sse3"),
    ("movsldup", "sse3"),
    ("fisttp", "sse3"),
    ("monitor", "sse3"),
    ("mwait", "sse3"),
    # SSSE3
    ("pshufb", "ssse3"),
    ("phaddw", "ssse3"),
    ("phaddd", "ssse3"),
    ("phaddsw", "ssse3"),
    ("pmaddubsw", "ssse3"),
    ("phsubw", "ssse3"),
    ("phsubd", "ssse3"),
    ("phsubsw", "ssse3"),
    ("psignb", "ssse3"),
    ("psignw", "ssse3"),
    ("psignd", "ssse3"),
    ("pmulhrsw", "ssse3"),
    ("pabsb", "ssse3"),
    ("pabsw", "ssse3"),
    ("pabsd", "ssse3"),
    ("palignr", "ssse3"),
    # SSE4.1
    ("roundss", "sse41"),
    ("roundsd", "sse41"),
    ("roundps", "sse41"),
    ("roundpd", "sse41"),
    ("blendps", "sse41"),
    ("blendpd", "sse41"),
    ("blendvps", "sse41"),
    ("blendvpd", "sse41"),
    ("pblendvb", "sse41"),
    ("pblendw", "sse41"),
    ("dpps", "sse41"),
    ("dppd", "sse41"),
    ("extractps", "sse41"),
    ("insertps", "sse41"),
    ("movntdqa", "sse41"),
    ("mpsadbw", "sse41"),
    ("packusdw", "sse41"),
    ("pcmpeqq", "sse41"),
    ("pextrb", "sse41"),
    ("pextrd", "sse41"),
    ("pextrq", "sse41"),
    ("phminposuw", "sse41"),
    ("pinsrb", "sse41"),
    ("pinsrd", "sse41"),
    ("pinsrq", "sse41"),
    ("pmaxsb", "sse41"),
    ("pmaxsd", "sse41"),
    ("pmaxuw", "sse41"),
    ("pmaxud", "sse41"),
    ("pminsb", "sse41"),
    ("pminsd", "sse41"),
    ("pminuw", "sse41"),
    ("pminud", "sse41"),
    ("pmovsxbw", "sse41"),
    ("pmovsxbd", "sse41"),
    ("pmovsxbq", "sse41"),
    ("pmovsxwd", "sse41"),
    ("pmovsxwq", "sse41"),
    ("pmovsxdq", "sse41"),
    ("pmovzxbw", "sse41"),
    ("pmovzxbd", "sse41"),
    ("pmovzxbq", "sse41"),
    ("pmovzxwd", "sse41"),
    ("pmovzxwq", "sse41"),
    ("pmovzxdq", "sse41"),
    ("pmuldq", "sse41"),
    ("pmulld", "sse41"),
    ("ptest", "sse41"),
    # SSE4.2
    ("pcmpestri", "sse42"),
    ("pcmpestrm", "sse42"),
    ("pcmpistri", "sse42"),
    ("pcmpistrm", "sse42"),
    # 原子与系统信息指令
    ("cmpxchg8b", "cx8"),
    ("cmpxchg16b", "cx16"),
    ("rdtscp", "rdtscp"),
    ("xgetbv", "xsave"),
    ("xsetbv", "xsave"),
    # 位计数、字节序与随机数指令
    ("popcnt", "popcnt"),
    ("lzcnt", "abm"),
    ("tzcnt", "bmi1"),
    ("crc32", "sse42"),
    ("movbe", "movbe"),
    ("rdrand", "rdrand"),
    ("rdseed", "rdseed"),
    ("rdpkru", "pku"),
    ("wrpkru", "pku"),

    # AVX/AVX2：全部 VEX 编码指令（浮点、传送、转换、比较、打包整数、
    # 洗牌/排列、广播与零化等）已迁移至 tools/insns.dat，由
    # gen_insn_tables.py 统一提供能力映射。
]


# ---------------------------------------------------------------------------
# 校验
# ---------------------------------------------------------------------------

def validate() -> None:
    if len(ISA_ORDER) > 64:
        fail("too many isa keys for a 64-bit mask")
    for key in ISA_ORDER:
        feat_ident(key)

    seen: set[str] = set()
    for mn, feat in INSTRUCTIONS:
        if feat not in ISA:
            fail("instruction '%s' refers to unknown feature '%s'"
                 % (mn, feat))
        if mn != mn.lower() or not mn.isalnum():
            fail("instruction '%s' must be lowercase alphanumeric" % mn)
        if mn in seen:
            fail("instruction '%s' duplicates an earlier entry" % mn)
        seen.add(mn)


# ---------------------------------------------------------------------------
# 代码生成
# ---------------------------------------------------------------------------

HEADER = """\
/* 自动生成文件，请勿手工编辑。
 * 生成器：tools/gen_cpu_tables.py（数据源：tools/cpus.dat）
 * 重新生成：python tools/gen_cpu_tables.py
 *
 * [isa] 指令集词表与 [cpu] 型号表由 cpus.dat 提供，型号的能力掩码由
 * 扩展闭包展开。max_bits 小于 64 的型号在 64 位输出下会被 cpu 伪指令
 * 拒绝；data_bus/addr_bus 等参考字段只存在于数据文件，不参与判断。
 */
#ifndef TATUM_LANG_CPU_TABLES_H
#define TATUM_LANG_CPU_TABLES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 指令集扩展能力位，位序与 cpus.dat 中 [isa] 的声明顺序一致。
 * 使用宏而非 enum：枚举底层类型是 int，超过 31 位会被截断。 */
typedef uint64_t CpuFeat;

"""


def generate() -> str:
    lines = [HEADER]

    for i, (key, _) in enumerate(FEATURES):
        lines.append("#define %s (1ull << %d)\n" % (feat_ident(key), i))
    lines.append("\n")

    lines.append("typedef struct {\n"
                 "    const char *name;\n"
                 "    CpuFeat     feat;\n"
                 "    unsigned    max_bits;\n"
                 "} CpuDef;\n\n")
    lines.append("typedef struct {\n"
                 "    const char *mn;\n"
                 "    CpuFeat     feat;\n"
                 "} InsnCpuDef;\n\n")

    lines.append("/* 处理器型号（含别名行）。查找时忽略大小写、'-'、'_' 与 '.'。 */\n")
    lines.append("static const CpuDef CPU_DEFS[] = {\n")
    for c in CPUS:
        for name in [c["name"]] + c["aliases"]:
            lines.append('    {"%s", 0x%016Xull, %d},\n'
                         % (name, c["feat"], c["max_bits"]))
    lines.append("};\n\n")

    lines.append("/* 指令集级别：与处理器模式无关，max_bits 恒为 64。 */\n")
    lines.append("static const CpuDef ISA_DEFS[] = {\n")
    for key in ISA_ORDER:
        lines.append('    {"%s", 0x%016Xull, 64},\n' % (key, isa_mask(key)))
    lines.append("};\n\n")

    lines.append("/* 指令 -> 所需最低扩展；未列出的指令不做 cpu 限制。 */\n")
    lines.append("static const InsnCpuDef INSN_CPU_DEFS[] = {\n")
    for mn, feat in INSTRUCTIONS:
        lines.append('    {"%s", %s},\n' % (mn, feat_ident(feat)))
    lines.append("};\n\n")

    lines.append(r"""static char cpu_fold(char c) {
    return (char)((c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c);
}

static bool cpu_ignored(char c) {
    return c == '-' || c == '_' || c == '.';
}

/* CPU 名比较：大小写不敏感，且忽略 '-'、'_' 与 '.'。 */
static bool cpu_name_eq(const char *a, const char *b) {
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

/* 助记符比较：只忽略大小写。 */
static bool cpu_mn_eq(const char *a, const char *b) {
    for (;;) {
        char ca = cpu_fold(*a);
        char cb = cpu_fold(*b);

        if (ca != cb) {
            return false;
        }
        if (!ca) {
            return true;
        }
        a++;
        b++;
    }
}

/* 处理器型号查找（含别名）。 */
static const CpuDef *cpu_lookup(const char *name) {
    for (size_t i = 0; i < sizeof CPU_DEFS / sizeof CPU_DEFS[0]; i++) {
        if (cpu_name_eq(CPU_DEFS[i].name, name)) {
            return &CPU_DEFS[i];
        }
    }
    return NULL;
}

/* 指令集级别查找；级别与处理器模式无关，可用于任意输出模式。 */
static const CpuDef *cpu_isa_lookup(const char *name) {
    for (size_t i = 0; i < sizeof ISA_DEFS / sizeof ISA_DEFS[0]; i++) {
        if (cpu_name_eq(ISA_DEFS[i].name, name)) {
            return &ISA_DEFS[i];
        }
    }
    return NULL;
}

static const char *cpu_feat_name(CpuFeat feat) {
    switch (feat) {
""")

    for key, display in FEATURES:
        lines.append('    case %s:\n        return "%s";\n'
                     % (feat_ident(key), display))

    lines.append(r"""    default:
        return "an unsupported instruction set";
    }
}

/* 返回助记符所需的最低扩展；不在表中时返回 0（不限制）。 */
static CpuFeat cpu_insn_feat(const char *mn) {
    for (size_t i = 0; i < sizeof INSN_CPU_DEFS / sizeof INSN_CPU_DEFS[0];
         i++) {
        if (cpu_mn_eq(INSN_CPU_DEFS[i].mn, mn)) {
            return INSN_CPU_DEFS[i].feat;
        }
    }
    return 0;
}

#endif /* TATUM_LANG_CPU_TABLES_H */
""")

    return "".join(lines)


def main() -> int:
    validate()
    text = generate()
    OUT_PATH.write_text(text, encoding="utf-8", newline="\n")
    print("generated %s: %d features, %d cpus, %d instructions"
          % (OUT_PATH.as_posix(), len(FEATURES), len(CPUS),
             len(INSTRUCTIONS)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
